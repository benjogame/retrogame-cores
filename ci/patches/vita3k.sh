#!/bin/sh
# Vita3K (PS Vita): núcleo libretro de RetroXR sobre el Vita3K oficial (GPL-2.0 o posterior), llevado a iPadOS.
# 1) vita3k.patch: compilación para iOS, memoria del JIT pedida a la app (iPadOS 26 solo la entrega una vez),
#    un depósito de código pequeño por hilo que crece si hace falta, y páginas de memoria de 16 KB.
# 2) vita3k.dynarmic.patch: el traductor del procesador (dynarmic) con doble mapeo y acceso directo a la memoria.
# Buena parte de los arreglos de iOS viene de Tsubomi (125hz) y de Hinoki (oledz-i), los dos GPL-2.0.
set -e
AQUI=$(cd "$(dirname "$0")" && pwd)
cd "$1"
git apply "$AQUI/vita3k.patch"
git -C external/dynarmic apply "$AQUI/vita3k.dynarmic.patch"
