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
#include <pthread.h>
#include <signal.h>
#include <sys/ucontext.h>

__attribute__((noinline, optnone, naked)) static void *peticion(uint64_t orden, void *addr, size_t len) {
    __asm__("mov x16, x0 \n mov x0, x1 \n mov x1, x2 \n brk #0xf00d \n ret");
}

// Sin StikDebug conectado, «brk» cerraría la app: aquí se convierte en la respuesta NULL.
static void sin_depurador(int s, siginfo_t *i, void *c) {
    ucontext_t *u = c;
    u->uc_mcontext->__ss.__x[0] = 0;
    __darwin_arm_thread_state64_set_pc_fptr(u->uc_mcontext->__ss, (void *)(__darwin_arm_thread_state64_get_pc(u->uc_mcontext->__ss) + 4));
}

static void *pedir(uint64_t orden, void *addr, size_t len) {
    static pthread_mutex_t m = PTHREAD_MUTEX_INITIALIZER;
    struct sigaction nueva = { .sa_sigaction = sin_depurador, .sa_flags = SA_SIGINFO }, antes;
    pthread_mutex_lock(&m);
    sigaction(SIGTRAP, &nueva, &antes);
    void *r = peticion(orden, addr, len);
    sigaction(SIGTRAP, &antes, NULL);
    pthread_mutex_unlock(&m);
    return r;
}

void *BreakGetJITMapping(void *addr, size_t len) { return pedir(1, addr, len); }
// No se suelta el depurador: retroGame y el motor de PS3 pueden necesitar más memoria después.
void BreakJITDetach(void) {}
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
