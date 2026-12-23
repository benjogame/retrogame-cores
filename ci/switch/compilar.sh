#!/bin/bash
# uso: compilar.sh <iphoneos|iphonesimulator> <código MeloNX> <salida>
set -e -o pipefail
SDK=$1; SRC=$2; OUT=$3; AQUI=$(cd "$(dirname "$0")" && pwd)
if [ "$SDK" = iphoneos ]; then RID=ios-arm64; TGT=arm64-apple-ios17.0; PLAT=iPhoneOS; SLICE=ios-arm64; MVK=ios
else RID=iossimulator-arm64; TGT=arm64-apple-ios17.0-simulator; PLAT=iPhoneSimulator; SLICE=ios-arm64_x86_64-simulator; MVK=all; fi # el paquete «ios» no trae el simulador
# Solo simulador: su GPU no admite «vertex input binding stride» dinámico y MoltenVK rechaza todas las pipelines (pantalla negra).
if [ "$SDK" = iphonesimulator ]; then
  V="$SRC/src/Ryujinx.Graphics.Vulkan/VulkanRenderer.cs"
  sed -i '' 's/bool isDynamicStateSupported = OperatingSystem/bool isDynamicStateSupported = false \&\& OperatingSystem/' "$V"
  grep -q 'isDynamicStateSupported = false &&' "$V"
fi
(cd "$SRC" && dotnet publish -c Release -r $RID -p:RuntimeIdentifiers=$RID -p:ExtraDefineConstants=DISABLE_UPDATER \
  src/Ryujinx.Headless.SDL2 --self-contained true -v:m > publish.log 2>&1) || { grep -v warning "$SRC/publish.log" | tail -60; exit 1; }
LIB=$(find "$SRC/src/Ryujinx.Headless.SDL2/bin/Release" -path "*$RID*" -name 'Ryujinx.Headless.SDL2.dylib' -not -path '*dSYM*' | head -1)
test -n "$LIB"; ls -lh "$LIB"
F="$OUT/$SDK/Frameworks"; TMP="$OUT/tmp"; mkdir -p "$F" "$TMP"

marco() { # marco <nombre> <binario>: envuelve una biblioteca en un .framework
  local D="$F/$1.framework"; mkdir -p "$D"; cp "$2" "$D/$1"; chmod u+w "$D/$1"
  install_name_tool -id "@rpath/$1.framework/$1" "$D/$1"
  /usr/libexec/PlistBuddy -c "Add :CFBundleExecutable string $1" -c "Add :CFBundleIdentifier string com.benjogame.retrogame.$1" \
    -c "Add :CFBundleName string $1" -c "Add :CFBundlePackageType string FMWK" -c "Add :CFBundleShortVersionString string 1.0" \
    -c "Add :CFBundleVersion string 1" -c "Add :MinimumOSVersion string 17.0" -c "Add :CFBundleSupportedPlatforms array" \
    -c "Add :CFBundleSupportedPlatforms:0 string $PLAT" "$D/Info.plist" >/dev/null
  codesign -f -s - "$D"
}
strip -x "$LIB" || true
# .NET marca la versión del SDK como mínima: se baja a la de retroGame.
[ "$SDK" = iphoneos ] && VT=ios || VT=iossim
vtool -set-build-version $VT 17.0 26.0 -replace -output "$TMP/SwitchCore" "$LIB"; LIB="$TMP/SwitchCore"
marco SwitchCore "$LIB"
SYS=$(xcrun --sdk "$SDK" --show-sdk-path)
auxiliar() { # auxiliar <nombre> <definición>
  xcrun --sdk "$SDK" clang -target $TGT -isysroot "$SYS" -D"$2" -dynamiclib -O1 -framework Foundation "$AQUI/auxiliares.m" -o "$TMP/$1"
  marco "$1" "$TMP/$1"
}
auxiliar BreakpointJIT AUX_JIT
auxiliar RyujinxHelper AUX_HELPER
marco SDL2 "$SRC/src/MeloNX/MeloNX/Dependencies/XCFrameworks/SDL2.xcframework/$SLICE/SDL2.framework/SDL2"
curl -fsSL --retry 3 "https://github.com/KhronosGroup/MoltenVK/releases/download/v1.4.2/MoltenVK-$MVK.tar" | tar -xf - -C "$TMP"
cp "$TMP/MoltenVK/MoltenVK/dynamic/MoltenVK.xcframework/$SLICE/MoltenVK.framework/MoltenVK" "$F/libMoltenVK.dylib"
install_name_tool -id @rpath/libMoltenVK.dylib "$F/libMoltenVK.dylib"; codesign -f -s - "$F/libMoltenVK.dylib"
cp "$SRC/LICENSE.txt" "$F/SwitchCore.framework/"; codesign -f -s - "$F/SwitchCore.framework"
vtool -show-build "$F/SwitchCore.framework/SwitchCore"; otool -L "$F/SwitchCore.framework/SwitchCore"
nm -gU "$F/SwitchCore.framework/SwitchCore" | grep -E "main_ryujinx|set_native_window|current_fps|dualmapped"
(cd "$OUT/$SDK" && zip -qry "../switch-$SDK.zip" .); ls -lh "$OUT"/*.zip
