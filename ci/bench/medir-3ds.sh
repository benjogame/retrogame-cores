#!/bin/sh
# medir-3ds.sh <núcleo> <libMoltenVK|libvulkan> <carpeta de capturas> [fotogramas]
# Procesador (JIT o intérprete) × dibujo (GPU o procesador), y la GPU a triple resolución. 300 fotogramas por tramo:
# 0 ligero, 1 procesador, 2 gráficos, 3 los dos. La primera es la que irá en el iPad.
# Con dibujo por procesador va a 1-3 fps: solo se miden 60 fotogramas del tramo ligero.
CORE=$1; VK=$2; OUT=$3; N=${4:-1200}
D=$(cd "$(dirname "$0")" && pwd)
ROM="$D/3ds/prueba3ds.3dsx"
mkdir -p "$OUT"
FALLOS=0
correr() {
  echo; echo "== $1"; NOMBRE=$2; F=$3; shift 3
  # Fotogramas 40-60: lápiz en el centro de la pantalla de abajo y palanca a la derecha (se ve en la captura 55).
  ./bench "$CORE" "$ROM" --quiet --frames "$F" --window 300 --system "$OUT/sys-$NOMBRE" \
    --shot "55:$OUT/$NOMBRE-0.ppm" --shot "850:$OUT/$NOMBRE-2.ppm" \
    --touch 40:60:0:16384 --stick 40:60:32767:0 "$@" 2>"$OUT/$NOMBRE.log"
  R=$?
  if [ $R -ne 0 ]; then echo "FALLO ($R)"; tail -25 "$OUT/$NOMBRE.log"; FALLOS=1; fi
  rm -rf "$OUT/sys-$NOMBRE"
}
correr "JIT + GPU (Vulkan)" jit-vulkan "$N" --vulkan "$VK" --set citra_graphics_api=Vulkan
correr "Intérprete + GPU (Vulkan)" int-vulkan "$N" --no-jit --set citra_use_cpu_jit=disabled --set citra_use_shader_jit=disabled --vulkan "$VK" --set citra_graphics_api=Vulkan
correr "JIT + dibujo por procesador" jit-software 60 --set citra_graphics_api=Software
correr "Intérprete + dibujo por procesador (lo que hay hoy en el iPad)" int-software 60 --no-jit --set citra_use_cpu_jit=disabled --set citra_use_shader_jit=disabled --set citra_graphics_api=Software
correr "JIT + GPU a triple resolución (calidad alta)" jit-vulkan-3x "$N" --vulkan "$VK" --set citra_graphics_api=Vulkan --set citra_resolution_factor=3
echo; echo "== ¿La imagen es correcta?"
comparar() {
  printf '%s: ' "$1"; python3 "$D/comparar.py" "$OUT/$2.ppm" "$OUT/$3.ppm" 2>&1 || FALLOS=1
}
comparar "GPU frente a procesador, con toque y palanca" jit-vulkan-0 int-software-0
[ "$N" -gt 850 ] && comparar "JIT frente a intérprete, tramo de gráficos" jit-vulkan-2 int-vulkan-2
exit $FALLOS
