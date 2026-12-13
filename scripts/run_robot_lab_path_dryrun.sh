#!/usr/bin/env bash
# Automated lab-path dry-run: layout fixtures → inventory/protocol → LAB_PATH_DRYRUN.
# Does NOT require real DigiFace download or self-hosted runner.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
PYTHON="${ROOT}/benchmarks/.venv/bin/python"
[[ -x "$PYTHON" ]] || PYTHON="${PYTHON3:-python3}"
export PYTHONPATH="${ROOT}/benchmarks/robot:${ROOT}/benchmarks/robot/automock:${PYTHONPATH:-}"

echo "[lab-path-dryrun] generate layout fixtures"
"$PYTHON" benchmarks/robot/generate_faceid_layout_fixtures.py --json

echo "[lab-path-dryrun] self-test fixtures"
"$PYTHON" benchmarks/robot/generate_faceid_layout_fixtures.py --self-test

echo "[lab-path-dryrun] dry-run matrix"
"$PYTHON" -m lab_path_dryrun --write

echo "[lab-path-dryrun] nightly_live DRY_RUN=1 prerequisite check"
DRY_RUN=1 REQUIRE_LIVE=0 bash scripts/run_robot_nightly_live.sh 2>&1 | tail -20

test -f benchmarks/benchmark_results/robot/LAB_PATH_DRYRUN.md
test -f benchmarks/benchmark_results/robot/lab_path_dryrun/LATEST/LAB_PATH_DRYRUN.md
echo "[lab-path-dryrun] OK → benchmarks/benchmark_results/robot/lab_path_dryrun/LATEST"
cat benchmarks/benchmark_results/robot/lab_path_dryrun/LATEST/LAB_PATH_DRYRUN.md
