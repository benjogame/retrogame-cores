#!/usr/bin/env python3
"""comparar.py a.ppm b.ppm: diferencia entre dos capturas, para saber sin mirarlas si la imagen de la GPU es la correcta."""
import sys


def leer(ruta):
    datos = open(ruta, "rb").read()
    campos, pos = [], 0
    while len(campos) < 4:
        fin = pos
        while not datos[fin:fin + 1].isspace():
            fin += 1
        campos.append(datos[pos:fin])
        pos = fin + 1
    return int(campos[1]), int(campos[2]), datos[pos:]


ancho, alto, a = leer(sys.argv[1])
ancho2, alto2, b = leer(sys.argv[2])
if (ancho, alto) != (ancho2, alto2):
    sys.exit(f"tamaños distintos: {ancho}x{alto} y {ancho2}x{alto2}")
total = ancho * alto
# Se comparan medias de bloques de 8x8: la GPU y el dibujo por procesador redondean distinto y desplazan las texturas
# finas un píxel, sin que la imagen esté mal.
L = 8


def bloques(d):
    for y in range(0, alto - L + 1, L):
        for x in range(0, ancho - L + 1, L):
            filas = [d[((y + k) * ancho + x) * 3:((y + k) * ancho + x + L) * 3] for k in range(L)]
            yield [sum(sum(f[c::3]) for f in filas) / (L * L) for c in range(3)]


pares = [max(abs(p - q) for p, q in zip(u, v)) for u, v in zip(bloques(a), bloques(b))]
distintos = sum(v > 24 for v in pares)
colores = len({a[i:i + 3] for i in range(0, total * 3, 3)})
print(f"{100 * distintos / len(pares):.2f}% de bloques distintos · {colores} colores en la primera")
if colores < 4:
    sys.exit("la primera captura está vacía")
if distintos > len(pares) * 0.02:
    sys.exit("las imágenes no coinciden")
