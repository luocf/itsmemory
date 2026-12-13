#!/usr/bin/env python3
"""Emit open-source fusion adoption matrix (Round38)."""

from __future__ import annotations

import argparse
import json
from pathlib import Path
from typing import Any, Dict

ROOT = Path(__file__).resolve().parents[3]
DOC = ROOT / "benchmarks" / "robot" / "datasets" / "fusion_adoption.json"
OUT_MD = ROOT / "benchmarks" / "benchmark_results" / "robot" / "FUSION_ADOPTION.md"
SCENARIO_DIR = Path(__file__).resolve().parent / "agent_scenarios"


def load() -> Dict[str, Any]:
    return json.loads(DOC.read_text(encoding="utf-8"))


def render_md(doc: Dict[str, Any]) -> str:
    lines = [
        "# FUSION_ADOPTION — 开源记忆思想采纳矩阵",
        "",
        f"- **schema:** `{doc.get('schema_version')}` round=`{doc.get('round')}`",
        f"- **doc:** `{doc.get('doc')}`",
        f"- **policy:** absorb_ideas_not_sor=`{(doc.get('policy') or {}).get('absorb_ideas_not_sor')}`",
        "",
        "| Source | Capability | Landed as | Status |",
        "|--------|------------|-----------|--------|",
    ]
    for row in doc.get("adoptions") or []:
        lines.append(
            f"| **{row.get('source')}** | {row.get('capability')} | {row.get('landed_as')} | `{row.get('status')}` |"
        )
    lines.extend(["", "## 明确不吸收", ""])
    for x in doc.get("explicitly_not_adopted") or []:
        lines.append(f"- {x}")
    lines.append("")
    return "\n".join(lines)


def sanity(doc: Dict[str, Any]) -> None:
    assert doc.get("policy", {}).get("absorb_ideas_not_sor") is True
    assert doc.get("policy", {}).get("no_motion_from_memory") is True
    adoptions = doc.get("adoptions") or []
    assert len(adoptions) >= 6
    assert all(a.get("status") == "done" for a in adoptions)
    # Evidence agent scenarios exist
    for a in adoptions:
        for ev in a.get("evidence") or []:
            if ev.startswith("agent_scenarios/"):
                path = SCENARIO_DIR / Path(ev).name
                assert path.is_file(), f"missing {path}"


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--write", action="store_true")
    ap.add_argument("--json", action="store_true")
    args = ap.parse_args()
    doc = load()
    sanity(doc)
    md = render_md(doc)
    if args.write:
        OUT_MD.parent.mkdir(parents=True, exist_ok=True)
        OUT_MD.write_text(md, encoding="utf-8")
    if args.json:
        print(json.dumps(doc, ensure_ascii=False, indent=2))
    else:
        print(md)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
