# Play! (PS2) en iPad con el JIT de StikDebug (iPadOS 26, iPad M2): la memoria ejecutable la entrega
# retroGame (RETRO_ENVIRONMENT_EXEC_MEM_ALLOC, doble mapeo: se escribe por un alias RW y se ejecuta
# desde la región RX). Play! reservaba una página por bloque con vm_allocate y cambiaba permisos con
# vm_protect, que en iPadOS 26 con TXM ya no funciona. Aquí los bloques salen de franjas de 32 MB.
#
# Importante: Play! genera código ya en retro_init (el «bloque vacío» de cada procesador, que es el
# primero que se ejecuta). Por eso la función que pide la memoria se registra en retro_init, antes de
# crear la máquina virtual, y no en retro_load_game.
import sys, pathlib

root = pathlib.Path(sys.argv[1])

def patch(rel, old, new, count=1):
    p = root / rel
    s = p.read_text()
    if s.count(old) < count:
        sys.exit(f"parche play: no se encontró el texto esperado en {rel}:\n{old[:120]}")
    p.write_text(s.replace(old, new, count))

# --- CodeGen: MemoryFunction.h
patch("deps/CodeGen/include/MemoryFunction.h",
      "\tvoid* GetCode() const;",
      "\tvoid* GetCode() const;\n\tvoid* GetWritableCode() const;")
patch("deps/CodeGen/include/MemoryFunction.h",
      "\tvoid* m_code;\n\tsize_t m_size;",
      "\tvoid* m_code;\n\tsize_t m_size;\n\tvoid* m_rw = nullptr;")

# --- CodeGen: MemoryFunction.cpp
mf = "deps/CodeGen/src/MemoryFunction.cpp"
patch(mf, "CMemoryFunction::CMemoryFunction()\n", r'''#include <map>
#include <mutex>
#include <set>
#include <utility>

// retroGame: memoria ejecutable entregada por la app (ver main_libretro.cpp).
// Con m_rw != nullptr el bloque vive en esta bolsa: se ejecuta en m_code y se escribe en m_rw.
extern "C" {
void* (*CodeGen_ExecAlloc)(size_t size, void** rw) = nullptr;
}

namespace
{
	constexpr size_t EXEC_SLAB_SIZE = 32 * 1024 * 1024;

	struct EXEC_FREE_RANGE
	{
		size_t size;
		ptrdiff_t rwDelta; //rw - rx, distinto en cada franja
	};

	std::mutex g_execMutex;
	std::map<uintptr_t, EXEC_FREE_RANGE> g_execFree;
	std::set<std::pair<size_t, uintptr_t>> g_execFreeBySize;

	size_t ExecRound(size_t size)
	{
		return (size + BLOCK_ALIGN - 1) & ~static_cast<size_t>(BLOCK_ALIGN - 1);
	}

	void ExecInsertFree(uintptr_t rx, EXEC_FREE_RANGE range)
	{
		g_execFree.emplace(rx, range);
		g_execFreeBySize.emplace(range.size, rx);
	}

	std::map<uintptr_t, EXEC_FREE_RANGE>::iterator ExecEraseFree(std::map<uintptr_t, EXEC_FREE_RANGE>::iterator it)
	{
		g_execFreeBySize.erase({it->second.size, it->first});
		return g_execFree.erase(it);
	}

	void* ExecPoolAlloc(size_t size, void** rw)
	{
		if(!CodeGen_ExecAlloc) return nullptr;
		size = ExecRound(size);
		std::lock_guard<std::mutex> lock(g_execMutex);
		auto bySize = g_execFreeBySize.lower_bound({size, 0});
		if(bySize == g_execFreeBySize.end())
		{
			size_t slabSize = std::max(size, EXEC_SLAB_SIZE);
			void* slabRw = nullptr;
			void* slabRx = CodeGen_ExecAlloc(slabSize, &slabRw);
			if(!slabRx || !slabRw) return nullptr;
			ExecInsertFree(reinterpret_cast<uintptr_t>(slabRx),
			               {slabSize, reinterpret_cast<uint8*>(slabRw) - reinterpret_cast<uint8*>(slabRx)});
			bySize = g_execFreeBySize.lower_bound({size, 0});
		}
		uintptr_t rx = bySize->second;
		auto it = g_execFree.find(rx);
		auto range = it->second;
		ExecEraseFree(it);
		if(range.size > size)
		{
			ExecInsertFree(rx + size, {range.size - size, range.rwDelta});
		}
		*rw = reinterpret_cast<uint8*>(rx) + range.rwDelta;
		return reinterpret_cast<void*>(rx);
	}

	void ExecPoolFree(void* rxPtr, void* rwPtr, size_t size)
	{
		size = ExecRound(size);
		auto rx = reinterpret_cast<uintptr_t>(rxPtr);
		EXEC_FREE_RANGE range = {size, reinterpret_cast<uint8*>(rwPtr) - reinterpret_cast<uint8*>(rxPtr)};
		std::lock_guard<std::mutex> lock(g_execMutex);
		auto next = g_execFree.lower_bound(rx);
		if(next != g_execFree.end() && next->first == rx + range.size && next->second.rwDelta == range.rwDelta)
		{
			range.size += next->second.size;
			next = ExecEraseFree(next);
		}
		if(next != g_execFree.begin())
		{
			auto prev = std::prev(next);
			if(prev->first + prev->second.size == rx && prev->second.rwDelta == range.rwDelta)
			{
				rx = prev->first;
				range.size += prev->second.size;
				ExecEraseFree(prev);
			}
		}
		ExecInsertFree(rx, range);
	}
}

extern "C" void CodeGen_ResetExecPool()
{
	std::lock_guard<std::mutex> lock(g_execMutex);
	g_execFree.clear();
	g_execFreeBySize.clear();
}

CMemoryFunction::CMemoryFunction()
''')
patch(mf, ": m_code(nullptr)\n{\n#if defined(MEMFUNC_USE_WIN32)\n\tm_size = size;",
      ": m_code(nullptr)\n{\n"
      "\tif(void* rx = ExecPoolAlloc(size, &m_rw))\n\t{\n"
      "\t\tmemcpy(m_rw, code, size);\n\t\tm_code = rx;\n\t\tm_size = size;\n\t\tClearCache();\n\t\treturn;\n\t}\n"
      "#if defined(MEMFUNC_USE_WIN32)\n\tm_size = size;")
patch(mf, "void CMemoryFunction::Reset()\n{\n",
      "void CMemoryFunction::Reset()\n{\n\tif(m_rw != nullptr)\n\t{\n\t\tExecPoolFree(m_code, m_rw, m_size);\n\t\tm_code = nullptr;\n\t\tm_rw = nullptr;\n\t}\n")
patch(mf, "\tstd::swap(m_size, rhs.m_size);\n",
      "\tstd::swap(m_size, rhs.m_size);\n\tstd::swap(m_rw, rhs.m_rw);\n")
patch(mf, "void* CMemoryFunction::GetCode() const\n{\n\treturn m_code;\n}\n",
      "void* CMemoryFunction::GetCode() const\n{\n\treturn m_code;\n}\n\nvoid* CMemoryFunction::GetWritableCode() const\n{\n\treturn m_rw ? m_rw : m_code;\n}\n")
# Con doble mapeo no se cambian permisos: se escribe por el alias RW.
patch(mf, "void CMemoryFunction::BeginModify()\n{\n",
      "void CMemoryFunction::BeginModify()\n{\n\tif(m_rw) return;\n")
patch(mf, "void CMemoryFunction::EndModify()\n{\n",
      "void CMemoryFunction::EndModify()\n{\n\tif(m_rw)\n\t{\n\t\tClearCache();\n\t\treturn;\n\t}\n")

# --- Play: enlaces entre bloques escritos por el alias RW
patch("Source/BasicBlock.cpp",
      "\tauto code = reinterpret_cast<uint8*>(m_function.GetCode());\n\tm_function.BeginModify();",
      "\tauto code = reinterpret_cast<uint8*>(m_function.GetWritableCode());\n\tm_function.BeginModify();", count=2)

# --- Play libretro: pedir la memoria a la app
ml = "Source/ui_libretro/main_libretro.cpp"
patch(ml, "void retro_init()\n{", r'''extern "C" void* (*CodeGen_ExecAlloc)(size_t size, void** rw);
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

void retro_init()
{
	// Antes de crear la máquina: su hilo ya compila código al arrancar.
	CodeGen_ResetExecPool();
	CodeGen_ExecAlloc = Play_ExecAlloc;''')
# Al salir: Release() borra los programas de OpenGL, y se llamaba en cada vuelta mientras la consola terminaba de parar.
# Si entre dos vueltas llegaba otra imagen, se dibujaba con un programa ya borrado y la app se cerraba. Ahora se atienden
# las imágenes pendientes hasta que para, y se libera todo una sola vez.
patch(ml, """				std::this_thread::yield();
				gsHandler->Release();
			}
""", """				std::this_thread::yield();
				gsHandler->FlushMailBox();
			}
			gsHandler->Release();
""")
# El aviso «sin JIT no se puede» solo se compilaba con -DIOS, que esta receta no define: sin él, Play! aceptaba
# el juego sin JIT y la app se cerraba.
patch(ml, "#if defined(IOS)", "#if defined(IOS) || defined(__APPLE__)")
print("parche play: aplicado")
