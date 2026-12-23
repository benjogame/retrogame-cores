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
# Crea un iPad del sistema más nuevo instalado; el tipo sale de los que ese sistema admite (mejor un iPad Air con chip M).
arrancar_sim() {
  read -r DT RT <<< "$(xcrun simctl list runtimes -j | python3 -c '
import json, sys
rts = [r for r in json.load(sys.stdin)["runtimes"] if r.get("isAvailable") and ".iOS-" in r["identifier"]]
rt = max(rts, key=lambda r: [int(x) for x in r["version"].split(".")])
ipads = [d["identifier"] for d in rt["supportedDeviceTypes"] if ".iPad-" in d["identifier"]]
best = [d for d in ipads if "iPad-Air" in d and "-M" in d] or ipads
print(best[0], rt["identifier"])')"
  echo "Simulador: $DT con $RT"
  SIM=$(xcrun simctl create prueba "$DT" "$RT"); xcrun simctl bootstatus "$SIM" -b >/dev/null
}
# correr <id> <segundos> <registro> <captura>: abre la app, espera, captura la pantalla y la cierra.
correr() {
  local i=0
  xcrun simctl launch --console --terminate-running-process "$SIM" "$1" > "$3" 2>&1 & P=$!
  while [ $i -lt "$2" ] && kill -0 $P 2>/dev/null; do sleep 5; i=$((i+5)); done
  # Con PILAS=<archivo> guarda qué está haciendo cada hilo (para ver dónde se atasca).
  if [ -n "${PILAS:-}" ] && kill -0 $P 2>/dev/null; then sample "$(pgrep -nix "${1##*.}")" 2 -file "$PILAS" >/dev/null 2>&1 || true; fi
  local T; T=$(mktemp -d)
  xcrun simctl io "$SIM" screenshot --type=bmp "$T/1.bmp" >/dev/null 2>&1 || true
  xcrun simctl io "$SIM" screenshot --type=bmp "$T/2.bmp" >/dev/null 2>&1 || true
  python3 ci/prueba/imagen.py "$T/1.bmp" "$T/2.bmp" || true
  sips -s format png "$T/2.bmp" --out "$4" >/dev/null 2>&1 || true
  if kill -0 $P 2>/dev/null; then echo "sigue abierta a los $2 s"; else echo "SE CERRÓ a los $i s"; fi
  xcrun simctl terminate "$SIM" "$1" 2>/dev/null || true; wait $P 2>/dev/null || true
}
# informes <resultado>: guarda los informes de cierre y muestra dónde falló cada uno. macOS tarda unos segundos en escribirlos.
informes() {
  local i D=~/Library/Logs/DiagnosticReports
  for i in 1 2 3 4 5 6; do ls "$D"/{Prueba,RetroGame}*.ips >/dev/null 2>&1 && break; sleep 5; done
  sleep 5; cp "$D"/{Prueba,RetroGame}*.ips "$1/" 2>/dev/null || true
  python3 - "$1"/*.ips <<'P' || true
import json, sys
for f in sys.argv[1:4]:
    try: d = json.loads(open(f).read().split("\n", 1)[1])
    except Exception as e: print("informe ilegible", e); continue
    im = d.get("usedImages", []); t = d["threads"][d.get("faultingThread", 0)]
    print("CIERRE", d.get("procName"), d.get("exception"), d.get("termination"), d.get("asi"), "hilo:", t.get("name"), t.get("queue"))
    e = t.get("threadState", {}); print("   ", {k: hex(e[k]["value"]) for k in ("pc", "lr", "sp", "far", "esr") if k in e}, [hex(x["value"]) for x in e.get("x", [])[:29]])
    for c in t["frames"][:30]:
        print("   ", im[c["imageIndex"]].get("name"), c.get("symbol", ""), hex(c["imageOffset"]))
P
}
