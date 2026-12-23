// Juego de prueba de 3DS para medir Azahar sin juegos comerciales.
// Cuatro tramos de 5 segundos de tiempo del 3DS (300 fotogramas cada uno):
//   0 ligero · 1 procesador al 85 % · 2 gráficos (unos 48 000 triángulos, luces, 6 materiales) · 3 las dos cosas
// Abajo: un cuadro sigue al lápiz táctil (amarillo) y otro a la palanca (verde).
#include <3ds.h>
#include <citro3d.h>
#include <math.h>
#include <string.h>
#include "vshader_shbin.h"

#define XFER(fmt) \
	(GX_TRANSFER_FLIP_VERT(0) | GX_TRANSFER_OUT_TILED(0) | GX_TRANSFER_RAW_COPY(0) | \
	GX_TRANSFER_IN_FORMAT(GX_TRANSFER_FMT_RGBA8) | GX_TRANSFER_OUT_FORMAT(fmt) | \
	GX_TRANSFER_SCALING(GX_TRANSFER_SCALE_NO))

typedef struct { float position[3]; float texcoord[2]; float normal[3]; } vertex;
#define SEG_U 20
#define SEG_V 10
#define SPHERE_VERTS ((SEG_U + 1) * (SEG_V + 1))
#define SPHERE_IDX (SEG_U * SEG_V * 6)
#define NTEX 4

static vertex* verts;
static u16* idx;
static vertex* quad;
static C3D_Tex tex[NTEX];
static shaderProgram_s program;
static int uProj, uMv;
static C3D_LightEnv lightEnv;
static C3D_Light light;
static C3D_LightLut lut;

// --- Trabajo de procesador: enteros, coma flotante (VFP), memoria y saltos
static u32 table[4096];
static float fa[1024], fb[1024];
static u8 bufA[32768], bufB[32768];
static volatile u32 sink;

static u32 __attribute__((noinline)) workInt(u32 x)
{
	for (int i = 0; i < 4000; i++)
	{
		x ^= x << 13; x ^= x >> 17; x ^= x << 5;
		u32 k = x & 4095;
		if (table[k] & 1) table[k] += x; else table[k] = (table[k] >> 1) ^ x;
	}
	return x;
}
static float __attribute__((noinline)) workFloat(float s)
{
	float acc = s;
	for (int i = 0; i < 1024; i++)
	{
		float v = fa[i] * 0.99f + fb[1023 - i] * 0.01f + s;
		fa[i] = v; acc += v * fb[i];
	}
	return acc * 0.0001f;
}
static u32 __attribute__((noinline)) workBranch(u32 n)
{
	u32 a = 1, b = 1;
	for (u32 i = 0; i < 3000; i++) { u32 t = a + b + (i & n); a = b; b = t; if (t > 0x70000000) b >>= 7; }
	return b;
}
static void cpuBusy(double ms)
{
	static u32 x = 0x12345678; static float s = 0.1f;
	u64 end = svcGetSystemTick() + (u64)(ms * CPU_TICKS_PER_MSEC);
	while (svcGetSystemTick() < end)
	{
		x = workInt(x);
		s = workFloat(s);
		x += workBranch(x);
		memcpy(bufB, bufA, sizeof bufA);
		bufA[x & 32767] = (u8)x;
	}
	sink = x + (u32)s;
}

static void fillTexture(C3D_Tex* t, int k, int frame)
{
	u32* p = (u32*)t->data;
	for (int i = 0; i < 128 * 128; i++)
	{
		u32 c = ((i >> 6) + k * 37 + frame) & 255;
		p[i] = (c << 24) | (((i * (k + 1)) & 255) << 16) | ((255 - c) << 8) | 0xFF;
	}
	C3D_TexFlush(t);
}

static void setAttr(void* data)
{
	C3D_BufInfo* b = C3D_GetBufInfo();
	BufInfo_Init(b);
	BufInfo_Add(b, data, sizeof(vertex), 3, 0x210);
}

static void material(int m)
{
	C3D_TexEnv* e0 = C3D_GetTexEnv(0);
	C3D_TexEnv* e1 = C3D_GetTexEnv(1);
	C3D_TexEnvInit(e0);
	C3D_TexEnvInit(e1);
	C3D_TexBind(0, &tex[m % NTEX]);
	if (m == 6) // color liso
	{
		C3D_TexEnvSrc(e0, C3D_Both, GPU_CONSTANT, 0, 0);
		C3D_TexEnvFunc(e0, C3D_Both, GPU_REPLACE);
		return;
	}
	C3D_TexEnvSrc(e0, C3D_Both, GPU_FRAGMENT_PRIMARY_COLOR, GPU_FRAGMENT_SECONDARY_COLOR, 0);
	C3D_TexEnvFunc(e0, C3D_Both, GPU_ADD);
	static const GPU_COMBINEFUNC f[6] = { GPU_MODULATE, GPU_ADD, GPU_ADD_SIGNED, GPU_INTERPOLATE, GPU_SUBTRACT, GPU_MODULATE };
	C3D_TexEnvSrc(e1, C3D_RGB, GPU_PREVIOUS, GPU_TEXTURE0, GPU_PREVIOUS);
	C3D_TexEnvFunc(e1, C3D_RGB, f[m]);
	C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, m == 5 ? GPU_SRC_ALPHA : GPU_ONE, m == 5 ? GPU_ONE_MINUS_SRC_ALPHA : GPU_ZERO, GPU_ONE, GPU_ZERO);
}

static void square(float x, float y, float size, u32 color)
{
	C3D_Mtx mv;
	material(6);
	C3D_TexEnvColor(C3D_GetTexEnv(0), color);
	Mtx_Identity(&mv);
	Mtx_Translate(&mv, x, y, -1.0f, true);
	Mtx_Scale(&mv, size, size, 1.0f);
	C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uMv, &mv);
	C3D_DrawArrays(GPU_TRIANGLES, 0, 6);
}

int main(void)
{
	osSetSpeedupEnable(true);
	gfxInitDefault();
	C3D_Init(0x100000);
	C3D_RenderTarget* top = C3D_RenderTargetCreate(240, 400, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
	C3D_RenderTarget* bot = C3D_RenderTargetCreate(240, 320, GPU_RB_RGBA8, GPU_RB_DEPTH24_STENCIL8);
	C3D_RenderTargetSetOutput(top, GFX_TOP, GFX_LEFT, XFER(GX_TRANSFER_FMT_RGB8));
	C3D_RenderTargetSetOutput(bot, GFX_BOTTOM, GFX_LEFT, XFER(GX_TRANSFER_FMT_RGB8));

	DVLB_s* dvlb = DVLB_ParseFile((u32*)vshader_shbin, vshader_shbin_size);
	shaderProgramInit(&program);
	shaderProgramSetVsh(&program, &dvlb->DVLE[0]);
	C3D_BindProgram(&program);
	uProj = shaderInstanceGetUniformLocation(program.vertexShader, "projection");
	uMv = shaderInstanceGetUniformLocation(program.vertexShader, "modelView");
	C3D_AttrInfo* attr = C3D_GetAttrInfo();
	AttrInfo_Init(attr);
	AttrInfo_AddLoader(attr, 0, GPU_FLOAT, 3);
	AttrInfo_AddLoader(attr, 1, GPU_FLOAT, 2);
	AttrInfo_AddLoader(attr, 2, GPU_FLOAT, 3);

	verts = linearAlloc(sizeof(vertex) * SPHERE_VERTS);
	idx = linearAlloc(sizeof(u16) * SPHERE_IDX);
	quad = linearAlloc(sizeof(vertex) * 6);
	for (int j = 0; j <= SEG_V; j++) for (int i = 0; i <= SEG_U; i++)
	{
		float u = i * 2.0f * M_PI / SEG_U, v = j * M_PI / SEG_V;
		float n[3] = { sinf(v) * cosf(u), cosf(v), sinf(v) * sinf(u) };
		vertex* p = &verts[j * (SEG_U + 1) + i];
		for (int k = 0; k < 3; k++) { p->normal[k] = n[k]; p->position[k] = n[k] * 0.5f; }
		p->texcoord[0] = 2.0f * i / SEG_U; p->texcoord[1] = (float)j / SEG_V;
	}
	u16* q = idx;
	for (int j = 0; j < SEG_V; j++) for (int i = 0; i < SEG_U; i++)
	{
		u16 a = j * (SEG_U + 1) + i, b = a + SEG_U + 1;
		*q++ = a; *q++ = b; *q++ = a + 1; *q++ = a + 1; *q++ = b; *q++ = b + 1;
	}
	static const float c[6][2] = { {-.5f,-.5f}, {.5f,-.5f}, {.5f,.5f}, {.5f,.5f}, {-.5f,.5f}, {-.5f,-.5f} };
	for (int i = 0; i < 6; i++) quad[i] = (vertex){ {c[i][0], c[i][1], 0}, {c[i][0], c[i][1]}, {0, 0, 1} };
	GSPGPU_FlushDataCache(verts, sizeof(vertex) * SPHERE_VERTS);
	GSPGPU_FlushDataCache(idx, sizeof(u16) * SPHERE_IDX);
	GSPGPU_FlushDataCache(quad, sizeof(vertex) * 6);

	for (int k = 0; k < NTEX; k++)
	{
		C3D_TexInit(&tex[k], 128, 128, GPU_RGBA8);
		C3D_TexSetFilter(&tex[k], GPU_LINEAR, GPU_NEAREST);
		C3D_TexSetWrap(&tex[k], GPU_REPEAT, GPU_REPEAT);
		fillTexture(&tex[k], k, 0);
	}
	for (int i = 0; i < 1024; i++) { fa[i] = i * 0.001f; fb[i] = 1.0f - i * 0.0005f; }
	for (int i = 0; i < 4096; i++) table[i] = i * 2654435761u;

	static const C3D_Material mat = { {0.2f,0.2f,0.2f}, {0.6f,0.6f,0.6f}, {0.6f,0.6f,0.6f}, {0,0,0}, {0,0,0} };
	C3D_LightEnvInit(&lightEnv);
	C3D_LightEnvBind(&lightEnv);
	C3D_LightEnvMaterial(&lightEnv, &mat);
	LightLut_Phong(&lut, 30);
	C3D_LightEnvLut(&lightEnv, GPU_LUT_D0, GPU_LUTINPUT_LN, false, &lut);
	C3D_FVec lv = FVec4_New(0.0f, 2.0f, 2.0f, 1.0f);
	C3D_LightInit(&light, &lightEnv);
	C3D_LightColor(&light, 1.0f, 1.0f, 1.0f);
	C3D_LightPosition(&light, &lv);
	C3D_CullFace(GPU_CULL_NONE);

	C3D_Mtx projTop, projBot, mv;
	Mtx_PerspTilt(&projTop, C3D_AngleFromDegrees(60.0f), C3D_AspectRatioTop, 0.1f, 100.0f, false);
	Mtx_OrthoTilt(&projBot, 0.0f, 320.0f, 240.0f, 0.0f, 0.1f, 10.0f, false);

	u64 start = svcGetSystemTick();
	float t = 0;
	touchPosition touch = { 160, 120 };
	for (int frame = 0; aptMainLoop(); frame++)
	{
		hidScanInput();
		if (hidKeysHeld() & KEY_TOUCH) hidTouchRead(&touch);
		bool touching = hidKeysHeld() & KEY_TOUCH;
		circlePosition cp;
		hidCircleRead(&cp);

		int phase = (int)((svcGetSystemTick() - start) / (5000ull * CPU_TICKS_PER_MSEC)) & 3;
		if (phase & 1) cpuBusy(phase == 3 ? 11.0 : 14.0);
		int nx = (phase & 2) ? 15 : 4, ny = (phase & 2) ? 8 : 3;
		fillTexture(&tex[frame % NTEX], frame % NTEX, frame);
		t += 0.02f;

		C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
		C3D_RenderTargetClear(top, C3D_CLEAR_ALL, 0x203050FF, 0);
		C3D_FrameDrawOn(top);
		C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uProj, &projTop);
		C3D_DepthTest(true, GPU_GREATER, GPU_WRITE_ALL);
		setAttr(verts);
		for (int y = 0; y < ny; y++) for (int x = 0; x < nx; x++)
		{
			material((x + y) % 6);
			Mtx_Identity(&mv);
			float s = (phase & 2) ? 0.45f : 1.0f;
			Mtx_Translate(&mv, (x - (nx - 1) * 0.5f) * s * 1.1f, (y - (ny - 1) * 0.5f) * s * 1.1f, -4.0f + 0.5f * sinf(t + x + y), true);
			Mtx_RotateX(&mv, t + x, true);
			Mtx_RotateY(&mv, t * 0.7f + y, true);
			Mtx_Scale(&mv, s, s, s);
			C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uMv, &mv);
			C3D_DrawElements(GPU_TRIANGLES, SPHERE_IDX, C3D_UNSIGNED_SHORT, idx);
		}

		static const u32 bg[4] = { 0x404040FF, 0x603030FF, 0x306030FF, 0x303060FF };
		C3D_RenderTargetClear(bot, C3D_CLEAR_ALL, bg[phase], 0);
		C3D_FrameDrawOn(bot);
		C3D_FVUnifMtx4x4(GPU_VERTEX_SHADER, uProj, &projBot);
		C3D_DepthTest(false, GPU_ALWAYS, GPU_WRITE_COLOR);
		setAttr(quad);
		C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_ONE, GPU_ZERO, GPU_ONE, GPU_ZERO);
		square(160.0f + cp.dx * 0.8f, 120.0f - cp.dy * 0.6f, 16, 0xFF40FF40);
		square(touch.px, touch.py, touching ? 30 : 12, touching ? 0xFF00FFFF : 0xFFFFFFFF);
		C3D_FrameEnd(0);
	}
	C3D_Fini();
	gfxExit();
	return 0;
}
