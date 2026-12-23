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
distintos = sum(max(abs(a[i + c] - b[i + c]) for c in range(3)) > 24 for i in range(0, total * 3, 3))
colores = len({a[i:i + 3] for i in range(0, total * 3, 3)})
print(f"{100 * distintos / total:.2f}% de píxeles distintos · {colores} colores en la primera")
if colores < 4:
    sys.exit("la primera captura está vacía")
if distintos > total * 0.05:
    sys.exit("las imágenes no coinciden")
