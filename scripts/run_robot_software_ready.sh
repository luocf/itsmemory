#!/usr/bin/env bash
# Software-lab readiness (no GitHub runner / no real faces required).
# Archives SOFTWARE_READY.md under benchmarks/benchmark_results/robot/software_ready/LATEST/
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

PYTHON="${ROOT}/benchmarks/.venv/bin/python"
[[ -x "$PYTHON" ]] || PYTHON="${PYTHON3:-python3}"

STAMP="$(date -u +%Y%m%dT%H%M%SZ)"
OUT_ROOT="${ROOT}/benchmarks/benchmark_results/robot/software_ready"
OUT_DIR="${OUT_ROOT}/${STAMP}"
mkdir -p "${OUT_DIR}"
LOG="${OUT_DIR}/software_ready.log"
READY="${OUT_DIR}/SOFTWARE_READY.md"

fail() { echo "[software-ready] FAIL: $*" | tee -a "${LOG}" >&2; exit 1; }
ok() { echo "[software-ready] OK: $*" | tee -a "${LOG}"; }

echo "[software-ready] stamp=${STAMP}" | tee "${LOG}"

./scripts/run_robot_precommit_gate.sh 2>&1 | tee -a "${LOG}"
ok "precommit"

./scripts/run_robot_faceid_dataset_probe.sh 2>&1 | tee -a "${LOG}"
ok "faceid catalog/harness"

./scripts/run_robot_faceid_pipeline.sh 2>&1 | tee -a "${LOG}"
ok "faceid synthetic pipeline"

./scripts/run_robot_ros_bridge_mock.sh 2>&1 | tee -a "${LOG}"
ok "ros bridge mock"

# Refresh authoritative offline report for contract slice
"${PYTHON}" benchmarks/robot/automock/run_automock.py --offline-only --scale 1 2>&1 | tee -a "${LOG}"
ok "offline automock refresh"

REPORT="${ROOT}/benchmarks/benchmark_results/robot/automock_report.json"
[[ -f "$REPORT" ]] || fail "missing automock_report.json"

GIT_SHA="$(git rev-parse HEAD 2>/dev/null || echo unknown)"
OUT_DIR="${OUT_DIR}" READY="${READY}" GIT_SHA="${GIT_SHA}" STAMP="${STAMP}" REPORT="${REPORT}" \
"${PYTHON}" - <<'PY'
import json, os
from pathlib import Path

report = Path(os.environ["REPORT"])
d = json.loads(report.read_text(encoding="utf-8")) if report.is_file() else {}
checks = (d.get("stages") or {}).get("contracts", {}).get("checks") or {}
required = [
    "schema_robot_0_1",
    "session_id_present",
    "session_id_public_only",
    "trip_chain_id_not_required",
    "itsme_native_abi_ok",
    "faceid_pipeline_ok",
    "faceid_dataset_harness_ok",
    "faceid_inventory_ok",
    "protocol_sample_ok",
    "spoof_no_bind_scenario",
    "trip_chain_dual_write_audit_ok",
    "effectiveness_module",
    "effectiveness_script",
    "effectiveness_doc",
    "lab_path_dryrun_ok",
    "lab_path_external_open_set",
    "open_datasets_catalog_ok",
    "robot_memory_prd_doc",
    "prd_story_coverage_ok",
    "rm_acceptance_ok",
    "ros2_bridge_mock_ok",
    "eval_platform_faceid_cases",
]
missing = [k for k in required if not checks.get(k)]
lines = [
    f"# SOFTWARE_READY ({os.environ['STAMP']})",
    "",
    f"- **git_sha:** `{os.environ['GIT_SHA']}`",
    f"- **automock_passed:** `{d.get('passed')}`",
    f"- **contract_missing:** `{missing}`",
    "",
    "## Covered (software only)",
    "- precommit OK",
    "- FaceID open catalog/harness OK",
    "- FaceID synthetic pipeline OK",
    "- FaceID inventory + protocol sample OK",
    "- spoof → no face_id bind Agent scenario OK",
    "- trip_chain dual-write audit OK (DROP not executed)",
    "- effectiveness scorecard module OK (see EFFECTIVENESS.md after gate)",
    "- ROS bridge mock OK",
    "- session_id public / trip_chain_id soft-deprecated OK",
    "",
    "## Still human / lab",
    "1. Self-hosted runner + ROBOT_NIGHTLY_LIVE (L5 lab effectiveness)",
    "2. Fetch DigiFace/LFW/OULU/RFW locally (do not commit)",
    "3. Optional colcon build on robot PC",
    "4. Vendor itsme SDK",
    "",
    "See docs/robot/32-Software-Lab-Ready.md · docs/robot/41-Memory-Effectiveness.md",
    "",
]
if missing or not d.get("passed"):
    lines.append("**STATUS: NOT READY**")
    Path(os.environ["READY"]).write_text("\n".join(lines) + "\n", encoding="utf-8")
    raise SystemExit(1)
lines.append("**STATUS: SOFTWARE READY**")
Path(os.environ["READY"]).write_text("\n".join(lines) + "\n", encoding="utf-8")
print(Path(os.environ["READY"]).read_text(encoding="utf-8"))
PY

cp -f "${REPORT}" "${OUT_DIR}/" 2>/dev/null || true
cp -f benchmarks/benchmark_results/robot/faceid_pipeline_report.json "${OUT_DIR}/" 2>/dev/null || true
cp -f benchmarks/benchmark_results/robot/junit.xml "${OUT_DIR}/" 2>/dev/null || true

LATEST="${OUT_ROOT}/LATEST"
rm -rf "${LATEST}"
mkdir -p "${LATEST}"
cp -f "${OUT_DIR}/"* "${LATEST}/" 2>/dev/null || true

ok "SOFTWARE_READY → ${LATEST}"
echo "[software-ready] archived ${OUT_DIR}"
