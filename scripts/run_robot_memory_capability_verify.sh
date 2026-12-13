#!/usr/bin/env bash
# Memory-capability software gate: in-process Agent 14–17 paths (no gRPC).
# Optional: if :50051 is up, also run live Agent 15–17.
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

OUT="${ROOT}/benchmarks/benchmark_results/robot/memory_capability_verify"
mkdir -p "${OUT}"
STAMP="$(date -u +%Y%m%dT%H%M%SZ)"
LOG="${OUT}/verify_${STAMP}.log"
REPORT="${OUT}/MEMORY_CAPABILITY_VERIFY.md"

fail() { echo "[memcap-verify] FAIL: $*" | tee -a "${LOG}" >&2; exit 1; }
ok() { echo "[memcap-verify] OK: $*" | tee -a "${LOG}"; }

echo "[memcap-verify] stamp=${STAMP}" | tee "${LOG}"

[[ -d build ]] || fail "missing build/ — run cmake configure first"

echo "[memcap-verify] build test_robot_memory_capability_service" | tee -a "${LOG}"
cmake --build build --target test_robot_memory_capability_service -j8 2>&1 | tee -a "${LOG}"

BIN=""
if [[ -x ./build/test/test_robot_memory_capability_service ]]; then
  BIN=./build/test/test_robot_memory_capability_service
elif [[ -x ./build/test_robot_memory_capability_service ]]; then
  BIN=./build/test_robot_memory_capability_service
else
  fail "test binary not found after build"
fi

echo "[memcap-verify] run in-process suite" | tee -a "${LOG}"
"${BIN}" 2>&1 | tee -a "${LOG}"
ok "in-process Agent 14–17 paths"

LIVE_STATUS="skipped"
# Live is best-effort: Cursor/CI sandboxes often see LISTEN on :50051 but
# still deny client→127.0.0.1 (Operation not permitted). In-process is the gate.
if [[ "${NEUROMEM_FORCE_LIVE:-0}" == "1" ]] || \
   { [[ "${NEUROMEM_SKIP_LIVE:-0}" != "1" ]] && lsof -nP -iTCP:50051 -sTCP:LISTEN >/dev/null 2>&1; }; then
  if ./scripts/run_robot_agent_live_15_17.sh 2>&1 | tee -a "${LOG}"; then
    LIVE_STATUS="pass"
    ok "live Agent 15–17"
  else
    LIVE_STATUS="fail_or_sandbox_blocked"
    echo "[memcap-verify] WARN: live Agent 15–17 did not pass (sandbox/gRPC?). in-process remains the software gate." | tee -a "${LOG}"
  fi
else
  echo "[memcap-verify] live Agent skipped (set NEUROMEM_FORCE_LIVE=1 outside sandbox if needed)" | tee -a "${LOG}"
fi

GIT_SHA="$(git rev-parse HEAD 2>/dev/null || echo unknown)"
{
  echo "# MEMORY_CAPABILITY_VERIFY (${STAMP})"
  echo ""
  echo "- **git_sha:** \`${GIT_SHA}\`"
  echo "- **in_process:** \`pass\` (spatial / skill / mission-end / supersede)"
  echo "- **live_15_17:** \`${LIVE_STATUS}\`"
  echo "- **binary:** \`${BIN}\`"
  echo ""
  echo "进程内门禁不依赖 Cursor 沙箱对本机 gRPC 的限制；live 仅在 :50051 已监听时附带。"
} > "${REPORT}"
cp -f "${REPORT}" "${OUT}/LATEST_MEMORY_CAPABILITY_VERIFY.md"
ok "wrote ${REPORT}"
echo "[memcap-verify] STATUS: PASS"
