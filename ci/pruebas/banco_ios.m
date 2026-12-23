// Simulador de iPad: mismo OpenGL ES (EAGL), misma imagen compartida (IOSurface) y mismo doble mapeo que la app.
#define GLES_SILENCE_DEPRECATION 1
#import <CoreVideo/CoreVideo.h>
#import <OpenGLES/EAGL.h>
#import <OpenGLES/ES3/gl.h>
#import <OpenGLES/ES3/glext.h>
#include <dlfcn.h>
#include <mach/mach.h>
#include <stdio.h>
#include <sys/mman.h>
#include "banco.h"

static EAGLContext *g_ctx; static GLuint g_fbo;
static CVPixelBufferRef g_pb; static CVOpenGLESTextureCacheRef g_cache; static CVOpenGLESTextureRef g_tex;

bool plat_gl_accepts(unsigned type) { return type == 4; } // OPENGLES3
bool plat_gl_create(unsigned w, unsigned h) {
    g_ctx = [[EAGLContext alloc] initWithAPI:kEAGLRenderingAPIOpenGLES3];
    if (!g_ctx || ![EAGLContext setCurrentContext:g_ctx]) return false;
    printf("Gráficos: %s · %s\n", glGetString(GL_RENDERER), glGetString(GL_VERSION));
    // El simulador dibuja por software y no admite imágenes tan grandes como las que Play! reserva (5120×3584).
    GLint max = 0; glGetIntegerv(GL_MAX_RENDERBUFFER_SIZE, &max);
    if (max > 0) { if (w > (unsigned)max) w = max; if (h > (unsigned)max) h = max; }
    glGenFramebuffers(1, &g_fbo); glBindFramebuffer(GL_FRAMEBUFFER, g_fbo);
    NSDictionary *attrs = @{ (id)kCVPixelBufferIOSurfacePropertiesKey: @{}, (id)kCVPixelBufferOpenGLESCompatibilityKey: @YES };
    if (CVPixelBufferCreate(NULL, w, h, kCVPixelFormatType_32BGRA, (__bridge CFDictionaryRef)attrs, &g_pb) == 0
        && CVOpenGLESTextureCacheCreate(NULL, NULL, g_ctx, NULL, &g_cache) == 0
        && CVOpenGLESTextureCacheCreateTextureFromImage(NULL, g_cache, g_pb, NULL, GL_TEXTURE_2D, GL_RGBA, w, h, GL_BGRA_EXT, GL_UNSIGNED_BYTE, 0, &g_tex) == 0) {
        glFramebufferTexture2D(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_TEXTURE_2D, CVOpenGLESTextureGetName(g_tex), 0);
        puts("Imagen compartida: sí");
    } else {
        GLuint rb; glGenRenderbuffers(1, &rb); glBindRenderbuffer(GL_RENDERBUFFER, rb); glRenderbufferStorage(GL_RENDERBUFFER, GL_RGBA8, w, h);
        glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_COLOR_ATTACHMENT0, GL_RENDERBUFFER, rb);
        puts("Imagen compartida: no");
    }
    GLuint depth; glGenRenderbuffers(1, &depth); glBindRenderbuffer(GL_RENDERBUFFER, depth);
    glRenderbufferStorage(GL_RENDERBUFFER, GL_DEPTH_COMPONENT24, w, h);
    glFramebufferRenderbuffer(GL_FRAMEBUFFER, GL_DEPTH_ATTACHMENT, GL_RENDERBUFFER, depth);
    GLenum status = glCheckFramebufferStatus(GL_FRAMEBUFFER);
    if (status != GL_FRAMEBUFFER_COMPLETE) printf("Lienzo de %ux%u incompleto: 0x%x, error 0x%x, máximo %d\n", w, h, status, glGetError(), max);
    return status == GL_FRAMEBUFFER_COMPLETE;
}
void plat_gl_make_current(void) { if (g_ctx && [EAGLContext currentContext] != g_ctx) [EAGLContext setCurrentContext:g_ctx]; }
uintptr_t plat_gl_framebuffer(void) { return g_fbo; }
void *plat_gl_proc(const char *name) { return dlsym(RTLD_DEFAULT, name); }
void plat_gl_read(uint8_t *px, unsigned w, unsigned h) {
    glBindFramebuffer(GL_READ_FRAMEBUFFER, g_fbo); glReadPixels(0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, px);
}
void plat_gl_finish(void) { glFinish(); }
void plat_gl_destroy(void) {
    if (!g_ctx) return;
    if (g_tex) { CFRelease(g_tex); g_tex = NULL; }
    if (g_cache) { CFRelease(g_cache); g_cache = NULL; }
    if (g_pb) { CVPixelBufferRelease(g_pb); g_pb = NULL; }
    [EAGLContext setCurrentContext:nil]; g_ctx = nil;
}

#define POOL ((size_t)384 << 20)
static char *g_rx, *g_rw; static size_t g_used;
bool plat_exec_alloc(size_t size, void **rx, void **rw) {
    if (!g_rx) {
        void *x = mmap(NULL, POOL, PROT_READ | PROT_EXEC, MAP_ANON | MAP_PRIVATE, -1, 0);
        if (x == MAP_FAILED) { perror("[banco] mmap RX"); return false; }
        vm_address_t w = 0; vm_prot_t cur = 0, max = 0;
        kern_return_t kr = vm_remap(mach_task_self(), &w, POOL, 0, VM_FLAGS_ANYWHERE, mach_task_self(), (vm_address_t)x, FALSE, &cur, &max, VM_INHERIT_NONE);
        if (kr != KERN_SUCCESS || mprotect((void *)w, POOL, PROT_READ | PROT_WRITE)) { fprintf(stderr, "[banco] doble mapeo: kr=%d\n", kr); return false; }
        g_rx = x; g_rw = (char *)w;
    }
    size = (size + 16383) & ~(size_t)16383;
    if (g_used + size > POOL) return false;
    *rx = g_rx + g_used; *rw = g_rw + g_used; g_used += size;
    return true;
}
void plat_exec_release(void) { g_used = 0; }
