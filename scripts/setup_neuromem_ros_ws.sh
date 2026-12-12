#!/usr/bin/env bash
# Create / refresh a colcon workspace that includes neuromem_robot_bridge.
# Safe without ROS: only lays out symlinks and validates package files.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
# Default inside repo so CI/sandbox can run; override for real robot PCs:
#   NEUROMEM_ROS_WS=$HOME/neuromem_ws ./scripts/setup_neuromem_ros_ws.sh
WS="${NEUROMEM_ROS_WS:-$ROOT/.neuromem_ws}"
PKG_SRC="${ROOT}/integrations/ros2/neuromem_robot_bridge"

echo "[ros-ws] workspace=${WS}"
mkdir -p "${WS}/src"
ln -sfn "${PKG_SRC}" "${WS}/src/neuromem_robot_bridge"

# Validate layout
for f in package.xml setup.py setup.cfg resource/neuromem_robot_bridge \
         neuromem_robot_bridge/bridge_node.py launch/bridge.launch.py; do
  [[ -e "${WS}/src/neuromem_robot_bridge/${f}" ]] || {
    echo "[ros-ws] missing ${f}" >&2
    exit 1
  }
done
echo "[ros-ws] package layout OK"

if command -v colcon >/dev/null 2>&1; then
  echo "[ros-ws] colcon found — building neuromem_robot_bridge"
  cd "${WS}"
  colcon build --packages-select neuromem_robot_bridge
  echo "[ros-ws] build done. Next: source ${WS}/install/setup.bash"
  echo "         ros2 run neuromem_robot_bridge bridge_node -- --mock"
else
  echo "[ros-ws] colcon not installed — layout only (OK for CI/laptop)"
  echo "         Install ROS 2 + colcon on the robot PC, then re-run this script."
fi

echo "[ros-ws] linked ${PKG_SRC} → ${WS}/src/neuromem_robot_bridge"
