#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
set -eo pipefail
HERE="$(cd "$(dirname "$0")" && pwd)"
ROOT="$(cd "$HERE/../.." && pwd)"
MODE=${1:-native}
BUILD="${WERK_BUILD_ROOT:-$ROOT/.tmp/werk}/$MODE"
options=(-DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_STANDARD=23)
# Re-evaluate auto-detection even for old builds with GPU support cached off.
case "${SHADCN_BUILD_GPU:-AUTO}" in
  AUTO) options+=(-USHADCN_BUILD_GPU) ;;
  ON|OFF) options+=("-DSHADCN_BUILD_GPU=$SHADCN_BUILD_GPU") ;;
  *) echo 'SHADCN_BUILD_GPU must be AUTO, ON or OFF' >&2; exit 2 ;;
esac
if [[ -n "${SHADCN_3CPP_DIR:-}" ]]; then
  options+=("-DSHADCN_3CPP_DIR:PATH=$SHADCN_3CPP_DIR")
fi
case "$MODE" in
  native) ;;
  web)
    EMSDK="${EMSDK:-$ROOT/.tmp/emsdk}"
    QT_WASM_PREFIX="${QT_WASM_PREFIX:-$ROOT/.tmp/Qt/6.12.0/wasm_singlethread}"
    QT_HOST_PATH="${QT_HOST_PATH:-$(qtpaths --query QT_INSTALL_PREFIX)}"
    export EMSDK_QUIET=1
    source "$EMSDK/emsdk_env.sh"
    options+=("-DCMAKE_TOOLCHAIN_FILE=$QT_WASM_PREFIX/lib/cmake/Qt6/qt.toolchain.cmake" "-DQT_HOST_PATH=$QT_HOST_PATH")
    ;;
  *) echo 'usage: bash examples/werk/build.sh [native|web]' >&2; exit 2 ;;
esac
cmake -S "$HERE" -B "$BUILD" -G Ninja "${options[@]}"
cmake --build "$BUILD" --target werk --parallel "${CMAKE_BUILD_PARALLEL_LEVEL:-5}"
case "$MODE" in
  native) if [[ -d "$BUILD/werk.app" ]]; then echo "open '$BUILD/werk.app'"; else echo "$BUILD/werk"; fi ;;
  web) echo "node '$ROOT/tools/acp-bridge/server.mjs' --werk" ;;
esac
