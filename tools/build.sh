#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
export PATH="${HOME}/.ftlc/bin:$PATH"

if ! command -v ftlc >/dev/null 2>&1; then
  echo "error: ftlc not found in PATH (${HOME}/.ftlc/bin)" >&2
  exit 1
fi

echo "==> [1/3] Compiling & testing pure-C++23 core with ftlc ($(ftlc --version | head -n1))"
mkdir -p "$ROOT/.tmp"
ftlc -std=c++23 -Wall -Wextra -I "$ROOT/include" \
  "$ROOT/src/core.cpp" \
  "$ROOT/src/ai_core.cpp" \
  "$ROOT/tests/core_ftlc_test.cpp" \
  -o "$ROOT/.tmp/shadcn_core_ftlc_test"
"$ROOT/.tmp/shadcn_core_ftlc_test"

echo "==> [2/3] Building Qt6 widgets, gallery & tests with CMake + Ninja"
QT_PREFIX="${QT_PREFIX:-/opt/homebrew/opt/qt}"
cmake -S "$ROOT" -B "$ROOT/build" -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DCMAKE_PREFIX_PATH="$QT_PREFIX" \
  -DSHADCN_BUILD_TESTS=ON
cmake --build "$ROOT/build"
ctest --test-dir "$ROOT/build" --output-on-failure

echo "==> [3/3] Running offline upstream parity audit"
python3 "$ROOT/tools/sync_upstream.py" --audit --offline
