#!/usr/bin/env bash
# Single entry: fully automated robot MemStone software test suite.
# Exit 0 only when all required steps pass. Produces FULL_AUTO_TEST.md + junit.
#
# Usage:
#   ./scripts/run_robot_full_auto_test.sh              # full (live if server present)
#   ./scripts/run_robot_full_auto_test.sh --skip-live  # CI without neuromem_server
#   ./scripts/run_robot_full_auto_test.sh --fast       # skip OPC; still hard-fail rest
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

PYTHON="${ROOT}/benchmarks/.venv/bin/python"
[[ -x "$PYTHON" ]] || PYTHON="${PYTHON3:-python3}"
export PYTHONPATH="${ROOT}/benchmarks/robot:${ROOT}/benchmarks/robot/automock:${PYTHONPATH:-}"

PROFILE=full
EXTRA_ARGS=()
for arg in "$@"; do
  case "$arg" in
    --fast) PROFILE=fast ;;
    --skip-live) EXTRA_ARGS+=(--skip-live); export FULL_AUTO_SKIP_LIVE=1 ;;
    -h|--help)
      echo "Usage: $0 [--fast] [--skip-live]"
      exit 0
      ;;
  esac
done

echo "[full-auto] profile=${PROFILE} skip_live=${FULL_AUTO_SKIP_LIVE:-0}"
"$PYTHON" -m full_auto_test --profile "${PROFILE}" --write ${EXTRA_ARGS[@]+"${EXTRA_ARGS[@]}"}

test -f benchmarks/benchmark_results/robot/FULL_AUTO_TEST.md
test -f benchmarks/benchmark_results/robot/full_auto/LATEST/FULL_AUTO_TEST.md

echo "[full-auto] OK → benchmarks/benchmark_results/robot/full_auto/LATEST"
tail -30 benchmarks/benchmark_results/robot/full_auto/LATEST/FULL_AUTO_TEST.md
