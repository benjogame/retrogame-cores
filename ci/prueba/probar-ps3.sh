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
  if [ $N = 1 ]; then PILAS="$R/pilas.txt"; else PILAS=; fi
  correr com.benjogame.PruebaPS3 45 "$R/$e.txt" "$R/$e.png"
  # Del primero se muestra también lo que dice el motor y qué carpetas creó.
  if [ $N = 1 ]; then
    echo "--- registro del motor"
    grep -E '^\[[0-9]\]|terminat|Assert|mvk' "$R/$e.txt" | sed -E 's#/Users/[^ ]*/Library/#~#g' | sed -n '/Booting installed/,$p' | cut -c1-260 | awk '!v[$0]++' > "$R/motor.txt"
    head -100 "$R/motor.txt"
    echo "--- pilas de hilos"
    grep -vE '^ *$|__workq_kernreturn|start_wqthread|\?\?\? \(in <unknown' "$R/pilas.txt" | cut -c1-200 | head -230 || true
  fi
  grep PRUEBA "$R/$e.txt" | grep -v "t=" || true; grep "PRUEBA t=" "$R/$e.txt" | tail -3 || true
done
informes "$R"
