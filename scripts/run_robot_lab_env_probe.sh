#!/usr/bin/env bash
# Probe local lab readiness for P2 items (datasets / runner / ROS / live).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
PYTHON="${ROOT}/benchmarks/.venv/bin/python"
[[ -x "$PYTHON" ]] || PYTHON="${PYTHON3:-python3}"
export PYTHONPATH="${ROOT}/benchmarks/robot/automock:${PYTHONPATH:-}"

"$PYTHON" benchmarks/robot/automock/lab_env_probe.py --write
echo "[lab-env] wrote benchmarks/benchmark_results/robot/LAB_ENV_REPORT.md"
