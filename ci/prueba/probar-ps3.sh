#!/bin/bash
# uso: probar-ps3.sh <paquete rpcs3-iphonesimulator descomprimido> <resultado>  (rutas absolutas)
set -e
cd "$(dirname "$0")/../.."; . ci/prueba/comun.sh
P3=$1; R=$2; mkdir -p "$R" fw; cp -R "$P3/RPCS3Core.framework" fw/
EXTRA="-I$P3/include -F$PWD/fw -framework RPCS3Core" hacer_app ci/prueba/PruebaPS3.m PruebaPS3 "$PWD/fw"
arrancar_sim; J=$(mktemp -d); N=0
for e in gs_gcm_cube gs_gcm_basic_triangle gs_gcm_hello_world gs_gcm_tetris ppu_thread; do
  N=$((N+1)); echo "=== $e"
  python3 ci/prueba/carpeta-ps3.py "$P3/pruebas/$e.elf" "TEST0000$N" "$J/$e"
  xcrun simctl uninstall "$SIM" com.benjogame.PruebaPS3 2>/dev/null || true; xcrun simctl install "$SIM" "$APP"
  export SIMCTL_CHILD_JUEGO="$J/$e"
  correr com.benjogame.PruebaPS3 45 "$R/$e.txt" "$R/$e.png"
  grep PRUEBA "$R/$e.txt" | grep -v "t=" || true; grep "PRUEBA t=" "$R/$e.txt" | tail -3 || true
done
informes "$R"
