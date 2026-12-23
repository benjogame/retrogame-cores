#!/bin/bash
# uso: probar-switch.sh <Frameworks> <carpeta .nro> <resultado>  (rutas absolutas)
set -e
cd "$(dirname "$0")/../.."; . ci/prueba/comun.sh
FW=$1; NRO=$2; R=$3; mkdir -p "$R"
EXTRA="$FW/libMoltenVK.dylib" hacer_app ci/prueba/PruebaSwitch.m PruebaSwitch "$FW"
arrancar_sim; xcrun simctl install "$SIM" "$APP"
export SIMCTL_CHILD_MVK_CONFIG_LOG_LEVEL=1
for n in "$NRO"/*.nro; do
  b=$(basename "$n" .nro); echo "=== $b"
  export SIMCTL_CHILD_ROM="$n"
  correr com.benjogame.PruebaSwitch 30 "$R/$b.txt" "$R/$b.png"
  grep PRUEBA "$R/$b.txt" | tail -4 || true
  grep -E "\|E\||Unhandled|Exception" "$R/$b.txt" | head -5 || true
  grep -F "[mvk-error]" "$R/$b.txt" | sort | uniq -c | cut -c1-240 | head -5 || true
done
informes "$R"
