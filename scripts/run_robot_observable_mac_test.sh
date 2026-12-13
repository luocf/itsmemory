#!/usr/bin/env bash
# Observable Mac automated self-test: step progress + structured results for UI/canvas.
# Usage: ./scripts/run_robot_observable_mac_test.sh [--with-live]
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

WITH_LIVE=0
for arg in "$@"; do
  case "$arg" in
    --with-live) WITH_LIVE=1 ;;
    -h|--help) echo "Usage: $0 [--with-live]"; exit 0 ;;
  esac
done

STAMP="$(date -u +%Y%m%dT%H%M%SZ)"
OUT_ROOT="${ROOT}/benchmarks/benchmark_results/robot/observable_mac_test"
OUT_DIR="${OUT_ROOT}/${STAMP}"
LATEST="${OUT_ROOT}/LATEST"
mkdir -p "${OUT_DIR}" "${LATEST}"
PROGRESS="${OUT_DIR}/PROGRESS.json"
RESULTS="${OUT_DIR}/RESULTS.json"
LOG="${OUT_DIR}/observable.log"
MD="${OUT_DIR}/OBSERVABLE_MAC_TEST.md"

PYTHON="${ROOT}/benchmarks/.venv/bin/python"
[[ -x "$PYTHON" ]] || PYTHON="${PYTHON3:-python3}"

write_progress() {
  # args: step_id status detail [optional duration_ms]
  local id="$1" status="$2" detail="${3:-}" dur="${4:-0}"
  STAMP_UTC="$(date -u +%Y-%m-%dT%H:%M:%SZ)" \
  OUT="${PROGRESS}" ID="$id" STATUS="$status" DETAIL="$detail" DUR="$dur" \
  "$PYTHON" - <<'PY'
import json, os
from pathlib import Path
path = Path(os.environ["OUT"])
steps = []
if path.is_file():
    try:
        steps = json.loads(path.read_text(encoding="utf-8")).get("steps") or []
    except json.JSONDecodeError:
        steps = []
# upsert by id
found = False
for s in steps:
    if s.get("id") == os.environ["ID"]:
        s["status"] = os.environ["STATUS"]
        s["detail"] = os.environ["DETAIL"]
        s["updated_at_utc"] = os.environ["STAMP_UTC"]
        if os.environ.get("DUR", "0") not in ("", "0"):
            s["duration_ms"] = int(os.environ["DUR"])
        found = True
        break
if not found:
    steps.append({
        "id": os.environ["ID"],
        "status": os.environ["STATUS"],
        "detail": os.environ["DETAIL"],
        "updated_at_utc": os.environ["STAMP_UTC"],
        "duration_ms": int(os.environ.get("DUR") or 0),
    })
payload = {
    "run_id": path.parent.name,
    "updated_at_utc": os.environ["STAMP_UTC"],
    "steps": steps,
}
path.write_text(json.dumps(payload, ensure_ascii=False, indent=2), encoding="utf-8")
# mirror to LATEST for live watchers
latest = path.parent.parent / "LATEST" / "PROGRESS.json"
latest.parent.mkdir(parents=True, exist_ok=True)
latest.write_text(path.read_text(encoding="utf-8"), encoding="utf-8")
print(f"[observable] {os.environ['STATUS']}: {os.environ['ID']} — {os.environ['DETAIL']}")
PY
}

run_step() {
  local id="$1" title="$2"
  shift 2
  write_progress "$id" "running" "$title"
  local t0 t1 rc=0
  t0=$(python3 -c 'import time; print(int(time.time()*1000))')
  set +e
  "$@" >>"${LOG}" 2>&1
  rc=$?
  set -e
  t1=$(python3 -c 'import time; print(int(time.time()*1000))')
  local dur=$((t1 - t0))
  if [[ $rc -eq 0 ]]; then
    write_progress "$id" "pass" "$title" "$dur"
  else
    write_progress "$id" "fail" "$title (exit=$rc)" "$dur"
    return $rc
  fi
}

echo "[observable] stamp=${STAMP} platform=$(uname -s)-$(uname -m)" | tee "${LOG}"
write_progress "boot" "pass" "platform $(uname -s) $(uname -m)"

# Seed planned steps so UI shows the pipeline before each runs
for pair in \
  "cmake_memcap:Build memcap C++ test" \
  "memcap_inprocess:In-process Agent 14–17 memory gate" \
  "agent_offline_17:Offline Agent plan suite (17)" \
  "full_auto_fast:Full-auto software suite (--fast --skip-live)" \
  "live_optional:Live smoke / Agent (optional)"; do
  id="${pair%%:*}"
  title="${pair#*:}"
  write_progress "$id" "pending" "$title"
done

OVERALL=pass
FAIL_REASON=""

run_step cmake_memcap "Build memcap C++ test" \
  cmake --build build --target test_robot_memory_capability_service -j8 \
  || { OVERALL=fail; FAIL_REASON=cmake_memcap; }

if [[ "$OVERALL" == "pass" ]]; then
  BIN=./build/test/test_robot_memory_capability_service
  [[ -x "$BIN" ]] || BIN=./build/test_robot_memory_capability_service
  run_step memcap_inprocess "In-process Agent 14–17 memory gate" "$BIN" \
    || { OVERALL=fail; FAIL_REASON=memcap_inprocess; }
fi

if [[ "$OVERALL" == "pass" ]]; then
  run_step agent_offline_17 "Offline Agent plan suite (17)" \
    env PYTHONPATH="${ROOT}/benchmarks:${ROOT}/benchmarks/robot:${ROOT}/benchmarks/robot/automock" \
    "$PYTHON" -m run_agent_offline_gate \
    --out "${LATEST}/agent_offline_all.json" \
    || { OVERALL=fail; FAIL_REASON=agent_offline_17; }
fi

if [[ "$OVERALL" == "pass" ]]; then
  run_step full_auto_fast "Full-auto software suite (--fast --skip-live)" \
    ./scripts/run_robot_full_auto_test.sh --fast --skip-live \
    || { OVERALL=fail; FAIL_REASON=full_auto_fast; }
fi

LIVE_STATUS="skipped"
if [[ "$OVERALL" == "pass" && "$WITH_LIVE" == "1" ]]; then
  if lsof -nP -iTCP:50051 -sTCP:LISTEN >/dev/null 2>&1; then
    # Prefer rebuilt binary semantics; live smoke exercises automock --live
    # including Agent supersede_chain (absent_scope=top1 + server drop).
    if run_step live_optional "Live smoke (automock --live)" ./scripts/run_robot_live_smoke.sh; then
      LIVE_STATUS="pass"
    else
      LIVE_STATUS="fail"
      OVERALL=fail
      FAIL_REASON=live_optional
      echo "[observable] HINT: rebuild+restart server if supersede still fails:" | tee -a "${LOG}"
      echo "  cmake --build build --target neuromem_server -j && ./scripts/run_robot_restart_server.sh" | tee -a "${LOG}"
    fi
  else
    write_progress live_optional "fail" "no listener on :50051 — start server first"
    LIVE_STATUS="fail_no_server"
    OVERALL=fail
    FAIL_REASON=live_optional
  fi
else
  write_progress live_optional "skipped" "pass --with-live to enable; default skip for sandbox"
fi

GIT_SHA="$(git rev-parse --short HEAD 2>/dev/null || echo unknown)"
# Collect step table into RESULTS
PROGRESS_PATH="${PROGRESS}" RESULTS_PATH="${RESULTS}" MD_PATH="${MD}" \
OVERALL="$OVERALL" FAIL_REASON="$FAIL_REASON" LIVE_STATUS="$LIVE_STATUS" \
GIT_SHA="$GIT_SHA" STAMP="$STAMP" LATEST="$LATEST" LOG="$LOG" \
"$PYTHON" - <<'PY'
import json, os, re
from pathlib import Path

prog = json.loads(Path(os.environ["PROGRESS_PATH"]).read_text(encoding="utf-8"))
steps = prog.get("steps") or []
overall = os.environ["OVERALL"]
payload = {
    "run_id": os.environ["STAMP"],
    "generated_at_utc": prog.get("updated_at_utc"),
    "platform": "Darwin",  # filled below
    "git_sha": os.environ["GIT_SHA"],
    "overall": overall,
    "fail_reason": os.environ.get("FAIL_REASON") or None,
    "live_status": os.environ["LIVE_STATUS"],
    "phase": "mac_debug_selftest",
    "next_phase": "orin_bringup",
    "steps": [s for s in steps if s.get("id") != "boot"],
    "log": os.environ["LOG"],
}
import platform as pf
payload["platform"] = f"{pf.system()} {pf.machine()}"

# Pull full_auto summary if present
fa = Path("benchmarks/benchmark_results/robot/full_auto/LATEST/FULL_AUTO_TEST.md")
fa_json = Path("benchmarks/benchmark_results/robot/full_auto/LATEST/full_auto_test.json")
if not fa_json.is_file():
    # try alternate
    cand = list(Path("benchmarks/benchmark_results/robot/full_auto").glob("*/full_auto_test.json"))
    if cand:
        fa_json = sorted(cand)[-1]
if fa_json.is_file():
    try:
        payload["full_auto"] = json.loads(fa_json.read_text(encoding="utf-8"))
    except json.JSONDecodeError:
        payload["full_auto"] = {"raw_md_exists": fa.is_file()}
elif fa.is_file():
    payload["full_auto"] = {"raw_md_exists": True}

off = Path("benchmarks/benchmark_results/robot/observable_mac_test/LATEST/agent_offline_all.json")
if off.is_file():
    payload["agent_offline"] = json.loads(off.read_text(encoding="utf-8"))

Path(os.environ["RESULTS_PATH"]).write_text(
    json.dumps(payload, ensure_ascii=False, indent=2), encoding="utf-8"
)

lines = [
    f"# OBSERVABLE_MAC_TEST ({os.environ['STAMP']})",
    "",
    f"- **overall:** `{overall}`",
    f"- **platform:** `{payload['platform']}`",
    f"- **git_sha:** `{os.environ['GIT_SHA']}`",
    f"- **live:** `{os.environ['LIVE_STATUS']}`",
    f"- **phase:** Mac self-test → Orin later",
    "",
    "| step | status | ms | detail |",
    "|------|--------|----|--------|",
]
for s in payload["steps"]:
    lines.append(
        f"| `{s.get('id')}` | `{s.get('status')}` | {s.get('duration_ms') or '-'} | {s.get('detail') or ''} |"
    )
lines.append("")
Path(os.environ["MD_PATH"]).write_text("\n".join(lines) + "\n", encoding="utf-8")

latest = Path(os.environ["LATEST"])
latest.mkdir(parents=True, exist_ok=True)
copies = {
    "PROGRESS.json": Path(os.environ["PROGRESS_PATH"]),
    "RESULTS.json": Path(os.environ["RESULTS_PATH"]),
    "OBSERVABLE_MAC_TEST.md": Path(os.environ["MD_PATH"]),
    "observable.log": Path(os.environ["LOG"]),
}
for name, src in copies.items():
    if not src.is_file():
        continue
    dst = latest / name
    if name.endswith(".log"):
        dst.write_bytes(src.read_bytes())
    else:
        dst.write_text(src.read_text(encoding="utf-8", errors="replace"), encoding="utf-8")
print(json.dumps({"overall": overall, "steps": len(payload["steps"])}, ensure_ascii=False))
PY

echo "[observable] STATUS: ${OVERALL}"
echo "[observable] report → ${LATEST}/OBSERVABLE_MAC_TEST.md"
echo "[observable] progress → ${LATEST}/PROGRESS.json"
echo "[observable] results → ${LATEST}/RESULTS.json"
[[ "$OVERALL" == "pass" ]]
