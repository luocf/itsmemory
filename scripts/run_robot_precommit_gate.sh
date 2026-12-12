#!/usr/bin/env bash
# Mandatory regression gate before any robot-memstone commit.
# Exit non-zero blocks commit / CI.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

echo "[precommit-gate] robot offline automock + C++ smoke"
./scripts/run_robot_tests.sh offline

REPORT="${ROOT}/benchmarks/benchmark_results/robot/automock_report.json"
[[ -f "$REPORT" ]] || {
  echo "[precommit-gate] FAIL: missing automock_report.json" >&2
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

report = json.loads(Path("benchmarks/benchmark_results/robot/automock_report.json").read_text(encoding="utf-8"))
if not report.get("passed"):
    print("[precommit-gate] FAIL: automock report passed=false", file=sys.stderr)
    sys.exit(1)
stages = report.get("stages") or {}
for name in ("generate", "contracts", "dataset_lint", "agent_harness", "sim_hil"):
    st = stages.get(name) or {}
    if not st.get("passed"):
        print(f"[precommit-gate] FAIL: stage {name} not passed", file=sys.stderr)
        sys.exit(1)
lint = (stages.get("dataset_lint") or {}).get("stats") or {}
print(
    "[precommit-gate] OK datasets="
    f"{lint.get('files')} events={lint.get('total_events')} "
    f"queries={lint.get('total_queries')} "
    f"agent_scenarios={(stages.get('agent_harness') or {}).get('offline', {}).get('scenario_count')}"
)
PY

echo "[precommit-gate] passed"
