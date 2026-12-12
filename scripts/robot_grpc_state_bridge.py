#!/usr/bin/env python3
"""gRPC bridge: push robot embodiment state into neuromem_server (C++).

Typical middleware / ROS node loop:
  1) read sensors
  2) call this script or import update helpers
  3) NeuroMem ProcessContext fills missing RCO fields from adapter state

Examples:
  python3 scripts/robot_grpc_state_bridge.py --place home_kitchen --battery 70
  echo '{"place_id":"home_study","battery_pct":40}' | \\
    python3 scripts/robot_grpc_state_bridge.py --stdin
  python3 scripts/robot_grpc_state_bridge.py --get
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from typing import Any, Dict, Optional

ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "benchmarks"))

from neuromem_client import NeuroMemClient  # noqa: E402


def parse_args(argv: Optional[list] = None) -> argparse.Namespace:
    p = argparse.ArgumentParser(description="Push embodiment state via UpdateEmbodimentState gRPC")
    p.add_argument("--endpoint", default="127.0.0.1:50051", help="gRPC host:port")
    p.add_argument("--get", action="store_true", help="Only fetch current state")
    p.add_argument("--stdin", action="store_true", help="Read one JSON object from stdin as state_json")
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
    p.add_argument("--start-session", action="store_true")
    p.add_argument("--session-id", default="")
    return p.parse_args(argv)


def main(argv: Optional[list] = None) -> int:
    args = parse_args(argv)
    client = NeuroMemClient(endpoint=args.endpoint, allow_fallback=False)
    if args.get:
        print(json.dumps(client.get_embodiment_state(), ensure_ascii=False))
        return 0

    kwargs: Dict[str, Any] = {
        "start_session": args.start_session,
        "session_id": args.session_id,
    }
    if args.stdin:
        kwargs["state_json"] = sys.stdin.read()
    if args.place_id is not None:
        kwargs["place_id"] = args.place_id
    if args.battery_pct is not None:
        kwargs["battery_pct"] = args.battery_pct
    if args.ambient_c is not None:
        kwargs["ambient_c"] = args.ambient_c
    if args.human_count is not None:
        kwargs["human_count"] = args.human_count
    if args.mode is not None:
        kwargs["mode"] = args.mode
    if args.home_id is not None:
        kwargs["home_id"] = args.home_id
    if args.robot_id is not None:
        kwargs["robot_id"] = args.robot_id
    if args.user_id is not None:
        kwargs["user_id"] = args.user_id
    if args.emergency_stop:
        kwargs["emergency_stop"] = True
    if args.stress_proxy is not None:
        kwargs["stress_proxy"] = args.stress_proxy

    if not any(k for k in kwargs if k not in ("start_session", "session_id") or kwargs.get(k)):
        # allow start_session-only updates
        if not args.start_session and "state_json" not in kwargs:
            print("no fields provided; use flags or --stdin / --get", file=sys.stderr)
            return 2

    result = client.update_embodiment_state(**kwargs)
    print(json.dumps(result, ensure_ascii=False))
    return 0 if int(result.get("error_code", 1)) == 0 else 1


if __name__ == "__main__":
    raise SystemExit(main())
