#!/usr/bin/env python3
"""Render Markdown full report from automock_report.json."""

from __future__ import annotations

import argparse
import json
from datetime import datetime, timezone
from pathlib import Path


def render(report: dict, round_id: str) -> str:
    stages = report.get("stages") or {}
    lint = stages.get("dataset_lint") or {}
    stats = lint.get("stats") or {}
    contracts = stages.get("contracts") or {}
    live = stages.get("live") or {}
    lines = [
        f"# Robot MemStone Round {round_id} Report",
        "",
        f"- generated_at: `{report.get('generated_at')}`",
        f"- platform: `{report.get('platform')}`",
        f"- overall_passed: **{report.get('passed')}**",
        f"- fusion_doc: `{report.get('fusion_doc')}`",
        "",
        "## Offline stages",
        "",
        f"| Stage | Passed | Detail |",
        f"|-------|--------|--------|",
        f"| generate | {stages.get('generate', {}).get('passed')} | files={stages.get('generate', {}).get('files')} |",
        f"| contracts | {contracts.get('passed')} | checks={len((contracts.get('checks') or {}))} |",
        f"| dataset_lint | {lint.get('passed')} | suites={stats.get('files')} events={stats.get('total_events')} queries={stats.get('total_queries')} |",
        "",
    ]
    if live:
        lines.extend(
            [
                "## Live stage",
                "",
                f"- skipped: `{live.get('skipped', False)}`",
                f"- passed: `{live.get('passed')}`",
                f"- mean_score: `{live.get('mean_score')}`",
                f"- emu_created_ratio: `{live.get('emus_created_ratio')}`",
                "",
            ]
        )
        suites = live.get("suites") or {}
        if suites:
            lines.append("| Suite | Score |")
            lines.append("|-------|-------|")
            for name, payload in suites.items():
                lines.append(f"| `{name}` | {payload.get('overall_score')} |")
            lines.append("")
    lines.extend(
        [
            "## Next actions",
            "",
            "1. If offline failed: fix contracts/fixtures before coding features.",
            "2. If live skipped: start `neuromem_server -c config/neuromem_robot.conf -a robot`.",
            "3. Update `docs/robot/19-Iterative-Dev-Loop.md` Round board.",
            "",
            f"_Rendered {datetime.now(timezone.utc).isoformat()}_",
        ]
    )
    return "\n".join(lines) + "\n"


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--report", type=Path, required=True)
    parser.add_argument("--round", default="1")
    parser.add_argument("--out", type=Path, required=True)
    args = parser.parse_args()
    data = json.loads(args.report.read_text(encoding="utf-8"))
    args.out.parent.mkdir(parents=True, exist_ok=True)
    args.out.write_text(render(data, args.round), encoding="utf-8")
    print(f"wrote {args.out}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
