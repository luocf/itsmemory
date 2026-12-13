#!/usr/bin/env bash
# Apply Round35 lab defaults into the current shell environment.
# Usage:
#   source ./scripts/lab_apply_defaults.sh
#   ./scripts/lab_apply_defaults.sh --print   # print exports only
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]:-$0}")/.." && pwd)"
JSON="${ROOT}/benchmarks/robot/datasets/lab_defaults.json"
FACE_ROOT="${FACEID_DATASETS_ROOT:-${ROOT}/data/face}"

if [[ ! -f "$JSON" ]]; then
  echo "[lab-defaults] missing $JSON" >&2
  return 1 2>/dev/null || exit 1
fi

BACKEND="$(python3 -c "
import json
from pathlib import Path
d=json.loads(Path(r'${JSON}').read_text())
print(d['vendor_sdk']['default_backend'])
")"

LIVE_ROOT="${LIVENESS_DATASET_ROOT:-${FACE_ROOT}/oulu_npu}"
FAIR_ROOT="${FAIRNESS_DATASET_ROOT:-${FACE_ROOT}/rfw}"

if [[ "${1:-}" == "--print" ]]; then
  cat <<EOF
export NEUROMEM_ITSME_BACKEND="${BACKEND}"
export FACEID_DATASETS_ROOT="${FACE_ROOT}"
export LIVENESS_DATASET_ROOT="${LIVE_ROOT}"
export FAIRNESS_DATASET_ROOT="${FAIR_ROOT}"
EOF
  exit 0
fi

export NEUROMEM_ITSME_BACKEND="${BACKEND}"
export FACEID_DATASETS_ROOT="${FACE_ROOT}"
export LIVENESS_DATASET_ROOT="${LIVE_ROOT}"
export FAIRNESS_DATASET_ROOT="${FAIR_ROOT}"
echo "[lab-defaults] NEUROMEM_ITSME_BACKEND=${NEUROMEM_ITSME_BACKEND}"
echo "[lab-defaults] FACEID_DATASETS_ROOT=${FACEID_DATASETS_ROOT}"
