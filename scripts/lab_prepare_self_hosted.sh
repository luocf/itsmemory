#!/usr/bin/env bash
# Prepare a lab machine for self-hosted nightly LIVE (GitHub Actions runner).
# Does NOT install the Actions runner binary (follow GitHub UI instructions).
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

PYTHON="${ROOT}/benchmarks/.venv/bin/python"
echo "[lab] repo=${ROOT}"

# 1) Python venv for benchmarks
if [[ ! -x "${PYTHON}" ]]; then
  echo "[lab] creating benchmarks/.venv"
  python3 -m venv benchmarks/.venv
  PYTHON="${ROOT}/benchmarks/.venv/bin/python"
  "${PYTHON}" -m pip install -U pip
  "${PYTHON}" -m pip install -r benchmarks/requirements.txt
fi

# 2) Server binary check
if [[ -x build/neuromem_server ]]; then
  echo "[lab] OK neuromem_server present"
else
  echo "[lab] WARN: build/neuromem_server missing — build before nightly-live"
  echo "       cmake -B build && cmake --build build --target neuromem_server -j"
fi

# 3) Smoke: offline precommit + ROS mock
echo "[lab] precommit smoke"
./scripts/run_robot_precommit_gate.sh
echo "[lab] ros bridge mock"
./scripts/run_robot_ros_bridge_mock.sh

# 4) Apply lab defaults + itsme backend smoke (native_ctypes default; example CI fallback)
# shellcheck disable=SC1091
source "${ROOT}/scripts/lab_apply_defaults.sh"
echo "[lab] itsme backend smoke (${NEUROMEM_ITSME_BACKEND})"
(
  cd "${ROOT}/benchmarks/robot"
  "${PYTHON}" -c "
from itsme_adapter import load_itsme_backend, recognize_persons, persona_to_rco_user_patch
b = load_itsme_backend()
cards = recognize_persons(scene_hint='小丽', backend=b)
print(persona_to_rco_user_patch(cards[0]))
assert cards and cards[0].face_id
print('itsme backend OK', type(b).__name__)
"
) || {
  echo "[lab] native backend unavailable — CI fallback example_vendor_sdk"
  NEUROMEM_ITSME_BACKEND="module:itsme_plugins.example_vendor_sdk:create_backend" \
    "${PYTHON}" -c "
from itsme_adapter import load_itsme_backend, recognize_persons, persona_to_rco_user_patch
b = load_itsme_backend()
cards = recognize_persons(scene_hint='小丽', backend=b)
assert cards[0].face_id == 'face_spouse_01'
print('itsme example_vendor_sdk OK')
"
}

# 5) Colcon package layout check (no ROS required)
[[ -f integrations/ros2/neuromem_robot_bridge/setup.py ]] || { echo "missing setup.py"; exit 1; }
[[ -f integrations/ros2/neuromem_robot_bridge/resource/neuromem_robot_bridge ]] || { echo "missing ament resource"; exit 1; }
echo "[lab] OK colcon package layout"

# 6) FaceID synthetic pipeline + open-dataset checklist
echo "[lab] faceid synthetic pipeline"
./scripts/run_robot_faceid_pipeline.sh
echo "[lab] faceid fetch/stand-in + bootstrap report"
./scripts/run_robot_lab_bootstrap.sh --skip-full-auto || true
echo "[lab] open dataset fetch: ./scripts/lab_fetch_faceid_datasets.sh --accept-license"
echo "[lab] lab env probe"
./scripts/run_robot_lab_env_probe.sh || true

cat <<EOF

[lab] Automated follow-ups: ./scripts/run_robot_lab_bootstrap.sh --accept-license
[lab] Still manual:
  1. GitHub → Actions → Runners → New self-hosted (labels: self-hosted, neuromem)
  2. Repo variable: ROBOT_NIGHTLY_LIVE=1
  3. Licensed DigiFace/OULU/RFW dumps under FACEID_DATASETS_ROOT (LFW via --accept-license)
  4. ROS2+colcon on robot PC → ./scripts/setup_neuromem_ros_ws.sh
  5. DROP trip_chain_id: deferred (lab_defaults.json)

Docs: docs/robot/46-Lab-Bootstrap.md · docs/robot/30-Lab-Self-Hosted-Runner.md
EOF
