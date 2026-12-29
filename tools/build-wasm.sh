#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export PATH="${HOME}/.ftlc/bin:$PATH"
FTLC_WASM="${HOME}/.ftlc/bin/ftlc-wasm32-wasi"

if [ ! -x "$FTLC_WASM" ]; then
  echo "==> Building ftlc-wasm32-wasi cross-compiler with ftlc"
  mkdir -p "$ROOT/.tmp"
  if [ ! -d "$ROOT/.tmp/ftlc-src/.git" ]; then
    git clone --depth 1 https://github.com/rysana-os/ftlc.git "$ROOT/.tmp/ftlc-src"
  fi
  (
    cd "$ROOT/.tmp/ftlc-src"
    mkdir -p build/gen/wasm32-wasi
    ftlc -std=c++23 -O3 src/tools/mkembed.cpp -o build/mkembed
    ./build/mkembed src build/gen/wasm32-wasi wasm32-wasi
    ftlc -std=c++23 -O3 -DFTL_ARCH_WASM32 -DFTL_OS_WASI -Isrc -Ibuild/gen/wasm32-wasi src/tools/mkimage.cpp -o build/mkimage-wasm32-wasi
    ./build/mkimage-wasm32-wasi build/gen/wasm32-wasi/libimage.bin build/gen/wasm32-wasi/libimage_embed.cpp
    ftlc -std=c++23 -O3 -Wall -Wextra -Wno-unused-parameter -DFTL_ARCH_WASM32 -DFTL_OS_WASI -Isrc -Ibuild/gen/wasm32-wasi src/unity.cpp -o "$FTLC_WASM"
  )
fi

echo "==> Compiling shadcn_demo.wasm with $("$FTLC_WASM" --version | head -n1)"
mkdir -p "$ROOT/examples/wasm/dist"
"$FTLC_WASM" -std=c++23 -O3 -Wall -Wextra -I "$ROOT/include" \
  "$ROOT/src/core.cpp" \
  "$ROOT/src/ai_core.cpp" \
  "$ROOT/examples/wasm/shadcn_wasm.cpp" \
  -o "$ROOT/examples/wasm/dist/shadcn_demo.wasm"

echo "==> Compiling the compiler itself to dist/ftlc.wasm, for the in-browser C++ editor"
if [ ! -d "$ROOT/.tmp/ftlc-src/build/gen/wasm32-wasi" ]; then
  echo "Missing $ROOT/.tmp/ftlc-src. Remove $FTLC_WASM and rerun to fetch and build it." >&2
  exit 1
fi
(
  cd "$ROOT/.tmp/ftlc-src"
  "$FTLC_WASM" -std=c++23 -O2 -DFTL_ARCH_WASM32 -DFTL_OS_WASI -Isrc -Ibuild/gen/wasm32-wasi \
    src/unity.cpp -o "$ROOT/examples/wasm/dist/ftlc.wasm"
)
echo "==> Building the desktop gallery for Qt WebAssembly"
bash "$ROOT/tools/build-qt-wasm.sh"

echo "==> Verifying the WASM modules in Node.js"
node "$ROOT/examples/wasm/verify_wasm.mjs"
