#!/usr/bin/env bash
# One iterative Round: plan-aware automock → unit smoke → Markdown report
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

ROUND="${1:-1}"
shift || true

SCALE=1
LIVE=0
while [[ $# -gt 0 ]]; do
  case "$1" in
    --scale) SCALE="${2:-1}"; shift 2 ;;
    --live) LIVE=1; shift ;;
    *) echo "Unknown arg: $1"; exit 2 ;;
  esac
done

PYTHON="${ROOT}/benchmarks/.venv/bin/python"
if [[ ! -x "$PYTHON" ]]; then
  PYTHON="${PYTHON3:-python3}"
fi

OUT_DIR="${ROOT}/benchmarks/benchmark_results/robot/rounds/round_${ROUND}"
mkdir -p "${OUT_DIR}"

echo "======== Robot MemStone Round ${ROUND} ========"
echo "[1/4] automock offline (scale=${SCALE})"
"$PYTHON" benchmarks/robot/automock/run_automock.py --offline-only --scale "${SCALE}" \
  --output-dir "${OUT_DIR}"

if [[ "$LIVE" -eq 1 ]]; then
  echo "[2/4] automock live"
  "$PYTHON" benchmarks/robot/automock/run_automock.py --live --scale "${SCALE}" \
    --output-dir "${OUT_DIR}"
else
  echo "[2/4] live skipped (pass --live to enable)"
fi

echo "[3/4] C++ unit smoke (if build exists)"
if [[ -d build ]]; then
  cmake --build build --target test_platform_adapter test_attention_gate_overlay -j8 >/dev/null 2>&1 || true
  for bin in build/test/test_platform_adapter build/test/test_attention_gate_overlay \
             build/test_platform_adapter build/test_attention_gate_overlay; do
    if [[ -x "$bin" ]]; then
      (cd "$ROOT" && "$bin")
    fi
  done
fi

echo "[4/4] write Markdown report"
REPORT_JSON="${OUT_DIR}/automock_report.json"
if [[ ! -f "$REPORT_JSON" ]]; then
  REPORT_JSON="${ROOT}/benchmarks/benchmark_results/robot/automock_report.json"
fi
"$PYTHON" benchmarks/robot/automock/write_round_report.py \
  --report "$REPORT_JSON" \
  --round "$ROUND" \
  --out "${OUT_DIR}/ROUND_REPORT.md"

cp -f "$REPORT_JSON" "${OUT_DIR}/automock_report.json" 2>/dev/null || true
[[ -f "${OUT_DIR}/junit.xml" ]] || cp -f benchmarks/benchmark_results/robot/junit.xml "${OUT_DIR}/" 2>/dev/null || true

echo "======== Round ${ROUND} complete ========"
echo "Report: ${OUT_DIR}/ROUND_REPORT.md"
cat "${OUT_DIR}/ROUND_REPORT.md"
