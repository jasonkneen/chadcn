#!/usr/bin/env bash
# Build the same Qt Widgets gallery as the desktop app, with the embedded web entry point.
set -eo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
QT_WASM_PREFIX="${QT_WASM_PREFIX:-$ROOT/.tmp/Qt/6.12.0/wasm_singlethread}"
EMSDK="${EMSDK:-$ROOT/.tmp/emsdk}"
BUILD="$ROOT/.tmp/qt-web"
GPU="${SHADCN_BUILD_GPU:-OFF}"
renderer=()
if [[ "$GPU" == ON ]]; then
    BUILD="$BUILD-gpu"
    if [[ -n "$SHADCN_3CPP_DIR" ]]; then renderer+=("-DSHADCN_3CPP_DIR=$SHADCN_3CPP_DIR"); fi
fi
DIST="$ROOT/examples/wasm/dist/qt"

if [[ ! -f "$EMSDK/emsdk_env.sh" || ! -f "$QT_WASM_PREFIX/lib/cmake/Qt6/qt.toolchain.cmake" ]]; then
    echo 'Set EMSDK and QT_WASM_PREFIX to the Emscripten SDK and Qt wasm_singlethread kit (see README.md).' >&2
    exit 1
fi
QT_HOST_PATH="${QT_HOST_PATH:-$(qtpaths --query QT_INSTALL_PREFIX)}"
export EMSDK_QUIET=1
source "$EMSDK/emsdk_env.sh"
cmake -S "$ROOT" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_STANDARD=23 \
    -DCMAKE_TOOLCHAIN_FILE="$QT_WASM_PREFIX/lib/cmake/Qt6/qt.toolchain.cmake" -DQT_HOST_PATH="$QT_HOST_PATH" \
    -DSHADCN_BUILD_GPU="$GPU" "${renderer[@]}" \
    -DSHADCN_BUILD_MEDIA=OFF -DSHADCN_BUILD_TESTS=OFF -DSHADCN_BUILD_EXAMPLES=ON
cmake --build "$BUILD" --target shadcn_gallery
mkdir -p "$DIST"
cp "$BUILD"/{shadcn_gallery.js,shadcn_gallery.wasm,qtloader.js} "$DIST/"
python3 "$ROOT/tools/bundle_sources.py"
