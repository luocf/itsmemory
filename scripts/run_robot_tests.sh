#!/usr/bin/env bash
# Robot MemStone automated entry (R0)
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

PYTHON="${ROOT}/benchmarks/.venv/bin/python"
if [[ ! -x "$PYTHON" ]]; then
  PYTHON="${PYTHON3:-python3}"
fi

echo "[robot] offline contracts + fixtures"
"$PYTHON" benchmarks/robot/run_robot_suite.py --offline-only

# Optional: build platform unit test if build tree exists
if [[ -d build ]]; then
  if cmake --build build --target test_platform_adapter -j8 2>/dev/null; then
    echo "[robot] C++ platform_adapter unit tests"
    ./build/test/test_platform_adapter || ./build/test_platform_adapter
  else
    echo "[robot] skip C++ unit test (target not configured yet — reconfigure with -DNEUROMEM_BUILD_TESTS=ON)"
  fi
fi

# Live gRPC if server already listening
if nc -z 127.0.0.1 50051 2>/dev/null; then
  echo "[robot] live gRPC suite on :50051"
  "$PYTHON" benchmarks/robot/run_robot_suite.py --endpoint localhost:50051 --disable-fallback
else
  echo "[robot] no server on :50051 — live suite skipped (offline passed)"
fi

echo "[robot] done"
