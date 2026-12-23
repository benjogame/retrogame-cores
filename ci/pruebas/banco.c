// Banco de pruebas de un emulador libretro sin la app ni el iPad.
// Uso: banco núcleo juego carpeta_salida segundos [clave=valor…]     (RONDAS=2 abre y cierra dos veces)
// Mide los fotogramas por segundo sin límite de velocidad, guarda capturas y termina con error si algo falla.
#include <dlfcn.h>
#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
#include <unistd.h>
#include <stdlib.h>
#include <string.h>
#include <sys/resource.h>
#include <sys/stat.h>
#include <time.h>
#include "banco.h"
#include "libretro.h"

#define ENV_GET_JIT_CAPABLE 74
#define ENV_EXEC_MEM_ALLOC 83
#define ENV_EXEC_MEM_FREE 84
struct exec_mem_alloc { unsigned version; size_t size; unsigned mode; void *rx, *rw; };

static struct {
    void *lib;
    void (*init)(void), (*deinit)(void), (*run)(void), (*unload)(void);
    void (*set_env)(retro_environment_t);
    void (*set_video)(retro_video_refresh_t);
    void (*set_audio)(retro_audio_sample_t);
    void (*set_audio_batch)(retro_audio_sample_batch_t);
    void (*set_poll)(retro_input_poll_t);
    void (*set_state)(retro_input_state_t);
    void (*av_info)(struct retro_system_av_info *);
    void (*sys_info)(struct retro_system_info *);
    bool (*load)(const struct retro_game_info *);
    void *(*mem_data)(unsigned);
    size_t (*mem_size)(unsigned);
    size_t (*state_size)(void);
    bool (*state_save)(void *, size_t), (*state_load)(const void *, size_t);
} core;

static char g_sys[1024], g_save[1024];
static struct retro_hw_render_callback g_hw;
static bool g_hw_on;
static unsigned g_w, g_h;
static uint8_t *g_soft; // imagen entregada por el núcleo en memoria (XRGB8888), sin OpenGL
static size_t g_soft_size;
static size_t g_jit;
static unsigned long g_audio, g_shown;
static struct { char key[96], value[96]; } g_opts[128];
static int g_nopts;

static double now(void) { struct timespec t; clock_gettime(CLOCK_MONOTONIC, &t); return t.tv_sec + t.tv_nsec / 1e9; }
static double cpu(void) {
    struct rusage u; getrusage(RUSAGE_SELF, &u);
    return u.ru_utime.tv_sec + u.ru_stime.tv_sec + (u.ru_utime.tv_usec + u.ru_stime.tv_usec) / 1e6;
}

static void set_opt(const char *key, const char *value, bool overwrite) {
    for (int i = 0; i < g_nopts; i++) if (!strcmp(g_opts[i].key, key)) {
        if (overwrite) snprintf(g_opts[i].value, sizeof g_opts[i].value, "%s", value);
        return;
    }
    if (g_nopts == 128) return;
    snprintf(g_opts[g_nopts].key, sizeof g_opts[0].key, "%s", key);
    snprintf(g_opts[g_nopts++].value, sizeof g_opts[0].value, "%s", value);
}

static void cb_log(enum retro_log_level level, const char *fmt, ...) {
    if (level < RETRO_LOG_INFO) return;
    va_list a; va_start(a, fmt); vfprintf(stderr, fmt, a); va_end(a);
}
static uintptr_t cb_fb(void) { return plat_gl_framebuffer(); }
static retro_proc_address_t cb_proc(const char *name) { return (retro_proc_address_t)plat_gl_proc(name); }

static bool cb_env(unsigned cmd, void *data) {
    switch (cmd) {
    case RETRO_ENVIRONMENT_GET_SYSTEM_DIRECTORY: *(const char **)data = g_sys; return true;
    case RETRO_ENVIRONMENT_GET_SAVE_DIRECTORY: *(const char **)data = g_save; return true;
    case RETRO_ENVIRONMENT_GET_LOG_INTERFACE: ((struct retro_log_callback *)data)->log = cb_log; return true;
    case RETRO_ENVIRONMENT_GET_CAN_DUPE: *(bool *)data = true; return true;
    case RETRO_ENVIRONMENT_SET_PIXEL_FORMAT: return true;
    case RETRO_ENVIRONMENT_SET_VARIABLES:
        for (const struct retro_variable *v = data; v && v->key; v++) {
            const char *s = v->value ? strstr(v->value, "; ") : NULL;
            if (!s) continue;
            char first[96]; snprintf(first, sizeof first, "%s", s + 2);
            char *bar = strchr(first, '|'); if (bar) *bar = 0;
            set_opt(v->key, first, false);
        }
        return true;
    case RETRO_ENVIRONMENT_GET_VARIABLE: {
        struct retro_variable *v = data; v->value = NULL;
        for (int i = 0; i < g_nopts; i++) if (v->key && !strcmp(g_opts[i].key, v->key)) v->value = g_opts[i].value;
        return v->value != NULL;
    }
    case RETRO_ENVIRONMENT_GET_VARIABLE_UPDATE: *(bool *)data = false; return true;
    case RETRO_ENVIRONMENT_SET_HW_RENDER: {
        struct retro_hw_render_callback *cb = data;
        if (!plat_gl_accepts(cb->context_type)) return false;
        cb->get_current_framebuffer = cb_fb; cb->get_proc_address = cb_proc;
        g_hw = *cb; g_hw_on = true;
        return true;
    }
    case ENV_GET_JIT_CAPABLE: *(bool *)data = getenv("SIN_JIT") == NULL; return true;
    case ENV_EXEC_MEM_ALLOC: {
        struct exec_mem_alloc *a = data;
        a->mode = 4; a->rx = a->rw = NULL;
        if (getenv("SIN_JIT")) { a->mode = 0; return !a->size; }
        if (!a->size) return true;
        bool ok = plat_exec_alloc(a->size, &a->rx, &a->rw);
        if (ok) g_jit += a->size;
        fprintf(stderr, "[banco] memoria JIT %s: %zu KB\n", ok ? "concedida" : "rechazada", a->size >> 10);
        return ok;
    }
    case ENV_EXEC_MEM_FREE: return true; // se recupera toda al cerrar el juego
    default: return false;
    }
}
static void cb_video(const void *data, unsigned w, unsigned h, size_t pitch) {
    if (!data || !w || !h) return;
    if (data == RETRO_HW_FRAME_BUFFER_VALID) plat_gl_finish();
    else {
        size_t need = (size_t)w * h * 4;
        if (need > g_soft_size) { g_soft = realloc(g_soft, need); g_soft_size = need; }
        for (unsigned y = 0; y < h; y++) memcpy(g_soft + (size_t)y * w * 4, (const uint8_t *)data + y * pitch, (size_t)w * 4);
    }
    g_w = w; g_h = h; g_shown++;
}
static size_t cb_audio_batch(const int16_t *d, size_t n) { (void)d; g_audio += n; return n; }
static void cb_audio(int16_t l, int16_t r) { (void)l; (void)r; g_audio++; }
static void cb_poll(void) {}
static int16_t cb_state(unsigned a, unsigned b, unsigned c, unsigned d) { (void)a; (void)b; (void)c; (void)d; return 0; }

static bool sym(void *target, const char *name) {
    *(void **)target = dlsym(core.lib, name);
    if (!*(void **)target) printf("ERROR: falta %s\n", name);
    return *(void **)target != NULL;
}
static bool open_core(const char *path) {
    core.lib = dlopen(path, RTLD_LAZY | RTLD_LOCAL);
    if (!core.lib) { printf("ERROR: %s\n", dlerror()); return false; }
    return sym(&core.init, "retro_init") && sym(&core.deinit, "retro_deinit") && sym(&core.run, "retro_run")
        && sym(&core.unload, "retro_unload_game") && sym(&core.set_env, "retro_set_environment")
        && sym(&core.set_video, "retro_set_video_refresh") && sym(&core.set_audio, "retro_set_audio_sample")
        && sym(&core.set_audio_batch, "retro_set_audio_sample_batch") && sym(&core.set_poll, "retro_set_input_poll")
        && sym(&core.set_state, "retro_set_input_state") && sym(&core.av_info, "retro_get_system_av_info")
        && sym(&core.sys_info, "retro_get_system_info") && sym(&core.load, "retro_load_game")
        && sym(&core.mem_data, "retro_get_memory_data") && sym(&core.mem_size, "retro_get_memory_size")
        && sym(&core.state_size, "retro_serialize_size") && sym(&core.state_save, "retro_serialize")
        && sym(&core.state_load, "retro_unserialize");
}

/// Porcentaje de la imagen que no es negro; guarda la captura en .ppm.
static int shot(const char *dir, int n) {
    if (!g_w || !g_h) return -1;
    uint8_t *px = malloc((size_t)g_w * g_h * 4);
    if (g_hw_on) plat_gl_read(px, g_w, g_h);
    else for (size_t i = 0, n = (size_t)g_w * g_h; i < n; i++) { // BGRX de arriba hacia abajo, a RGBA de abajo hacia arriba
        const uint8_t *s = g_soft + i * 4; uint8_t *d = px + ((size_t)(g_h - 1 - i / g_w) * g_w + i % g_w) * 4;
        d[0] = s[2]; d[1] = s[1]; d[2] = s[0]; d[3] = 255;
    }
    char path[1200]; snprintf(path, sizeof path, "%s/captura-%02d.ppm", dir, n);
    FILE *f = fopen(path, "wb");
    size_t lit = 0;
    if (f) fprintf(f, "P6\n%u %u\n255\n", g_w, g_h);
    for (unsigned y = 0; y < g_h; y++) {
        const uint8_t *q = px + (size_t)(g_h - 1 - y) * g_w * 4;
        for (unsigned x = 0; x < g_w; x++, q += 4) { if (q[0] + q[1] + q[2] > 30) lit++; if (f) fwrite(q, 1, 3, f); }
    }
    if (f) fclose(f);
    free(px);
    return (int)(100 * lit / ((size_t)g_w * g_h));
}

static const char *g_out;
static double g_secs;
static int g_result;

/// Sigue jugando hasta ver n imágenes nuevas (o 10 s): dice si el juego sigue vivo.
static bool keeps_going(unsigned long n) {
    double t0 = now(); unsigned long from = g_shown;
    while (now() - t0 < 10 && g_shown - from < n) core.run();
    return g_shown - from >= n;
}

/// Como el menú de pausa de la app: parar un momento, guardar, seguir, cargar y seguir.
static bool state_test(void) {
    if (g_hw_on) plat_gl_make_current();
    usleep(500000);
    size_t size = core.state_size(); void *data = calloc(1, size ? size : 1);
    double t = now(); bool saved = size && core.state_save(data, size); double t_save = now() - t;
    bool a = keeps_going(30);
    t = now(); bool loaded = saved && core.state_load(data, size); double t_load = now() - t;
    bool b = keeps_going(30);
    free(data);
    printf("ESTADO guardar=%s (%.0f ms) sigue=%s cargar=%s (%.0f ms) sigue=%s\n", saved ? "sí" : "no", t_save * 1000, a ? "sí" : "no",
           loaded ? "sí" : "no", t_load * 1000, b ? "sí" : "no");
    return saved && a && loaded && b;
}

static void *emu_thread(void *arg) {
    (void)arg;
    g_result = 5;
    if (g_hw_on) {
        struct retro_system_av_info av = {0}; core.av_info(&av);
        if (!plat_gl_create(av.geometry.max_width, av.geometry.max_height)) { puts("ERROR: sin contexto OpenGL ES"); return NULL; }
        g_hw.context_reset();
    }
    double t0 = now(), c0 = cpu(), last = t0, next = 1, worst = 0;
    unsigned long counted = 0;
    int frames = 0, total = 0, n = 0, lit = 0;
    unsigned iterations = 0, errors = 0;
    while (now() - t0 < g_secs) {
        if (g_hw_on) plat_gl_make_current();
        double f0 = now(); core.run(); double f1 = now();
        if (total > 60 && f1 - f0 > worst) worst = f1 - f0;
        // Solo cuentan las imágenes nuevas: algunos núcleos repiten la anterior si aún no hay otra.
        frames = (int)(g_shown - counted); total++;
        if (f1 - t0 < next) continue;
        const uint32_t *ram = core.mem_size(RETRO_MEMORY_SYSTEM_RAM) > 0xF0010 ? core.mem_data(RETRO_MEMORY_SYSTEM_RAM) : NULL;
        char extra[96] = "";
        if (ram && ram[0xF0000 / 4] == 0x31544752) {
            iterations = ram[0xF0000 / 4 + 1]; errors = ram[0xF0000 / 4 + 2];
            snprintf(extra, sizeof extra, " | autoprueba: %u iteraciones, %u errores", iterations, errors);
        }
        printf("t=%4.1f s  %6.1f fps (%3.0f %% de la velocidad de una PS2)%s\n", f1 - t0, frames / (f1 - last), 100 * frames / (f1 - last) / 60, extra);
        if (n < 8) { int l = shot(g_out, n++); if (l > lit) lit = l; }
        last = now(); counted = g_shown; next = last - t0 + 2;
    }
    double dt = now() - t0;
    printf("RESULTADO fotogramas=%d imágenes=%lu tamaño=%ux%u media=%.1f fps peor=%.1f ms CPU=%.0f%% imagen=%d%% audio=%lu JIT=%zu KB errores=%u\n",
           total, g_shown, g_w, g_h, g_shown / dt, worst * 1000, 100 * (cpu() - c0) / dt, lit, g_audio, g_jit >> 10, errors);
    g_result = errors ? 6 : 0;
    if (getenv("ESTADO") && !state_test()) g_result = 6;
    if (g_hw_on) { plat_gl_make_current(); if (g_hw.context_destroy) g_hw.context_destroy(); }
    return NULL;
}

int main(int argc, char **argv) {
    if (argc < 5) { puts("uso: banco núcleo juego salida segundos [clave=valor…]"); return 2; }
    setvbuf(stdout, NULL, _IOLBF, 0);
    g_out = argv[3]; g_secs = atof(argv[4]);
    mkdir(g_out, 0755);
    snprintf(g_sys, sizeof g_sys, "%s/sys", g_out); mkdir(g_sys, 0755);
    snprintf(g_save, sizeof g_save, "%s/save", g_out); mkdir(g_save, 0755);
    for (int i = 5; i < argc; i++) { char *eq = strchr(argv[i], '='); if (eq) { *eq = 0; set_opt(argv[i], eq + 1, true); } }
    int rounds = getenv("RONDAS") ? atoi(getenv("RONDAS")) : 1;
    for (int r = 0; r < rounds; r++) {
        // Como en iPadOS: una biblioteca con clases de Objective-C no se descarga entre partidas.
        if (getenv("SIN_DESCARGAR")) dlopen(argv[1], RTLD_NOW);
        if (!open_core(argv[1])) return 3;
        core.set_env(cb_env); core.set_video(cb_video); core.set_audio(cb_audio); core.set_audio_batch(cb_audio_batch);
        core.set_poll(cb_poll); core.set_state(cb_state);
        core.init();
        struct retro_system_info si = {0}; core.sys_info(&si);
        printf("Núcleo: %s %s · juego: %s\n", si.library_name, si.library_version, argv[2]);
        struct retro_game_info gi = { .path = argv[2] };
        if (!core.load(&gi)) { puts("El núcleo no acepta el juego"); core.deinit(); return 4; }
        // Como en la app: la emulación corre en su propio hilo, con 512 KB de pila.
        pthread_t t; pthread_attr_t at; pthread_attr_init(&at); pthread_attr_setstacksize(&at, 512 << 10);
        pthread_create(&t, &at, emu_thread, NULL); pthread_join(t, NULL);
        if (g_hw_on) plat_gl_make_current();
        core.unload(); core.deinit();
        if (g_hw_on) plat_gl_destroy(); plat_exec_release();
        dlclose(core.lib);
        g_hw_on = false; g_w = g_h = 0; g_jit = 0; g_audio = g_shown = 0;
        if (g_result) return g_result;
        puts("Cerrado sin fallos");
    }
    return 0;
}
