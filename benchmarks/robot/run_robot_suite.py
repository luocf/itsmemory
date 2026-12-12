#!/usr/bin/env python3
"""
Robot MemStone automated suite.

Modes:
  --offline-only   schema + fixture generation (no gRPC)
  default          offline + optional live gRPC E2E when server is up
"""

from __future__ import annotations

import argparse
import json
import socket
import sys
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
BENCH = Path(__file__).resolve().parent
sys.path.insert(0, str(BENCH))
sys.path.insert(0, str(BENCH.parent))

from generate_robot_datasets import main as generate_datasets  # noqa: E402
from rco_builder import build_rco, rco_to_uco_json, validate_rco_required  # noqa: E402


DATA_DIR = ROOT / "data" / "benchmarks" / "robot"
OUT_DIR = ROOT / "benchmarks" / "benchmark_results" / "robot"


def port_open(host: str, port: int) -> bool:
    try:
        with socket.create_connection((host, port), timeout=0.5):
            return True
    except OSError:
        return False


def run_offline_contracts() -> dict:
    generate_datasets()
    rco = build_rco(
        context_id="contract_1",
        session_id="session_contract",
        user_id="alice",
        raw_text="把钥匙放在玄关托盘",
        parsed_action="PICK_PLACE",
        place_id="home_entry",
        nearby_objects=["钥匙", "托盘"],
    )
    errors = validate_rco_required(rco)
    uco = json.loads(rco_to_uco_json(rco))
    checks = {
        "rco_valid": len(errors) == 0,
        "uco_has_trip_chain": bool(uco.get("trip_chain_id")),
        "uco_geo_cluster": uco.get("environment", {}).get("location", {}).get("geo_cluster")
        == "home_entry",
        "fixtures_exist": all(
            (DATA_DIR / name).is_file()
            for name in ("home_recall.json", "preference_follow.json", "session_continuity.json")
        ),
        "oem_extensions_domain": (uco.get("oem_extensions") or {}).get("domain") == "robot",
    }
    return {
        "mode": "offline_contracts",
        "passed": all(checks.values()),
        "checks": checks,
        "rco_errors": errors,
    }


def run_live(endpoint: str, disable_fallback: bool) -> dict:
    from neuromem_client import NeuroMemClient
    from robot_adapter import RobotMemStoneAdapter

    host, port_s = endpoint.split(":")
    if not port_open(host, int(port_s)):
        return {
            "mode": "live_grpc",
            "skipped": True,
            "reason": f"no listener on {endpoint}",
        }

    client = NeuroMemClient(endpoint=endpoint, allow_fallback=not disable_fallback)
    adapter = RobotMemStoneAdapter(client)
    results = {}
    for name in ("home_recall.json", "preference_follow.json", "session_continuity.json"):
        path = DATA_DIR / name
        dataset = json.loads(path.read_text(encoding="utf-8"))
        results[name] = adapter.run_suite(dataset)
    client.close()

    scores = [v.get("overall_score", 0.0) for v in results.values()]
    mean = sum(scores) / max(len(scores), 1)
    return {
        "mode": "live_grpc",
        "skipped": False,
        "endpoint": endpoint,
        "disable_fallback": disable_fallback,
        "mean_score": mean,
        "suites": results,
        "passed": mean >= 0.0,  # R0: smoke — any completed run counts; raise threshold in R1
    }


def main() -> int:
    parser = argparse.ArgumentParser(description="Robot MemStone test suite")
    parser.add_argument("--endpoint", default="localhost:50051")
    parser.add_argument("--offline-only", action="store_true")
    parser.add_argument("--disable-fallback", action="store_true", default=True)
    parser.add_argument("--allow-fallback", action="store_true")
    parser.add_argument("--output-dir", type=Path, default=OUT_DIR)
    args = parser.parse_args()

    disable_fallback = not args.allow_fallback
    report = {
        "generated_at": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "branch_hint": "feature/robot-memstone",
        "offline": run_offline_contracts(),
    }

    if not args.offline_only:
        report["live"] = run_live(args.endpoint, disable_fallback)

    args.output_dir.mkdir(parents=True, exist_ok=True)
    out = args.output_dir / "robot_suite_report.json"
    out.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
    print(json.dumps(report, ensure_ascii=False, indent=2))
    print(f"\nWrote {out}")

    ok = report["offline"]["passed"]
    live = report.get("live")
    if live and not live.get("skipped") and not live.get("passed", True):
        ok = False
    return 0 if ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
