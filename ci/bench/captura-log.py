"""Escribe una captura .ppm en el registro como PNG en base64, a la mitad de tamaño (los artefactos no siempre se pueden descargar)."""
import base64, sys, zlib

data = open(sys.argv[1], "rb").read()
_, size, _, raw = data.split(b"\n", 3)
w, h = map(int, size.split())
rows = b"".join(b"\0" + b"".join(raw[(y * w + x) * 3:(y * w + x) * 3 + 3] for x in range(0, w - 1, 2)) for y in range(0, h - 1, 2))


def chunk(kind, body):
    return len(body).to_bytes(4, "big") + kind + body + zlib.crc32(kind + body).to_bytes(4, "big")


png = b"\x89PNG\r\n\x1a\n" + chunk(b"IHDR", (w // 2).to_bytes(4, "big") + (h // 2).to_bytes(4, "big") + b"\x08\x02\0\0\0") \
    + chunk(b"IDAT", zlib.compress(rows, 9)) + chunk(b"IEND", b"")
text = base64.b64encode(png).decode()
print("CAPTURA", sys.argv[1])
for i in range(0, len(text), 4000):
    print("B64 " + text[i:i + 4000])
