#!/usr/bin/env bash
# Mandatory regression gate before any robot-memstone commit.
# Fully automated: fast full-auto suite (skip live unless FULL_AUTO_PRECOMMIT_LIVE=1).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

echo "[precommit-gate] full-auto --fast (automated)"

if [[ "${FULL_AUTO_PRECOMMIT_LIVE:-0}" == "1" ]]; then
  ./scripts/run_robot_full_auto_test.sh --fast
else
  ./scripts/run_robot_full_auto_test.sh --fast --skip-live
fi

REPORT="${ROOT}/benchmarks/benchmark_results/robot/automock_report.json"
[[ -f "$REPORT" ]] || {
  echo "[precommit-gate] FAIL: missing automock_report.json" >&2
  exit 1
}
[[ -f "${ROOT}/benchmarks/benchmark_results/robot/FULL_AUTO_TEST.md" ]] || {
  echo "[precommit-gate] FAIL: missing FULL_AUTO_TEST.md" >&2
  exit 1
}

PYTHON="${ROOT}/benchmarks/.venv/bin/python"
if [[ ! -x "$PYTHON" ]]; then
  PYTHON="${PYTHON3:-python3}"
fi

"$PYTHON" - <<'PY'
import json
import sys
from pathlib import Path

fa = json.loads(Path("benchmarks/benchmark_results/robot/full_auto_test.json").read_text(encoding="utf-8"))
if not fa.get("ok"):
    print("[precommit-gate] FAIL: full_auto ok=false verdict=", fa.get("verdict"), file=sys.stderr)
    sys.exit(1)
report = json.loads(Path("benchmarks/benchmark_results/robot/automock_report.json").read_text(encoding="utf-8"))
if not report.get("passed"):
    print("[precommit-gate] FAIL: automock report passed=false", file=sys.stderr)
    sys.exit(1)
stages = report.get("stages") or {}
lint = (stages.get("dataset_lint") or {}).get("stats") or {}
print(
    "[precommit-gate] OK full_auto="
    f"{fa.get('verdict')} datasets="
    f"{lint.get('files')} events={lint.get('total_events')} "
    f"queries={lint.get('total_queries')} "
    f"agent_scenarios={(stages.get('agent_harness') or {}).get('offline', {}).get('scenario_count')}"
)
PY

echo "[precommit-gate] passed"
