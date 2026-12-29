#!/usr/bin/env bash
# SPDX-License-Identifier: MIT
# Run explicitly on a trusted local widget, never from generated markup.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
if (( $# < 2 )); then
    echo 'Usage: bash tools/build-werk-widget.sh [namespace::]Widget include/shadcn/widget.hpp [src/widget.cpp ...]' >&2
    exit 2
fi
CLASS="$1"; TAG="${CLASS##*::}"; HEADER="$(realpath "$2")"; shift 2
[[ $TAG =~ ^[A-Z][A-Za-z0-9]{0,63}$ ]] || { echo 'Use a PascalCase widget class name.' >&2; exit 2; }
BUILD_ROOT="${WERK_BUILD_ROOT:-$ROOT/.tmp/werk}"
LIB="${SHADCN_LIB:-$BUILD_ROOT/native/shadcn}"
DEST="${WERK_WIDGET_DIR:-$HOME/.config/shadcn-cpp/widgets}"
[[ $DEST == /* && ! -L $DEST ]] || { echo 'Use a trusted absolute plugin directory.' >&2; exit 2; }
[[ -f $LIB/libshadcn_widgets.a ]] || { echo 'Set SHADCN_LIB to the folder with the compiled shadcn archives.' >&2; exit 2; }
BUILD="$BUILD_ROOT/plugins/$TAG"
REVISION="$(python3 -c 'import secrets; print(secrets.token_hex(8))')"
SOURCES=''; for source in "$@"; do SOURCES+="$(realpath "$source");"; done
EXISTING=OFF
if [[ -z $SOURCES && $HEADER == "$ROOT/include/shadcn/"* && $HEADER -ot "$LIB/libshadcn_widgets.a" ]]; then EXISTING=ON; fi
cmake -S "$ROOT/tools/werk-widget" -B "$BUILD" -G Ninja -DCMAKE_BUILD_TYPE=Release \
    -DCLASS="$CLASS" -DTAG="$TAG" -DHEADER="$HEADER" -DSOURCES="$SOURCES" -DSHADCN_LIB="$LIB" \
    -DEXISTING="$EXISTING" -DREVISION="$REVISION"
cmake --build "$BUILD" --target control
mkdir -p -m 700 "$DEST"
# Stage on the same filesystem, then publish in one rename. Old versions may
# still back open cards, so don't overwrite their mapped images.
STAGE="$(mktemp -d "$DEST/.install.XXXXXXXX")"
cmake --install "$BUILD" --prefix "$STAGE"
mv "$STAGE/$TAG-$REVISION".* "$DEST/"
rmdir "$STAGE"
echo "Installed $TAG. Use shadcn::artifact::widget(\"$TAG\", \"Label\") in a desktop artifact."
