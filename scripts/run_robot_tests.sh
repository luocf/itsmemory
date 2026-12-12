#!/usr/bin/env bash
# Robot MemStone automated test platform entry
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

PYTHON="${ROOT}/benchmarks/.venv/bin/python"
if [[ ! -x "$PYTHON" ]]; then
  PYTHON="${PYTHON3:-python3}"
fi

MODE="${1:-offline}"  # offline | live | all

echo "[robot-automock] mode=${MODE}"

case "$MODE" in
  offline)
    "$PYTHON" benchmarks/robot/automock/run_automock.py --offline-only --scale 1
    ;;
  live)
    "$PYTHON" benchmarks/robot/automock/run_automock.py --live --scale 1
    ;;
  all)
    "$PYTHON" benchmarks/robot/automock/run_automock.py --scale 1
    if nc -z 127.0.0.1 50051 2>/dev/null; then
      "$PYTHON" benchmarks/robot/automock/run_automock.py --live --scale 1
    else
      echo "[robot-automock] server not on :50051 — live skipped after offline"
    fi
    ;;
  *)
    echo "Usage: $0 [offline|live|all]"
    exit 2
    ;;
esac

# Optional C++ unit smoke
if [[ -d build ]]; then
  if cmake --build build --target test_platform_adapter -j8 >/dev/null 2>&1; then
    echo "[robot-automock] C++ platform_adapter"
    if [[ -x ./build/test/test_platform_adapter ]]; then
      ./build/test/test_platform_adapter
    elif [[ -x ./build/test_platform_adapter ]]; then
      ./build/test_platform_adapter
    fi
  fi
fi

echo "[robot-automock] done"
