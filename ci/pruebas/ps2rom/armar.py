# Une el programa y la lista de archivos (ROMDIR) que los emuladores esperan en una BIOS de 4 MB.
import struct, sys
prog = open(sys.argv[1], "rb").read()
base = 0x20000
assert len(prog) <= base
version = b"0100PD20261223\n\0"  # P: BIOS libre
dir_ = b""
n = 4
for nombre, tam in (("RESET", base), ("ROMDIR", (n + 1) * 16), ("EXTINFO", 32), ("ROMVER", 16)):
    dir_ += struct.pack("<10sHI", nombre.encode(), 0, tam)
dir_ += bytes(16)
ext = bytes(16) + b"retroGame-prueba"
rom = prog.ljust(base, b"\0") + dir_ + ext + version
open(sys.argv[2], "wb").write(rom.ljust(4 << 20, b"\0"))
