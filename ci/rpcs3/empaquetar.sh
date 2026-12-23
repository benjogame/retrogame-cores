#!/bin/sh
# RPCS3Core.framework + cabecera C + programas de prueba libres de RPCS3 (bin/test).
# uso: empaquetar.sh <sdk> <código> <salida>
set -e
SDK=$1; SRC=$2; OUT=$3
FW="$OUT/$SDK/RPCS3Core.framework"
mkdir -p "$FW" "$OUT/$SDK/include" "$OUT/$SDK/pruebas"
cp "$SRC/build/rpcs3/libRPCS3Core.dylib" "$FW/RPCS3Core"
strip -x "$FW/RPCS3Core"
install_name_tool -id @rpath/RPCS3Core.framework/RPCS3Core "$FW/RPCS3Core"
[ "$SDK" = iphoneos ] && PLAT=iPhoneOS || PLAT=iPhoneSimulator
/usr/libexec/PlistBuddy -c "Add :CFBundleExecutable string RPCS3Core" \
  -c "Add :CFBundleIdentifier string com.benjogame.retrogame.core.rpcs3" -c "Add :CFBundleName string RPCS3Core" \
  -c "Add :CFBundlePackageType string FMWK" -c "Add :CFBundleShortVersionString string 1.0" -c "Add :CFBundleVersion string 1" \
  -c "Add :MinimumOSVersion string 17.0" -c "Add :CFBundleSupportedPlatforms array" \
  -c "Add :CFBundleSupportedPlatforms:0 string $PLAT" "$FW/Info.plist"
cp "$SRC/LICENSE" "$FW/LICENSE"
cp "$SRC/rpcs3/ios/RPCS3IOS.h" "$OUT/$SDK/include/"
cp "$SRC"/bin/test/gs_gcm_*.elf "$SRC"/bin/test/ppu_thread.elf "$SRC"/bin/test/spurs_test.self "$OUT/$SDK/pruebas/"
codesign -f -s - "$FW"
vtool -show-build "$FW/RPCS3Core"; otool -L "$FW/RPCS3Core"; nm -gU "$FW/RPCS3Core" | grep -c _rpcs3_ios_; ls -lh "$FW"
(cd "$OUT/$SDK" && zip -qry "../rpcs3-$SDK.zip" .)
