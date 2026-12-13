#!/usr/bin/env bash
# Local mirror of .github/workflows/robot-memstone.yml software jobs (no self-hosted).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

PYTHON="${ROOT}/benchmarks/.venv/bin/python"
[[ -x "$PYTHON" ]] || PYTHON="${PYTHON3:-python3}"

STAMP="$(date -u +%Y%m%dT%H%M%SZ)"
OUT_ROOT="${ROOT}/benchmarks/benchmark_results/robot/ci_local"
OUT_DIR="${OUT_ROOT}/${STAMP}"
mkdir -p "${OUT_DIR}"
LOG="${OUT_DIR}/ci_local.log"
SUMMARY="${OUT_DIR}/CI_LOCAL.md"

fail() { echo "[ci-local] FAIL: $*" | tee -a "${LOG}" >&2; exit 1; }
ok() { echo "[ci-local] OK: $*" | tee -a "${LOG}"; }

echo "[ci-local] stamp=${STAMP}" | tee "${LOG}"

"$PYTHON" benchmarks/robot/automock/run_automock.py --offline-only --scale 1 2>&1 | tee -a "${LOG}"
ok "automock offline"

./scripts/run_robot_faceid_pipeline.sh 2>&1 | tee -a "${LOG}"
ok "faceid pipeline"

./scripts/run_robot_lab_path_dryrun.sh 2>&1 | tee -a "${LOG}"
ok "lab path dry-run"

./scripts/run_robot_ros_bridge_mock.sh 2>&1 | tee -a "${LOG}"
ok "ros bridge mock"

DRY_RUN=1 REQUIRE_LIVE=0 ./scripts/run_robot_nightly_live.sh 2>&1 | tee -a "${LOG}"
ok "nightly_live DRY_RUN"

# Soft effectiveness (uses prior LIVE_SMOKE if any; does not require :50051)
PYTHONPATH="${ROOT}/benchmarks/robot/automock:${PYTHONPATH:-}" \
  "$PYTHON" -m effectiveness --write 2>&1 | tee -a "${LOG}"
ok "effectiveness scorecard"

# Optional C++ smoke if binaries exist
CPP_OK="skipped"
if [[ -x build/test/test_embodiment_service ]] || [[ -x build/test_embodiment_service ]]; then
  for tgt in test_platform_adapter test_rco_platform_enrich test_embodiment_service; do
    if [[ -x "build/test/${tgt}" ]]; then
      "./build/test/${tgt}" 2>&1 | tee -a "${LOG}"
    elif [[ -x "build/${tgt}" ]]; then
      "./build/${tgt}" 2>&1 | tee -a "${LOG}"
    fi
  done
  CPP_OK="ran"
  ok "cpp smoke"
else
  echo "[ci-local] cpp smoke skipped (build tests missing)" | tee -a "${LOG}"
fi

REPORT="${ROOT}/benchmarks/benchmark_results/robot/automock_report.json"
[[ -f "$REPORT" ]] || fail "missing automock_report.json"
GIT_SHA="$(git rev-parse HEAD 2>/dev/null || echo unknown)"

OUT_DIR="${OUT_DIR}" SUMMARY="${SUMMARY}" GIT_SHA="${GIT_SHA}" STAMP="${STAMP}" \
REPORT="${REPORT}" CPP_OK="${CPP_OK}" "$PYTHON" - <<'PY'
import json, os
from pathlib import Path
d = json.loads(Path(os.environ["REPORT"]).read_text(encoding="utf-8"))
checks = (d.get("stages") or {}).get("contracts", {}).get("checks") or {}
required = [
    "lab_path_dryrun_ok",
    "lab_path_external_open_set",
    "faceid_pipeline_ok",
    "effectiveness_module",
    "trip_chain_dual_write_audit_ok",
    "protocol_sample_ok",
]
missing = [k for k in required if not checks.get(k)]
eff = d.get("effectiveness") or {}
lines = [
    f"# CI_LOCAL ({os.environ['STAMP']})",
    "",
    f"- **git_sha:** `{os.environ['GIT_SHA']}`",
    f"- **automock_passed:** `{d.get('passed')}`",
    f"- **effectiveness_verdict:** `{eff.get('verdict')}`",
    f"- **cpp_smoke:** `{os.environ['CPP_OK']}`",
    f"- **contract_missing:** `{missing}`",
    "",
    "## Jobs mirrored",
    "- automock offline",
    "- faceid pipeline",
    "- lab path dry-run",
    "- ros bridge mock",
    "- nightly_live DRY_RUN",
    "- effectiveness scorecard",
    "",
    "See docs/robot/43-CI-and-RC-Hardening.md",
    "",
]
if missing or not d.get("passed"):
    lines.append("**STATUS: CI_LOCAL FAIL**")
    Path(os.environ["SUMMARY"]).write_text("\n".join(lines) + "\n", encoding="utf-8")
    raise SystemExit(1)
lines.append("**STATUS: CI_LOCAL PASS**")
Path(os.environ["SUMMARY"]).write_text("\n".join(lines) + "\n", encoding="utf-8")
print(Path(os.environ["SUMMARY"]).read_text(encoding="utf-8"))
PY

cp -f "$REPORT" "${OUT_DIR}/" 2>/dev/null || true
cp -f benchmarks/benchmark_results/robot/LAB_PATH_DRYRUN.md "${OUT_DIR}/" 2>/dev/null || true
cp -f benchmarks/benchmark_results/robot/EFFECTIVENESS.md "${OUT_DIR}/" 2>/dev/null || true

LATEST="${OUT_ROOT}/LATEST"
rm -rf "${LATEST}"
mkdir -p "${LATEST}"
cp -f "${OUT_DIR}/"* "${LATEST}/" 2>/dev/null || true
ok "CI_LOCAL → ${LATEST}"
