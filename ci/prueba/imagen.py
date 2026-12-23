"""Comprueba que el juego dibuja: compara dos capturas del simulador en la zona del juego.
uso: imagen.py <captura1.bmp> <captura2.bmp>
La zona es 1280x720 desde la esquina superior izquierda; con PANTALLA=1, toda la pantalla (la app completa va centrada)."""
import os, struct, sys
from collections import Counter

def zona(ruta):
    b = open(ruta, "rb").read()
    ini, = struct.unpack_from("<I", b, 10)
    ancho, alto = struct.unpack_from("<ii", b, 18)
    bytes_px = struct.unpack_from("<H", b, 28)[0] // 8
    fila = (ancho * bytes_px + 3) & ~3
    puntos = []
    if os.environ.get("PANTALLA"):
        filas = []
        for y in range(0, abs(alto), 4):
            base = ini + (y if alto < 0 else abs(alto) - 1 - y) * fila
            filas.append([b[base + x * bytes_px:base + x * bytes_px + 3] for x in range(0, ancho, 4)])
        ys = [i for i, f in enumerate(filas) if sum(max(p) > 24 for p in f) > len(f) // 5]
        xs = [i for i in range(len(filas[0])) if sum(max(f[i]) > 24 for f in filas) > len(filas) // 5]
        print(f"PRUEBA pantalla {ancho}x{abs(alto)}; zona iluminada: x {xs[0] * 4}-{xs[-1] * 4}, y {ys[0] * 4}-{ys[-1] * 4}" if xs and ys
              else f"PRUEBA pantalla {ancho}x{abs(alto)}; sin zona iluminada")
        return [p for f in filas for p in f]
    # se saltan los primeros 100 px (barra de estado del iPad) y se mira 1 de cada 4 puntos
    for y in range(100, 720, 4):
        base = ini + (y if alto < 0 else alto - 1 - y) * fila
        puntos += [b[base + x * bytes_px:base + x * bytes_px + 3] for x in range(0, 1280, 4)]
    return puntos

a, b = zona(sys.argv[1]), zona(sys.argv[2])
colores = Counter(b)
fondo = colores.most_common(1)[0]
print(f"PRUEBA imagen: {len(colores)} colores, fondo rgb{tuple(reversed(fondo[0]))} en {100 * fondo[1] / len(b):.1f} %, "
      f"cambia {100 * sum(x != y for x, y in zip(a, b)) / len(b):.1f} % entre dos capturas")
