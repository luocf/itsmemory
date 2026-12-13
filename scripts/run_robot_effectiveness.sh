#!/usr/bin/env bash
# One-page memory effectiveness proof (software + optional local live smoke).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
PYTHON="${ROOT}/benchmarks/.venv/bin/python"
[[ -x "$PYTHON" ]] || PYTHON="${PYTHON3:-python3}"
export PYTHONPATH="${ROOT}/benchmarks/robot/automock:${PYTHONPATH:-}"

echo "[effectiveness] refresh offline automock"
"$PYTHON" benchmarks/robot/automock/run_automock.py --offline-only --scale 1

# Soft L4 if :50051 already up (do not fail the script if down)
if command -v lsof >/dev/null 2>&1 && lsof -nP -iTCP:50051 -sTCP:LISTEN >/dev/null 2>&1; then
  echo "[effectiveness] :50051 up → refresh live smoke soft evidence"
  ./scripts/run_robot_live_smoke.sh 2>&1 | tail -20 || true
else
  echo "[effectiveness] no :50051 — using prior LIVE_SMOKE if any"
fi

echo "[effectiveness] write scorecard"
"$PYTHON" -m effectiveness --write

test -f benchmarks/benchmark_results/robot/EFFECTIVENESS.md
test -f benchmarks/benchmark_results/robot/effectiveness/LATEST/EFFECTIVENESS.md
echo "[effectiveness] OK → benchmarks/benchmark_results/robot/effectiveness/LATEST"
cat benchmarks/benchmark_results/robot/effectiveness/LATEST/EFFECTIVENESS.md
