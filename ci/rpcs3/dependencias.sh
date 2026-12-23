#!/bin/sh
# MoltenVK 1.4.2 (binario oficial de Khronos) y FFmpeg 8.1.1 (solo los códecs que usa RPCS3).
# uso: dependencias.sh <iphoneos|iphonesimulator> <carpeta>
set -e
SDK=$1; OUT=$2
mkdir -p "$OUT/moltenvk" "$OUT/src" "$OUT/build"
# El paquete «ios» solo trae el iPad real; el simulador viene en «all».
[ "$SDK" = iphoneos ] && MVK=ios || MVK=all
curl -fsSL --retry 3 "https://github.com/KhronosGroup/MoltenVK/releases/download/v1.4.2/MoltenVK-$MVK.tar" | tar -xf - -C "$OUT/moltenvk"
ls "$OUT/moltenvk/MoltenVK/MoltenVK/static/MoltenVK.xcframework"

V=8.1.1
curl -fsSL --retry 3 "https://ffmpeg.org/releases/ffmpeg-$V.tar.xz" | tar -xf - -C "$OUT/src"
[ "$SDK" = iphoneos ] && MIN=-miphoneos-version-min=17.0 || MIN=-mios-simulator-version-min=17.0
FLAGS="-arch arm64 -isysroot $(xcrun --sdk "$SDK" --show-sdk-path) $MIN"
CC="$(xcrun --sdk "$SDK" -f clang)"
cd "$OUT/build"
"$OUT/src/ffmpeg-$V/configure" --prefix="$OUT/ffmpeg" \
  --enable-cross-compile --target-os=darwin --arch=aarch64 --cc="$CC" --as="$CC" \
  --extra-cflags="$FLAGS" --extra-ldflags="$FLAGS" \
  --enable-static --disable-shared --enable-pic --disable-programs --disable-doc --disable-debug \
  --disable-avdevice --disable-avfilter --disable-everything --disable-network \
  --disable-openssl --disable-securetransport --disable-videotoolbox --disable-audiotoolbox \
  --disable-iconv --disable-bzlib --disable-lzma --disable-sdl2 --disable-xlib --disable-libxcb \
  --enable-decoder=aac,aac_latm,atrac3,atrac3p,atrac9,mp3,pcm_s16le,pcm_s8,h264,mpeg4,mpeg2video,mjpeg,mjpegb \
  --enable-encoder=pcm_s16le,ac3,aac,ffv1,mpeg4,mjpeg \
  --enable-muxer=avi,h264,mjpeg,mp4 \
  --enable-demuxer=h264,m4v,mp3,mpegvideo,mpegps,mjpeg,mov,avi,aac,pmp,oma,pcm_s16le,pcm_s8,wav \
  --enable-parser=h264,mpeg4video,mpegaudio,mpegvideo,mjpeg,aac,aac_latm \
  --enable-protocol=file --enable-bsf=mjpeg2jpeg > configure.log || { tail -30 configure.log ffbuild/config.log; exit 1; }
make -j"$(sysctl -n hw.ncpu)" > make.log 2>&1 || { tail -40 make.log; exit 1; }
make install > /dev/null
ls "$OUT/ffmpeg/lib"
