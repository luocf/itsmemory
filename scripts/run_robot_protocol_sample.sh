#!/usr/bin/env bash
# Stratified liveness + RFW-style fairness protocol sample → PROTOCOL_SAMPLE.md
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
PYTHON="${ROOT}/benchmarks/.venv/bin/python"
[[ -x "$PYTHON" ]] || PYTHON="${PYTHON3:-python3}"
export PYTHONPATH="${ROOT}/benchmarks/robot:${PYTHONPATH:-}"

echo "[protocol-sample] self-test"
"$PYTHON" -m itsme_plugins.protocol_sample --self-test --json

echo "[protocol-sample] write artifacts"
"$PYTHON" -m itsme_plugins.protocol_sample --write

test -f benchmarks/benchmark_results/robot/PROTOCOL_SAMPLE.md
test -f benchmarks/benchmark_results/robot/protocol_sample/LATEST/PROTOCOL_SAMPLE.md
echo "[protocol-sample] OK → benchmarks/benchmark_results/robot/protocol_sample/LATEST"
