#!/usr/bin/env bash
# Probe local open FaceID datasets → opaque face_id cards only (no embeddings).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"
PYTHON="${ROOT}/benchmarks/.venv/bin/python"
[[ -x "$PYTHON" ]] || PYTHON="${PYTHON3:-python3}"

export PYTHONPATH="${ROOT}/benchmarks/robot:${PYTHONPATH:-}"

echo "[faceid-dataset] catalog summary"
"$PYTHON" -m itsme_plugins.dataset_harness --catalog-summary

echo "[faceid-dataset] self-test"
"$PYTHON" -m itsme_plugins.dataset_harness --self-test --json

if [[ -n "${FACEID_DATASET_ROOT:-}" ]]; then
  echo "[faceid-dataset] probing FACEID_DATASET_ROOT=${FACEID_DATASET_ROOT}"
  "$PYTHON" -m itsme_plugins.dataset_harness --root "$FACEID_DATASET_ROOT" \
    --dataset-id "${FACEID_DATASET_ID:-}" \
    --max-identities "${FACEID_MAX_IDENTITIES:-32}" --json
else
  echo "[faceid-dataset] FACEID_DATASET_ROOT unset — skip external probe (OK)"
fi

echo "[faceid-dataset] OK"
