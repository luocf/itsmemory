#!/usr/bin/env bash
# Robot MemStone automated test platform entry
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

PYTHON="${ROOT}/benchmarks/.venv/bin/python"
if [[ ! -x "$PYTHON" ]]; then
  PYTHON="${PYTHON3:-python3}"
fi

MODE="${1:-offline}"  # offline | live | all | sim-hil | opc

echo "[robot-automock] mode=${MODE}"

case "$MODE" in
  offline)
    "$PYTHON" benchmarks/robot/automock/run_automock.py --offline-only --scale 1
    ;;
  live)
    "$PYTHON" benchmarks/robot/automock/run_automock.py --live --scale 1
    ;;
  sim-hil)
    ./scripts/run_robot_sim_hil.sh
    ;;
  opc)
    ./scripts/run_robot_opc_autopilot.sh "${2:-offline}"
    ;;
  all)
    "$PYTHON" benchmarks/robot/automock/run_automock.py --scale 1
    if nc -z 127.0.0.1 50051 2>/dev/null; then
      "$PYTHON" benchmarks/robot/automock/run_automock.py --live --scale 1
    else
      echo "[robot-automock] server not on :50051 — live skipped after offline"
      echo "[robot-automock] launching sim-hil helper (may start local server)"
      ./scripts/run_robot_sim_hil.sh
    fi
    ;;
  *)
    echo "Usage: $0 [offline|live|all|sim-hil|opc]"
    exit 2
    ;;
esac

# Optional C++ unit smoke (robot adapter + RCO enrich)
if [[ -d build ]]; then
  for tgt in test_platform_adapter test_rco_platform_enrich test_embodiment_service test_robot_memory_capability_service; do
    if cmake --build build --target "$tgt" -j8 >/dev/null 2>&1; then
      echo "[robot-automock] C++ ${tgt}"
      if [[ -x ./build/test/$tgt ]]; then
        ./build/test/$tgt
      elif [[ -x ./build/$tgt ]]; then
        ./build/$tgt
      fi
    fi
  done
fi

echo "[robot-automock] done"
