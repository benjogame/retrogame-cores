// ROM de prueba propia de retroGame para ARMSX2 (PS2): ocupa el lugar de la BIOS y comprueba, sin BIOS ni juegos de
// nadie, el procesador (EE), la unidad de vectores (VU1), el código que se modifica a sí mismo y los gráficos (GS).
// Resultado en la memoria 0x000F0000: 'RGT1', fotogramas, errores, valor de comprobación, excepciones, errores de VU1.
typedef unsigned int u32;
typedef unsigned long u64 __attribute__((mode(DI)));
typedef union { u64 d[2]; u32 w[4]; float f[4]; } __attribute__((aligned(16))) qw;

#define RES ((volatile u32 *)0xA00F0000)
#define R32(a) (*(volatile u32 *)(a))
#define R64(a) (*(volatile u64 *)(a))
#define SINCACHE(p) ((void *)(((u32)(p) & 0x1FFFFFFF) | 0xA0000000))
#define FISICA(p) ((u32)(p) & 0x1FFFFFFF)

extern u32 vu_ini[], vu_fin[];
static qw lista[2][8192];
static qw vif[2048];
static qw textura[64 * 64 / 4];
static u32 generado[4096] __attribute__((aligned(16384)));

static void dma(u32 canal, const void *datos, u32 qwc, u32 dir)
{
	R32(canal + 0x10) = FISICA(datos);
	R32(canal + 0x20) = qwc;
	__asm__ volatile("sync.l");
	R32(canal) = 0x100 | dir;
	while (R32(canal) & 0x100) ;
}

static u32 enteros(u32 s)
{
	int i;
	for (i = 0; i < 20000; i++) s = (s ^ (s << 13)) + (s >> 7) * 33 + i;
	return s;
}
static float decimales(void)
{
	float x = 1.0f, suma = 0.0f;
	int i;
	for (i = 1; i < 10000; i++) { x = x * 0.999f + 0.001f * i; suma += x / (float)i; }
	return suma;
}
static int automodificado(int v)
{
	u32 *c = SINCACHE(generado);
	c[0] = 0x24020000 | (v & 0x7FFF);
	c[1] = 0x03E00008;
	c[2] = 0;
	__asm__ volatile("sync.p");
	return ((int (*)(void))generado)();
}

static float seno(float x)
{
	float x2;
	while (x > 3.14159265f) x -= 6.2831853f;
	while (x < -3.14159265f) x += 6.2831853f;
	x2 = x * x;
	return x * (1.0f - x2 / 6.0f * (1.0f - x2 / 20.0f * (1.0f - x2 / 42.0f * (1.0f - x2 / 72.0f))));
}

static qw *p;
static void ad(u32 reg, u64 v) { p->d[0] = v; p->d[1] = reg; p++; }
static void etiqueta(u32 n, u32 fin) { p->d[0] = n | (fin << 15) | ((u64)1 << 60); p->d[1] = 0xE; p++; }
#define XYZ(x, y, z) ((u64)((x) + 1728 * 16) | ((u64)((y) + 1824 * 16) << 16) | ((u64)(z) << 32))
#define RGBA(r, g, b, a) ((u64)(r) | ((u64)(g) << 8) | ((u64)(b) << 16) | ((u64)(a) << 24) | ((u64)0x3F800000 << 32))
static void rect(int x, int y, int an, int al, u64 color)
{
	ad(0, 6); ad(1, color); ad(5, XYZ(x * 16, y * 16, 0)); ad(5, XYZ((x + an) * 16, (y + al) * 16, 0));
}

static void subir_textura(void)
{
	int x, y;
	qw *t;
	u32 *px = SINCACHE(textura);
	for (y = 0; y < 64; y++) for (x = 0; x < 64; x++)
		px[y * 64 + x] = (((x ^ y) & 8) ? 0x80F0F0F0 : 0x80404040) ^ (x << 2) ^ (y << 10);
	p = t = SINCACHE(lista[0]);
	etiqueta(4, 0);
	ad(0x50, (u64)(0x2C00) << 32 | (u64)1 << 48);
	ad(0x51, 0); ad(0x52, 64 | (u64)64 << 32); ad(0x53, 0);
	p->d[0] = (64 * 64 / 4) | 0x8000 | ((u64)2 << 58); p->d[1] = 0; p++;
	dma(0xB000A000, t, p - t, 1);
	dma(0xB000A000, textura, 64 * 64 / 4, 1);
}

// Cubo girando, transformado e iluminado por la VU1 (el mismo camino que usan los juegos).
static const signed char caras[36][3] = {
	{-1,-1,-1},{1,-1,-1},{-1,1,-1},{1,-1,-1},{1,1,-1},{-1,1,-1}, {-1,-1,1},{1,-1,1},{-1,1,1},{1,-1,1},{1,1,1},{-1,1,1},
	{-1,-1,-1},{-1,1,-1},{-1,-1,1},{-1,1,-1},{-1,1,1},{-1,-1,1}, {1,-1,-1},{1,1,-1},{1,-1,1},{1,1,-1},{1,1,1},{1,-1,1},
	{-1,-1,-1},{1,-1,-1},{-1,-1,1},{1,-1,-1},{1,-1,1},{-1,-1,1}, {-1,1,-1},{1,1,-1},{-1,1,1},{1,1,-1},{1,1,1},{-1,1,1}};

static void cubo(float ang, float cx, float cy, float tam)
{
	float s = seno(ang), c = seno(ang + 1.5707963f), s2 = seno(ang * 0.7f), c2 = seno(ang * 0.7f + 1.5707963f);
	qw *v = SINCACHE(vif), *ini = v;
	int i;
	v->w[0] = 0x01000101; v->w[1] = 0; v->w[2] = 0; v->w[3] = 0x6C000000 | ((8 + 72) << 16); v++; // STCYCL 1:1, UNPACK V4-32
	v->f[0] = c * tam; v->f[1] = s * s2 * tam; v->f[2] = s * c2 * tam; v->f[3] = 0; v++;
	v->f[0] = 0; v->f[1] = c2 * tam; v->f[2] = -s2 * tam; v->f[3] = 0; v++;
	v->f[0] = -s * tam; v->f[1] = c * s2 * tam; v->f[2] = c * c2 * tam; v->f[3] = 0; v++;
	v->f[0] = 0; v->f[1] = 0; v->f[2] = 0; v->f[3] = 1; v++;
	v->w[0] = 36; v->w[1] = v->w[2] = v->w[3] = 0; v++;
	v->d[0] = 36 | 0x8000 | ((u64)1 << 46) | ((u64)(3 | 8) << 47) | ((u64)2 << 60); v->d[1] = 0x51; v++;
	v->f[0] = v->f[1] = 1.0f; v->f[2] = 1000.0f; v->f[3] = 0; v++;
	v->f[0] = 1728.0f + cx; v->f[1] = 1824.0f + cy; v->f[2] = 500000.0f; v->f[3] = 0; v++;
	for (i = 0; i < 36; i++) {
		int k = i / 6;
		v->w[0] = 60 + 60 * (k & 1); v->w[1] = 60 + 60 * ((k >> 1) & 1); v->w[2] = 60 + 60 * ((k >> 2) & 1); v->w[3] = 128; v++;
		v->f[0] = caras[i][0]; v->f[1] = caras[i][1]; v->f[2] = caras[i][2]; v->f[3] = 1.0f; v++;
	}
	v->w[0] = 0x14000000; v->w[1] = 0x11000000; v->w[2] = 0; v->w[3] = 0; v++; // MSCAL 0, FLUSH
	dma(0xB0009000, ini, v - ini, 1);
}

static void subir_vu1(void)
{
	u32 n = (vu_fin - vu_ini) / 2, i;
	u32 *w = SINCACHE(vif);
	w[0] = w[1] = 0; w[2] = 0x11000000; w[3] = 0x4A000000 | (n << 16);
	for (i = 0; i < n * 2; i++) w[4 + i] = vu_ini[i];
	while (i & 3) w[4 + i++] = 0;
	dma(0xB0009000, w, 1 + i / 4, 1);
}

static void modo_ntsc(void)
{
	// SetGsCrt(entrelazado, NTSC, 1): el emulador toma de aquí el modo de vídeo; el vector de excepciones la ignora.
	register int v1 __asm__("$3") = 2, a0 __asm__("$4") = 1, a1 __asm__("$5") = 2, a2 __asm__("$6") = 0;
	__asm__ volatile("syscall" : : "r"(v1), "r"(a0), "r"(a1), "r"(a2) : "memory");
}

void principal(void)
{
	u32 cuadro = 0, errores = 0, ent0 = enteros(1234567), carga;
	float dec0 = decimales();
	int i;
	RES[1] = RES[2] = RES[4] = RES[5] = 0;
	R64(0xB2001000) = 0x200;
	modo_ntsc();
	R64(0xB2000000) = 0xFF62;
	R64(0xB2000020) = 1;
	R64(0xB2000090) = 10 << 9;
	R64(0xB20000A0) = 636 | (50 << 12) | (3 << 23) | ((u64)2559 << 32) | ((u64)447 << 44);
	R32(0xB000E000) = 1;
	subir_textura();
	subir_vu1();
	RES[0] = 0x31544752;
	carga = RES[8] ? RES[8] : 150; // el banco de pruebas puede pedir más o menos trabajo
	while (1) {
		qw *ini = p = SINCACHE(lista[cuadro & 1]);
		u32 base = (cuadro & 1) ? 0x8C : 0; // dos imágenes de 640x448 (páginas de 8 KB)
		p++;
		ad(0x4C, base | (10 << 16));
		ad(0x4E, 0x118 | ((u64)0 << 24));
		ad(0x18, (1728 * 16) | ((u64)(1824 * 16) << 32));
		ad(0x40, ((u64)639 << 16) | ((u64)447 << 48));
		ad(0x1A, 1); ad(0x46, 1); ad(0x45, 0);
		ad(0x47, 0x30000);
		rect(0, 0, 640, 448, RGBA(16, 24, 64, 128));
		ad(0x47, 0x70000 & ~0x20000);
		ad(0x47, 0x30000);
		ad(0x42, 0x44); // mezcla: (Cs - Cd) * As + Cd
		ad(0x14, 0x60);
		ad(0x06, 0x2C00 | (1 << 14) | (6 << 26) | ((u64)6 << 30) | ((u64)1 << 34));
		for (i = 0; i < (int)carga; i++) {
			float a = cuadro * 0.02f + i * 0.35f;
			int x = 300 + (int)(260.0f * seno(a)), y = 204 + (int)(170.0f * seno(a * 1.3f + 1.0f));
			ad(0, 6 | (1 << 4) | (1 << 6) | (1 << 8));
			ad(1, RGBA(64 + (i * 7 & 63), 64 + (i * 13 & 63), 64 + (i * 29 & 63), 48));
			ad(3, 8 | (8 << 16)); ad(5, XYZ(x * 16, y * 16, 0));
			ad(3, (63 * 16) | ((u64)(63 * 16) << 16)); ad(5, XYZ((x + 48) * 16, (y + 48) * 16, 0));
		}
		ad(0x47, 0x50000);
		// Barra de estado: verde si todo va bien, roja con el primer error; el punto avanza con cada fotograma.
		rect(16, 412, 608, 20, errores ? RGBA(200, 0, 0, 128) : RGBA(0, 160, 0, 128));
		rect(16 + cuadro % 590, 412, 18, 20, RGBA(255, 255, 255, 128));
		ini->d[0] = (p - ini - 1) | 0x8000 | ((u64)1 << 60); ini->d[1] = 0xE;
		dma(0xB000A000, ini, p - ini, 1);
		for (i = 0; i < 12; i++) cubo(cuadro * 0.03f + i, 90 + (i % 4) * 150, 90 + (i / 4) * 120, 34.0f);

		for (i = 0; i < 4; i++) { int v = (cuadro * 4 + i) & 0x7FFF; if (automodificado(v) != v) errores++; }
		if (enteros(1234567) != ent0) errores++;
		if (decimales() != dec0) errores++;
		cuadro++;
		RES[1] = cuadro; RES[2] = errores; RES[3] = ent0;
		R64(0xB2001000) = 8;
		while (!(R64(0xB2001000) & 8)) ;
		R64(0xB2000090) = (10 << 9) | base;
	}
}
