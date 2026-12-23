// Prueba propia de retroGame para PS2: cálculo entero y de coma flotante, y código que se modifica a sí mismo
// (los juegos cargan módulos sobre código ya ejecutado; el emulador lo detecta protegiendo páginas de memoria).
// El resultado se deja en 0x000F0000: 'RGT1', iteraciones, errores, valor de comprobación.
#include <kernel.h>
#include <tamtypes.h>
#include <debug.h>
#include <string.h>

#define RESULT ((volatile u32 *)0x000F0000)

static u32 code[4096] __attribute__((aligned(16384)));

static int run_generated(int value)
{
	code[0] = 0x24020000 | (value & 0x7FFF); // addiu v0, zero, value
	code[1] = 0x03E00008;                    // jr ra
	code[2] = 0x00000000;
	FlushCache(0);
	FlushCache(2);
	return ((int (*)(void))code)();
}

static u32 integer_work(u32 seed)
{
	int i;
	for (i = 0; i < 200000; i++) seed = (seed ^ (seed << 13)) + (seed >> 7) * 33 + i;
	return seed;
}

static float float_work(void)
{
	float x = 1.0f, sum = 0.0f;
	int i;
	for (i = 1; i < 100000; i++) { x = x * 0.999f + 0.001f * i; sum += x / (float)i; }
	return sum;
}

int main(void)
{
	u32 iterations = 0, errors = 0, check = 0;
	u32 int0 = integer_work(1234567);
	float flt0 = float_work();
	init_scr();
	RESULT[1] = RESULT[2] = 0;
	RESULT[0] = 0x31544752;
	while (1)
	{
		int i;
		for (i = 0; i < 50; i++)
		{
			int v = (iterations * 50 + i) & 0x7FFF;
			if (run_generated(v) != v) errors++;
		}
		if (integer_work(1234567) != int0) errors++;
		if (float_work() != flt0) errors++;
		check = int0;
		iterations++;
		RESULT[1] = iterations;
		RESULT[2] = errors;
		RESULT[3] = check;
		scr_setXY(2, 4);
		scr_printf("retroGame PS2  iteraciones %u  errores %u  ", (unsigned)iterations, (unsigned)errors);
	}
}
