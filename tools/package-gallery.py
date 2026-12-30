#!/usr/bin/env python3
"""Package only the static browser gallery. Run after tools/build-wasm.sh."""
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

root = Path(__file__).resolve().parents[1]
web = root / "examples/wasm"
files = {name: web / name for name in (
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
for path in files.values():
    if not path.is_file() or path.is_symlink():
        raise SystemExit(f"Missing or linked gallery asset: {path}. Run bash tools/build-wasm.sh first.")
output = root / ".tmp/chadcn-site.zip"
with ZipFile(output, "w", compression=ZIP_DEFLATED) as archive:
    for name, path in files.items():
        archive.write(path, name)
print(output)
