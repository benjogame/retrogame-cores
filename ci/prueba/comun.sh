# Funciones comunes para las pruebas en el simulador de iPad.
hacer_app() { # hacer_app <fuente.m> <nombre> <carpeta Frameworks>
  APP="$PWD/$2.app"; mkdir -p "$APP"; cp -R "$3" "$APP/Frameworks"
  xcrun --sdk iphonesimulator clang -target arm64-apple-ios17.0-simulator -fobjc-arc -O1 "$1" -o "$APP/$2" \
    -framework UIKit -framework QuartzCore -framework Metal -framework AVFoundation -Wl,-rpath,@executable_path/Frameworks ${EXTRA:-}
  cat > "$APP/Info.plist" <<P
<?xml version="1.0" encoding="UTF-8"?>
<!DOCTYPE plist PUBLIC "-//Apple//DTD PLIST 1.0//EN" "http://www.apple.com/DTDs/PropertyList-1.0.dtd">
<plist version="1.0"><dict>
<key>CFBundleExecutable</key><string>$2</string><key>CFBundleIdentifier</key><string>com.benjogame.$2</string>
<key>CFBundleName</key><string>$2</string><key>CFBundlePackageType</key><string>APPL</string><key>CFBundleVersion</key><string>1</string>
<key>CFBundleShortVersionString</key><string>1</string><key>MinimumOSVersion</key><string>17.0</string>
<key>UIDeviceFamily</key><array><integer>2</integer></array><key>UILaunchScreen</key><dict/><key>UIFileSharingEnabled</key><true/>
</dict></plist>
P
  codesign -f -s - "$APP"
}
arrancar_sim() {
  RT=$(xcrun simctl list runtimes | grep -o 'com.apple.CoreSimulator.SimRuntime.iOS-[0-9-]*' | sort -V | tail -1)
  DT=$(xcrun simctl list devicetypes | grep -o 'com.apple.CoreSimulator.SimDeviceType.iPad-Air[A-Za-z0-9.-]*' | tail -1)
  echo "Simulador: $DT con $RT"
  SIM=$(xcrun simctl create prueba "$DT" "$RT"); xcrun simctl bootstatus "$SIM" -b >/dev/null
}
# correr <id> <segundos> <registro> <captura>: abre la app, espera, captura la pantalla y la cierra.
correr() {
  local i=0
  xcrun simctl launch --console --terminate-running-process "$SIM" "$1" > "$3" 2>&1 & P=$!
  while [ $i -lt "$2" ] && kill -0 $P 2>/dev/null; do sleep 5; i=$((i+5)); done
  xcrun simctl io "$SIM" screenshot "$4" >/dev/null 2>&1 || true
  if kill -0 $P 2>/dev/null; then echo "sigue abierta a los $2 s"; else echo "SE CERRÓ a los $i s"; fi
  xcrun simctl terminate "$SIM" "$1" 2>/dev/null || true; wait $P 2>/dev/null || true
}
informes() { cp ~/Library/Logs/DiagnosticReports/Prueba*.ips "$1/" 2>/dev/null || true; }
