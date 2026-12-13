#!/usr/bin/env bash
# Restart local neuromem_server (robot adapter) on :50051 with a clean or kept data_dir.
# Usage:
#   ./scripts/run_robot_restart_server.sh           # keep default robot_runtime
#   ./scripts/run_robot_restart_server.sh --fresh   # wipe ./data/robot_runtime_mac_live
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

FRESH=0
for arg in "$@"; do
  case "$arg" in
    --fresh) FRESH=1 ;;
    -h|--help) echo "Usage: $0 [--fresh]"; exit 0 ;;
  esac
done

[[ -x ./build/neuromem_server ]] || {
  echo "[restart-server] FAIL: missing ./build/neuromem_server — cmake --build build --target neuromem_server -j" >&2
  exit 1
}

pids="$(lsof -t -nP -iTCP:50051 -sTCP:LISTEN 2>/dev/null || true)"
if [[ -n "${pids}" ]]; then
  echo "[restart-server] stop :50051 pids=${pids}"
  # shellcheck disable=SC2086
  kill ${pids} 2>/dev/null || true
  sleep 1
  # shellcheck disable=SC2086
  kill -9 ${pids} 2>/dev/null || true
  sleep 0.5
fi

DATA_DIR="./data/robot_runtime"
CONF="${ROOT}/config/neuromem_robot.conf"
if [[ "${FRESH}" == "1" ]]; then
  DATA_DIR="./data/robot_runtime_mac_live"
  rm -rf "${ROOT}/data/robot_runtime_mac_live"
  mkdir -p "${ROOT}/data/robot_runtime_mac_live"
  CONF="/tmp/neuromem_robot_mac_live.conf"
  sed "s|data_dir = .*|data_dir = ${DATA_DIR}|" \
    "${ROOT}/config/neuromem_robot.conf" > "${CONF}"
fi

mkdir -p "${ROOT}/benchmarks/benchmark_results/robot/server"
LOG="${ROOT}/benchmarks/benchmark_results/robot/server/neuromem_server.log"
nohup ./build/neuromem_server --config "${CONF}" --adapter robot >>"${LOG}" 2>&1 &
echo $! > "${ROOT}/benchmarks/benchmark_results/robot/server/neuromem_server.pid"
echo "[restart-server] pid=$(cat "${ROOT}/benchmarks/benchmark_results/robot/server/neuromem_server.pid") conf=${CONF}"

for _ in $(seq 1 40); do
  if lsof -nP -iTCP:50051 -sTCP:LISTEN >/dev/null 2>&1; then
    echo "[restart-server] OK listening on :50051"
    exit 0
  fi
  sleep 0.25
done
echo "[restart-server] FAIL: server did not bind :50051 — see ${LOG}" >&2
tail -40 "${LOG}" >&2 || true
exit 1
