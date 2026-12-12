#!/usr/bin/env bash
# Simulated robot HIL: offline mission lint + optional live middleware loop.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

PYTHON="${ROOT}/benchmarks/.venv/bin/python"
if [[ ! -x "$PYTHON" ]]; then
  PYTHON="${PYTHON3:-python3}"
fi

START_SERVER=1
ENDPOINT="127.0.0.1:50051"
for arg in "$@"; do
  case "$arg" in
    --no-start-server) START_SERVER=0 ;;
    --endpoint=*) ENDPOINT="${arg#*=}" ;;
    -h|--help)
      echo "Usage: $0 [--no-start-server] [--endpoint=host:port]"
      exit 0
      ;;
  esac
done

echo "[sim-hil] offline mission validation"
"$PYTHON" benchmarks/robot/automock/sim_hil.py | tee /tmp/sim_hil_offline.json
"$PYTHON" - <<'PY'
import json, sys
from pathlib import Path
# sim_hil prints JSON to stdout; also re-run API
sys.path.insert(0, "benchmarks/robot/automock")
from sim_hil import run_offline_suite
r = run_offline_suite()
print("[sim-hil] offline_passed=", r.get("passed"), "missions=", r.get("mission_count"))
sys.exit(0 if r.get("passed") else 1)
PY

HOST="${ENDPOINT%%:*}"
PORT="${ENDPOINT##*:}"
SERVER_PID=""
cleanup() {
  if [[ -n "${SERVER_PID}" ]] && kill -0 "${SERVER_PID}" 2>/dev/null; then
    kill "${SERVER_PID}" 2>/dev/null || true
    wait "${SERVER_PID}" 2>/dev/null || true
  fi
}
trap cleanup EXIT

if ! nc -z "${HOST}" "${PORT}" 2>/dev/null; then
  if [[ "${START_SERVER}" -eq 1 && -x ./build/neuromem_server ]]; then
    echo "[sim-hil] starting local neuromem_server on ${ENDPOINT}"
    DATA_DIR="${ROOT}/data/robot_runtime_sim_hil"
    rm -rf "${DATA_DIR}"
    mkdir -p "${DATA_DIR}"
    CONF=/tmp/neuromem_robot_sim_hil.conf
    sed "s|data_dir = ./data/robot_runtime|data_dir = ${DATA_DIR}|" \
      config/neuromem_robot.conf > "${CONF}"
    ./build/neuromem_server --config "${CONF}" --adapter robot \
      > /tmp/neuromem_sim_hil.log 2>&1 &
    SERVER_PID=$!
    for _ in $(seq 1 40); do
      if nc -z "${HOST}" "${PORT}" 2>/dev/null; then
        break
      fi
      sleep 0.25
    done
  fi
fi

if ! nc -z "${HOST}" "${PORT}" 2>/dev/null; then
  echo "[sim-hil] no server on ${ENDPOINT} — live skipped (offline already passed)"
  exit 0
fi

echo "[sim-hil] live missions against ${ENDPOINT}"
"$PYTHON" benchmarks/robot/automock/run_sim_hil_live.py --endpoint "${ENDPOINT}"
echo "[sim-hil] passed"
