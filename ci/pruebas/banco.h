// Funciones que cada sistema aporta al banco de pruebas (banco_ios.m, banco_linux.c).
#ifndef BANCO_H
#define BANCO_H
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>
/// ¿Puede dar este contexto? (enum retro_hw_context_type)
bool plat_gl_accepts(unsigned context_type);
bool plat_gl_create(unsigned width, unsigned height);
void plat_gl_make_current(void);
uintptr_t plat_gl_framebuffer(void);
void *plat_gl_proc(const char *name);
/// Lee la imagen en RGBA (de abajo hacia arriba, como OpenGL).
void plat_gl_read(uint8_t *rgba, unsigned width, unsigned height);
void plat_gl_finish(void);
void plat_gl_destroy(void);
/// Memoria ejecutable con doble mapeo: se ejecuta en rx y se escribe en rw.
bool plat_exec_alloc(size_t size, void **rx, void **rw);
void plat_exec_release(void);
#endif
