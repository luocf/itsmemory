#!/usr/bin/env bash
# Software Release Candidate freeze — archives RC_FREEZE.md (no lab runner required).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

PYTHON="${ROOT}/benchmarks/.venv/bin/python"
[[ -x "$PYTHON" ]] || PYTHON="${PYTHON3:-python3}"

WITH_RELEASE=0
for arg in "$@"; do
  case "$arg" in
    --with-release) WITH_RELEASE=1 ;;
    -h|--help) echo "Usage: $0 [--with-release]"; exit 0 ;;
  esac
done

STAMP="$(date -u +%Y%m%dT%H%M%SZ)"
OUT_ROOT="${ROOT}/benchmarks/benchmark_results/robot/rc_freeze"
OUT_DIR="${OUT_ROOT}/${STAMP}"
mkdir -p "${OUT_DIR}"
LOG="${OUT_DIR}/rc_freeze.log"
READY="${OUT_DIR}/RC_FREEZE.md"

fail() { echo "[rc-freeze] FAIL: $*" | tee -a "${LOG}" >&2; exit 1; }
ok() { echo "[rc-freeze] OK: $*" | tee -a "${LOG}"; }

echo "[rc-freeze] stamp=${STAMP}" | tee "${LOG}"

./scripts/run_robot_software_ready.sh 2>&1 | tee -a "${LOG}"
ok "software ready"

if [[ "$WITH_RELEASE" -eq 1 ]]; then
  ./scripts/run_robot_release_gate.sh 2>&1 | tee -a "${LOG}"
  ok "release gate"
fi

REPORT="${ROOT}/benchmarks/benchmark_results/robot/automock_report.json"
RM="${ROOT}/benchmarks/benchmark_results/robot/RM_ACCEPTANCE.md"
[[ -f "$REPORT" ]] || fail "missing automock_report.json"
[[ -f "$RM" ]] || fail "missing RM_ACCEPTANCE.md"
[[ -f docs/robot/33-Robot-Memory-PRD.md ]] || fail "missing PRD"
[[ -f docs/robot/34-Software-RC-Freeze.md ]] || fail "missing RC freeze doc"

GIT_SHA="$(git rev-parse HEAD 2>/dev/null || echo unknown)"
GIT_BRANCH="$(git rev-parse --abbrev-ref HEAD 2>/dev/null || echo unknown)"

OUT_DIR="${OUT_DIR}" READY="${READY}" GIT_SHA="${GIT_SHA}" GIT_BRANCH="${GIT_BRANCH}" \
STAMP="${STAMP}" REPORT="${REPORT}" RM="${RM}" WITH_RELEASE="${WITH_RELEASE}" \
"${PYTHON}" - <<'PY'
import json, os
from pathlib import Path

report = json.loads(Path(os.environ["REPORT"]).read_text(encoding="utf-8"))
checks = (report.get("stages") or {}).get("contracts", {}).get("checks") or {}
required = [
    "robot_memory_prd_doc",
    "prd_story_coverage_ok",
    "rm_acceptance_ok",
    "faceid_pipeline_ok",
    "session_id_public_only",
    "software_ready_script",
    "agent_scenarios_present",
    "sim_hil_missions_present",
    "lab_path_dryrun_ok",
    "lab_path_external_open_set",
    "protocol_sample_ok",
    "trip_chain_dual_write_audit_ok",
    "effectiveness_doc",
    "ci_local_script",
    "ci_hardening_doc",
    "full_auto_script",
    "full_auto_doc",
    "rc_freeze_script",
    "rc_freeze_doc",
]
missing = [k for k in required if not checks.get(k)]
agent_n = ((report.get("stages") or {}).get("agent_harness") or {}).get("offline", {}).get("scenario_count")
hil_n = ((report.get("stages") or {}).get("sim_hil") or {}).get("offline", {}).get("mission_count")
agent_floor_ok = int(agent_n or 0) >= 11
eff = report.get("effectiveness") or {}
lines = [
    f"# RC_FREEZE ({os.environ['STAMP']})",
    "",
    f"- **git:** `{os.environ['GIT_BRANCH']}@{os.environ['GIT_SHA']}`",
    f"- **automock_passed:** `{report.get('passed')}`",
    f"- **agent_scenarios:** `{agent_n}` (need ≥11)",
    f"- **sim_hil_missions:** `{hil_n}`",
    f"- **effectiveness_verdict:** `{eff.get('verdict')}`",
    f"- **with_release:** `{os.environ['WITH_RELEASE']}`",
    f"- **contract_missing:** `{missing}`",
    "",
    "## Freeze scope",
    "- Software P0 (RM) green",
    "- PRD story coverage green",
    "- FaceID synthetic + lab-path layout fixtures green",
    "- protocol sample + trip_chain dual-write audit green",
    "- Lab live / vendor SDK / colcon NOT required",
    "",
    "## Artifacts",
    "- `SOFTWARE_READY` via software_ready/LATEST",
    "- `RM_ACCEPTANCE.md` / `EFFECTIVENESS.md` / `LAB_PATH_DRYRUN.md`",
    "- `docs/robot/33-Robot-Memory-PRD.md`",
    "",
    "See docs/robot/34-Software-RC-Freeze.md · docs/robot/43-CI-and-RC-Hardening.md",
    "",
]
if missing or not report.get("passed") or not agent_floor_ok:
    lines.append("**STATUS: NOT FROZEN**")
    Path(os.environ["READY"]).write_text("\n".join(lines) + "\n", encoding="utf-8")
    raise SystemExit(1)
lines.append("**STATUS: SOFTWARE RC FROZEN**")
Path(os.environ["READY"]).write_text("\n".join(lines) + "\n", encoding="utf-8")
print(Path(os.environ["READY"]).read_text(encoding="utf-8"))
PY

cp -f "${REPORT}" "${OUT_DIR}/" 2>/dev/null || true
cp -f "${RM}" "${OUT_DIR}/" 2>/dev/null || true
cp -f docs/robot/33-Robot-Memory-PRD.md "${OUT_DIR}/PRD.md"
cp -f benchmarks/benchmark_results/robot/software_ready/LATEST/SOFTWARE_READY.md \
  "${OUT_DIR}/" 2>/dev/null || true
cp -f benchmarks/benchmark_results/robot/EFFECTIVENESS.md "${OUT_DIR}/" 2>/dev/null || true
cp -f benchmarks/benchmark_results/robot/LAB_PATH_DRYRUN.md "${OUT_DIR}/" 2>/dev/null || true

LATEST="${OUT_ROOT}/LATEST"
rm -rf "${LATEST}"
mkdir -p "${LATEST}"
cp -f "${OUT_DIR}/"* "${LATEST}/" 2>/dev/null || true

ok "RC_FREEZE → ${LATEST}"
echo "[rc-freeze] archived ${OUT_DIR}"
