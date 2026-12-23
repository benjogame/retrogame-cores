"""Falla si alguna captura PPM sale casi vacía (menos del 10 % de los píxeles distintos del más común)."""
import sys
from collections import Counter

mal = False
for ruta in sys.argv[1:]:
    datos = open(ruta, "rb").read()
    ancho, alto = map(int, datos.split(None, 3)[1:3])
    px = datos[-ancho * alto * 3:]
    colores = Counter(px[i:i + 3] for i in range(0, len(px), 3 * 7))
    total = sum(colores.values())
    dibujado = 100 * (total - colores.most_common(1)[0][1]) / total
    print(f"{ruta}: {dibujado:.1f} % dibujado, {len(colores)} colores")
    mal |= dibujado < 10
sys.exit("La imagen sale vacía" if mal else 0)
