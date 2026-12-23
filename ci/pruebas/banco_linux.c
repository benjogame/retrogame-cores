// Linux: OpenGL ES por EGL sin ventana. La memoria JIT es la única ejecutable: al núcleo se le niega
// crear más por su cuenta, igual que hace iPadOS 26.
#include <EGL/egl.h>
#include <EGL/eglext.h>
#include <GLES3/gl3.h>
#include <dlfcn.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/syscall.h>
#include <unistd.h>
#include "banco.h"

static EGLDisplay g_dpy; static EGLContext g_ctx; static GLuint g_fbo;

static bool g_core; // OpenGL de escritorio (tipo 3) en vez de OpenGL ES 3 (tipo 4)
bool plat_gl_accepts(unsigned type) { g_core = type == 3; return type == 3 || type == 4; }
bool plat_gl_create(unsigned w, unsigned h) {
    PFNEGLGETPLATFORMDISPLAYEXTPROC get = (PFNEGLGETPLATFORMDISPLAYEXTPROC)eglGetProcAddress("eglGetPlatformDisplayEXT");
    g_dpy = get(EGL_PLATFORM_SURFACELESS_MESA, EGL_DEFAULT_DISPLAY, NULL);
    if (!eglInitialize(g_dpy, NULL, NULL)) return false;
    eglBindAPI(g_core ? EGL_OPENGL_API : EGL_OPENGL_ES_API);
    EGLint want[] = { EGL_SURFACE_TYPE, 0, EGL_RENDERABLE_TYPE, g_core ? EGL_OPENGL_BIT : EGL_OPENGL_ES3_BIT, EGL_NONE }, n;
    EGLConfig cfg; eglChooseConfig(g_dpy, want, &cfg, 1, &n);
    EGLint attrs[] = { EGL_CONTEXT_MAJOR_VERSION, g_core ? 4 : 3, EGL_CONTEXT_MINOR_VERSION, g_core ? 5 : 0, EGL_NONE };
    g_ctx = eglCreateContext(g_dpy, cfg, EGL_NO_CONTEXT, attrs);
    if (!eglMakeCurrent(g_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, g_ctx)) return false;
    printf("Gráficos: %s\n", glGetString(GL_RENDERER));
    GLuint rb[2]; glGenFramebuffers(1, &g_fbo); glBindFramebuffer(GL_FRAMEBUFFER, g_fbo); glGenRenderbuffers(2, rb);
    glBindRenderbuffer(GL_RENDERBUFFER, rb[0]); glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w, h);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb[0]);
    glBindRenderbuffer(GL_RENDERBUFFER, rb[1]); glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, rb[1]);
    return glCheckFramebufferStatus(GL_FRAMEBUFFER) == GL_FRAMEBUFFER_COMPLETE;
}
void plat_gl_make_current(void) { if (g_ctx && eglGetCurrentContext() != g_ctx) eglMakeCurrent(g_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, g_ctx); }
uintptr_t plat_gl_framebuffer(void) { return g_fbo; }
void *plat_gl_proc(const char *name) { return (void *)eglGetProcAddress(name); }
void plat_gl_read(uint8_t *px, unsigned w, unsigned h) {
    glBindFramebuffer(GL_READ_FRAMEBUFFER, g_fbo); glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
}
void plat_gl_finish(void) { glFinish(); }
void plat_gl_destroy(void) {
    if (!g_ctx) return;
    eglMakeCurrent(g_dpy, EGL_NO_SURFACE, EGL_NO_SURFACE, EGL_NO_CONTEXT); eglDestroyContext(g_dpy, g_ctx); g_ctx = NULL;
}

#define POOL ((size_t)384 << 20)
static char *g_rx, *g_rw; static size_t g_used;
bool plat_exec_alloc(size_t size, void **rx, void **rw) {
    if (!g_rx) {
        int fd = memfd_create("jit", 0);
        if (ftruncate(fd, POOL)) return false;
        g_rw = (char *)syscall(SYS_mmap, NULL, POOL, PROT_READ | PROT_WRITE, MAP_SHARED, fd, (off_t)0);
        g_rx = (char *)syscall(SYS_mmap, NULL, POOL, PROT_READ | PROT_EXEC, MAP_SHARED, fd, (off_t)0);
    }
    if (g_used + size > POOL) return false;
    *rx = g_rx + g_used; *rw = g_rw + g_used; g_used += size;
    return true;
}
void plat_exec_release(void) { g_used = 0; }

static void *checked_mmap(void *caller, void *a, size_t l, int p, int f, int fd, off_t o) {
    Dl_info i;
    // SIN_REGLA: para núcleos que en Linux reservan su propia memoria ejecutable (ARMSX2).
    if ((p & PROT_EXEC) && !getenv("SIN_REGLA") && dladdr(caller, &i) && i.dli_fname && strstr(i.dli_fname, "_libretro")) {
        p &= ~PROT_EXEC;
        fprintf(stderr, "[regla iPadOS 26] memoria ejecutable negada: %zu bytes\n", l);
    }
    return (void *)syscall(SYS_mmap, a, l, p, f, fd, o);
}
void *mmap(void *a, size_t l, int p, int f, int fd, off_t o) { return checked_mmap(__builtin_return_address(0), a, l, p, f, fd, o); }
void *mmap64(void *a, size_t l, int p, int f, int fd, off_t o) { return checked_mmap(__builtin_return_address(0), a, l, p, f, fd, o); }
