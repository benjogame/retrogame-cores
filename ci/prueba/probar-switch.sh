#!/bin/bash
# uso: probar-switch.sh <Frameworks> <carpeta .nro> <resultado>  (rutas absolutas)
set -e
cd "$(dirname "$0")/../.."; . ci/prueba/comun.sh
FW=$1; NRO=$2; R=$3; mkdir -p "$R"
EXTRA="$FW/libMoltenVK.dylib" hacer_app ci/prueba/PruebaSwitch.m PruebaSwitch "$FW"
arrancar_sim; xcrun simctl install "$SIM" "$APP"
# Diagnóstico de imagen: mismo programa con distintas opciones de MoltenVK, con sus avisos.
export SIMCTL_CHILD_MVK_CONFIG_LOG_LEVEL=2
for v in 1:0 0:0 0:1; do
  export SIMCTL_CHILD_MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=${v%:*} SIMCTL_CHILD_MVK_CONFIG_SYNCHRONOUS_QUEUE_SUBMITS=${v#*:}
  for b in simple_triangle hello-world; do
    echo "=== diagnóstico $b · argument buffers=${v%:*} envío síncrono=${v#*:}"
    export SIMCTL_CHILD_ROM="$NRO/$b.nro"
    correr com.benjogame.PruebaSwitch 15 "$R/diag-$b-$v.txt" "$R/diag-$b-$v.png"
    [ $b = simple_triangle ] && grep -v "PRUEBA t=" "$R/diag-$b-$v.txt" | cut -c1-260 | awk '!v[substr($0, 25)]++' | head -70
  done
done
export SIMCTL_CHILD_MVK_CONFIG_USE_METAL_ARGUMENT_BUFFERS=0; unset SIMCTL_CHILD_MVK_CONFIG_SYNCHRONOUS_QUEUE_SUBMITS
for n in "$NRO"/*.nro; do
  b=$(basename "$n" .nro); echo "=== $b"
  export SIMCTL_CHILD_ROM="$n"
  correr com.benjogame.PruebaSwitch 30 "$R/$b.txt" "$R/$b.png"
  grep PRUEBA "$R/$b.txt" | tail -4 || true
  grep -E "\|E\||Unhandled|Exception" "$R/$b.txt" | head -5 || true
done
informes "$R"
