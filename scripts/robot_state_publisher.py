#!/usr/bin/env python3
"""Publish robot embodiment state for NeuroMem DefaultRobotAdapter hot-reload.

Middleware / ROS bridges can call this (or import write_state) to atomically
update the JSON file pointed at by NEUROMEM_ROBOT_STATE_FILE.

Examples:
  export NEUROMEM_ROBOT_STATE_FILE=/tmp/neuromem_robot_state.json
  python3 scripts/robot_state_publisher.py --place home_kitchen --battery 63
  echo '{"place_id":"home_study","battery_pct":40}' | \\
    python3 scripts/robot_state_publisher.py --stdin
"""

from __future__ import annotations

import argparse
import json
import os
import sys
import tempfile
from pathlib import Path
from typing import Any, Dict, Optional


DEFAULT_KEYS = (
    "place_id",
    "battery_pct",
    "ambient_c",
    "human_count",
    "mode",
    "home_id",
    "robot_id",
    "emergency_stop",
    "stress_proxy",
    "user_id",
)


def resolve_path(path: Optional[str] = None) -> Path:
    raw = path or os.environ.get("NEUROMEM_ROBOT_STATE_FILE") or "/tmp/neuromem_robot_state.json"
    return Path(raw).expanduser().resolve()


def load_existing(path: Path) -> Dict[str, Any]:
    if not path.is_file():
        return {}
    try:
        data = json.loads(path.read_text(encoding="utf-8"))
        return data if isinstance(data, dict) else {}
    except (OSError, json.JSONDecodeError):
        return {}


def write_state(path: Path, patch: Dict[str, Any], merge: bool = True) -> Dict[str, Any]:
    """Atomically write embodiment JSON. Returns the final document."""
    current = load_existing(path) if merge else {}
    for key, value in patch.items():
        if value is None:
            continue
        current[key] = value

    path.parent.mkdir(parents=True, exist_ok=True)
    fd, tmp_name = tempfile.mkstemp(prefix=path.name + ".", dir=str(path.parent))
    try:
        with os.fdopen(fd, "w", encoding="utf-8") as out:
            json.dump(current, out, ensure_ascii=False, indent=2)
            out.write("\n")
            out.flush()
            os.fsync(out.fileno())
        os.replace(tmp_name, path)
    except Exception:
        try:
            os.unlink(tmp_name)
        except OSError:
            pass
        raise
    return current


def parse_args(argv: Optional[list] = None) -> argparse.Namespace:
    p = argparse.ArgumentParser(description="Publish NeuroMem robot embodiment state JSON")
    p.add_argument("--out", default=None, help="Output path (default: $NEUROMEM_ROBOT_STATE_FILE)")
    p.add_argument("--stdin", action="store_true", help="Read one JSON object from stdin")
    p.add_argument("--jsonl", action="store_true", help="Read JSON lines from stdin until EOF")
    p.add_argument("--replace", action="store_true", help="Replace file instead of merge")
    p.add_argument("--place", dest="place_id")
    p.add_argument("--battery", dest="battery_pct", type=float)
    p.add_argument("--ambient", dest="ambient_c", type=float)
    p.add_argument("--humans", dest="human_count", type=int)
    p.add_argument("--mode")
    p.add_argument("--home", dest="home_id")
    p.add_argument("--robot", dest="robot_id")
    p.add_argument("--user", dest="user_id")
    p.add_argument("--e-stop", dest="emergency_stop", action="store_true")
    p.add_argument("--stress", dest="stress_proxy", type=float)
    return p.parse_args(argv)


def cli_patch(args: argparse.Namespace) -> Dict[str, Any]:
    patch: Dict[str, Any] = {}
    for key in DEFAULT_KEYS:
        if hasattr(args, key):
            val = getattr(args, key)
            if val is not None and val is not False:
                patch[key] = val
            elif key == "emergency_stop" and val is True:
                patch[key] = True
    if args.emergency_stop:
        patch["emergency_stop"] = True
    return patch


def main(argv: Optional[list] = None) -> int:
    args = parse_args(argv)
    path = resolve_path(args.out)
    merge = not args.replace

    if args.jsonl:
        count = 0
        for line in sys.stdin:
            line = line.strip()
            if not line:
                continue
            patch = json.loads(line)
            if not isinstance(patch, dict):
                print("jsonl line must be object", file=sys.stderr)
                return 2
            doc = write_state(path, patch, merge=merge)
            count += 1
            print(json.dumps({"wrote": str(path), "n": count, "place_id": doc.get("place_id")}, ensure_ascii=False))
        return 0

    patch: Dict[str, Any] = {}
    if args.stdin:
        patch = json.load(sys.stdin)
        if not isinstance(patch, dict):
            print("stdin JSON must be an object", file=sys.stderr)
            return 2
    patch.update(cli_patch(args))
    if not patch:
        print("no fields to write; pass flags or --stdin", file=sys.stderr)
        return 2

    doc = write_state(path, patch, merge=merge)
    print(json.dumps({"wrote": str(path), "state": doc}, ensure_ascii=False))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
