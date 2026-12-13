#!/usr/bin/env bash
# Lab readiness gate — software path to OPC production cadence (no GitHub UI required).
# Archives LAB_READY.md under benchmarks/benchmark_results/robot/lab_gate/LATEST/
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

PYTHON="${ROOT}/benchmarks/.venv/bin/python"
[[ -x "$PYTHON" ]] || PYTHON="${PYTHON3:-python3}"

STAMP="$(date -u +%Y%m%dT%H%M%SZ)"
OUT_ROOT="${ROOT}/benchmarks/benchmark_results/robot/lab_gate"
OUT_DIR="${OUT_ROOT}/${STAMP}"
mkdir -p "${OUT_DIR}"
LOG="${OUT_DIR}/lab_gate.log"
READY="${OUT_DIR}/LAB_READY.md"

echo "[lab-gate] stamp=${STAMP}" | tee "${LOG}"

fail() { echo "[lab-gate] FAIL: $*" | tee -a "${LOG}" >&2; exit 1; }
ok() { echo "[lab-gate] OK: $*" | tee -a "${LOG}"; }

# 1) Precommit (offline + C++ smoke)
./scripts/run_robot_precommit_gate.sh 2>&1 | tee -a "${LOG}"
ok "precommit"

# 2) OPC offline autopilot
./scripts/run_robot_opc_autopilot.sh offline --max-attempts=2 2>&1 | tee -a "${LOG}"
ok "opc offline"

# 3) ROS bridge mock
./scripts/run_robot_ros_bridge_mock.sh 2>&1 | tee -a "${LOG}"
ok "ros bridge mock"

# 4) itsme vendor plugin
(
  cd "${ROOT}/benchmarks/robot"
  NEUROMEM_ITSME_BACKEND="module:itsme_plugins.example_vendor_sdk:create_backend" \
    "${PYTHON}" -c "
from itsme_adapter import load_itsme_backend, recognize_persons, persona_to_rco_user_patch, assert_no_embeddings
b = load_itsme_backend()
cards = recognize_persons(scene_hint='小丽', backend=b)
patch = persona_to_rco_user_patch(cards[0])
assert_no_embeddings(patch)
assert cards[0].face_id == 'face_spouse_01'
print('vendor', patch)
"
) 2>&1 | tee -a "${LOG}"
ok "itsme vendor plugin"

# 4b) itsme native ctypes ABI + strip biometrics (dylib optional)
(
  cd "${ROOT}/benchmarks/robot"
  "${PYTHON}" -c "
from itsme_plugins.native_ctypes import abi_self_check, persona_card_from_native, ItsMePersonaCard, resolve_itsme_lib
abi = abi_self_check()
assert abi['ok'], abi
c = ItsMePersonaCard()
c.user_id = b'face_lab_01'
c.display_name = b'lab'
c.confidence = 0.88
c.reid_valid = 1
c.reid[0] = 1.0
m = persona_card_from_native(c)
assert m and m.face_id == 'face_lab_01'
assert 'reid' not in str(m.extras).lower()
try:
    lib = resolve_itsme_lib()
    print('native_lib', lib)
except FileNotFoundError:
    print('native_lib missing (run ./scripts/build_itsme_native_dylib.sh)')
print('native_abi_ok', abi)
"
) 2>&1 | tee -a "${LOG}"
ok "itsme native ctypes"

# 4c) open datasets catalog + faceid harness (external root optional)
./scripts/run_robot_faceid_dataset_probe.sh 2>&1 | tee -a "${LOG}"
ok "faceid open datasets probe"

# 4d) synthetic FaceID pipeline → opaque RCO
./scripts/run_robot_faceid_pipeline.sh 2>&1 | tee -a "${LOG}"
ok "faceid synthetic pipeline"

# 4e) lab path dry-run (layout fixtures → inventory/protocol; no real downloads)
./scripts/run_robot_lab_path_dryrun.sh 2>&1 | tee -a "${LOG}"
ok "lab path dry-run"

# 5) Package layout / docs
[[ -f integrations/ros2/neuromem_robot_bridge/setup.py ]] || fail "ros setup.py"
[[ -f integrations/ros2/neuromem_robot_bridge/resource/neuromem_robot_bridge ]] || fail "ament resource"
[[ -f docs/robot/30-Lab-Self-Hosted-Runner.md ]] || fail "lab doc"
[[ -x scripts/lab_prepare_self_hosted.sh ]] || fail "lab prepare script"
[[ -x scripts/run_robot_nightly_live.sh ]] || fail "nightly live script"
ok "lab assets"

# 6) Optional live if server up (do not fail software gate solely on flaky leftover servers;
#    require live via run_robot_nightly_live.sh / release --live instead)
LIVE="skipped"
if [[ "${LAB_GATE_LIVE:-0}" == "1" ]] && command -v lsof >/dev/null 2>&1 \
  && lsof -nP -iTCP:50051 -sTCP:LISTEN >/dev/null 2>&1; then
  "${PYTHON}" benchmarks/robot/automock/run_automock.py --live --scale 1 2>&1 | tee -a "${LOG}"
  LIVE="ran"
  ok "live automock (LAB_GATE_LIVE=1)"
else
  echo "[lab-gate] live skipped (set LAB_GATE_LIVE=1 to enable) — software gate uses offline" | tee -a "${LOG}"
  # Refresh authoritative offline report so leftover live failures don't poison gate
  "${PYTHON}" benchmarks/robot/automock/run_automock.py --offline-only --scale 1 2>&1 | tee -a "${LOG}"
fi

cp -f benchmarks/benchmark_results/robot/automock_report.json "${OUT_DIR}/" 2>/dev/null || true
cp -f benchmarks/benchmark_results/robot/opc_autopilot/LATEST_SUMMARY.md "${OUT_DIR}/opc_SUMMARY.md" 2>/dev/null || true

GIT_SHA="$(git rev-parse HEAD 2>/dev/null || echo unknown)"
REPORT="${ROOT}/benchmarks/benchmark_results/robot/automock_report.json"
OUT_DIR="${OUT_DIR}" READY="${READY}" GIT_SHA="${GIT_SHA}" LIVE="${LIVE}" STAMP="${STAMP}" REPORT="${REPORT}" \
"${PYTHON}" - <<'PY'
import json, os
from pathlib import Path
report = Path(os.environ["REPORT"])
d = json.loads(report.read_text(encoding="utf-8")) if report.is_file() else {}
checks = (d.get("stages") or {}).get("contracts", {}).get("checks") or {}
required = [
    "eval_platform_server",
    "itsme_vendor_plugin_ok",
    "itsme_native_abi_ok",
    "itsme_native_strip_biometrics",
    "itsme_native_plugin_module",
    "open_datasets_catalog_ok",
    "faceid_dataset_harness_ok",
    "faceid_pipeline_ok",
    "lab_path_dryrun_ok",
    "lab_path_external_open_set",
    "ros2_bridge_mock_ok",
    "ros2_bridge_setup_py",
    "lab_prepare_script",
    "lab_runner_doc",
    "nightly_live_script",
]
missing = [k for k in required if not checks.get(k)]
lines = [
    f"# LAB_READY ({os.environ['STAMP']})",
    "",
    f"- **git_sha:** `{os.environ['GIT_SHA']}`",
    f"- **automock_passed:** `{d.get('passed')}`",
    f"- **live:** `{os.environ['LIVE']}`",
    f"- **contract_missing:** `{missing}`",
    "",
    "## Software lab gate",
    "- precommit OK",
    "- OPC offline OK",
    "- ROS bridge mock OK",
    "- itsme vendor plugin OK",
    "- itsme native ctypes ABI / strip OK",
    "- open FaceID datasets catalog + harness OK",
    "- lab path dry-run (layout fixtures) OK",
    "",
    "## Human / lab still required",
    "1. Register GitHub self-hosted runner (labels: self-hosted, neuromem)",
    "2. Set repo variable ROBOT_NIGHTLY_LIVE=1",
    "3. Ensure build/neuromem_server (or :50051) on runner host",
    "4. Run ./scripts/run_robot_nightly_live.sh",
    "5. Optional: ./scripts/setup_neuromem_ros_ws.sh && colcon build",
    "",
    "See docs/robot/30-Lab-Self-Hosted-Runner.md",
    "",
]
Path(os.environ["READY"]).write_text("\n".join(lines), encoding="utf-8")
print(Path(os.environ["READY"]).read_text(encoding="utf-8"))
if missing:
    raise SystemExit("missing contracts: " + ",".join(missing))
if not d.get("passed"):
    raise SystemExit("automock not passed")
PY

LATEST="${OUT_ROOT}/LATEST"
rm -rf "${LATEST}"
mkdir -p "${LATEST}"
cp -f "${OUT_DIR}/"* "${LATEST}/" 2>/dev/null || true
echo "[lab-gate] archived ${OUT_DIR}" | tee -a "${LOG}"
echo "[lab-gate] LATEST → ${LATEST}" | tee -a "${LOG}"
ok "LAB_READY"
