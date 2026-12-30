# Netlify deployment

Netlify builds from the repository root so edits to the gallery and packaging script trigger a deploy. Only `deploy/public` is published. Run `python3 tools/package-gallery.py --netlify` from the root to stage the same files locally.

Refresh `runtime.zip` after rebuilding the Qt browser gallery with `bash tools/build-wasm.sh` and `python3 tools/package-gallery.py --prepare-netlify`. The standalone 3cpp scenes are tracked separately in `examples/wasm/3cpp`. To refresh them, run `python3 tools/import-3cpp.py ../3cpp` after a browser build in the sibling repository.
