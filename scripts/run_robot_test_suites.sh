#!/usr/bin/env bash
# Robot-dedicated test suites + methods entry (see docs/robot/57-...).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

PYTHON="${ROOT}/benchmarks/.venv/bin/python"
if [[ ! -x "$PYTHON" ]]; then
  PYTHON="${PYTHON3:-python3}"
fi

MODE="${1:-help}"

usage() {
  cat <<'EOF'
Robot MemStone test suites & methods

Usage: ./scripts/run_robot_test_suites.sh <command>

  catalog        List fixtures / Agent / HIL / methods (writes TEST_SUITE_CATALOG)
  generate       Generate robot fixtures (core + scale pack + quadruped)
  offline        M1–M4: contracts + lint + agent + HIL offline + scale retrieval
  hil            M3: Sim HIL
  live           M5: live E2E (requires neuromem_server :50051)
  effectiveness  M6: write EFFECTIVENESS one-pager
  all            generate + offline + effectiveness (+ live if :50051 up)
  help           Show this help

Docs: docs/robot/57-Robot-Test-Suites-and-Methods.md
EOF
}

case "$MODE" in
  help|-h|--help)
    usage
    ;;
  catalog)
    "$PYTHON" benchmarks/robot/automock/list_test_suites.py --write
    ;;
  generate)
    "$PYTHON" benchmarks/robot/generate_robot_datasets.py --out data/benchmarks/robot
    "$PYTHON" benchmarks/robot/automock/list_test_suites.py --write
    ;;
  offline)
    "$PYTHON" benchmarks/robot/automock/run_automock.py --offline-only --scale 1
    "$PYTHON" benchmarks/robot/automock/list_test_suites.py --write
    ;;
  hil|sim-hil)
    ./scripts/run_robot_sim_hil.sh
    ;;
  live)
    "$PYTHON" benchmarks/robot/automock/run_automock.py --live --scale 1
    ;;
  effectiveness)
    ./scripts/run_robot_effectiveness.sh
    ;;
  all)
    "$PYTHON" benchmarks/robot/generate_robot_datasets.py --out data/benchmarks/robot
    "$PYTHON" benchmarks/robot/automock/run_automock.py --offline-only --scale 1
    "$PYTHON" benchmarks/robot/automock/list_test_suites.py --write
    ./scripts/run_robot_effectiveness.sh
    if nc -z 127.0.0.1 50051 2>/dev/null; then
      echo "[robot-test-suites] :50051 up → live"
      "$PYTHON" benchmarks/robot/automock/run_automock.py --live --scale 1
    else
      echo "[robot-test-suites] :50051 down → live skipped (run hil optionally)"
    fi
    ;;
  *)
    usage
    exit 2
    ;;
esac

echo "[robot-test-suites] done mode=${MODE}"
