# Azahar (3DS) en iPad con el JIT de StikDebug. De serie, la versión de iOS lleva el JIT apagado a la
# fuerza y va con intérprete. En iPadOS 26 con TXM la memoria ejecutable no puede cambiar de permisos:
# se escribe por un alias RW y se ejecuta por otro RX, y la entrega retroGame
# (RETRO_ENVIRONMENT_EXEC_MEM_ALLOC, modo «doble mapeo»).
# - dynarmic (procesador ARM11) y el compilador de shaders pasan de CodeBlock (mprotect) a DualCodeBlock.
# - Si retroGame no puede dar la memoria, Azahar sigue con el intérprete rápido, como antes.
# Con -DRETROGAME_HOST_JIT se activa el mismo camino fuera de iOS (banco de pruebas en Mac).
import sys, pathlib

root = pathlib.Path(sys.argv[1])

def patch(rel, old, new, count=1):
    p = root / rel
    s = p.read_text()
    if s.count(old) < max(count, 1):
        sys.exit(f"parche azahar: no se encontró el texto esperado en {rel}:\n{old[:160]}")
    p.write_text(s.replace(old, new) if count == 0 else s.replace(old, new, count))

# --- oaknut (hay dos copias: la de Azahar y la de dynarmic): memoria entregada por el frontend
for base in ("externals/oaknut", "externals/dynarmic/externals/oaknut"):
    f = f"{base}/include/oaknut/dual_code_block.hpp"
    patch(f, "class DualCodeBlock {\npublic:\n    explicit DualCodeBlock(std::size_t size)\n        : m_size(size)\n    {\n",
r'''// retroGame: si están definidas, la memoria la da el frontend (rx = ejecutar, *rw = escribir).
inline void* (*exec_alloc_hook)(std::size_t size, void** rw) = nullptr;
inline void (*exec_free_hook)(void* rx) = nullptr;

class DualCodeBlock {
public:
    explicit DualCodeBlock(std::size_t size)
        : m_size(size)
    {
        if (exec_alloc_hook) {
            void* rw = nullptr;
            void* rx = exec_alloc_hook(size, &rw);
            if (!rx || !rw)
                throw std::bad_alloc{};
            m_xmem = static_cast<std::uint32_t*>(rx);
            m_wmem = static_cast<std::uint32_t*>(rw);
            m_hooked = true;
            return;
        }
''')
    patch(f, "    ~DualCodeBlock()\n    {\n",
r'''    ~DualCodeBlock()
    {
        if (m_hooked) {
            if (exec_free_hook)
                exec_free_hook(m_xmem);
            return;
        }
''')
    patch(f, "#elif defined(__APPLE__)\n#else\n        munmap(m_wmem, m_size);",
             "#elif defined(__APPLE__)\n        munmap(m_wmem, m_size);\n        munmap(m_xmem, m_size);\n#else\n        munmap(m_wmem, m_size);")
    patch(f, "    std::size_t m_size = 0;\n};", "    std::size_t m_size = 0;\n    bool m_hooked = false;\n};")

# --- dynarmic: doble mapeo. Azahar no usa fastmem (lee la memoria por tabla de páginas), así que
# tampoco hace falta el manejador de excepciones, que chocaría con el depurador de StikDebug.
d = "externals/dynarmic/src/dynarmic/backend/arm64/"
h, c = d + "address_space.h", d + "address_space.cpp"
patch(h, "#include <oaknut/code_block.hpp>", "#include <oaknut/dual_code_block.hpp>")
patch(h, "        mem.protect();", "        // doble mapeo: los permisos no cambian")
patch(h, "        mem.unprotect();", "        // doble mapeo: los permisos no cambian")
patch(h, "    oaknut::CodeBlock mem;", "    oaknut::DualCodeBlock mem;")
patch(c, "        , code(mem.ptr(), mem.ptr())", "        , code(mem.wptr(), mem.xptr())")
patch(c, '''    exception_handler.Register(mem, code_cache_size);
    exception_handler.SetFastmemCallback([this](u64 host_pc) {
        return FastmemCallback(host_pc);
    });
''', "")
patch(c, "for (u32* ptr = mem.ptr();", "for (u32* ptr = mem.xptr();")
patch(c, "CodeGenerator c{mem.ptr(), mem.ptr()};", "CodeGenerator c{mem.wptr(), mem.xptr()};", count=0)
if "mem.ptr()" in (root / c).read_text():
    sys.exit("parche azahar: queda un mem.ptr() en address_space.cpp")

# --- Azahar: caché de código más pequeña. Hay un compilador por núcleo del 3DS (4) y por proceso;
# con los 128 MB de serie no caben en la bolsa de 384 MB. El código de un juego de 3DS ocupa pocos MB.
patch("src/core/arm/dynarmic/arm_dynarmic.cpp", "    config.define_unpredictable_behaviour = true;\n",
'''    config.define_unpredictable_behaviour = true;
#if CITRA_ARCH(arm64)
    // El compilador inicial (sin proceso) apenas ejecuta nada.
    config.code_cache_size = (current_page_table ? 32 : 2) * 1024 * 1024;
#endif
''')
patch("src/core/arm/dynarmic/arm_dynarmic.cpp", '#include "common/assert.h"\n', '#include "common/arch.h"\n#include "common/assert.h"\n')

# --- Azahar: compilador de shaders de la GPU del 3DS
sh, sc = "src/video_core/shader/shader_jit_a64_compiler.h", "src/video_core/shader/shader_jit_a64_compiler.cpp"
patch(sh, "#include <oaknut/code_block.hpp>", "#include <oaknut/dual_code_block.hpp>")
patch(sh, "std::unique_ptr<oaknut::CodeBlock> code_mem;", "std::unique_ptr<oaknut::DualCodeBlock> code_mem;")
patch(sh, "code_mem->ptr()", "code_mem->xptr()")
patch(sc, "std::make_unique<oaknut::CodeBlock>(code_size);\n    code_mem->unprotect();", "std::make_unique<oaknut::DualCodeBlock>(code_size);")
patch(sc, "reinterpret_cast<std::byte*>(code_mem->ptr())", "reinterpret_cast<std::byte*>(code_mem->xptr())")
patch(sc, "std::memcpy(code_mem->ptr(),", "std::memcpy(code_mem->wptr(),")
patch(sc, "    code_mem->protect();\n", "")

# --- Azahar libretro: pedir la memoria a retroGame y encender el JIT solo si la da
e = "src/citra_libretro/environment.cpp"
patch("src/citra_libretro/environment.h", "#ifdef IOS\nbool CanUseJIT();", "#if defined(IOS) || defined(RETROGAME_HOST_JIT)\nbool CanUseJIT();")
patch(e, '#include "core/3ds.h"\n', '#include "core/3ds.h"\n#if defined(IOS) || defined(RETROGAME_HOST_JIT)\n#include <oaknut/dual_code_block.hpp>\n#endif\n')
patch(e, '''#ifdef IOS
bool CanUseJIT() {
    bool can_jit = false;
    return environ_cb(RETRO_ENVIRONMENT_GET_JIT_CAPABLE, &can_jit) && can_jit;
}
''', r'''#if defined(IOS) || defined(RETROGAME_HOST_JIT)
// Igual que en libretro.h reciente (la copia que trae Azahar es anterior a estas llamadas).
struct RetrogameExecMemAlloc {
    unsigned version;
    size_t size;
    unsigned mode;
    void* rx;
    void* rw;
};
struct RetrogameExecMemFree {
    void* rx;
};
constexpr unsigned kExecMemAlloc = 83;
constexpr unsigned kExecMemFree = 84;
constexpr unsigned kExecMemDualMap = 4;

static void* HostExecAlloc(std::size_t size, void** rw) {
    RetrogameExecMemAlloc request{1, size, 0, nullptr, nullptr};
    if (!environ_cb(kExecMemAlloc, &request) || request.mode != kExecMemDualMap || !request.rx ||
        !request.rw)
        return nullptr;
    *rw = request.rw;
    return request.rx;
}

static void HostExecFree(void* rx) {
    RetrogameExecMemFree request{rx};
    environ_cb(kExecMemFree, &request);
}

bool CanUseJIT() {
    static int cached = -1; // el emulador se vuelve a cargar con cada juego
    if (cached >= 0)
        return cached == 1;
    cached = 0;
    bool can_jit = false;
    if (!environ_cb(RETRO_ENVIRONMENT_GET_JIT_CAPABLE, &can_jit) || !can_jit)
        return false;
    // Comprobación: ¿cabe lo que van a pedir los 4 núcleos y los shaders?
    void* rw = nullptr;
    void* rx = HostExecAlloc(160 * 1024 * 1024, &rw);
    if (!rx)
        return false;
    HostExecFree(rx);
    oaknut::exec_alloc_hook = HostExecAlloc;
    oaknut::exec_free_hook = HostExecFree;
    cached = 1;
    return true;
}
''')
s = "src/citra_libretro/core_settings.cpp"
for name, cat in (("use_cpu_jit", "cpu"), ("use_shader_jit", "graphics")):
    text = (root / s).read_text()
    a = text.index(f"    Settings::values.{name} =\n#ifdef IOS\n")
    b = text.index("#endif\n", a) + len("#endif\n")
    text = text[:a] + f'''#if defined(IOS) || defined(RETROGAME_HOST_JIT)
    Settings::values.{name} =
        LibRetro::CanUseJIT() &&
        LibRetro::FetchVariable(config::{cat}::{name}, config::enabled) == config::enabled;
#else
    Settings::values.{name} =
        LibRetro::FetchVariable(config::{cat}::{name}, config::enabled) == config::enabled;
#endif
''' + text[b:]
    (root / s).write_text(text)
patch(s, "    Settings::values.use_fastinterp =\n", '''    LOG_INFO(Frontend, "[3DS] Procesador: {}",
             Settings::values.use_cpu_jit ? "JIT (dynarmic)" : "interprete");

    Settings::values.use_fastinterp =
''')
# El enlace de oaknut (solo cabeceras) hace falta en la parte libretro.
patch("src/citra_libretro/CMakeLists.txt", "if(IOS)\n", "if(TARGET oaknut)\n  target_link_libraries(citra_libretro_common PRIVATE oaknut)\nendif()\nif(IOS)\n")
print("parche azahar: aplicado")
