#!/bin/sh
# ARMSX2 (PS2): prepara el código para compilarlo como emulador de retroGame.
# 1) armsx2.patch: imagen con Metal hacia la app, memoria del JIT pedida a la app (iPadOS 26 solo la entrega una vez).
# 2) Bibliotecas que necesita, compiladas dentro de src/.deps.
# 3) Programas de gráficos (Metal), que van en la carpeta de recursos.
# PLATAFORMA=iphonesimulator prepara la versión del simulador.
set -e
AQUI=$(cd "$(dirname "$0")" && pwd)
PLATAFORMA=${PLATAFORMA:-iphoneos}
cd "$1"
git apply "$AQUI/armsx2.patch"
APPLE_PLATFORM=ios APPLE_SYSROOT=$PLATAFORMA APPLE_DEPLOYMENT_TARGET=17.4 \
  bash .github/workflows/scripts/macos/build-dependencies-embedded.sh "$PWD/.deps" > deps.log 2>&1 || { tail -60 deps.log; exit 1; }
DESTINO=air64-apple-ios17.4
if [ "$PLATAFORMA" = iphonesimulator ]; then DESTINO=$DESTINO-simulator; fi
METAL=pcsx2/GS/Renderers/Metal
mkdir -p metal
for f in $METAL/*.metal; do
  xcrun -sdk "$PLATAFORMA" metal -ffast-math -std=metal3.0 -target $DESTINO -I $METAL -I 3rdparty/include -o "metal/$(basename "$f").air" -c "$f"
done
xcrun -sdk "$PLATAFORMA" metallib -o bin/resources/Metal23.metallib metal/*.air
# Lo que el iPad no usa (gráficos de Vulkan, OpenGL y Windows).
rm -rf bin/resources/shaders/vulkan bin/resources/shaders/opengl bin/resources/shaders/dx11
