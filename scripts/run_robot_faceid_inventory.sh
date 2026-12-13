#!/usr/bin/env bash
# Multi-dataset FaceID inventory → FACEID_DATASETS.md (opaque ids only).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
PYTHON="${ROOT}/benchmarks/.venv/bin/python"
[[ -x "$PYTHON" ]] || PYTHON="${PYTHON3:-python3}"
export PYTHONPATH="${ROOT}/benchmarks/robot:${PYTHONPATH:-}"

echo "[faceid-inventory] self-test"
"$PYTHON" -m itsme_plugins.faceid_inventory --self-test --json

# Ensure synthetic face + liveness stand-ins exist for offline hosts
./scripts/run_robot_faceid_pipeline.sh 2>/dev/null || \
  "$PYTHON" benchmarks/robot/generate_faceid_synthetic.py

echo "[faceid-inventory] scan"
"$PYTHON" -m itsme_plugins.faceid_inventory --write

test -f benchmarks/benchmark_results/robot/FACEID_DATASETS.md
test -f benchmarks/benchmark_results/robot/faceid_inventory/LATEST/FACEID_DATASETS.md
echo "[faceid-inventory] OK → benchmarks/benchmark_results/robot/faceid_inventory/LATEST"
