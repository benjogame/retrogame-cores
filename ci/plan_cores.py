# Decide qué emuladores hay que compilar en un Mac (solo los que cambiaron) y cuáles ya están
# guardados como adjuntos de la versión «emuladores» del repositorio. Así cada compilación
# solo paga minutos de Mac por los emuladores nuevos o modificados.
# Salida (para $GITHUB_OUTPUT): missing=<lista JSON de emuladores a compilar>, keys=<todas las claves>.
import glob, hashlib, json, os, subprocess, sys

REPO = os.environ["GITHUB_REPOSITORY"]
TAG = "emuladores"
RECIPE = "r3"  # subir este número obliga a recompilar todos

def gh(*args, check=True):
    r = subprocess.run(["gh", "api", *args], capture_output=True, text=True)
    if check and r.returncode != 0:
        sys.exit(f"gh api {' '.join(args)}: {r.stderr}")
    return r

cores = json.load(open("ci/cores.json"))
for core in cores:
    h = hashlib.sha256(json.dumps(core, sort_keys=True).encode())
    for patch in sorted(glob.glob(f"ci/patches/{core['name']}.*")):
        h.update(open(patch, "rb").read())
    core["key"] = f"core-{core['name']}-{core['commit'][:10]}-{h.hexdigest()[:10]}-{RECIPE}"

r = gh(f"repos/{REPO}/releases/tags/{TAG}", check=False)
if r.returncode != 0:
    r = gh(f"repos/{REPO}/releases", "-f", f"tag_name={TAG}", "-f", "name=Emuladores compilados (uso interno de la compilación)",
           "-f", "body=Adjuntos generados por el flujo «Compilar iPad». No borrar: evitan recompilar los emuladores.",
           "-F", "prerelease=true")
release = json.loads(r.stdout)
assets = set()
page = 1
while True:
    batch = json.loads(gh(f"repos/{REPO}/releases/{release['id']}/assets?per_page=100&page={page}").stdout)
    assets |= {a["name"] for a in batch}
    if len(batch) < 100:
        break
    page += 1

missing = [c for c in cores if f"{c['key']}.zip" not in assets]
for c in cores:
    print(("COMPILAR " if c in missing else "guardado ") + c["key"], file=sys.stderr)
print("missing=" + json.dumps(missing, separators=(",", ":")))
print("keys=" + json.dumps([c["key"] for c in cores], separators=(",", ":")))
