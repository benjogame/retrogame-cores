#!/bin/sh
# Al compilar deja las capturas también en el registro (captura-log.py).
# medir-vita.sh <núcleo> <libMoltenVK|libvulkan> <programa.vpk> <carpeta de capturas> [fotogramas] [opciones de bench…]
# Va al ritmo de la consola: los FPS que cuentan son los que anota el propio programa (RGVITA fps=).
# La memoria JIT está limitada a 384 MB, como en el iPad.
CORE=$1; VK=$2; VPK=$3; OUT=$4; N=${5:-1800}
[ $# -gt 5 ] && shift 5 || shift $#
mkdir -p "$OUT"
./bench "$CORE" "$VPK" --frames "$N" --window 300 --system "$OUT/sys" --vulkan "$VK" --jit-pool 384 --realtime "$@" \
  --shot "$((N / 2)):$OUT/tocando.ppm" --shot "$((N - 60)):$OUT/final.ppm" \
  --touch "$((N / 2 - 60)):$((N / 2 + 10)):-10000:8000" --stick "$((N / 2 - 60)):$((N / 2 + 10)):32767:0" 2>"$OUT/registro.txt"
R=$?
grep -a "RGVITA\|\[VITA\]" "$OUT/registro.txt" | tail -12
grep -a "|[WEC]|" "$OUT/registro.txt" | sed "s/^.*|\([WEC]\)|/\1/" | sort | uniq -c | sort -rn | cut -c1-260 | head -25
if [ $R -ne 0 ]; then echo "FALLO ($R)"; tail -60 "$OUT/registro.txt"; fi
for f in "$OUT"/*.ppm; do [ -f "$f" ] && python3 "$(dirname "$0")/captura-log.py" "$f"; done
rm -rf "$OUT/sys"
# Una imagen casi negra es un fallo aunque el programa vaya rápido
[ $R -eq 0 ] && { python3 "$(dirname "$0")/imagen-viva.py" "$OUT/tocando.ppm" "$OUT/final.ppm" || R=1; }
exit $R
