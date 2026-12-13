#!/usr/bin/env bash
# Self-hosted nightly LIVE gate — requires neuromem_server binary or :50051.
# Use on lab machines / self-hosted runners; GitHub-hosted skips live.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

PYTHON="${ROOT}/benchmarks/.venv/bin/python"
if [[ ! -x "$PYTHON" ]]; then
  PYTHON="${PYTHON3:-python3}"
fi

REQUIRE_LIVE="${REQUIRE_LIVE:-1}"
DRY_RUN="${DRY_RUN:-0}"
STAMP="$(date -u +%Y%m%dT%H%M%SZ)"
OUT_DIR="${ROOT}/benchmarks/benchmark_results/robot/nightly_live/${STAMP}"
mkdir -p "${OUT_DIR}"
LOG="${OUT_DIR}/nightly_live.log"

echo "[nightly-live] stamp=${STAMP}" | tee "${LOG}"

if [[ "${DRY_RUN}" == "1" ]]; then
  echo "[nightly-live] DRY_RUN=1 — prerequisite check only (no live E2E)" | tee -a "${LOG}"
  miss=0
  [[ -f "${ROOT}/scripts/run_robot_opc_autopilot.sh" ]] || { echo "missing opc"; miss=1; }
  [[ -f "${ROOT}/scripts/run_robot_ros_bridge_mock.sh" ]] || { echo "missing ros mock"; miss=1; }
  [[ -x "${ROOT}/build/neuromem_server" ]] && echo "[nightly-live] neuromem_server: present" | tee -a "${LOG}" \
    || echo "[nightly-live] neuromem_server: absent (lab must build)" | tee -a "${LOG}"
  if command -v lsof >/dev/null 2>&1 && lsof -nP -iTCP:50051 -sTCP:LISTEN >/dev/null 2>&1; then
    echo "[nightly-live] :50051: listening" | tee -a "${LOG}"
  else
    echo "[nightly-live] :50051: not listening (OK for dry-run)" | tee -a "${LOG}"
  fi
  cat > "${OUT_DIR}/NIGHTLY_LIVE_SUMMARY.md" <<EOF
# Nightly LIVE Summary (DRY_RUN)

- **dry_run:** \`true\`
- **passed:** \`true\`
- **note:** Prerequisites checked; full live requires ROBOT_NIGHTLY_LIVE host.

EOF
  LATEST="${ROOT}/benchmarks/benchmark_results/robot/nightly_live/LATEST"
  rm -rf "${LATEST}"
  mkdir -p "${LATEST}"
  cp -f "${OUT_DIR}/"* "${LATEST}/" 2>/dev/null || true
  echo "[nightly-live] DRY_RUN archived ${OUT_DIR}" | tee -a "${LOG}"
  exit "${miss}"
fi

# Always start from OPC offline hygiene
bash "${ROOT}/scripts/run_robot_opc_autopilot.sh" offline --max-attempts=2 \
  2>&1 | tee -a "${LOG}" || true

STARTED=0
SPID=""
cleanup() {
  if [[ "${STARTED}" == "1" && -n "${SPID}" ]]; then
    kill "${SPID}" 2>/dev/null || true
    wait "${SPID}" 2>/dev/null || true
  fi
}
trap cleanup EXIT

if command -v lsof >/dev/null 2>&1 && lsof -nP -iTCP:50051 -sTCP:LISTEN >/dev/null 2>&1; then
  echo "[nightly-live] using existing :50051" | tee -a "${LOG}"
elif [[ -x "${ROOT}/build/neuromem_server" ]]; then
  echo "[nightly-live] spawning neuromem_server" | tee -a "${LOG}"
  rm -rf "${ROOT}/data/robot_runtime_nightly_live"
  mkdir -p "${ROOT}/data/robot_runtime_nightly_live"
  CONF="${OUT_DIR}/neuromem_robot_nightly_live.conf"
  sed 's|data_dir = .*|data_dir = ./data/robot_runtime_nightly_live|' \
    "${ROOT}/config/neuromem_robot.conf" > "${CONF}"
  "${ROOT}/build/neuromem_server" --config "${CONF}" --adapter robot \
    >> "${OUT_DIR}/server.log" 2>&1 &
  SPID=$!
  STARTED=1
  for _ in $(seq 1 50); do
    if lsof -nP -iTCP:50051 -sTCP:LISTEN >/dev/null 2>&1; then
      break
    fi
    sleep 0.2
  done
  if ! lsof -nP -iTCP:50051 -sTCP:LISTEN >/dev/null 2>&1; then
    echo "[nightly-live] server failed to bind" | tee -a "${LOG}"
    tail -80 "${OUT_DIR}/server.log" | tee -a "${LOG}" || true
    exit 1
  fi
else
  msg="no listener on :50051 and no build/neuromem_server"
  echo "[nightly-live] FAIL: ${msg}" | tee -a "${LOG}"
  if [[ "${REQUIRE_LIVE}" == "1" ]]; then
    exit 1
  fi
  echo "[nightly-live] REQUIRE_LIVE=0 — falling back to offline-only nightly"
  exec bash "${ROOT}/scripts/run_robot_nightly.sh"
fi

echo "[nightly-live] automock --live" | tee -a "${LOG}"
"${PYTHON}" benchmarks/robot/automock/run_automock.py --live --scale 1 \
  2>&1 | tee -a "${LOG}"

echo "[nightly-live] OPC all (retest)" | tee -a "${LOG}"
bash "${ROOT}/scripts/run_robot_opc_autopilot.sh" all --max-attempts=2 \
  2>&1 | tee -a "${LOG}" || true

echo "[nightly-live] ROS bridge mock (mapping smoke)" | tee -a "${LOG}"
bash "${ROOT}/scripts/run_robot_ros_bridge_mock.sh" 2>&1 | tee -a "${LOG}"

cp -f benchmarks/benchmark_results/robot/automock_report.json "${OUT_DIR}/" 2>/dev/null || true
cp -f benchmarks/benchmark_results/robot/opc_autopilot/LATEST.json "${OUT_DIR}/opc_LATEST.json" 2>/dev/null || true
cp -f benchmarks/benchmark_results/robot/opc_autopilot/LATEST_SUMMARY.md "${OUT_DIR}/opc_LATEST_SUMMARY.md" 2>/dev/null || true

OUT_DIR="${OUT_DIR}" python3 - <<'PY' | tee -a "${LOG}"
import json, os
from pathlib import Path
p = Path("benchmarks/benchmark_results/robot/automock_report.json")
d = json.loads(p.read_text(encoding="utf-8")) if p.is_file() else {}
live = (d.get("stages") or {}).get("live") or {}
ok = bool(d.get("passed")) and not live.get("skipped", True) and bool(live.get("passed"))
summary = Path(os.environ["OUT_DIR"]) / "NIGHTLY_LIVE_SUMMARY.md"
lines = [
    f"# Nightly LIVE Summary",
    "",
    f"- **passed:** `{ok}`",
    f"- **live_mean:** `{live.get('mean_score')}`",
    f"- **live_skipped:** `{live.get('skipped')}`",
    f"- **agent_harness:** `{live.get('agent_harness_passed')}`",
    f"- **sim_hil:** `{live.get('sim_hil_passed')}`",
    "",
]
summary.write_text("\n".join(lines), encoding="utf-8")
print(summary.read_text(encoding="utf-8"))
raise SystemExit(0 if ok else 1)
PY

LATEST="${ROOT}/benchmarks/benchmark_results/robot/nightly_live/LATEST"
rm -rf "${LATEST}"
mkdir -p "${LATEST}"
cp -f "${OUT_DIR}/"* "${LATEST}/" 2>/dev/null || true
echo "[nightly-live] archived ${OUT_DIR}" | tee -a "${LOG}"
