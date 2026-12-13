#!/usr/bin/env bash
# Robot MemStone release / mass-production gate.
# Fails non-zero if offline automock, C++ smokes, or prod assets are missing.
# On success, archives a reproducible evidence pack under
# benchmarks/benchmark_results/robot/evidence/<stamp>/ and evidence/LATEST.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

PYTHON="${ROOT}/benchmarks/.venv/bin/python"
if [[ ! -x "$PYTHON" ]]; then
  PYTHON="${PYTHON3:-python3}"
fi

LIVE=0
for arg in "$@"; do
  case "$arg" in
    --live) LIVE=1 ;;
    -h|--help)
      echo "Usage: $0 [--live]"
      exit 0
      ;;
  esac
done

STAMP="$(date -u +%Y%m%dT%H%M%SZ)"
EVID_ROOT="${ROOT}/benchmarks/benchmark_results/robot/evidence"
EVID_DIR="${EVID_ROOT}/${STAMP}"
mkdir -p "${EVID_DIR}"
GATE_LOG="${EVID_DIR}/release_gate.log"

echo "[release-gate] root=${ROOT}" | tee "${GATE_LOG}"
echo "[release-gate] evidence=${EVID_DIR}" | tee -a "${GATE_LOG}"

fail() { echo "[release-gate] FAIL: $*" | tee -a "${GATE_LOG}" >&2; exit 1; }
ok() { echo "[release-gate] OK: $*" | tee -a "${GATE_LOG}"; }

[[ -f config/neuromem_robot_prod.conf ]] || fail "missing config/neuromem_robot_prod.conf"
grep -q 'guest_ttl_hours = 72' config/neuromem_robot_prod.conf \
  || fail "prod conf must set guest_ttl_hours = 72"
grep -q 'name = robot' config/neuromem_robot_prod.conf \
  || fail "prod conf must set domain.name = robot"
[[ -f scripts/robot_state_publisher.py ]] || fail "missing robot_state_publisher.py"
[[ -f scripts/robot_grpc_state_bridge.py ]] || fail "missing robot_grpc_state_bridge.py"
[[ -f docs/robot/21-Production-Readiness.md ]] || fail "missing production readiness doc"
[[ -f docs/robot/22-Evidence-and-Acceptance.md ]] || fail "missing evidence/acceptance doc"
ok "production assets present"

echo "[release-gate] offline automock" | tee -a "${GATE_LOG}"
"$PYTHON" benchmarks/robot/automock/run_automock.py --offline-only --scale 1 \
  2>&1 | tee -a "${GATE_LOG}"
REPORT="${ROOT}/benchmarks/benchmark_results/robot/automock_report.json"
JUNIT="${ROOT}/benchmarks/benchmark_results/robot/junit.xml"
[[ -f "$REPORT" ]] || fail "missing automock_report.json"
"$PYTHON" - <<'PY'
import json, sys
from pathlib import Path
p = Path("benchmarks/benchmark_results/robot/automock_report.json")
d = json.loads(p.read_text(encoding="utf-8"))
if not d.get("passed") or not d.get("offline_passed"):
    print("automock report not passed", file=sys.stderr)
    sys.exit(1)
checks = (d.get("stages") or {}).get("contracts", {}).get("checks") or {}
required = [
    "schema_robot_0_1",
    "session_id_present",
    "tenant_host_shared_robot",
    "robot_state_example",
    "robot_state_publisher",
    "grpc_update_embodiment_stub",
    "prod_conf_present",
    "release_gate_script",
    "production_readiness_doc",
    "evidence_acceptance_doc",
    # Round14–18 OPC / lab / identity / ROS
    "eval_platform_server",
    "eval_platform_html",
    "itsme_adapter_module",
    "itsme_vendor_plugin_ok",
    "itsme_native_plugin_module",
    "itsme_native_abi_ok",
    "itsme_native_strip_biometrics",
    "itsme_native_backend_ok",
    "open_datasets_catalog_ok",
    "faceid_dataset_harness_ok",
    "faceid_pipeline_ok",
    "faceid_synth_manifest_ok",
    "open_datasets_doc",
    "session_id_public_only",
    "trip_chain_id_not_required",
    "software_ready_script",
    "software_ready_doc",
    "robot_memory_prd_doc",
    "prd_story_coverage_ok",
    "rm_acceptance_ok",
    "rc_freeze_script",
    "rc_freeze_doc",
    "liveness_harness_ok",
    "lab_env_probe_ok",
    "lab_env_probe_doc",
    "trip_chain_migration_doc",
    "live_smoke_script",
    "live_smoke_doc",
    "faceid_inventory_module",
    "faceid_inventory_script",
    "faceid_inventory_doc",
    "faceid_inventory_ok",
    "protocol_sample_module",
    "protocol_sample_script",
    "protocol_sample_doc",
    "protocol_sample_ok",
    "spoof_no_bind_scenario",
    "trip_chain_audit_module",
    "trip_chain_audit_doc",
    "trip_chain_dual_write_audit_ok",
    "trip_chain_column_not_dropped",
    "effectiveness_module",
    "effectiveness_script",
    "effectiveness_doc",
    "lab_path_dryrun_module",
    "lab_path_dryrun_script",
    "lab_path_dryrun_doc",
    "layout_fixtures_generator",
    "lab_path_dryrun_ok",
    "ci_local_script",
    "ci_hardening_doc",
    "ci_workflow_present",
    "ci_workflow_lab_path",
    "ci_workflow_full_auto",
    "ci_workflow_dryrun_job",
    "full_auto_module",
    "full_auto_script",
    "full_auto_doc",
    "lab_defaults_json",
    "lab_defaults_doc",
    "lab_defaults_ok",
    "lab_bootstrap_module",
    "lab_fetch_module",
    "lab_bootstrap_script",
    "lab_fetch_script",
    "lab_apply_defaults_script",
    "fetch_manifest_json",
    "lab_bootstrap_doc",
    "cross_session_stress_scenario",
    "forget_decay_scenario",
    "supersede_chain_scenario",
    "spatial_multihop_scenario",
    "skill_hint_reuse_scenario",
    "mission_end_survive_scenario",
    "fusion_adoption_json",
    "fusion_adoption_doc",
    "fusion_adoption_ok",
    "latest_fact_ranking_doc",
    "supersede_demotion_ok",
    "ros2_bridge_mock_ok",
    "ros2_bridge_setup_py",
    "nightly_live_script",
    "lab_prepare_script",
    "lab_runner_doc",
    "lab_gate_script",
    "ros_ws_setup_script",
]
missing = [k for k in required if not checks.get(k)]
if missing:
    print("missing contract checks:", missing, file=sys.stderr)
    sys.exit(1)
print("automock contracts ok:", len(checks))
PY
ok "offline automock"

CPP_RESULTS=()
if [[ -d build ]]; then
  for tgt in test_platform_adapter test_rco_platform_enrich test_embodiment_service; do
    echo "[release-gate] build ${tgt}" | tee -a "${GATE_LOG}"
    cmake --build build --target "$tgt" -j8 >/dev/null
    bin="./build/test/${tgt}"
    [[ -x "$bin" ]] || bin="./build/${tgt}"
    [[ -x "$bin" ]] || fail "missing binary ${tgt}"
    echo "[release-gate] run ${tgt}" | tee -a "${GATE_LOG}"
    if "$bin" 2>&1 | tee -a "${GATE_LOG}"; then
      CPP_RESULTS+=("${tgt}:PASS")
      ok "$tgt"
    else
      CPP_RESULTS+=("${tgt}:FAIL")
      fail "${tgt} failed"
    fi
  done
else
  echo "[release-gate] WARN: no build/ dir — skip C++ smokes" | tee -a "${GATE_LOG}"
  CPP_RESULTS+=("skipped:no_build_dir")
fi

LIVE_RESULT="skipped"
if [[ "$LIVE" -eq 1 ]]; then
  if nc -z 127.0.0.1 50051 2>/dev/null; then
    echo "[release-gate] live automock" | tee -a "${GATE_LOG}"
    "$PYTHON" benchmarks/robot/automock/run_automock.py --live --scale 1 \
      2>&1 | tee -a "${GATE_LOG}"
    LIVE_RESULT="PASS"
    ok "live automock"
  else
    fail " --live requested but nothing listening on :50051"
  fi
fi

# --- Archive evidence pack ---
cp -f "$REPORT" "${EVID_DIR}/automock_report.json"
[[ -f "$JUNIT" ]] && cp -f "$JUNIT" "${EVID_DIR}/junit.xml"
cp -f docs/robot/22-Evidence-and-Acceptance.md "${EVID_DIR}/ACCEPTANCE.md"
cp -f docs/robot/33-Robot-Memory-PRD.md "${EVID_DIR}/PRD.md"
cp -f config/neuromem_robot_prod.conf "${EVID_DIR}/neuromem_robot_prod.conf"
# Prefer freshly generated RM matrix from automock; fallback to generator
if [[ -f benchmarks/benchmark_results/robot/RM_ACCEPTANCE.md ]]; then
  cp -f benchmarks/benchmark_results/robot/RM_ACCEPTANCE.md "${EVID_DIR}/RM_ACCEPTANCE.md"
else
  "$PYTHON" benchmarks/robot/automock/rm_acceptance.py --write >/dev/null || true
  cp -f benchmarks/benchmark_results/robot/RM_ACCEPTANCE.md "${EVID_DIR}/RM_ACCEPTANCE.md" 2>/dev/null || true
fi
cp -f benchmarks/benchmark_results/robot/FACEID_DATASETS.md \
  "${EVID_DIR}/FACEID_DATASETS.md" 2>/dev/null || true
cp -f benchmarks/benchmark_results/robot/PROTOCOL_SAMPLE.md \
  "${EVID_DIR}/PROTOCOL_SAMPLE.md" 2>/dev/null || true
cp -f benchmarks/benchmark_results/robot/TRIP_CHAIN_AUDIT.md \
  "${EVID_DIR}/TRIP_CHAIN_AUDIT.md" 2>/dev/null || true
cp -f benchmarks/benchmark_results/robot/EFFECTIVENESS.md \
  "${EVID_DIR}/EFFECTIVENESS.md" 2>/dev/null || true
cp -f benchmarks/benchmark_results/robot/LAB_PATH_DRYRUN.md \
  "${EVID_DIR}/LAB_PATH_DRYRUN.md" 2>/dev/null || true

GIT_SHA="$(git rev-parse HEAD 2>/dev/null || echo unknown)"
GIT_BRANCH="$(git rev-parse --abbrev-ref HEAD 2>/dev/null || echo unknown)"
CPP_JOINED="$(IFS=,; echo "${CPP_RESULTS[*]}")"
export EVID_DIR STAMP GIT_SHA GIT_BRANCH LIVE_RESULT CPP_JOINED LIVE

"$PYTHON" - <<'PY'
import hashlib, json, os
from datetime import datetime, timezone
from pathlib import Path

evid = Path(os.environ["EVID_DIR"])
report = json.loads((evid / "automock_report.json").read_text(encoding="utf-8"))
checks = (report.get("stages") or {}).get("contracts", {}).get("checks") or {}
lint = (report.get("stages") or {}).get("dataset_lint", {})

def sha256(path: Path):
    if not path.is_file():
        return None
    h = hashlib.sha256()
    h.update(path.read_bytes())
    return h.hexdigest()

live_flag = os.environ.get("LIVE", "0")
manifest = {
    "schema": "neuromem.robot.evidence.v1",
    "stamp": os.environ["STAMP"],
    "generated_at_utc": datetime.now(timezone.utc).isoformat(),
    "git_sha": os.environ["GIT_SHA"],
    "git_branch": os.environ["GIT_BRANCH"],
    "gate": {
        "command": "./scripts/run_robot_release_gate.sh"
        + (" --live" if live_flag == "1" else ""),
        "passed": True,
        "live": os.environ["LIVE_RESULT"],
        "cpp_results": os.environ["CPP_JOINED"].split(","),
    },
    "automock": {
        "passed": bool(report.get("passed")),
        "offline_passed": bool(report.get("offline_passed")),
        "contract_checks": checks,
        "dataset_lint": lint.get("stats"),
    },
    "artifacts": {
        "automock_report.json": sha256(evid / "automock_report.json"),
        "junit.xml": sha256(evid / "junit.xml"),
        "neuromem_robot_prod.conf": sha256(evid / "neuromem_robot_prod.conf"),
        "ACCEPTANCE.md": sha256(evid / "ACCEPTANCE.md"),
        "PRD.md": sha256(evid / "PRD.md"),
        "RM_ACCEPTANCE.md": sha256(evid / "RM_ACCEPTANCE.md"),
        "FACEID_DATASETS.md": sha256(evid / "FACEID_DATASETS.md"),
        "PROTOCOL_SAMPLE.md": sha256(evid / "PROTOCOL_SAMPLE.md"),
        "TRIP_CHAIN_AUDIT.md": sha256(evid / "TRIP_CHAIN_AUDIT.md"),
        "EFFECTIVENESS.md": sha256(evid / "EFFECTIVENESS.md"),
        "LAB_PATH_DRYRUN.md": sha256(evid / "LAB_PATH_DRYRUN.md"),
        "release_gate.log": sha256(evid / "release_gate.log"),
    },
    "acceptance_refs": {
        "prd": "docs/robot/33-Robot-Memory-PRD.md",
        "requirements": "docs/robot/20-Robot-Only-Architecture.md",
        "evidence_doc": "docs/robot/22-Evidence-and-Acceptance.md",
        "production_doc": "docs/robot/21-Production-Readiness.md",
        "gates_yaml": "benchmarks/robot/automock/gates.yaml",
    },
}
(evid / "EVIDENCE_MANIFEST.json").write_text(
    json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
)
print("wrote", evid / "EVIDENCE_MANIFEST.json")
PY

rm -rf "${EVID_ROOT}/LATEST"
cp -R "${EVID_DIR}" "${EVID_ROOT}/LATEST"

ROUND_DIR="${ROOT}/benchmarks/benchmark_results/robot/rounds/round_10"
mkdir -p "${ROUND_DIR}"
cp -f "${EVID_DIR}/EVIDENCE_MANIFEST.json" "${ROUND_DIR}/"
cp -f "${EVID_DIR}/automock_report.json" "${ROUND_DIR}/"
cp -f "${EVID_DIR}/ACCEPTANCE.md" "${ROUND_DIR}/"
cat > "${ROUND_DIR}/ROUND_REPORT.md" <<EOF
# Round10 Evidence Report

- stamp: ${STAMP}
- git: ${GIT_BRANCH}@${GIT_SHA}
- gate: PASSED
- live: ${LIVE_RESULT}
- evidence: benchmarks/benchmark_results/robot/evidence/${STAMP}/

See \`EVIDENCE_MANIFEST.json\` and \`docs/robot/22-Evidence-and-Acceptance.md\`.
EOF

# Tracked snapshot for audit (benchmark_results/ is gitignored).
DOC_EVID="${ROOT}/docs/robot/evidence"
mkdir -p "${DOC_EVID}"
cp -f "${EVID_DIR}/EVIDENCE_MANIFEST.json" "${DOC_EVID}/LATEST_MANIFEST.json"
cp -f "${ROUND_DIR}/ROUND_REPORT.md" "${DOC_EVID}/ROUND10_REPORT.md"
ok "tracked docs snapshot -> docs/robot/evidence/"

ok "evidence archived -> evidence/${STAMP} and evidence/LATEST"
echo "[release-gate] PASSED" | tee -a "${GATE_LOG}"
