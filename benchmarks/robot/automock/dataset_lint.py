#!/usr/bin/env python3
"""Lint robot benchmark fixtures for schema completeness and consistency."""

from __future__ import annotations

import json
import sys
from pathlib import Path
from typing import Any, Dict, List, Set, Tuple

_ROBOT = Path(__file__).resolve().parents[1]
if str(_ROBOT) not in sys.path:
    sys.path.insert(0, str(_ROBOT))

from rco_builder import ACTION_MAP  # noqa: E402

REQUIRED_EVENT = ("context_id", "raw_text", "parsed_action", "place_id")
REQUIRED_QUERY = ("id", "question", "expected", "type")
REQUIRED_SESSION = ("session_id", "user_id", "home_id", "robot_id")
ABSENT_TYPES = {"privacy_absent", "cross_tenant_absent"}
KNOWN_QUERY_TYPES = {
    "fact_recall",
    "spatial_recall",
    "spatial_multihop",
    "preference_recall",
    "preference",
    "preference_update",
    "persona_recall",
    "persona_consistency",
    "knowledge_update",
    "skill_hint",
    "safety",
    "session_continuity",
    "session_recall",
    "privacy_absent",
    "cross_tenant_absent",
    "visual_locate",
    "mission_summary",
    "multi_hop",
    "object_locate",
    "isolation",
    "guest_ttl",
    "share",
    "other",
}


def _load_known_actions() -> Set[str]:
    actions = set(ACTION_MAP.keys())
    profile = Path(__file__).resolve().parents[3] / "config" / "profiles" / "robot_actions.json"
    if profile.is_file():
        try:
            data = json.loads(profile.read_text(encoding="utf-8"))
            for item in data.get("actions") or []:
                if item.get("id"):
                    actions.add(str(item["id"]))
        except (OSError, json.JSONDecodeError):
            pass
    actions.update({"VOICE_COMMAND", "SYSTEM_ALERT", "UNKNOWN"})
    return actions


KNOWN_ACTIONS = _load_known_actions()


def lint_event(path: Path, si: int, group_name: str, ei: int, ev: Dict[str, Any]) -> List[str]:
    errors: List[str] = []
    prefix = f"{path.name}: session[{si}].{group_name}[{ei}]"
    for k in REQUIRED_EVENT:
        if k not in ev or ev[k] in ("", None):
            errors.append(f"{prefix} missing {k}")
    action = ev.get("parsed_action")
    if action and action not in KNOWN_ACTIONS:
        errors.append(f"{prefix} unknown parsed_action={action}")
    role = ev.get("role")
    if role is not None and role not in ("host", "guest"):
        errors.append(f"{prefix} invalid role={role}")
    vos = ev.get("visual_objects")
    if vos is not None:
        if not isinstance(vos, list):
            errors.append(f"{prefix} visual_objects must be list")
        else:
            for vi, vo in enumerate(vos):
                if not isinstance(vo, dict):
                    errors.append(f"{prefix} visual_objects[{vi}] must be object")
                    continue
                if not (vo.get("display_name") or vo.get("object_type") or vo.get("name")):
                    errors.append(f"{prefix} visual_objects[{vi}] missing name/type")
    return errors


def lint_query(path: Path, si: int, group_name: str, qi: int, q: Dict[str, Any]) -> List[str]:
    errors: List[str] = []
    prefix = f"{path.name}: session[{si}].{group_name}[{qi}]"
    for k in REQUIRED_QUERY:
        if k not in q or q[k] in ("", None):
            # expected may be empty for absent-type only
            if k == "expected" and str(q.get("type") or "") in ABSENT_TYPES:
                continue
            errors.append(f"{prefix} missing {k}")
    qtype = str(q.get("type") or "")
    if qtype and qtype not in KNOWN_QUERY_TYPES:
        # soft: allow unknown but flag for review as warning-style error to keep gate tight
        errors.append(f"{prefix} unknown query type={qtype}")
    if qtype in ABSENT_TYPES:
        # for isolation/privacy, expected is the forbidden substring when present
        pass
    elif q.get("expected") in ("", None):
        errors.append(f"{prefix} expected must be non-empty for type={qtype}")
    if not str(q.get("question") or "").strip():
        errors.append(f"{prefix} question empty")
    as_role = q.get("as_role")
    if as_role is not None and as_role not in ("host", "guest"):
        errors.append(f"{prefix} invalid as_role={as_role}")
    return errors


def lint_suite(path: Path, data: Dict[str, Any]) -> List[str]:
    errors: List[str] = []
    if data.get("domain") != "robot":
        errors.append(f"{path.name}: domain must be 'robot'")
    if not data.get("suite"):
        errors.append(f"{path.name}: missing suite")
    sessions = data.get("sessions") or []
    if not sessions:
        errors.append(f"{path.name}: no sessions")
    seen_ctx: Set[str] = set()
    seen_qid: Set[str] = set()
    for si, session in enumerate(sessions):
        for k in REQUIRED_SESSION:
            if not session.get(k):
                # guest_ttl / multi may omit home on rare legacy; require going forward
                errors.append(f"{path.name}: session[{si}] missing {k}")
        role = session.get("role")
        if role is not None and role not in ("host", "guest"):
            errors.append(f"{path.name}: session[{si}] invalid role={role}")

        event_groups = [("events", session.get("events") or [])]
        if session.get("guest_events") is not None:
            event_groups.append(("guest_events", session.get("guest_events") or []))
        total_ev = 0
        for group_name, events in event_groups:
            if not isinstance(events, list):
                errors.append(f"{path.name}: session[{si}].{group_name} must be list")
                continue
            total_ev += len(events)
            for ei, ev in enumerate(events):
                if not isinstance(ev, dict):
                    errors.append(f"{path.name}: session[{si}].{group_name}[{ei}] not object")
                    continue
                errors.extend(lint_event(path, si, group_name, ei, ev))
                cid = ev.get("context_id")
                if cid:
                    if cid in seen_ctx:
                        errors.append(f"{path.name}: duplicate context_id {cid}")
                    seen_ctx.add(str(cid))
        if total_ev == 0:
            errors.append(f"{path.name}: session[{si}] has no events")

        query_groups = [("queries", session.get("queries") or [])]
        if session.get("pre_purge_queries") is not None:
            query_groups.append(("pre_purge_queries", session.get("pre_purge_queries") or []))
        all_queries: List[Dict[str, Any]] = []
        for group_name, qs in query_groups:
            if not isinstance(qs, list):
                errors.append(f"{path.name}: session[{si}].{group_name} must be list")
                continue
            all_queries.extend([q for q in qs if isinstance(q, dict)])
            for qi, q in enumerate(qs):
                if not isinstance(q, dict):
                    errors.append(f"{path.name}: session[{si}].{group_name}[{qi}] not object")
                    continue
                errors.extend(lint_query(path, si, group_name, qi, q))
                qid = q.get("id")
                key = f"{session.get('session_id')}:{qid}"
                if qid and key in seen_qid:
                    errors.append(f"{path.name}: duplicate query id {key}")
                if qid:
                    seen_qid.add(key)
        if not all_queries:
            errors.append(f"{path.name}: session[{si}] has no queries")
    return errors


def lint_dir(data_dir: Path) -> Tuple[bool, Dict[str, Any]]:
    files = sorted(data_dir.glob("*.json"))
    all_errors: List[str] = []
    total_events = 0
    total_queries = 0
    suites: Set[str] = set()
    for path in files:
        try:
            data = json.loads(path.read_text(encoding="utf-8"))
        except json.JSONDecodeError as exc:
            all_errors.append(f"{path.name}: invalid JSON ({exc})")
            continue
        suite = str(data.get("suite") or "")
        if suite:
            if suite in suites:
                all_errors.append(f"{path.name}: duplicate suite name {suite}")
            suites.add(suite)
        all_errors.extend(lint_suite(path, data))
        for session in data.get("sessions") or []:
            total_events += len(session.get("events") or [])
            total_events += len(session.get("guest_events") or [])
            total_queries += len(session.get("queries") or [])
            total_queries += len(session.get("pre_purge_queries") or [])
    return len(all_errors) == 0, {
        "files": len(files),
        "suites": len(suites),
        "total_events": total_events,
        "total_queries": total_queries,
        "errors": all_errors,
    }


if __name__ == "__main__":
    root = Path(__file__).resolve().parents[3]
    target = Path(sys.argv[1]) if len(sys.argv) > 1 else root / "data" / "benchmarks" / "robot"
    ok, stats = lint_dir(target)
    print(json.dumps({"passed": ok, **stats}, ensure_ascii=False, indent=2))
    raise SystemExit(0 if ok else 1)
