#!/usr/bin/env bash
# Build and check a relocatable package without building any application examples.
set -eo pipefail
root="$(cd "$(dirname "$0")/.." && pwd)"
mode="${1:-native}"
media="${SHADCN_BUILD_MEDIA:-OFF}"
gpu="${SHADCN_BUILD_GPU:-OFF}"
widgets=ON
flags=()
case "$mode" in
    core) widgets=OFF ;;
    native) ;;
    wasm)
        EMSDK="${EMSDK:-$root/.tmp/emsdk}"
        QT_WASM_PREFIX="${QT_WASM_PREFIX:-$root/.tmp/Qt/6.12.0/wasm_singlethread}"
        export EMSDK_QUIET=1
        source "$EMSDK/emsdk_env.sh"
        flags+=("-DCMAKE_TOOLCHAIN_FILE=$QT_WASM_PREFIX/lib/cmake/Qt6/qt.toolchain.cmake"
                "-DQT_HOST_PATH=${QT_HOST_PATH:-$(qtpaths --query QT_INSTALL_PREFIX)}")
        ;;
    *) echo "usage: bash tools/build-sdk.sh [core|native|wasm]" >&2; exit 2 ;;
esac
case "$media" in ON|OFF) ;; *) echo "SHADCN_BUILD_MEDIA must be ON or OFF" >&2; exit 2 ;; esac
if [[ -n "$QT_PREFIX" && "$mode" == native ]]; then
    flags+=("-DCMAKE_PREFIX_PATH=$QT_PREFIX")
fi
base="$root/.tmp/sdk/$mode-$media"
renderer=()
case "$gpu" in
    OFF) ;;
    ON)
        [[ "$widgets" == ON ]] || { echo "GPU requires widgets" >&2; exit 2; }
        base="$base-gpu"
        if [[ -n "$SHADCN_3CPP_DIR" ]]; then renderer+=("-DSHADCN_3CPP_DIR=$SHADCN_3CPP_DIR"); fi
        ;;
    *) echo "SHADCN_BUILD_GPU must be ON or OFF" >&2; exit 2 ;;
esac
prefix="$base/install"
flags+=(-G Ninja -DCMAKE_BUILD_TYPE=Release -DCMAKE_CXX_STANDARD=23)
cmake -S "$root" -B "$base/build" "${flags[@]}" -DSHADCN_BUILD_EXAMPLES=OFF \
    -DSHADCN_BUILD_TESTS=OFF -DSHADCN_BUILD_WIDGETS="$widgets" -DSHADCN_BUILD_MEDIA="$media" \
    -DSHADCN_BUILD_GPU="$gpu" "${renderer[@]}" -DCMAKE_INSTALL_LIBDIR=lib
cmake --build "$base/build"
cmake --install "$base/build" --prefix "$prefix"

components=(core)
if [[ "$widgets" == ON ]]; then components+=(base canvas ai werk collections widgets); fi
if [[ "$media" == ON ]]; then components+=(media); fi
if [[ "$gpu" == ON ]]; then components+=(gpu); fi
for component in "${components[@]}"; do
    out="$base/check-$component"
    cmake -S "$root/tests/consumer" -B "$out" "${flags[@]}" \
        -Dshadcn_DIR="$prefix/lib/cmake/shadcn" -DCOMPONENT="$component"
    cmake --build "$out"
    if [[ "$mode" != wasm ]]; then
        QT_QPA_PLATFORM=offscreen "$out/consumer"
    fi
done
echo "SDK: $prefix"
