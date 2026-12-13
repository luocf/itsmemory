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

# 4) Optional itsme vendor plugin smoke
echo "[lab] itsme vendor plugin"
(
  cd "${ROOT}/benchmarks/robot"
  NEUROMEM_ITSME_BACKEND="module:itsme_plugins.example_vendor_sdk:create_backend" \
    "${PYTHON}" -c "
from itsme_adapter import load_itsme_backend, recognize_persons, persona_to_rco_user_patch
b = load_itsme_backend()
cards = recognize_persons(scene_hint='小丽', backend=b)
print(persona_to_rco_user_patch(cards[0]))
assert cards[0].face_id == 'face_spouse_01'
print('itsme vendor plugin OK')
"
)

# 5) Colcon package layout check (no ROS required)
[[ -f integrations/ros2/neuromem_robot_bridge/setup.py ]] || { echo "missing setup.py"; exit 1; }
[[ -f integrations/ros2/neuromem_robot_bridge/resource/neuromem_robot_bridge ]] || { echo "missing ament resource"; exit 1; }
echo "[lab] OK colcon package layout"

# 6) FaceID synthetic pipeline + open-dataset checklist
echo "[lab] faceid synthetic pipeline"
./scripts/run_robot_faceid_pipeline.sh
echo "[lab] open dataset fetch checklist: scripts/lab_fetch_faceid_datasets.md"
echo "[lab] lab env probe"
./scripts/run_robot_lab_env_probe.sh || true

cat <<EOF

[lab] Next steps (manual):
  1. GitHub repo → Settings → Actions → Runners → New self-hosted runner
  2. Labels: self-hosted, neuromem
  3. Repo variable: ROBOT_NIGHTLY_LIVE=1
  4. On the runner host, keep build/neuromem_server available
  5. Test: ./scripts/run_robot_nightly_live.sh
  6. ROS workspace: ./scripts/setup_neuromem_ros_ws.sh
     (optional) NEUROMEM_ROS_WS=\$HOME/neuromem_ws ./scripts/setup_neuromem_ros_ws.sh
  7. FaceID 开源集（勿入库）: scripts/lab_fetch_faceid_datasets.md
     然后 FACEID_DATASET_ROOT=... ./scripts/run_robot_faceid_dataset_probe.sh

Docs: docs/robot/30-Lab-Self-Hosted-Runner.md · docs/robot/31-Open-Datasets-Survey.md
EOF
