#!/usr/bin/env bash
# Live-run all (or selected) Agent scenarios against local neuromem_server (:50051).
# Usage:
#   ./scripts/run_robot_agent_live_all.sh
#   AGENT_LIVE_IDS=cross_session_recall_stress,supersede_chain ./scripts/run_robot_agent_live_all.sh
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

PYTHON="${ROOT}/benchmarks/.venv/bin/python"
[[ -x "$PYTHON" ]] || PYTHON="${PYTHON3:-python3}"
export PYTHONPATH="${ROOT}/benchmarks:${ROOT}/benchmarks/robot:${ROOT}/benchmarks/robot/automock:${PYTHONPATH:-}"

OUT="${ROOT}/benchmarks/benchmark_results/robot/agent_live_all"
mkdir -p "${OUT}"

if ! lsof -nP -iTCP:50051 -sTCP:LISTEN >/dev/null 2>&1; then
  echo "[agent-live-all] FAIL: nothing listening on :50051" >&2
  echo "  start: ./build/neuromem_server --config config/neuromem_robot.conf --adapter robot" >&2
  exit 1
fi

export AGENT_LIVE_IDS="${AGENT_LIVE_IDS:-}"

"$PYTHON" - <<'PY'
import json
import os
from datetime import datetime, timezone
from pathlib import Path

from dialogue_agent import load_scenarios, run_live_suite
from neuromem_client import NeuroMemClient

ids_raw = (os.environ.get("AGENT_LIVE_IDS") or "").strip()
ids = [x.strip() for x in ids_raw.split(",") if x.strip()] or None

client = NeuroMemClient(endpoint="127.0.0.1:50051", allow_fallback=False)
report = run_live_suite(client, scenario_ids=ids)
client.close()

# When ids=None, suite uses all scenarios on disk
all_ids = [s.get("id") for s in load_scenarios()]
used_ids = ids or all_ids

out_dir = Path("benchmarks/benchmark_results/robot/agent_live_all")
out_dir.mkdir(parents=True, exist_ok=True)
payload = {
    "generated_at_utc": datetime.now(timezone.utc).isoformat(),
    "endpoint": "127.0.0.1:50051",
    "scenario_ids": used_ids,
    "passed": bool(report.get("passed")),
    "scenario_count": report.get("scenario_count"),
    "scenarios": report.get("scenarios"),
}
(out_dir / "agent_live_all.json").write_text(
    json.dumps(payload, ensure_ascii=False, indent=2), encoding="utf-8"
)
lines = [
    "# AGENT_LIVE_ALL",
    "",
    f"- **utc:** `{payload['generated_at_utc']}`",
    f"- **passed:** `{payload['passed']}`",
    f"- **count:** `{payload['scenario_count']}`",
    "",
    "| id | ok | fails |",
    "|----|----|-------|",
]
for s in payload["scenarios"] or []:
    bad = [t for t in (s.get("turns") or []) if not t.get("ok")]
    detail = "; ".join(
        f"{t.get('id')}:{' / '.join(t.get('errors') or [])}" for t in bad
    )[:160]
    lines.append(f"| `{s.get('id')}` | `{s.get('passed')}` | {detail or '-'} |")
    if bad:
        print("FAIL", s.get("id"))
        for t in bad:
            print(" ", t.get("id"), t.get("errors"))
            print("   retrieved:", (t.get("retrieved") or "")[:220])
md = "\n".join(lines) + "\n"
(out_dir / "AGENT_LIVE_ALL.md").write_text(md, encoding="utf-8")
print(md)
print("STATUS:", "PASS" if payload["passed"] else "FAIL")
raise SystemExit(0 if payload["passed"] else 1)
PY
