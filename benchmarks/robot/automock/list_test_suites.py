#!/usr/bin/env python3
"""List Robot MemStone test suites / methods (machine-readable catalog)."""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from typing import Any, Dict, List

ROBOT = Path(__file__).resolve().parents[1]
ROOT = Path(__file__).resolve().parents[3]
AUTO = Path(__file__).resolve().parent
DATA = ROOT / "data" / "benchmarks" / "robot"
SCENARIO_DIR = AUTO / "agent_scenarios"
HIL_DIR = AUTO / "sim_hil_missions"

METHODS = [
    {"id": "M0", "name": "generate", "cmd": "./scripts/run_robot_test_suites.sh generate"},
    {"id": "M1", "name": "offline_gates", "cmd": "./scripts/run_robot_test_suites.sh offline"},
    {"id": "M2", "name": "agent_offline", "cmd": "included in offline"},
    {"id": "M3", "name": "sim_hil", "cmd": "./scripts/run_robot_test_suites.sh hil"},
    {"id": "M4", "name": "scale_retrieval", "cmd": "included in offline"},
    {"id": "M5", "name": "live_e2e", "cmd": "./scripts/run_robot_test_suites.sh live"},
    {"id": "M6", "name": "effectiveness", "cmd": "./scripts/run_robot_test_suites.sh effectiveness"},
    {"id": "M7", "name": "full_auto", "cmd": "./scripts/run_robot_full_auto_test.sh"},
]


def _suite_stats(path: Path) -> Dict[str, Any]:
    data = json.loads(path.read_text(encoding="utf-8"))
    events = queries = 0
    for s in data.get("sessions") or []:
        events += len(s.get("events") or []) + len(s.get("guest_events") or [])
        queries += len(s.get("queries") or []) + len(s.get("pre_purge_queries") or [])
    ff = data.get("form_factor")
    if not ff:
        ff = "quadruped" if "quadruped" in path.name else "service"
    return {
        "file": path.name,
        "suite": data.get("suite"),
        "form_factor": ff,
        "live_skip": bool(data.get("live_skip")),
        "sessions": len(data.get("sessions") or []),
        "events": events,
        "queries": queries,
    }


def build_catalog() -> Dict[str, Any]:
    fixtures: List[Dict[str, Any]] = []
    if DATA.is_dir():
        for path in sorted(DATA.glob("*.json")):
            try:
                fixtures.append(_suite_stats(path))
            except (OSError, json.JSONDecodeError) as exc:
                fixtures.append({"file": path.name, "error": str(exc)})

    agents = []
    for path in sorted(SCENARIO_DIR.glob("*.json")):
        try:
            doc = json.loads(path.read_text(encoding="utf-8"))
            agents.append(
                {
                    "file": path.name,
                    "id": doc.get("id"),
                    "rm_ids": doc.get("rm_ids") or [],
                    "prd_stories": doc.get("prd_stories") or [],
                }
            )
        except (OSError, json.JSONDecodeError):
            agents.append({"file": path.name, "error": "invalid"})

    hil = []
    for path in sorted(HIL_DIR.glob("*.json")):
        try:
            doc = json.loads(path.read_text(encoding="utf-8"))
            hil.append({"file": path.name, "id": doc.get("id") or path.stem})
        except (OSError, json.JSONDecodeError):
            hil.append({"file": path.name, "error": "invalid"})

    by_ff: Dict[str, int] = {}
    for row in fixtures:
        if "error" in row:
            continue
        by_ff[str(row.get("form_factor"))] = by_ff.get(str(row.get("form_factor")), 0) + 1

    return {
        "domain": "robot",
        "doc": "docs/robot/57-Robot-Test-Suites-and-Methods.md",
        "methods": METHODS,
        "fixtures": fixtures,
        "fixture_count": len(fixtures),
        "fixtures_by_form_factor": by_ff,
        "agent_scenarios": agents,
        "agent_count": len(agents),
        "sim_hil_missions": hil,
        "hil_count": len(hil),
        "totals": {
            "events": sum(int(x.get("events") or 0) for x in fixtures),
            "queries": sum(int(x.get("queries") or 0) for x in fixtures),
        },
    }


def render_md(cat: Dict[str, Any]) -> str:
    lines = [
        "# Robot test suite catalog",
        "",
        f"- fixtures: **{cat['fixture_count']}**",
        f"- agents: **{cat['agent_count']}**",
        f"- hil: **{cat['hil_count']}**",
        f"- events/queries: **{cat['totals']['events']}** / **{cat['totals']['queries']}**",
        f"- by form_factor: `{json.dumps(cat.get('fixtures_by_form_factor'), ensure_ascii=False)}`",
        "",
        "## Methods",
        "",
        "| ID | Name | Command |",
        "|----|------|---------|",
    ]
    for m in cat["methods"]:
        lines.append(f"| {m['id']} | {m['name']} | `{m['cmd']}` |")
    lines += ["", "## Fixtures", "", "| File | form | live_skip | events | queries |", "|------|------|-----------|--------|---------|"]
    for row in cat["fixtures"]:
        if row.get("error"):
            lines.append(f"| `{row['file']}` | — | — | err | err |")
            continue
        lines.append(
            f"| `{row['file']}` | {row.get('form_factor')} | {row.get('live_skip')} | "
            f"{row.get('events')} | {row.get('queries')} |"
        )
    lines += ["", "## Agent scenarios", ""]
    for a in cat["agent_scenarios"]:
        lines.append(f"- `{a.get('file')}` → `{a.get('id')}`")
    lines += ["", "## Sim HIL", ""]
    for h in cat["sim_hil_missions"]:
        lines.append(f"- `{h.get('file')}` → `{h.get('id')}`")
    lines.append("")
    return "\n".join(lines)


def main() -> int:
    ap = argparse.ArgumentParser(description="List robot test suites")
    ap.add_argument("--json", action="store_true")
    ap.add_argument("--write", action="store_true", help="Write catalog under benchmark_results")
    args = ap.parse_args()
    # Ensure fixtures exist for accurate counts
    if not DATA.is_dir() or not list(DATA.glob("*.json")):
        sys.path.insert(0, str(ROBOT))
        from generate_robot_datasets import main as gen_main  # noqa: WPS433

        sys.argv = ["generate_robot_datasets.py", "--out", str(DATA)]
        gen_main()

    cat = build_catalog()
    if args.write:
        out = ROOT / "benchmarks" / "benchmark_results" / "robot"
        out.mkdir(parents=True, exist_ok=True)
        (out / "TEST_SUITE_CATALOG.json").write_text(
            json.dumps(cat, ensure_ascii=False, indent=2), encoding="utf-8"
        )
        (out / "TEST_SUITE_CATALOG.md").write_text(render_md(cat), encoding="utf-8")
        print(f"wrote {out / 'TEST_SUITE_CATALOG.md'}")
    if args.json:
        print(json.dumps(cat, ensure_ascii=False, indent=2))
    else:
        print(render_md(cat))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
