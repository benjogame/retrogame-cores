// Sustitutos propios de las dos bibliotecas auxiliares que el motor de Switch busca por nombre:
//  - BreakpointJIT.framework: pide a StikDebug (universal.js) la memoria ejecutable.
//  - RyujinxHelper.framework: avisos del motor hacia la app (primer cuadro, progreso, teclado).
// La app registra su función con retro_switch_set_callbacks; sin registrar, los avisos se ignoran.
#import <Foundation/Foundation.h>
#include <sys/mman.h>

#ifdef AUX_JIT
#if TARGET_OS_SIMULATOR
// El simulador no necesita depurador.
void *BreakGetJITMapping(void *addr, size_t len) {
    void *p = mmap(addr, len, PROT_READ | PROT_EXEC, MAP_ANON | MAP_PRIVATE, -1, 0);
    return p == MAP_FAILED ? NULL : p;
}
void BreakJITDetach(void) {}
#else
__attribute__((noinline, optnone, naked)) void *BreakGetJITMapping(void *addr, size_t len) {
    __asm__("mov x16, #1 \n brk #0xf00d \n ret");
}
__attribute__((noinline, optnone, naked)) void BreakJITDetach(void) {
    __asm__("mov x16, #0 \n brk #0xf00d \n ret");
}
#endif
// Método antiguo (legacy.js): no se usa; NULL hace que el motor pruebe BreakGetJITMapping.
void *BreakMarkJITMapping(size_t len) { (void)len; return NULL; }
#endif

#ifdef AUX_HELPER
typedef void (*evento_t)(const char *nombre, const void *datos, size_t n);
static evento_t g_evento;
void retro_switch_set_callbacks(evento_t f) { g_evento = f; }
void TriggerCallback(const char *nombre) { if (g_evento) g_evento(nombre, NULL, 0); }
void TriggerCallbackWithData(const char *nombre, const void *datos, size_t n) { if (g_evento) g_evento(nombre, datos, n); }
void showAlert(const char *t, const char *m, bool c) {
    (void)c;
    NSLog(@"Aviso del motor: %s — %s", t ?: "", m ?: "");
    if (g_evento) g_evento("alerta", m, m ? strlen(m) : 0);
}
// El teclado de la consola responde siempre con un nombre por defecto.
void showKeyboardAlert(const char *t, const char *m, const char *p) { (void)t; (void)m; (void)p; }
const char *getKeyboardInput(void) { return strdup("retroGame"); }
void clearKeyboardInput(void) {}
#endif
