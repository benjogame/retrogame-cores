// Autoprueba de PS Vita para retroGame (código propio): imagen con la GPU, pantalla táctil, palancas, botones,
// sonido y cuatro hilos de cálculo. Cada segundo escribe en el registro los fps y las cuentas que hizo la CPU.
#include <math.h>
#include <stdbool.h>
#include <stdlib.h>
#include <string.h>
#include <psp2/audioout.h>
#include <psp2/ctrl.h>
#include <psp2/kernel/clib.h>
#include <psp2/kernel/processmgr.h>
#include <psp2/kernel/threadmgr.h>
#include <psp2/touch.h>
#include <vita2d.h>

#define HILOS 4
#define SPRITES 600
#define ANCHO 960
#define ALTO 544

// Letra de 5x7: cada byte es una columna, de arriba (bit 0) abajo.
static const struct { char c; unsigned char col[5]; } LETRAS[] = {
  {'0',{0x3E,0x51,0x49,0x45,0x3E}},{'1',{0x00,0x42,0x7F,0x40,0x00}},{'2',{0x42,0x61,0x51,0x49,0x46}},
  {'3',{0x21,0x41,0x45,0x4B,0x31}},{'4',{0x18,0x14,0x12,0x7F,0x10}},{'5',{0x27,0x45,0x45,0x45,0x39}},
  {'6',{0x3C,0x4A,0x49,0x49,0x30}},{'7',{0x01,0x71,0x09,0x05,0x03}},{'8',{0x36,0x49,0x49,0x49,0x36}},
  {'9',{0x06,0x49,0x49,0x29,0x1E}},{'A',{0x7E,0x11,0x11,0x11,0x7E}},{'B',{0x7F,0x49,0x49,0x49,0x36}},
  {'C',{0x3E,0x41,0x41,0x41,0x22}},{'D',{0x7F,0x41,0x41,0x22,0x1C}},{'E',{0x7F,0x49,0x49,0x49,0x41}},
  {'F',{0x7F,0x09,0x09,0x09,0x01}},{'G',{0x3E,0x41,0x49,0x49,0x7A}},{'H',{0x7F,0x08,0x08,0x08,0x7F}},
  {'I',{0x00,0x41,0x7F,0x41,0x00}},{'J',{0x20,0x40,0x41,0x3F,0x01}},{'L',{0x7F,0x40,0x40,0x40,0x40}},
  {'M',{0x7F,0x02,0x0C,0x02,0x7F}},{'N',{0x7F,0x04,0x08,0x10,0x7F}},{'O',{0x3E,0x41,0x41,0x41,0x3E}},
  {'P',{0x7F,0x09,0x09,0x09,0x06}},{'Q',{0x3E,0x41,0x51,0x21,0x5E}},{'R',{0x7F,0x09,0x19,0x29,0x46}},
  {'S',{0x46,0x49,0x49,0x49,0x31}},{'T',{0x01,0x01,0x7F,0x01,0x01}},{'U',{0x3F,0x40,0x40,0x40,0x3F}},
  {'V',{0x1F,0x20,0x40,0x20,0x1F}},{'X',{0x63,0x14,0x08,0x14,0x63}},{'Y',{0x07,0x08,0x70,0x08,0x07}},
  {'Z',{0x61,0x51,0x49,0x45,0x43}},{':',{0x00,0x36,0x36,0x00,0x00}},{'-',{0x08,0x08,0x08,0x08,0x08}},
  {'.',{0x00,0x60,0x60,0x00,0x00}},{'+',{0x08,0x08,0x3E,0x08,0x08}},
};

static void texto(float x, float y, float p, unsigned color, const char *s) {
  for (; *s; s++, x += 6 * p)
    for (unsigned i = 0; i < sizeof LETRAS / sizeof *LETRAS; i++)
      if (LETRAS[i].c == *s)
        for (int c = 0; c < 5; c++)
          for (int f = 0; f < 7; f++)
            if (LETRAS[i].col[c] >> f & 1) vita2d_draw_rectangle(x + c * p, y + f * p, p, p, color);
}

static volatile unsigned cuentas[HILOS];
static volatile bool nota;

static int calcular(SceSize n, void *arg) {
  const int id = *(int *)arg;
  static unsigned tablas[HILOS][1024];
  unsigned *t = tablas[id], x = 12345 + id;
  volatile float suma = 0;
  for (;;) {
    float f = 0;
    for (int i = 0; i < 20000; i++) {
      x = x * 1664525 + 1013904223;
      t[x >> 22] ^= x;
      f += sinf((float)(i & 255) * 0.01f) * (float)(t[i & 1023] & 7);
    }
    suma = f;
    cuentas[id]++;
    sceKernelDelayThread(500);
  }
  (void)suma;
  return 0;
}

static int sonar(SceSize n, void *arg) {
  static short m[512 * 2];
  const int puerto = sceAudioOutOpenPort(SCE_AUDIO_OUT_PORT_TYPE_BGM, 512, 48000, SCE_AUDIO_OUT_MODE_STEREO);
  float fase = 0;
  for (;;) {
    for (int i = 0; i < 512; i++) {
      m[i * 2] = m[i * 2 + 1] = nota ? (short)(sinf(fase) * 6000) : 0;
      fase += 2 * (float)M_PI * 440 / 48000;
      if (fase > 2 * (float)M_PI) fase -= 2 * (float)M_PI;
    }
    sceAudioOutOutput(puerto, m);
  }
  return 0;
}

static void lineas_cubo(float a) {
  float p[8][2];
  for (int i = 0; i < 8; i++) {
    const float x = i & 1 ? 1 : -1, y = i & 2 ? 1 : -1, z = i & 4 ? 1 : -1;
    const float x1 = x * cosf(a) + z * sinf(a), z1 = z * cosf(a) - x * sinf(a);
    const float y1 = y * cosf(a * 0.7f) - z1 * sinf(a * 0.7f), z2 = z1 * cosf(a * 0.7f) + y * sinf(a * 0.7f);
    p[i][0] = 480 + x1 * 420 / (z2 + 4); p[i][1] = 290 + y1 * 420 / (z2 + 4);
  }
  for (int i = 0; i < 8; i++)
    for (int b = 1; b < 8; b <<= 1)
      if (!(i & b)) vita2d_draw_line(p[i][0], p[i][1], p[i | b][0], p[i | b][1], RGBA8(255, 220, 60, 255));
}

int main(void) {
  sceCtrlSetSamplingMode(SCE_CTRL_MODE_ANALOG_WIDE);
  sceTouchSetSamplingState(SCE_TOUCH_PORT_FRONT, SCE_TOUCH_SAMPLING_STATE_START);
  vita2d_init();
  vita2d_set_clear_color(RGBA8(18, 22, 38, 255));

  vita2d_texture *bola = vita2d_create_empty_texture(32, 32);
  unsigned *pix = vita2d_texture_get_datap(bola);
  const unsigned paso = vita2d_texture_get_stride(bola) / 4;
  for (int y = 0; y < 32; y++)
    for (int x = 0; x < 32; x++) {
      const float d = sqrtf((x - 15.5f) * (x - 15.5f) + (y - 15.5f) * (y - 15.5f));
      pix[y * paso + x] = d < 15 ? RGBA8(255 - (int)(d * 8), 255 - (int)(d * 8), 255, 255) : 0;
    }

  struct { float x, y, vx, vy; unsigned color; } s[SPRITES];
  srand(1);
  for (int i = 0; i < SPRITES; i++) {
    s[i].x = rand() % (ANCHO - 32); s[i].y = rand() % (ALTO - 32);
    s[i].vx = 1 + rand() % 4; s[i].vy = 1 + rand() % 3;
    s[i].color = RGBA8(80 + rand() % 176, 80 + rand() % 176, 80 + rand() % 176, 150);
  }

  static int ids[HILOS];
  for (int i = 0; i < HILOS; i++) {
    ids[i] = i;
    const SceUID h = sceKernelCreateThread("calculo", calcular, 0x10000100, 0x10000, 0, 0, NULL);
    sceKernelStartThread(h, sizeof(int), &ids[i]);
  }
  sceKernelStartThread(sceKernelCreateThread("sonido", sonar, 0x10000100, 0x10000, 0, 0, NULL), 0, NULL);

  unsigned fotogramas = 0, fps = 0, antes = 0, por_segundo = 0;
  uint64_t desde = sceKernelGetProcessTimeWide();
  for (float a = 0;; a += 0.02f) {
    SceCtrlData pad; SceTouchData toque;
    sceCtrlPeekBufferPositive(0, &pad, 1);
    sceTouchPeek(SCE_TOUCH_PORT_FRONT, &toque, 1);
    nota = pad.buttons & SCE_CTRL_CROSS;

    vita2d_start_drawing();
    vita2d_clear_screen();
    for (int i = 0; i < SPRITES; i++) {
      s[i].x += s[i].vx; s[i].y += s[i].vy;
      if (s[i].x < 0 || s[i].x > ANCHO - 32) s[i].vx = -s[i].vx;
      if (s[i].y < 0 || s[i].y > ALTO - 32) s[i].vy = -s[i].vy;
      vita2d_draw_texture_tint(bola, s[i].x, s[i].y, s[i].color);
    }
    lineas_cubo(a);

    char t[96];
    vita2d_draw_rectangle(0, 0, ANCHO, 74, RGBA8(0, 0, 0, 170));
    texto(16, 12, 5, RGBA8(255, 255, 255, 255), "PRUEBA PS VITA");
    sceClibSnprintf(t, sizeof t, "FPS %u  CPU %u", fps, por_segundo);
    texto(520, 12, 5, RGBA8(90, 255, 130, 255), t);
    texto(16, 54, 2, RGBA8(200, 200, 200, 255), "TOCA LA PANTALLA - MUEVE LAS PALANCAS - X HACE UN SONIDO");

    vita2d_draw_fill_circle(100, 460, 60, RGBA8(255, 255, 255, 40));
    vita2d_draw_fill_circle(100 + (pad.lx - 128) * 0.45f, 460 + (pad.ly - 128) * 0.45f, 18, RGBA8(90, 200, 255, 255));
    vita2d_draw_fill_circle(860, 460, 60, RGBA8(255, 255, 255, 40));
    vita2d_draw_fill_circle(860 + (pad.rx - 128) * 0.45f, 460 + (pad.ry - 128) * 0.45f, 18, RGBA8(255, 140, 200, 255));
    for (int b = 0; b < 16; b++)
      vita2d_draw_rectangle(240 + b * 30, 510, 22, 22, pad.buttons >> b & 1 ? RGBA8(255, 200, 40, 255) : RGBA8(255, 255, 255, 40));
    for (unsigned i = 0; i < toque.reportNum; i++)
      vita2d_draw_fill_circle(toque.report[i].x / 2, toque.report[i].y / 2, 40, RGBA8(255, 70, 70, 255));

    vita2d_end_drawing();
    vita2d_swap_buffers();

    fotogramas++;
    const uint64_t ahora = sceKernelGetProcessTimeWide();
    if (ahora - desde >= 1000000) {
      unsigned total = 0;
      for (int i = 0; i < HILOS; i++) total += cuentas[i];
      fps = (unsigned)((fotogramas * 1000000ull + 500000) / (ahora - desde));
      por_segundo = (unsigned)((total - antes) * 1000000ull / (ahora - desde));
      sceClibPrintf("RGVITA fps=%u cpu=%u toques=%u botones=%x palanca=%u\n", fps, por_segundo, (unsigned)toque.reportNum, pad.buttons, pad.lx);
      antes = total; fotogramas = 0; desde = ahora;
    }
  }
}
