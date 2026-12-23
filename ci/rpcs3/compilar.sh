#!/bin/sh
# uso: compilar.sh <iphoneos|iphonesimulator> <dependencias> <código>
set -e
SDK=$1; DEPS=$2; SRC=$3
TRIPLE=arm64-apple-ios17.0
[ "$SDK" = iphonesimulator ] && TRIPLE=$TRIPLE-simulator
cmake -S "$SRC" -B "$SRC/build" -G Ninja \
  -DCMAKE_SYSTEM_NAME=iOS -DCMAKE_OSX_SYSROOT="$SDK" -DCMAKE_OSX_ARCHITECTURES=arm64 -DCMAKE_OSX_DEPLOYMENT_TARGET=17.0 \
  -DCMAKE_MACOSX_BUNDLE=OFF -DCMAKE_BUILD_TYPE=Release -DRPCS3_FRONTEND=IOS \
  -DBUILD_LLVM=ON -DWITH_LLVM=ON -DLLVM_TARGETS_TO_BUILD=AArch64 \
  -DLLVM_HOST_TRIPLE=$TRIPLE -DLLVM_DEFAULT_TARGET_TRIPLE=$TRIPLE -DLLVM_NO_DEAD_STRIP=ON \
  -DRPCS3_MOLTENVK_ROOT="$DEPS/moltenvk/MoltenVK" -DRPCS3_FFMPEG_ROOT="$DEPS/ffmpeg" \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5
cmake --build "$SRC/build" --target RPCS3Core -j "$(sysctl -n hw.ncpu)"
ccache -s || true
