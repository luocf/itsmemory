#!/usr/bin/env python3
"""Offline Agent plan gate — all scenarios; writes JSON summary."""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path

from dialogue_agent import run_offline_suite

ROOT = Path(__file__).resolve().parents[3]


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument(
        "--out",
        default=str(
            ROOT
            / "benchmarks"
            / "benchmark_results"
            / "robot"
            / "observable_mac_test"
            / "LATEST"
            / "agent_offline_all.json"
        ),
    )
    args = ap.parse_args()
    r = run_offline_suite()
    out = Path(args.out)
    out.parent.mkdir(parents=True, exist_ok=True)
    payload = {
        "passed": bool(r.get("passed")),
        "scenario_count": r.get("scenario_count"),
        "scenarios": [
            {"id": s.get("id"), "passed": s.get("passed")} for s in (r.get("scenarios") or [])
        ],
    }
    out.write_text(json.dumps(payload, ensure_ascii=False, indent=2), encoding="utf-8")
    print(f"offline_passed={payload['passed']} count={payload['scenario_count']} → {out}")
    return 0 if payload["passed"] else 1


if __name__ == "__main__":
    raise SystemExit(main())
