#!/usr/bin/env bash
# Robot MemStone nightly gate: OPC offline → optional live → archive evidence.
# Designed for OPC量产节奏：发现问题入口与发版证据同源。
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

PYTHON="${ROOT}/benchmarks/.venv/bin/python"
if [[ ! -x "$PYTHON" ]]; then
  PYTHON="${PYTHON3:-python3}"
fi

STAMP="$(date -u +%Y%m%dT%H%M%SZ)"
NIGHTLY_ROOT="${ROOT}/benchmarks/benchmark_results/robot/nightly"
OUT_DIR="${NIGHTLY_ROOT}/${STAMP}"
mkdir -p "${OUT_DIR}"
LOG="${OUT_DIR}/nightly.log"
SUMMARY="${OUT_DIR}/NIGHTLY_SUMMARY.md"

echo "[robot-nightly] stamp=${STAMP}" | tee "${LOG}"

echo "[robot-nightly] OPC autopilot offline (detect→heal→retest)" | tee -a "${LOG}"
bash "${ROOT}/scripts/run_robot_opc_autopilot.sh" offline --max-attempts=2 \
  2>&1 | tee -a "${LOG}" || true

echo "[robot-nightly] FaceID synthetic pipeline (opaque ids)" | tee -a "${LOG}"
bash "${ROOT}/scripts/run_robot_faceid_pipeline.sh" 2>&1 | tee -a "${LOG}" || true

echo "[robot-nightly] FaceID multi-dataset inventory" | tee -a "${LOG}"
bash "${ROOT}/scripts/run_robot_faceid_inventory.sh" 2>&1 | tee -a "${LOG}" || true

echo "[robot-nightly] liveness/fairness protocol sample" | tee -a "${LOG}"
bash "${ROOT}/scripts/run_robot_protocol_sample.sh" 2>&1 | tee -a "${LOG}" || true

echo "[robot-nightly] offline automock (authoritative report)" | tee -a "${LOG}"
"${PYTHON}" benchmarks/robot/automock/run_automock.py --offline-only --scale 1 \
  2>&1 | tee -a "${LOG}"

LIVE_OK=0
LIVE_NOTE="skipped"
if command -v lsof >/dev/null 2>&1 && lsof -nP -iTCP:50051 -sTCP:LISTEN >/dev/null 2>&1; then
  echo "[robot-nightly] live against existing :50051" | tee -a "${LOG}"
  "${PYTHON}" benchmarks/robot/automock/run_automock.py --live --scale 1 \
    2>&1 | tee -a "${LOG}"
  LIVE_OK=1
  LIVE_NOTE="existing_listener"
elif [[ -x "${ROOT}/build/neuromem_server" ]]; then
  echo "[robot-nightly] starting neuromem_server" | tee -a "${LOG}"
  rm -rf "${ROOT}/data/robot_runtime_nightly"
  mkdir -p "${ROOT}/data/robot_runtime_nightly"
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
  LIVE_NOTE="spawned_local"
  cleanup
  trap - EXIT
else
  echo "[robot-nightly] live skipped (no server binary / listener)" | tee -a "${LOG}"
fi

cp -f benchmarks/benchmark_results/robot/automock_report.json \
  "${OUT_DIR}/automock_report.json" 2>/dev/null || true
cp -f benchmarks/benchmark_results/robot/junit.xml \
  "${OUT_DIR}/junit.xml" 2>/dev/null || true
cp -f benchmarks/benchmark_results/robot/opc_autopilot/LATEST.json \
  "${OUT_DIR}/opc_LATEST.json" 2>/dev/null || true
cp -f benchmarks/benchmark_results/robot/opc_autopilot/LATEST_SUMMARY.md \
  "${OUT_DIR}/opc_LATEST_SUMMARY.md" 2>/dev/null || true
cp -f benchmarks/benchmark_results/robot/faceid_pipeline_report.json \
  "${OUT_DIR}/faceid_pipeline_report.json" 2>/dev/null || true
cp -f benchmarks/benchmark_results/robot/FACEID_DATASETS.md \
  "${OUT_DIR}/FACEID_DATASETS.md" 2>/dev/null || true
cp -f benchmarks/benchmark_results/robot/faceid_inventory.json \
  "${OUT_DIR}/faceid_inventory.json" 2>/dev/null || true
cp -f benchmarks/benchmark_results/robot/PROTOCOL_SAMPLE.md \
  "${OUT_DIR}/PROTOCOL_SAMPLE.md" 2>/dev/null || true
cp -f benchmarks/benchmark_results/robot/protocol_sample.json \
  "${OUT_DIR}/protocol_sample.json" 2>/dev/null || true

LIVE_OK="${LIVE_OK}" LIVE_NOTE="${LIVE_NOTE}" OUT_DIR="${OUT_DIR}" SUMMARY="${SUMMARY}" \
STAMP="${STAMP}" python3 - <<'PY' | tee -a "${LOG}"
import json, os
from pathlib import Path
p = Path("benchmarks/benchmark_results/robot/automock_report.json")
ok = False
mean = None
findings = 0
opc_passed = None
stages = {}
if p.is_file():
    d = json.loads(p.read_text(encoding="utf-8"))
    ok = bool(d.get("passed"))
    stages = d.get("stages") or {}
    live = stages.get("live") or {}
    mean = live.get("mean_score")
    print("[robot-nightly] automock_passed=", ok,
          "live_attempted=", os.environ.get("LIVE_OK", "0"),
          "live_note=", os.environ.get("LIVE_NOTE"),
          "mean_score=", mean)
else:
    print("[robot-nightly] missing automock_report.json")

opc_p = Path("benchmarks/benchmark_results/robot/opc_autopilot/LATEST.json")
if opc_p.is_file():
    opc = json.loads(opc_p.read_text(encoding="utf-8"))
    opc_passed = opc.get("passed")
    findings = len(opc.get("final_findings") or [])

summary = Path(os.environ["SUMMARY"])
lines = [
    f"# Nightly Summary ({os.environ['STAMP']})",
    "",
    f"- **automock_passed:** `{ok}`",
    f"- **opc_passed:** `{opc_passed}`",
    f"- **opc_findings:** `{findings}`",
    f"- **live_attempted:** `{os.environ.get('LIVE_OK')}` ({os.environ.get('LIVE_NOTE')})",
    f"- **live_mean_score:** `{mean}`",
    f"- **faceid_pipeline_ok:** `{(stages.get('contracts') or {}).get('checks', {}).get('faceid_pipeline_ok')}`",
    f"- **faceid_inventory_ok:** `{(stages.get('contracts') or {}).get('checks', {}).get('faceid_inventory_ok')}`",
    f"- **protocol_sample_ok:** `{(stages.get('contracts') or {}).get('checks', {}).get('protocol_sample_ok')}`",
    f"- **session_id_public_only:** `{(stages.get('contracts') or {}).get('checks', {}).get('session_id_public_only')}`",
    "",
    "## Stages",
]
for name in ("generate", "contracts", "dataset_lint", "agent_harness", "sim_hil", "live"):
    st = stages.get(name) or {}
    if not st and name != "live":
        continue
    lines.append(f"- `{name}`: passed={st.get('passed')} skipped={st.get('skipped')}")
lines.append("")
lines.append("## Next")
if ok:
    lines.append("- green: ship candidate; run release gate when tagging")
else:
    lines.append("- red: open Eval Platform :8100 → Findings / fail-only cases")
summary.write_text("\n".join(lines) + "\n", encoding="utf-8")
print(summary.read_text(encoding="utf-8"))
raise SystemExit(0 if ok else 1)
PY

# Point LATEST at this stamp (portable: rm + cp -R when ln -sfn unavailable)
LATEST="${NIGHTLY_ROOT}/LATEST"
rm -rf "${LATEST}"
mkdir -p "${LATEST}"
cp -f "${OUT_DIR}/"* "${LATEST}/" 2>/dev/null || true

echo "[robot-nightly] archived ${OUT_DIR}" | tee -a "${LOG}"
echo "[robot-nightly] LATEST → ${LATEST}" | tee -a "${LOG}"
