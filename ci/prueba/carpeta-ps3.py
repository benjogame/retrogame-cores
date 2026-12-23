"""Envuelve un ejecutable de prueba de PS3 en una carpeta de juego instalable. uso: carpeta-ps3.py <elf> <id> <destino>"""
import pathlib, shutil, struct, sys

elf, titulo_id, destino = sys.argv[1], sys.argv[2], pathlib.Path(sys.argv[3])
campos = {"APP_VER": "01.00", "ATTRIBUTE": 0, "BOOTABLE": 1, "CATEGORY": "HG", "PARENTAL_LEVEL": 1, "PS3_SYSTEM_VER": "01.0000",
          "RESOLUTION": 63, "SOUND_FORMAT": 1, "TITLE": pathlib.Path(elf).stem, "TITLE_ID": titulo_id, "VERSION": "01.00"}
claves = datos = indice = b""
for k in sorted(campos):
    v = campos[k]
    d, tipo = (struct.pack("<I", v), 0x0404) if isinstance(v, int) else (v.encode() + b"\0", 0x0204)
    largo = (len(d) + 3) & ~3
    indice += struct.pack("<HHIII", len(claves), tipo, len(d), largo, len(datos))
    claves += k.encode() + b"\0"
    datos += d.ljust(largo, b"\0")
claves = claves.ljust((len(claves) + 3) & ~3, b"\0")
ini = 20 + len(indice)
(destino / "USRDIR").mkdir(parents=True)
(destino / "PARAM.SFO").write_bytes(struct.pack("<4sIIII", b"\0PSF", 0x101, ini, ini + len(claves), len(campos)) + indice + claves + datos)
shutil.copy(elf, destino / "USRDIR" / "EBOOT.BIN")
