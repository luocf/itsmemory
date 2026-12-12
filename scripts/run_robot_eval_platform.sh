#!/usr/bin/env bash
# Launch MemStone Robot Eval Platform (browser UI on :8100)
set -euo pipefail

ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

PYTHON="${ROOT}/benchmarks/.venv/bin/python"
if [[ ! -x "$PYTHON" ]]; then
  PYTHON="${PYTHON3:-python3}"
fi

HOST="${HOST:-127.0.0.1}"
PORT="${PORT:-8100}"

# Ensure FastAPI stack present (reuse benchmarks venv deps)
if ! "$PYTHON" -c "import fastapi, uvicorn" 2>/dev/null; then
  echo "[eval-platform] installing fastapi/uvicorn into env…"
  "$PYTHON" -m pip install -q 'fastapi>=0.115.0' 'uvicorn[standard]' websockets
fi

echo "[eval-platform] MemStone Eval → http://${HOST}:${PORT}"
echo "[eval-platform] cockpit benchmark dashboard remains on :8000 if started separately"
exec "$PYTHON" benchmarks/robot/platform/eval_platform_server.py --host "${HOST}" --port "${PORT}"
