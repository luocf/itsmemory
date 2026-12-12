#!/usr/bin/env python3
"""Live Sim HIL entry (for CI / local; requires neuromem_server)."""

from __future__ import annotations

import argparse
import json
import socket
import sys
from pathlib import Path

ROOT = Path(__file__).resolve().parents[3]
sys.path.insert(0, str(ROOT / "benchmarks"))
sys.path.insert(0, str(ROOT / "benchmarks" / "robot"))
sys.path.insert(0, str(Path(__file__).resolve().parent))

from neuromem_client import NeuroMemClient  # noqa: E402
from sim_hil import run_live_suite  # noqa: E402


def port_open(host: str, port: int) -> bool:
    try:
        with socket.create_connection((host, port), timeout=0.5):
            return True
    except OSError:
        return False


def main() -> int:
    p = argparse.ArgumentParser()
    p.add_argument("--endpoint", default="127.0.0.1:50051")
    p.add_argument(
        "--out",
        type=Path,
        default=ROOT / "benchmarks" / "benchmark_results" / "robot" / "sim_hil_report.json",
    )
    args = p.parse_args()
    host, port_s = args.endpoint.split(":")
    if not port_open(host, int(port_s)):
        print(json.dumps({"passed": False, "skipped": True, "reason": f"no server {args.endpoint}"}))
        return 2
    client = NeuroMemClient(endpoint=args.endpoint, allow_fallback=False)
    try:
        result = run_live_suite(client)
    finally:
        client.close()
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(json.dumps(result, ensure_ascii=False, indent=2), encoding="utf-8")
    print(json.dumps(result, ensure_ascii=False, indent=2))
    print(f"Wrote {args.out}")
    return 0 if result.get("passed") else 1


if __name__ == "__main__":
    raise SystemExit(main())
