#!/usr/bin/env bash
# Install repo pre-commit hook by copying into .git/hooks (no git config changes).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
HOOK_SRC="${ROOT}/.githooks/pre-commit"
HOOK_DST="${ROOT}/.git/hooks/pre-commit"

[[ -d "${ROOT}/.git" ]] || {
  echo "not a git repo: ${ROOT}" >&2
  exit 1
}
[[ -f "$HOOK_SRC" ]] || {
  echo "missing ${HOOK_SRC}" >&2
  exit 1
}

mkdir -p "${ROOT}/.git/hooks"
cp -f "$HOOK_SRC" "$HOOK_DST"
chmod +x "$HOOK_DST" "$HOOK_SRC" "${ROOT}/scripts/run_robot_precommit_gate.sh"
echo "installed ${HOOK_DST}"
echo "every git commit will run: ./scripts/run_robot_full_auto_test.sh --fast --skip-live"
echo "(via run_robot_precommit_gate.sh)"
