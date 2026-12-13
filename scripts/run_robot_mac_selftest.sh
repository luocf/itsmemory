#!/usr/bin/env bash
# Mac 本机：调试后的自动化自测 + 评测入口（Orin 迁移前的软件证据）。
# Usage:
#   ./scripts/run_robot_mac_selftest.sh           # memcap + full_auto --fast --skip-live
#   ./scripts/run_robot_mac_selftest.sh --with-live  # 另附 live smoke（需 :50051）
#   ./scripts/run_robot_mac_selftest.sh --full       # full_auto 完整档（仍默认 skip-live）
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

WITH_LIVE=0
FULL_AUTO_ARGS=(--fast --skip-live)
for arg in "$@"; do
  case "$arg" in
    --with-live) WITH_LIVE=1 ;;
    --full) FULL_AUTO_ARGS=(--skip-live) ;;
    -h|--help)
      echo "Usage: $0 [--with-live] [--full]"
      exit 0
      ;;
  esac
done

STAMP="$(date -u +%Y%m%dT%H%M%SZ)"
OUT_ROOT="${ROOT}/benchmarks/benchmark_results/robot/mac_selftest"
OUT_DIR="${OUT_ROOT}/${STAMP}"
mkdir -p "${OUT_DIR}"
LOG="${OUT_DIR}/mac_selftest.log"
REPORT="${OUT_DIR}/MAC_SELFTEST.md"

fail() { echo "[mac-selftest] FAIL: $*" | tee -a "${LOG}" >&2; exit 1; }
ok() { echo "[mac-selftest] OK: $*" | tee -a "${LOG}"; }

echo "[mac-selftest] stamp=${STAMP} platform=$(uname -s)-$(uname -m)" | tee "${LOG}"
echo "[mac-selftest] phase=mac_debug_selftest (Orin later)" | tee -a "${LOG}"

# 1) Memory capability in-process gate
NEUROMEM_SKIP_LIVE=1 ./scripts/run_robot_memory_capability_verify.sh 2>&1 | tee -a "${LOG}" \
  || fail "memory capability verify"
ok "memcap in-process"

# 2) Full auto software suite (skip live by default — sandbox/CI friendly)
./scripts/run_robot_full_auto_test.sh "${FULL_AUTO_ARGS[@]}" 2>&1 | tee -a "${LOG}" \
  || fail "full_auto_test"
ok "full_auto ${FULL_AUTO_ARGS[*]}"

# 3) Optional live smoke on Mac Terminal when server is up
LIVE_STATUS="skipped"
if [[ "${WITH_LIVE}" == "1" ]]; then
  if lsof -nP -iTCP:50051 -sTCP:LISTEN >/dev/null 2>&1; then
    if ./scripts/run_robot_live_smoke.sh 2>&1 | tee -a "${LOG}"; then
      LIVE_STATUS="pass"
      ok "live smoke"
    else
      LIVE_STATUS="fail"
      fail "live smoke"
    fi
  else
    fail "--with-live requested but nothing on :50051"
  fi
fi

GIT_SHA="$(git rev-parse HEAD 2>/dev/null || echo unknown)"
{
  echo "# MAC_SELFTEST (${STAMP})"
  echo ""
  echo "- **platform:** \`$(uname -s) $(uname -m)\`"
  echo "- **git_sha:** \`${GIT_SHA}\`"
  echo "- **phase:** \`mac_debug_selftest\`"
  echo "- **next:** \`orin_bringup\` (see docs/robot/53-Mac-to-Orin-Migration.md)"
  echo "- **memcap_in_process:** \`pass\`"
  echo "- **full_auto:** \`pass\` args=\`${FULL_AUTO_ARGS[*]}\`"
  echo "- **live_smoke:** \`${LIVE_STATUS}\`"
  echo ""
  echo "Mac 上完成调试与自动化评测后，再按文档 53 迁移 Orin；不在此脚本交叉编译。"
} > "${REPORT}"

rm -rf "${OUT_ROOT}/LATEST"
mkdir -p "${OUT_ROOT}/LATEST"
cp -f "${REPORT}" "${OUT_ROOT}/LATEST/MAC_SELFTEST.md"
cp -f "${LOG}" "${OUT_ROOT}/LATEST/mac_selftest.log" 2>/dev/null || true
ok "wrote ${REPORT}"
echo "[mac-selftest] STATUS: PASS"
echo "[mac-selftest] → ${OUT_ROOT}/LATEST/MAC_SELFTEST.md"
