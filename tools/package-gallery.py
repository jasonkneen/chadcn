#!/usr/bin/env python3
"""Package only the static browser gallery. Run after tools/build-wasm.sh."""
import argparse
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

root = Path(__file__).resolve().parents[1]
web = root / "examples/wasm"
files = {name: web / name for name in (
    "3cpp/index.html", "3cpp/page.css", "3cpp/player.js", "3cpp/scene.html", "3cpp/3cpp.js", "3cpp/planet.js", "3cpp/glass.js", "3cpp/wave.js", "3cpp/city.js", "3cpp/ocean.js", "3cpp/planet.jpg", "3cpp/licenses.txt",
    "index.html", "gallery.html", "layers.svg", "landing.css", "landing.js",
    "app.js", "demo-agent.js", "services.js", "acp.js", "cpp.js", "wasi.js", "compiler-worker.js",
    "dist/catalog.json", "dist/library.json", "dist/sources.json",
    "dist/ftlc.wasm", "dist/shadcn_demo.wasm", "dist/qt/qtloader.js",
    "dist/qt/shadcn_gallery.js", "dist/qt/shadcn_gallery.wasm",
)}
files["LICENSE"] = root / "LICENSE"
for path in sorted((root / "LICENSES").glob("*.txt")):
    files["LICENSES/" + path.name] = path
files["LICENSES/ftlc.txt"] = root / ".tmp/ftlc-src/LICENSE"
files["LICENSES/ftlc-llvm.txt"] = root / ".tmp/ftlc-src/docs/apache-2.0.txt"
parser = argparse.ArgumentParser(description=__doc__)
mode = parser.add_mutually_exclusive_group()
mode.add_argument("--prepare-netlify", action="store_true", help="Refresh the checked-in browser runtime")
mode.add_argument("--netlify", action="store_true", help="Stage the static site from a clean checkout")
args = parser.parse_args()

runtime = root / "deploy/runtime.zip"
assets = {name for name in files if name.startswith(("dist/qt/", "LICENSES/ftlc"))}
assets.add("dist/ftlc.wasm")
if args.netlify:
    public = root / "deploy/public"
    # Use only the listed filenames, even if the archive contains other entries.
    with ZipFile(runtime) as archive:
        for name, path in files.items():
            dest = public / name
            dest.parent.mkdir(parents=True, exist_ok=True)
            dest.write_bytes(archive.read(name) if name in assets else path.read_bytes())
    print(public)
    raise SystemExit

for path in files.values():
    if not path.is_file() or path.is_symlink():
        raise SystemExit(f"Missing or linked gallery asset: {path}. Run bash tools/build-wasm.sh first.")
if args.prepare_netlify:
    runtime.parent.mkdir(exist_ok=True)
    with ZipFile(runtime, "w", compression=ZIP_DEFLATED) as archive:
        for name in sorted(assets):
            archive.write(files[name], name)
    print(runtime)
output = root / ".tmp/chadcn-site.zip"
with ZipFile(output, "w", compression=ZIP_DEFLATED) as archive:
    for name, path in files.items():
        archive.write(path, name)
print(output)
