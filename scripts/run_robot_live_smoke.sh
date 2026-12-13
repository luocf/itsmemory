#!/usr/bin/env bash
# Local live smoke against :50051 (or spawn neuromem_server).
# Lighter than nightly_live — no OPC-all / self-hosted runner required.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

PYTHON="${ROOT}/benchmarks/.venv/bin/python"
[[ -x "$PYTHON" ]] || PYTHON="${PYTHON3:-python3}"

STAMP="$(date -u +%Y%m%dT%H%M%SZ)"
OUT_ROOT="${ROOT}/benchmarks/benchmark_results/robot/live_smoke"
OUT_DIR="${OUT_ROOT}/${STAMP}"
mkdir -p "${OUT_DIR}"
LOG="${OUT_DIR}/live_smoke.log"
SUMMARY="${OUT_DIR}/LIVE_SMOKE.md"

fail() { echo "[live-smoke] FAIL: $*" | tee -a "${LOG}" >&2; exit 1; }
ok() { echo "[live-smoke] OK: $*" | tee -a "${LOG}"; }

echo "[live-smoke] stamp=${STAMP}" | tee "${LOG}"

# Ensure synthetic FaceID fixture exists for opaque pipeline hygiene
./scripts/run_robot_faceid_pipeline.sh 2>&1 | tee -a "${LOG}" || true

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
  echo "[live-smoke] using existing :50051" | tee -a "${LOG}"
elif [[ -x "${ROOT}/build/neuromem_server" ]]; then
  echo "[live-smoke] spawning neuromem_server" | tee -a "${LOG}"
  rm -rf "${ROOT}/data/robot_runtime_live_smoke"
  mkdir -p "${ROOT}/data/robot_runtime_live_smoke"
  CONF="${OUT_DIR}/neuromem_robot_live_smoke.conf"
  sed 's|data_dir = .*|data_dir = ./data/robot_runtime_live_smoke|' \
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
    tail -80 "${OUT_DIR}/server.log" | tee -a "${LOG}" || true
    fail "server failed to bind :50051"
  fi
else
  fail "no :50051 listener and no build/neuromem_server"
fi

echo "[live-smoke] automock --live" | tee -a "${LOG}"
"${PYTHON}" benchmarks/robot/automock/run_automock.py --live --scale 1 \
  2>&1 | tee -a "${LOG}"

cp -f benchmarks/benchmark_results/robot/automock_report.json "${OUT_DIR}/" 2>/dev/null || true
cp -f benchmarks/benchmark_results/robot/junit.xml "${OUT_DIR}/" 2>/dev/null || true
cp -f benchmarks/benchmark_results/robot/RM_ACCEPTANCE.md "${OUT_DIR}/" 2>/dev/null || true
cp -f benchmarks/benchmark_results/robot/faceid_pipeline_report.json "${OUT_DIR}/" 2>/dev/null || true

GIT_SHA="$(git rev-parse HEAD 2>/dev/null || echo unknown)"
OUT_DIR="${OUT_DIR}" SUMMARY="${SUMMARY}" GIT_SHA="${GIT_SHA}" STAMP="${STAMP}" \
"${PYTHON}" - <<'PY'
import json, os
from pathlib import Path

report = Path("benchmarks/benchmark_results/robot/automock_report.json")
d = json.loads(report.read_text(encoding="utf-8")) if report.is_file() else {}
live = (d.get("stages") or {}).get("live") or {}
ok = bool(d.get("passed")) and not live.get("skipped", True) and bool(live.get("passed"))
lines = [
    f"# LIVE_SMOKE ({os.environ['STAMP']})",
    "",
    f"- **git_sha:** `{os.environ['GIT_SHA']}`",
    f"- **automock_passed:** `{d.get('passed')}`",
    f"- **live_passed:** `{live.get('passed')}`",
    f"- **live_skipped:** `{live.get('skipped')}`",
    f"- **live_mean_score:** `{live.get('mean_score')}`",
    f"- **agent_harness:** `{live.get('agent_harness_passed')}`",
    f"- **sim_hil:** `{live.get('sim_hil_passed')}`",
    "",
    "## Scope",
    "- Local gRPC live (RM-Q12 soft evidence)",
    "- Does **not** replace self-hosted nightly_live (RM-Q11)",
    "",
    "See docs/robot/37-Local-Live-Smoke.md",
    "",
]
status = "SOFTWARE LIVE SMOKE PASS" if ok else "LIVE SMOKE FAIL"
lines.append(f"**STATUS: {status}**")
Path(os.environ["SUMMARY"]).write_text("\n".join(lines) + "\n", encoding="utf-8")
print(Path(os.environ["SUMMARY"]).read_text(encoding="utf-8"))
raise SystemExit(0 if ok else 1)
PY

LATEST="${OUT_ROOT}/LATEST"
rm -rf "${LATEST}"
mkdir -p "${LATEST}"
cp -f "${OUT_DIR}/"* "${LATEST}/" 2>/dev/null || true

# Do not kill an externally managed server
if [[ "${STARTED}" == "1" ]]; then
  cleanup
  trap - EXIT
fi

ok "LIVE_SMOKE → ${LATEST}"
echo "[live-smoke] archived ${OUT_DIR}"
