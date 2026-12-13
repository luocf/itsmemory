#!/usr/bin/env python3
"""
Trip-chain → session_id dual-write audit (migration step 1; no DROP).

Static source checks only — see docs/robot/36-TripChain-Migration-Notes.md.
"""

from __future__ import annotations

import argparse
import json
import re
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Dict, List

ROOT = Path(__file__).resolve().parents[3]
OUT_JSON = ROOT / "benchmarks" / "benchmark_results" / "robot" / "trip_chain_audit.json"
OUT_MD = ROOT / "benchmarks" / "benchmark_results" / "robot" / "TRIP_CHAIN_AUDIT.md"

# Store writers that must dual-write session_id beside trip_chain_id.
STORE_FILES = [
    ROOT / "src" / "core" / "long_term_memory" / "emu_store.cpp",
    ROOT / "src" / "core" / "long_term_memory" / "visual_memory_store.cpp",
    ROOT / "src" / "core" / "long_term_memory" / "conversation_memory_store.cpp",
]


def _read(path: Path) -> str:
    try:
        return path.read_text(encoding="utf-8", errors="replace")
    except OSError:
        return ""


def _check(item_id: str, title: str, ok: bool, detail: str) -> Dict[str, Any]:
    return {"id": item_id, "title": title, "ok": bool(ok), "detail": detail}


def audit() -> Dict[str, Any]:
    items: List[Dict[str, Any]] = []

    doc36 = ROOT / "docs" / "robot" / "36-TripChain-Migration-Notes.md"
    items.append(
        _check(
            "migration_doc",
            "Migration notes present",
            doc36.is_file(),
            str(doc36.relative_to(ROOT)) if doc36.is_file() else "missing",
        )
    )

    for path in STORE_FILES:
        text = _read(path)
        rel = str(path.relative_to(ROOT)) if path.is_file() else path.name
        has_both_cols = "trip_chain_id" in text and "session_id" in text
        insert_dual = bool(
            re.search(
                r"INSERT\s+(OR\s+REPLACE\s+)?INTO\s+\w+[\s\S]{0,400}?trip_chain_id[\s\S]{0,200}?session_id",
                text,
                re.IGNORECASE,
            )
        ) or bool(
            re.search(
                r"INSERT\s+(OR\s+REPLACE\s+)?INTO\s+\w+[\s\S]{0,400}?session_id[\s\S]{0,200}?trip_chain_id",
                text,
                re.IGNORECASE,
            )
        )
        coalesce = "COALESCE(NULLIF(session_id" in text or "COALESCE(NULLIF(session_id," in text
        items.append(
            _check(
                f"store_{path.stem}_dual_cols",
                f"{path.stem} mentions both columns",
                path.is_file() and has_both_cols,
                rel,
            )
        )
        items.append(
            _check(
                f"store_{path.stem}_insert_dual",
                f"{path.stem} INSERT lists trip_chain_id + session_id",
                path.is_file() and insert_dual,
                "INSERT dual-write" if insert_dual else "INSERT may be single-column",
            )
        )
        items.append(
            _check(
                f"store_{path.stem}_coalesce_read",
                f"{path.stem} COALESCE session read path",
                path.is_file() and coalesce,
                "COALESCE(NULLIF(session_id…))" if coalesce else "no COALESCE view/select",
            )
        )

    emu = _read(STORE_FILES[0])
    items.append(
        _check(
            "emu_session_trigger",
            "emu session_id backfill trigger",
            "emu_session_id_ai" in emu and "emu_session_id_au" in emu,
            "emu_session_id_ai/au" if "emu_session_id_ai" in emu else "missing triggers",
        )
    )
    items.append(
        _check(
            "emu_by_session_view",
            "emu_by_session view",
            "emu_by_session" in emu,
            "present" if "emu_by_session" in emu else "missing",
        )
    )

    # Public soft-deprecation anchors
    types_h = _read(ROOT / "src" / "common" / "types.h")
    items.append(
        _check(
            "types_soft_deprecate_comment",
            "types.h documents soft-deprecation",
            "soft-deprecated" in types_h.lower() or "SessionId" in types_h,
            "src/common/types.h",
        )
    )

    # Automock public RCO must not require trip_chain_id
    run_am = _read(ROOT / "benchmarks" / "robot" / "automock" / "run_automock.py")
    items.append(
        _check(
            "automock_public_only_check",
            "automock session_id_public_only contract",
            "session_id_public_only" in run_am and "trip_chain_id_not_required" in run_am,
            "run_automock contracts",
        )
    )

    # DROP must not have been executed yet (column still present in schema)
    items.append(
        _check(
            "column_not_dropped",
            "trip_chain_id column still present (DROP not done)",
            "trip_chain_id TEXT" in emu,
            "expected until migration step 5",
        )
    )

    n_ok = sum(1 for i in items if i["ok"])
    critical = [i for i in items if not i["ok"] and i["id"] != "column_not_dropped"]
    # column_not_dropped failing would mean DROP already happened — still report
    return {
        "generated_at_utc": datetime.now(timezone.utc).isoformat(),
        "migration_step": 1,
        "drop_executed": not any(i["id"] == "column_not_dropped" and i["ok"] for i in items),
        "n_checks": len(items),
        "n_ok": n_ok,
        "items": items,
        "ok": len(critical) == 0 and all(
            i["ok"] for i in items if i["id"] in (
                "migration_doc",
                "store_emu_store_insert_dual",
                "store_visual_memory_store_insert_dual",
                "store_conversation_memory_store_insert_dual",
                "emu_session_trigger",
                "automock_public_only_check",
                "column_not_dropped",
            )
        ),
    }


def render_md(report: Dict[str, Any]) -> str:
    lines = [
        "# TRIP_CHAIN_AUDIT",
        "",
        f"- **generated_at_utc:** `{report['generated_at_utc']}`",
        f"- **migration_step:** `{report.get('migration_step')}` (dual-write audit; no DROP)",
        f"- **checks:** `{report['n_ok']}/{report['n_checks']} ok`",
        f"- **drop_executed:** `{report.get('drop_executed')}`",
        f"- **ok:** `{report.get('ok')}`",
        "",
        "| ID | Title | OK | Detail |",
        "|----|-------|----|--------|",
    ]
    for i in report["items"]:
        lines.append(
            f"| `{i['id']}` | {i['title']} | {'✅' if i['ok'] else '❌'} | {i['detail']} |"
        )
    lines.extend(
        [
            "",
            "## Next",
            "1. Keep dual-write; observe ≥1 release.",
            "2. Stop writing trip_chain_id only after writers are session_id-first.",
            "3. DROP only after docs/robot/36 checklist — never in this audit.",
            "",
            "See docs/robot/40-TripChain-DualWrite-Audit.md",
            "",
        ]
    )
    return "\n".join(lines)


def write_artifacts(report: Dict[str, Any]) -> None:
    OUT_JSON.parent.mkdir(parents=True, exist_ok=True)
    OUT_JSON.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    OUT_MD.write_text(render_md(report), encoding="utf-8")


def main(argv: List[str] | None = None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--write", action="store_true")
    ap.add_argument("--json", action="store_true")
    args = ap.parse_args(argv)
    report = audit()
    if args.write:
        write_artifacts(report)
    if args.json:
        print(json.dumps(report, ensure_ascii=False, indent=2))
    else:
        print(render_md(report))
    return 0 if report.get("ok") else 1


if __name__ == "__main__":
    raise SystemExit(main())
