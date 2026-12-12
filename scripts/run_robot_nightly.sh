#!/usr/bin/env bash
# Robot MemStone nightly gate: offline automock + optional live gRPC suites.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

PYTHON="${ROOT}/benchmarks/.venv/bin/python"
if [[ ! -x "$PYTHON" ]]; then
  PYTHON="${PYTHON3:-python3}"
fi

STAMP="$(date -u +%Y%m%dT%H%M%SZ)"
OUT_DIR="${ROOT}/benchmarks/benchmark_results/robot/nightly/${STAMP}"
mkdir -p "${OUT_DIR}"
LOG="${OUT_DIR}/nightly.log"

echo "[robot-nightly] stamp=${STAMP}" | tee "${LOG}"

echo "[robot-nightly] offline automock" | tee -a "${LOG}"
"${PYTHON}" benchmarks/robot/automock/run_automock.py --offline-only --scale 1 \
  2>&1 | tee -a "${LOG}"

LIVE_OK=0
if command -v lsof >/dev/null 2>&1 && lsof -nP -iTCP:50051 -sTCP:LISTEN >/dev/null 2>&1; then
  echo "[robot-nightly] live against existing :50051" | tee -a "${LOG}"
  "${PYTHON}" benchmarks/robot/automock/run_automock.py --live --scale 1 \
    2>&1 | tee -a "${LOG}"
  LIVE_OK=1
elif [[ -x "${ROOT}/build/neuromem_server" ]]; then
  echo "[robot-nightly] starting neuromem_server" | tee -a "${LOG}"
  rm -rf "${ROOT}/data/robot_runtime_nightly"
  mkdir -p "${ROOT}/data/robot_runtime_nightly"
  # Override data dir via conf copy
  CONF="${OUT_DIR}/neuromem_robot_nightly.conf"
  sed 's|data_dir = .*|data_dir = ./data/robot_runtime_nightly|' \
    "${ROOT}/config/neuromem_robot.conf" > "${CONF}"
  "${ROOT}/build/neuromem_server" --config "${CONF}" --adapter robot \
    >> "${OUT_DIR}/server.log" 2>&1 &
  SPID=$!
  cleanup() { kill "${SPID}" 2>/dev/null || true; wait "${SPID}" 2>/dev/null || true; }
  trap cleanup EXIT
  for _ in $(seq 1 40); do
    if lsof -nP -iTCP:50051 -sTCP:LISTEN >/dev/null 2>&1; then
      break
    fi
    sleep 0.25
  done
  if ! lsof -nP -iTCP:50051 -sTCP:LISTEN >/dev/null 2>&1; then
    echo "[robot-nightly] server failed to bind :50051" | tee -a "${LOG}"
    tail -50 "${OUT_DIR}/server.log" | tee -a "${LOG}" || true
    exit 1
  fi
  "${PYTHON}" benchmarks/robot/automock/run_automock.py --live --scale 1 \
    2>&1 | tee -a "${LOG}"
  LIVE_OK=1
  cleanup
  trap - EXIT
else
  echo "[robot-nightly] live skipped (no server binary / listener)" | tee -a "${LOG}"
fi

cp -f benchmarks/benchmark_results/robot/automock_report.json \
  "${OUT_DIR}/automock_report.json" 2>/dev/null || true
cp -f benchmarks/benchmark_results/robot/junit.xml \
  "${OUT_DIR}/junit.xml" 2>/dev/null || true

LIVE_OK="${LIVE_OK}" python3 - <<'PY' | tee -a "${LOG}"
import json
import os
from pathlib import Path
p = Path("benchmarks/benchmark_results/robot/automock_report.json")
ok = False
if p.is_file():
    d = json.loads(p.read_text())
    ok = bool(d.get("passed"))
    print("[robot-nightly] automock_passed=", ok,
          "live_attempted=", os.environ.get("LIVE_OK", "0"))
else:
    print("[robot-nightly] missing automock_report.json")
raise SystemExit(0 if ok else 1)
PY

echo "[robot-nightly] archived ${OUT_DIR}" | tee -a "${LOG}"
