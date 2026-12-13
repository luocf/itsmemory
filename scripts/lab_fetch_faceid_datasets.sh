#!/usr/bin/env bash
# Fetch lab FaceID datasets per fetch_manifest.json (Round36).
# NEVER commits faces into git (writes under data/face by default).
#
# Usage:
#   ./scripts/lab_fetch_faceid_datasets.sh --accept-license
#   ./scripts/lab_fetch_faceid_datasets.sh --accept-license --lfw-only
#   FACEID_DATASETS_ROOT=/data/face ./scripts/lab_fetch_faceid_datasets.sh --accept-license
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

ACCEPT=0
LFW_ONLY=0
STAND_IN=1
for arg in "$@"; do
  case "$arg" in
    --accept-license) ACCEPT=1 ;;
    --lfw-only) LFW_ONLY=1 ;;
    --no-stand-in) STAND_IN=0 ;;
    -h|--help)
      echo "Usage: $0 --accept-license [--lfw-only] [--no-stand-in]"
      exit 0
      ;;
  esac
done

if [[ "$ACCEPT" -ne 1 ]]; then
  echo "[fetch] refuse: pass --accept-license after reviewing dataset terms" >&2
  echo "        see scripts/lab_fetch_faceid_datasets.md · docs/robot/31-Open-Datasets-Survey.md" >&2
  exit 2
fi

FACE_ROOT="${FACEID_DATASETS_ROOT:-${ROOT}/data/face}"
mkdir -p "${FACE_ROOT}"
MANIFEST="${ROOT}/benchmarks/robot/datasets/fetch_manifest.json"
PYTHON="${ROOT}/benchmarks/.venv/bin/python"
[[ -x "$PYTHON" ]] || PYTHON="${PYTHON3:-python3}"
export PYTHONPATH="${ROOT}/benchmarks/robot:${ROOT}/benchmarks/robot/automock:${PYTHONPATH:-}"

EXTRA=()
[[ "$LFW_ONLY" -eq 1 ]] && EXTRA+=(--lfw-only)
if [[ "$STAND_IN" -eq 1 ]]; then
  EXTRA+=(--stand-in)
else
  EXTRA+=(--no-stand-in)
fi

echo "[fetch] root=${FACE_ROOT}"
"$PYTHON" -m lab_fetch \
  --root "${FACE_ROOT}" \
  --manifest "${MANIFEST}" \
  --accept-license \
  "${EXTRA[@]}" \
  --write

echo "[fetch] next: FACEID_DATASETS_ROOT=${FACE_ROOT} ./scripts/run_robot_faceid_inventory.sh"
