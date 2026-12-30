#!/usr/bin/env python3
"""Bundle C++ sources for the browser demo into examples/wasm/dist.

library.json  the Qt-free headers and sources that programs in the in-browser editor can use
sources.json  the C++ behind each demo on the page, cut from files that the build compiles,
              between lines reading `// [demo:<id>] <title>` and `// [/demo:<id>]`
"""
import json
import pathlib
import re
import sys
import textwrap

ROOT = pathlib.Path(__file__).resolve().parent.parent
DIST = ROOT / "examples" / "wasm" / "dist"
LIBRARY = ["core", "ai_core"]
SOURCES = ["examples/gallery/blocks.cpp", "examples/gallery/demos.cpp", "examples/agent-chat/main.cpp", "examples/wasm/shadcn_wasm.cpp"]

library = {"/include/shadcn/artifact.hpp": (ROOT / "include/shadcn/artifact.hpp").read_text()}
for header in sorted((ROOT / "include/shadcn/artifacts").rglob("*.hpp")):
    if not header.is_symlink() and header.resolve().is_relative_to(ROOT / "include/shadcn/artifacts"):
        library["/" + header.relative_to(ROOT).as_posix()] = header.read_text()
for name in LIBRARY:
    library[f"/include/shadcn/{name}.hpp"] = (ROOT / f"include/shadcn/{name}.hpp").read_text()
    library[f"/src/{name}.cpp"] = (ROOT / f"src/{name}.cpp").read_text()

demos = {}
for path in SOURCES:
    text = (ROOT / path).read_text()
    for match in re.finditer(r"^[ \t]*// \[demo:([\w-]+)\][^\n]*\n(.*?)^[ \t]*// \[/demo:\1\]", text, re.M | re.S):
        if match[1] in demos:
            sys.exit(f"demo:{match[1]} is marked twice")
        demos[match[1]] = {
            "file": path,
            "line": text.count("\n", 0, match.start(2)) + 1,
            "code": textwrap.dedent(match[2]).strip("\n") + "\n",
        }
    opened = set(re.findall(r"// \[demo:([\w-]+)\]", text))
    if opened - demos.keys():
        sys.exit(f"{path}: no closing marker for {', '.join(sorted(opened - demos.keys()))}")

wanted = set(re.findall(r'data-source="([\w-]+)"', (ROOT / "examples/wasm/index.html").read_text()))
if wanted - demos.keys():
    sys.exit(f"The page shows C++ that is not marked in any source: {', '.join(sorted(wanted - demos.keys()))}")

# Werk previews share setup and signal handlers within each gallery translation
# unit. Keep one copy per module, with the complete runnable Qt example.
for path in sorted((ROOT / "examples/gallery").glob("werk_*.cpp")):
    demos[path.stem.replace("_", "-")] = {
        "file": path.relative_to(ROOT).as_posix(), "line": 1, "code": path.read_text()
    }

DIST.mkdir(parents=True, exist_ok=True)
(DIST / "library.json").write_text(json.dumps(library))
(DIST / "sources.json").write_text(json.dumps(demos))
print(f"Bundled {len(library)} library files and {len(demos)} demo sources")

# Use the desktop gallery's route tables as the web directory's source of truth.
gallery = ROOT / "examples/gallery"
source = (gallery / "demos.cpp").read_text()
names = source.split("QStringList names{", 1)[1].split("};", 1)[0]
werk = source.split("werkDemos{", 1)[1].split("};", 1)[0]
collections = (gallery / "collections.cpp").read_text().split("constexpr Entry entries[] = {", 1)[1].split("};", 1)[0]
catalog = {
    "components": sorted(re.findall(r'"([\w-]+)"', names)),
    "werk": sorted(re.findall(r'"(werk-[\w-]+)"', werk)),
    "collections": re.findall(r'\{"([\w-]+)", "([^"]+)"', collections),
}
if not all(catalog.values()):
    sys.exit("Missing gallery routes in web directory")
(DIST / "catalog.json").write_text(json.dumps(catalog, indent=2) + "\n")
