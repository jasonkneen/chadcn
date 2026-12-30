"""Refresh the embedded WebGL demos after a trusted 3cpp browser build."""
from pathlib import Path
from shutil import copyfile
import sys

source = Path(sys.argv[1])
target = Path(__file__).resolve().parents[1] / "examples/wasm/3cpp"
dist = source / "dist"
copyfile(dist / "3cpp.js", target / "3cpp.js")
for scene in ("planet", "glass", "wave", "city", "ocean"):
    copyfile(dist / "demos" / (scene + ".js"), target / (scene + ".js"))
copyfile(dist / "demos/planet.jpg", target / "planet.jpg")
notices = [source / "LICENSE", dist / "THREE-LICENSE", dist / "gl-matrix.LICENSE", dist / "earcut.LICENSE"]
(target / "licenses.txt").write_text("\n\n".join(p.name + "\n\n" + p.read_text().strip() for p in notices) + "\n")
