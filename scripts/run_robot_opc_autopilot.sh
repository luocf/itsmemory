#!/usr/bin/env bash
# OPC Eval Autopilot: detect → classify → safe-heal → retest (production-oriented for solo ops)
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

PYTHON="${ROOT}/benchmarks/.venv/bin/python"
if [[ ! -x "$PYTHON" ]]; then
  PYTHON="${PYTHON3:-python3}"
fi

MODE="offline"
MAX_ATTEMPTS=3
ENDPOINT="127.0.0.1:50051"
EXTRA=()
for arg in "$@"; do
  case "$arg" in
    offline|live|sim-hil|all) MODE="$arg" ;;
    --max-attempts=*) MAX_ATTEMPTS="${arg#*=}" ;;
    --endpoint=*) ENDPOINT="${arg#*=}" ;;
    --no-start-server) EXTRA+=(--no-start-server) ;;
    -h|--help)
      echo "Usage: $0 [offline|live|sim-hil|all] [--max-attempts=N] [--endpoint=host:port] [--no-start-server]"
      exit 0
      ;;
  esac
done

echo "[opc] mode=${MODE} attempts=${MAX_ATTEMPTS}"
"$PYTHON" benchmarks/robot/automock/eval_autopilot.py \
  --mode "${MODE}" \
  --max-attempts "${MAX_ATTEMPTS}" \
  --endpoint "${ENDPOINT}" \
  "${EXTRA[@]+"${EXTRA[@]}"}"

echo "[opc] done — see benchmarks/benchmark_results/robot/opc_autopilot/LATEST_SUMMARY.md"
