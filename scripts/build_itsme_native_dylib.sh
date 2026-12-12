#!/usr/bin/env bash
# Link itsme static archive into a ctypes-loadable dylib under
# benchmarks/robot/itsme_plugins/native/ (does not modify itsme/build).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
ITSME_ROOT="${ITSME_ROOT:-$(cd "$ROOT/../itsme" 2>/dev/null && pwd || true)}"
ITSME_ROOT="${ITSME_ROOT:-/Users/luocf/Desktop/worspace/2026Project/itsme}"
OUT_DIR="$ROOT/benchmarks/robot/itsme_plugins/native"
OUT="$OUT_DIR/libitsme.dylib"
ORT="${ITSME_ORT:-$ITSME_ROOT/third_party/onnxruntime}"
STATIC="${ITSME_STATIC:-$ITSME_ROOT/build/libitsme.a}"
OPENSSL_LIB="${OPENSSL_LIB:-/opt/homebrew/opt/openssl@3/lib}"

if [[ ! -f "$STATIC" ]]; then
  echo "missing $STATIC — build itsme first (cmake --build build --target itsme)" >&2
  exit 1
fi
if [[ ! -d "$ORT/lib" ]]; then
  echo "missing ORT at $ORT — run itsme/scripts/download_models.py / fetch onnxruntime" >&2
  exit 1
fi

mkdir -p "$OUT_DIR"
clang++ -dynamiclib -o "$OUT" \
  -Wl,-force_load,"$STATIC" \
  -I"$ITSME_ROOT/include" \
  -L"$ORT/lib" -lonnxruntime \
  -L"$OPENSSL_LIB" -lcrypto -lssl \
  -install_name "@rpath/libitsme.dylib" \
  -rpath "$ORT/lib" \
  -rpath @loader_path
echo "wrote $OUT"
nm -gU "$OUT" | grep -E 'itsme_(create|analyze_rgb|destroy)' || true
