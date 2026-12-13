#!/usr/bin/env bash
# Automate remaining lab follow-ups that software can do (Round36).
# Produces LAB_BOOTSTRAP.md — remaining human items listed explicitly.
#
# Usage:
#   ./scripts/run_robot_lab_bootstrap.sh
#   ./scripts/run_robot_lab_bootstrap.sh --accept-license   # also try LFW download
#   ./scripts/run_robot_lab_bootstrap.sh --skip-full-auto
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

# shellcheck disable=SC1091
source "${ROOT}/scripts/lab_apply_defaults.sh"

PYTHON="${ROOT}/benchmarks/.venv/bin/python"
[[ -x "$PYTHON" ]] || PYTHON="${PYTHON3:-python3}"
export PYTHONPATH="${ROOT}/benchmarks/robot:${ROOT}/benchmarks/robot/automock:${PYTHONPATH:-}"

EXTRA=(--write)
for arg in "$@"; do
  case "$arg" in
    --accept-license|--skip-full-auto|--skip-fetch) EXTRA+=("$arg") ;;
    -h|--help)
      echo "Usage: $0 [--accept-license] [--skip-full-auto] [--skip-fetch]"
      exit 0
      ;;
  esac
done

echo "[lab-bootstrap] FACEID_DATASETS_ROOT=${FACEID_DATASETS_ROOT}"
echo "[lab-bootstrap] NEUROMEM_ITSME_BACKEND=${NEUROMEM_ITSME_BACKEND}"
"$PYTHON" -m lab_bootstrap "${EXTRA[@]}"

test -f benchmarks/benchmark_results/robot/LAB_BOOTSTRAP.md
echo "[lab-bootstrap] OK → benchmarks/benchmark_results/robot/LAB_BOOTSTRAP.md"
tail -40 benchmarks/benchmark_results/robot/LAB_BOOTSTRAP.md
