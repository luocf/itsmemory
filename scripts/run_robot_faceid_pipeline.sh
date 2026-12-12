#!/usr/bin/env bash
# Synthetic FaceID fixture → opaque RCO patches (optional native create).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
PYTHON="${ROOT}/benchmarks/.venv/bin/python"
[[ -x "$PYTHON" ]] || PYTHON="${PYTHON3:-python3}"
export PYTHONPATH="${ROOT}/benchmarks/robot:${PYTHONPATH:-}"

"$PYTHON" benchmarks/robot/generate_faceid_synthetic.py
"$PYTHON" -m itsme_plugins.faceid_pipeline --json
test -f benchmarks/benchmark_results/robot/faceid_pipeline_report.json
echo "[faceid-pipeline] OK → benchmarks/benchmark_results/robot/faceid_pipeline_report.json"
