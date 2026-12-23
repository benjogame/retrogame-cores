#!/bin/sh
# medir-3ds.sh <núcleo> <libMoltenVK|libvulkan> <carpeta de capturas> [fotogramas]
# Cuatro combinaciones: procesador (JIT o intérprete) × dibujo (GPU o procesador). 300 fotogramas por tramo:
# 0 ligero, 1 procesador, 2 gráficos, 3 los dos. La primera es la que irá en el iPad.
CORE=$1; VK=$2; OUT=$3; N=${4:-1200}
D=$(cd "$(dirname "$0")" && pwd)
ROM="$D/3ds/prueba3ds.3dsx"
mkdir -p "$OUT"
FALLOS=0
correr() {
  echo; echo "== $1"; NOMBRE=$2; F=$3; shift 3
  # Tramo gráfico con el lápiz en el centro de la pantalla de abajo y la palanca a la derecha.
  ./bench "$CORE" "$ROM" --quiet --frames "$F" --window 300 --system "$OUT/sys-$NOMBRE" \
    --shot "250:$OUT/$NOMBRE-0.ppm" --shot "850:$OUT/$NOMBRE-2.ppm" \
    --touch 800:860:0:16384 --stick 800:860:32767:0 "$@" 2>"$OUT/$NOMBRE.log"
  R=$?
  if [ $R -ne 0 ]; then echo "FALLO ($R)"; tail -25 "$OUT/$NOMBRE.log"; FALLOS=1; fi
  rm -rf "$OUT/sys-$NOMBRE"
}
correr "JIT + GPU (Vulkan)" jit-vulkan "$N" --vulkan "$VK" --set citra_graphics_api=Vulkan
correr "Intérprete + GPU (Vulkan)" int-vulkan "$N" --no-jit --set citra_use_cpu_jit=disabled --set citra_use_shader_jit=disabled --vulkan "$VK" --set citra_graphics_api=Vulkan
correr "JIT + dibujo por procesador" jit-software 900 --set citra_graphics_api=Software
correr "Intérprete + dibujo por procesador (lo que hay hoy en el iPad)" int-software 900 --no-jit --set citra_use_cpu_jit=disabled --set citra_use_shader_jit=disabled --set citra_graphics_api=Software
exit $FALLOS
