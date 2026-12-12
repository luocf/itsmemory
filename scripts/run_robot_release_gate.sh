#!/usr/bin/env bash
# Robot MemStone release / mass-production gate.
# Fails non-zero if offline automock, C++ smokes, or prod assets are missing.
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

PYTHON="${ROOT}/benchmarks/.venv/bin/python"
if [[ ! -x "$PYTHON" ]]; then
  PYTHON="${PYTHON3:-python3}"
fi

LIVE=0
for arg in "$@"; do
  case "$arg" in
    --live) LIVE=1 ;;
    -h|--help)
      echo "Usage: $0 [--live]"
      exit 0
      ;;
  esac
done

echo "[release-gate] root=${ROOT}"

fail() { echo "[release-gate] FAIL: $*" >&2; exit 1; }
ok() { echo "[release-gate] OK: $*"; }

[[ -f config/neuromem_robot_prod.conf ]] || fail "missing config/neuromem_robot_prod.conf"
grep -q 'guest_ttl_hours = 72' config/neuromem_robot_prod.conf \
  || fail "prod conf must set guest_ttl_hours = 72"
grep -q 'name = robot' config/neuromem_robot_prod.conf \
  || fail "prod conf must set domain.name = robot"
[[ -x scripts/robot_state_publisher.py || -f scripts/robot_state_publisher.py ]] \
  || fail "missing robot_state_publisher.py"
[[ -f scripts/robot_grpc_state_bridge.py ]] || fail "missing robot_grpc_state_bridge.py"
[[ -f docs/robot/21-Production-Readiness.md ]] || fail "missing production readiness doc"
ok "production assets present"

echo "[release-gate] offline automock"
"$PYTHON" benchmarks/robot/automock/run_automock.py --offline-only --scale 1
REPORT="${ROOT}/benchmarks/benchmark_results/robot/automock_report.json"
[[ -f "$REPORT" ]] || fail "missing automock_report.json"
"$PYTHON" - <<'PY'
import json, sys
from pathlib import Path
p = Path("benchmarks/benchmark_results/robot/automock_report.json")
d = json.loads(p.read_text(encoding="utf-8"))
if not d.get("passed") or not d.get("offline_passed"):
    print("automock report not passed", file=sys.stderr)
    sys.exit(1)
checks = (d.get("stages") or {}).get("contracts", {}).get("checks") or {}
required = [
    "schema_robot_0_1",
    "session_id_present",
    "tenant_host_shared_robot",
    "robot_state_example",
    "robot_state_publisher",
    "grpc_update_embodiment_stub",
    "prod_conf_present",
    "release_gate_script",
]
missing = [k for k in required if not checks.get(k)]
if missing:
    print("missing contract checks:", missing, file=sys.stderr)
    sys.exit(1)
print("automock contracts ok:", len(checks))
PY
ok "offline automock"

if [[ -d build ]]; then
  for tgt in test_platform_adapter test_rco_platform_enrich test_embodiment_service; do
    echo "[release-gate] build ${tgt}"
    cmake --build build --target "$tgt" -j8 >/dev/null
    bin="./build/test/${tgt}"
    [[ -x "$bin" ]] || bin="./build/${tgt}"
    [[ -x "$bin" ]] || fail "missing binary ${tgt}"
    echo "[release-gate] run ${tgt}"
    "$bin"
    ok "$tgt"
  done
else
  echo "[release-gate] WARN: no build/ dir — skip C++ smokes"
fi

if [[ "$LIVE" -eq 1 ]]; then
  if nc -z 127.0.0.1 50051 2>/dev/null; then
    echo "[release-gate] live automock"
    "$PYTHON" benchmarks/robot/automock/run_automock.py --live --scale 1
    ok "live automock"
  else
    fail " --live requested but nothing listening on :50051"
  fi
fi

echo "[release-gate] PASSED"
