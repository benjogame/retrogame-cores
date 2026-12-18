# Play! (PS2) en iPad con el JIT de StikDebug (iPadOS 26, iPad M2): la memoria ejecutable la entrega
# retroGame (RETRO_ENVIRONMENT_EXEC_MEM_ALLOC, doble mapeo: se escribe por un alias RW y se ejecuta
# desde la región RX). Play! reservaba una página por bloque con vm_allocate y cambiaba permisos con
# vm_protect, que en iPadOS 26 con TXM ya no funciona. Aquí los bloques salen de franjas de 32 MB.
import sys, pathlib

root = pathlib.Path(sys.argv[1])

def patch(rel, old, new, count=1):
    p = root / rel
    s = p.read_text()
    if old not in s:
        sys.exit(f"parche play: no se encontró el texto esperado en {rel}:\n{old[:120]}")
    p.write_text(s.replace(old, new, count))

# --- CodeGen: MemoryFunction.h
patch("deps/CodeGen/include/MemoryFunction.h",
      "\tvoid* GetCode() const;",
      "\tvoid* GetCode() const;\n\tvoid* GetWritableCode() const;")
patch("deps/CodeGen/include/MemoryFunction.h",
      "\tvoid* m_code;\n\tsize_t m_size;",
      "\tvoid* m_code;\n\tsize_t m_size;\n\tvoid* m_rw = nullptr;\n\tbool m_pooled = false;")

# --- CodeGen: MemoryFunction.cpp
mf = "deps/CodeGen/src/MemoryFunction.cpp"
patch(mf, "CMemoryFunction::CMemoryFunction()\n", r'''#include <mutex>
#include <algorithm>

// retroGame: memoria ejecutable entregada por el frontend (ver main_libretro.cpp).
extern "C" {
void* (*CodeGen_ExecAlloc)(size_t size, void** rw) = nullptr;
}
static std::mutex s_execPoolMutex;
static uint8* s_execPoolRx = nullptr;
static uint8* s_execPoolRw = nullptr;
static size_t s_execPoolLeft = 0;

extern "C" void CodeGen_ResetExecPool()
{
	std::lock_guard<std::mutex> lock(s_execPoolMutex);
	s_execPoolRx = s_execPoolRw = nullptr;
	s_execPoolLeft = 0;
}

static void* CodeGenPoolAlloc(size_t size, void** rw)
{
	if(!CodeGen_ExecAlloc) return nullptr;
	size = (size + BLOCK_ALIGN - 1) & ~static_cast<size_t>(BLOCK_ALIGN - 1);
	std::lock_guard<std::mutex> lock(s_execPoolMutex);
	if(size > s_execPoolLeft)
	{
		size_t slab = std::max<size_t>(size, 32 * 1024 * 1024);
		void* slabRw = nullptr;
		void* slabRx = CodeGen_ExecAlloc(slab, &slabRw);
		if(!slabRx || !slabRw) return nullptr;
		s_execPoolRx = reinterpret_cast<uint8*>(slabRx);
		s_execPoolRw = reinterpret_cast<uint8*>(slabRw);
		s_execPoolLeft = slab;
	}
	void* rx = s_execPoolRx;
	*rw = s_execPoolRw;
	s_execPoolRx += size;
	s_execPoolRw += size;
	s_execPoolLeft -= size;
	return rx;
}

CMemoryFunction::CMemoryFunction()
''')
patch(mf, "#elif defined(MEMFUNC_USE_MACHVM)\n\tvm_size_t page_size = 0;",
      "#elif defined(MEMFUNC_USE_MACHVM)\n\tvoid* pooledRw = nullptr;\n\tif((m_code = CodeGenPoolAlloc(size, &pooledRw)) != nullptr)\n\t{\n\t\tmemcpy(pooledRw, code, size);\n\t\tm_rw = pooledRw;\n\t\tm_pooled = true;\n\t\tm_size = size;\n\t}\n\telse\n\t{\n\tvm_size_t page_size = 0;")
patch(mf, "\tm_size = allocSize;\n#elif defined(MEMFUNC_USE_MMAP)",
      "\tm_size = allocSize;\n\t}\n#elif defined(MEMFUNC_USE_MMAP)")
patch(mf, "#elif defined(MEMFUNC_USE_MACHVM)\n\t\tvm_deallocate(",
      "#elif defined(MEMFUNC_USE_MACHVM)\n\t\tif(!m_pooled) vm_deallocate(")
patch(mf, "\tm_code = nullptr;\n\tm_size = 0;\n",
      "\tm_code = nullptr;\n\tm_size = 0;\n\tm_rw = nullptr;\n\tm_pooled = false;\n")
patch(mf, "\tstd::swap(m_size, rhs.m_size);\n",
      "\tstd::swap(m_size, rhs.m_size);\n\tstd::swap(m_rw, rhs.m_rw);\n\tstd::swap(m_pooled, rhs.m_pooled);\n")
patch(mf, "void* CMemoryFunction::GetCode() const\n{\n\treturn m_code;\n}\n",
      "void* CMemoryFunction::GetCode() const\n{\n\treturn m_code;\n}\n\nvoid* CMemoryFunction::GetWritableCode() const\n{\n\treturn m_rw ? m_rw : m_code;\n}\n")
# Con doble mapeo no se cambian permisos: se escribe por el alias RW.
patch(mf, "#if defined(MEMFUNC_USE_MACHVM) && defined(MEMFUNC_MACHVM_STRICT_PROTECTION)\n\tkern_return_t result = vm_protect(mach_task_self(), reinterpret_cast<vm_address_t>(m_code), m_size, 0, VM_PROT_READ | VM_PROT_WRITE);",
      "#if defined(MEMFUNC_USE_MACHVM) && defined(MEMFUNC_MACHVM_STRICT_PROTECTION)\n\tif(m_pooled) return;\n\tkern_return_t result = vm_protect(mach_task_self(), reinterpret_cast<vm_address_t>(m_code), m_size, 0, VM_PROT_READ | VM_PROT_WRITE);")
patch(mf, "#if defined(MEMFUNC_USE_MACHVM) && defined(MEMFUNC_MACHVM_STRICT_PROTECTION)\n\tkern_return_t result = vm_protect(mach_task_self(), reinterpret_cast<vm_address_t>(m_code), m_size, 0, VM_PROT_READ | VM_PROT_EXECUTE);\n\tassert(result == 0);",
      "#if defined(MEMFUNC_USE_MACHVM) && defined(MEMFUNC_MACHVM_STRICT_PROTECTION)\n\tif(!m_pooled)\n\t{\n\tkern_return_t result = vm_protect(mach_task_self(), reinterpret_cast<vm_address_t>(m_code), m_size, 0, VM_PROT_READ | VM_PROT_EXECUTE);\n\tassert(result == 0);\n\t}")

# --- Play: enlaces entre bloques escritos por el alias RW
patch("Source/BasicBlock.cpp",
      "\tauto code = reinterpret_cast<uint8*>(m_function.GetCode());\n\tm_function.BeginModify();",
      "\tauto code = reinterpret_cast<uint8*>(m_function.GetWritableCode());\n\tm_function.BeginModify();", count=2)
s = (root / "Source/BasicBlock.cpp").read_text()
if s.count("GetWritableCode()") != 2:
    sys.exit("parche play: BasicBlock.cpp no tiene los dos puntos de enlace esperados")

# --- Play libretro: pedir la memoria al frontend
ml = "Source/ui_libretro/main_libretro.cpp"
patch(ml, "bool retro_load_game(const retro_game_info* info)\n{", r'''extern "C" void* (*CodeGen_ExecAlloc)(size_t size, void** rw);
extern "C" void CodeGen_ResetExecPool();

// Igual que retro_exec_mem_alloc de libretro.h (RETRO_ENVIRONMENT_EXEC_MEM_ALLOC = 83, modo 4 = doble mapeo).
struct retrogame_exec_mem_alloc
{
	unsigned version;
	size_t size;
	unsigned mode;
	void* rx;
	void* rw;
};

static void* Play_ExecAlloc(size_t size, void** rw)
{
	retrogame_exec_mem_alloc request = {1, size, 0, nullptr, nullptr};
	if(g_environ_cb && g_environ_cb(83, &request) && request.mode == 4 && request.rx && request.rw)
	{
		*rw = request.rw;
		return request.rx;
	}
	return nullptr;
}

bool retro_load_game(const retro_game_info* info)
{
	CodeGen_ResetExecPool();
	CodeGen_ExecAlloc = Play_ExecAlloc;''')
print("parche play: aplicado")
