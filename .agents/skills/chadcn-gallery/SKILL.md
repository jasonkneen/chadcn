---
name: chadcn-gallery
description: Update the chadcn landing page, Qt WebAssembly demos, Studio previews and disconnected agent simulations. Verify browser interactions and package the static site.
---

# chadcn gallery

Run from the chadcn repository root. Use lowercase chadcn, [jasonkneen/chadcn](https://github.com/jasonkneen/chadcn) and the footer credit “by Jason Kneen”. The existing C++ and CMake identifiers use `shadcn`.

## Find the owner

- The homepage lives in `examples/wasm/index.html`, `landing.css` and `landing.js`. Keep the branded header consistent with `gallery.html`. Preserve old hash links, browser history and the narrow page picker in `app.js`.
- The demos are real Qt widgets in `examples/gallery`. Use the controls skill. Add components in `demos.cpp` and collection entries in `collections.cpp`. Regenerate the browser directory with `python3 tools/bundle_sources.py`. For top-level pages, align `host.cpp`, `gallery.html` and `landing.js`.
- Workflow styles are Essential, Iris, Blueprint, Studio and Circuit. Preserve graph identity and existing numeric IDs when changing presentation.
- C++ Studio compiles WASI programs in a worker. Keep HTML and SVG in sandboxed frames. Qt already supplies viewport coordinates. Check stacking, clipping on scroll and hiding under popups or after navigation.
- The browser uses `demo-agent.js` for disconnected Chat and Studio. Agent Composer handles its own demo events in `agent_composer.cpp`. Label simulated output, keep it local, and never retry real submissions as simulated successes. Use `node --test tests/gallery-agent.test.mjs` for cancellation and live routing. Test real connections separately with a fixture.

## Build and verify

Use `bash tools/build-wasm.sh` for a full build including the browser compiler. For Qt-only changes with existing WASI assets, use `bash tools/build-qt-wasm.sh`. See the README for matching Qt and Emscripten kits. Static HTML and JS changes only require a reload.

```sh
python3 tools/serve-wasm.py 8791
```

In another terminal, using the same free port and Chrome:

```sh
npm install --prefix .tmp/site-test playwright --no-save
NODE_PATH="$PWD/.tmp/site-test/node_modules" node tools/verify-gallery.cjs http://127.0.0.1:8791/
```

Inspect the affected pages in light and dark mode at desktop and phone widths. Route checks confirm navigation. Exercise changed controls and inspect their results separately.

For a static delivery, update the asset lists in `tools/package-gallery.py` and `tools/serve-composer.mjs` when adding runtime files. Run `python3 tools/package-gallery.py`, unpack `.tmp/chadcn-site.zip` in a fresh directory, serve it with `python3 -m http.server 18791 --bind 127.0.0.1 --directory <directory>` and rerun the browser check against that URL. Packaging is local. Deploy to chadcn.dev only when requested.

Netlify publishes chadcn.dev from `main`. After changing the C++ gallery or compiler, run `bash tools/build-wasm.sh` and `python3 tools/package-gallery.py --prepare-netlify`. Include `deploy/runtime.zip` and updated tracked gallery assets in the same commit. HTML, CSS and JavaScript edits deploy directly. Run `python3 tools/package-gallery.py --netlify` in a clean checkout to preview the production files in `deploy/public`.

## 3cpp page

The standalone page at `/3cpp/` runs five real WebGL 2 scenes inside a replaceable frame. Its browser build is independent of the optional Qt GPU backend. To refresh the demo assets, run `WEB_ONLY=1 npm run build` in a trusted 3cpp checkout, then run `python3 tools/import-3cpp.py ../3cpp` in chadcn. Keep the imported notices with the demos. Verify each scene renders, responds to input and stops, and keep historical measurements tied to the source revision in the 3cpp benchmark report.
