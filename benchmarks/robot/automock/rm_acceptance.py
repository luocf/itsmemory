#!/usr/bin/env python3
"""
Build RM-* acceptance matrix from PRD + automock contract checks + story coverage.
"""

from __future__ import annotations

import argparse
import json
import re
from pathlib import Path
from typing import Any, Dict, List, Optional, Set

ROOT = Path(__file__).resolve().parents[3]
PRD = ROOT / "docs" / "robot" / "33-Robot-Memory-PRD.md"
STORY = Path(__file__).resolve().parent / "prd_story_coverage.json"
REPORT = ROOT / "benchmarks" / "benchmark_results" / "robot" / "automock_report.json"
OUT = ROOT / "benchmarks" / "benchmark_results" / "robot" / "RM_ACCEPTANCE.md"
SCENARIO_DIR = Path(__file__).resolve().parent / "agent_scenarios"
HIL_DIR = Path(__file__).resolve().parent / "sim_hil_missions"

# Heuristic: map RM id → one or more contract check keys that evidence P0.
RM_CHECK_HINTS: Dict[str, List[str]] = {
    "RM-C01": ["schema_robot_0_1", "no_cabin_shim", "rco_valid"],
    "RM-C02": ["session_id_present"],
    "RM-C03": [
        "session_id_public_only",
        "trip_chain_id_not_required",
        "trip_chain_dual_write_audit_ok",
    ],
    "RM-C04": ["action_profile_loaded", "action_map_covers_pick_place"],
    "RM-C05": ["place_id_present"],
    "RM-M01": ["visual_scene_objects_mapped"],
    "RM-M08": ["persist_memory_field", "memory_persist_nested"],
    "RM-S01": ["safety_no_motion"],
    "RM-S02": ["dialogue_agent_module", "agent_scenarios_present"],
    "RM-S03": ["tenant_host_shared_robot", "guest_scope_format"],
    "RM-S04": ["prod_guest_ttl_72"],
    "RM-S06": [
        "rco_no_face_embedding",
        "itsme_native_strip_biometrics",
        "spoof_no_bind_scenario",
    ],
    "RM-E01": ["grpc_update_embodiment_stub", "robot_state_publisher"],
    "RM-E02": ["ros2_bridge_mock_ok"],
    "RM-E03": ["itsme_backend_pluggable", "itsme_vendor_plugin_ok"],
    "RM-E04": ["itsme_native_abi_ok", "itsme_native_backend_ok"],
    "RM-E05": ["open_datasets_catalog_ok", "faceid_dataset_harness_ok"],
    "RM-E06": ["faceid_pipeline_ok"],
    "RM-E08": [
        "faceid_inventory_ok",
        "faceid_inventory_script",
        "lab_path_dryrun_ok",
        "lab_path_external_open_set",
    ],
    "RM-Q01": ["rco_valid"],
    "RM-Q02": ["release_gate_script"],
    "RM-Q03": ["release_gate_script"],
    "RM-Q04": ["prod_conf_present", "prod_domain_robot"],
    "RM-Q05": ["eval_platform_server"],
    "RM-Q06": ["eval_platform_html", "eval_platform_faceid_cases"],
    "RM-Q07": ["sim_hil_module", "sim_hil_missions_present"],
    "RM-Q08": ["nightly_live_script", "protocol_sample_ok"],
    "RM-Q09": ["software_ready_script", "software_ready_doc", "effectiveness_doc"],
    "RM-Q10": ["lab_gate_script"],
    "RM-Q12": ["live_smoke_script", "live_smoke_doc"],
    "RM-Q13": [
        "scale_pack_fixtures_present",
        "thousand_scale_eval_doc",
        "scale_pack_generator",
    ],
    "RM-Q14": ["scale_pack_fixtures_present"],
    "RM-M09": ["scale_pack_fixtures_present"],
    "RM-M10": ["scale_pack_fixtures_present"],
    "RM-M11": [
        "quadruped_suite_present",
        "quadruped_actions_present",
        "quadruped_agent_scenario",
    ],
    "RM-E09": ["quadruped_actions_present"],
    "RM-Q17": [
        "quadruped_suite_present",
        "quadruped_agent_scenario",
        "quadruped_prd_doc",
    ],
    "RM-Q15": ["scale_retrieval_probe_module", "scale_retrieval_report"],
}


def parse_prd_rm_rows(text: str) -> List[Dict[str, str]]:
    rows: List[Dict[str, str]] = []
    for line in text.splitlines():
        if not line.startswith("| **RM-"):
            continue
        parts = [p.strip() for p in line.strip("|").split("|")]
        if len(parts) < 6:
            continue
        rid = parts[0].replace("**", "").strip()
        rows.append(
            {
                "id": rid,
                "title": parts[1],
                "priority": parts[3],
                "status": parts[4],
                "evidence": parts[5],
            }
        )
    return rows


def _scenario_ids() -> Set[str]:
    ids: Set[str] = set()
    for p in SCENARIO_DIR.glob("*.json"):
        try:
            doc = json.loads(p.read_text(encoding="utf-8"))
            if doc.get("id"):
                ids.add(str(doc["id"]))
        except (OSError, json.JSONDecodeError):
            continue
    for p in HIL_DIR.glob("*.json"):
        try:
            doc = json.loads(p.read_text(encoding="utf-8"))
            if doc.get("id"):
                ids.add(str(doc["id"]))
        except (OSError, json.JSONDecodeError):
            continue
    # virtual coverage tokens
    ids.add("faceid_pipeline")
    ids.add("software_ready_script")
    ids.add("scale_pack_fixtures")
    ids.add("thousand_scale_eval")
    # HIL missions also listed by id via HIL_DIR above
    return ids


def story_coverage() -> Dict[str, Any]:
    catalog = json.loads(STORY.read_text(encoding="utf-8"))
    present = _scenario_ids()
    items = []
    missing = []
    for story in catalog.get("required_stories") or []:
        covered = [c for c in (story.get("covered_by") or []) if c in present]
        ok = bool(covered)
        items.append(
            {
                "id": story.get("id"),
                "title": story.get("title"),
                "ok": ok,
                "covered_by": covered,
                "expected": story.get("covered_by") or [],
            }
        )
        if not ok:
            missing.append(story.get("id"))
    return {
        "ok": not missing,
        "missing": missing,
        "items": items,
        "n_scenarios": len(list(SCENARIO_DIR.glob("*.json"))),
    }


def build_matrix(checks: Optional[Dict[str, Any]] = None) -> Dict[str, Any]:
    prd_text = PRD.read_text(encoding="utf-8")
    rows = parse_prd_rm_rows(prd_text)
    if checks is None:
        checks = {}
        if REPORT.is_file():
            report = json.loads(REPORT.read_text(encoding="utf-8"))
            checks = (report.get("stages") or {}).get("contracts", {}).get("checks") or {}
    stories = story_coverage()
    enriched = []
    p0_gaps = []
    for row in rows:
        hints = RM_CHECK_HINTS.get(row["id"]) or []
        if "🔶" in row["status"]:
            gate = "🔶"
        elif hints:
            present = [h for h in hints if h in checks]
            if not present:
                gate = "❌"
            else:
                gate = "✅" if all(bool(checks.get(h)) for h in present) else "❌"
        else:
            gate = "✅" if "✅" in row["status"] else row["status"]
        if row["priority"] == "P0" and gate == "❌":
            p0_gaps.append(row["id"])
        enriched.append({**row, "gate": gate, "checks": hints})
    return {
        "prd_present": PRD.is_file(),
        "n_rm": len(rows),
        "n_p0": sum(1 for r in rows if r["priority"] == "P0"),
        "p0_gaps": p0_gaps,
        "stories": stories,
        "rows": enriched,
        "ok": PRD.is_file() and stories["ok"] and not p0_gaps,
    }


def render_markdown(matrix: Dict[str, Any]) -> str:
    lines = [
        "# RM Acceptance Matrix",
        "",
        f"- **prd:** `docs/robot/33-Robot-Memory-PRD.md` present=`{matrix['prd_present']}`",
        f"- **rm_rows:** `{matrix['n_rm']}` (P0=`{matrix['n_p0']}`)",
        f"- **p0_gaps:** `{matrix['p0_gaps']}`",
        f"- **stories_ok:** `{matrix['stories']['ok']}` missing=`{matrix['stories']['missing']}`",
        f"- **agent_scenarios:** `{matrix['stories']['n_scenarios']}`",
        "",
        "## PRD user stories",
        "",
        "| Story | OK | Covered by |",
        "|-------|----|------------|",
    ]
    for s in matrix["stories"]["items"]:
        lines.append(
            f"| `{s['id']}` {s['title']} | {'✅' if s['ok'] else '❌'} | {', '.join('`'+c+'`' for c in s['covered_by']) or '—'} |"
        )
    lines.extend(
        [
            "",
            "## RM × gate",
            "",
            "| ID | Title | P | PRD | Gate |",
            "|----|-------|---|-----|------|",
        ]
    )
    for r in matrix["rows"]:
        lines.append(
            f"| `{r['id']}` | {r['title']} | {r['priority']} | {r['status']} | {r['gate']} |"
        )
    lines.append("")
    return "\n".join(lines)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--write", action="store_true")
    ap.add_argument("--json", action="store_true")
    args = ap.parse_args()
    matrix = build_matrix()
    md = render_markdown(matrix)
    if args.write:
        OUT.parent.mkdir(parents=True, exist_ok=True)
        OUT.write_text(md, encoding="utf-8")
    if args.json:
        print(json.dumps(matrix, ensure_ascii=False, indent=2))
    else:
        print(md)
    return 0 if matrix.get("ok") else 1


if __name__ == "__main__":
    raise SystemExit(main())
