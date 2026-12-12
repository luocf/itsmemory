#!/usr/bin/env bash
# CI / laptop: ROS bridge mock loop (no rclpy / no server required)
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
PYTHON="${ROOT}/benchmarks/.venv/bin/python"
[[ -x "$PYTHON" ]] || PYTHON="${PYTHON3:-python3}"
exec "$PYTHON" integrations/ros2/neuromem_robot_bridge/neuromem_bridge_node.py --mock --ticks 6
