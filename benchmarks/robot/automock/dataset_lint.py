#!/usr/bin/env python3
"""Lint robot benchmark fixtures for schema completeness and uniqueness."""

from __future__ import annotations

import json
from pathlib import Path
from typing import Any, Dict, List, Tuple


REQUIRED_EVENT = ("context_id", "raw_text", "parsed_action", "place_id")
REQUIRED_QUERY = ("id", "question", "expected", "type")


def lint_suite(path: Path, data: Dict[str, Any]) -> List[str]:
    errors: List[str] = []
    if data.get("domain") != "robot":
        errors.append(f"{path.name}: domain must be 'robot'")
    if not data.get("suite"):
        errors.append(f"{path.name}: missing suite")
    sessions = data.get("sessions") or []
    if not sessions:
        errors.append(f"{path.name}: no sessions")
    seen_ctx = set()
    seen_qid = set()
    for si, session in enumerate(sessions):
        if not session.get("session_id"):
            errors.append(f"{path.name}: session[{si}] missing session_id")
        if not session.get("user_id"):
            errors.append(f"{path.name}: session[{si}] missing user_id")
        event_groups = [("events", session.get("events") or [])]
        if session.get("guest_events"):
            event_groups.append(("guest_events", session.get("guest_events") or []))
        for group_name, events in event_groups:
            for ei, ev in enumerate(events):
                for k in REQUIRED_EVENT:
                    if k not in ev or ev[k] in ("", None):
                        errors.append(
                            f"{path.name}: session[{si}].{group_name}[{ei}] missing {k}"
                        )
                cid = ev.get("context_id")
                if cid in seen_ctx:
                    errors.append(f"{path.name}: duplicate context_id {cid}")
                seen_ctx.add(cid)
        query_groups = [("queries", session.get("queries") or [])]
        if session.get("pre_purge_queries"):
            query_groups.append(("pre_purge_queries", session.get("pre_purge_queries") or []))
        all_queries = []
        for _, qs in query_groups:
            all_queries.extend(qs)
        if not all_queries:
            errors.append(f"{path.name}: session[{si}] has no queries")
        for group_name, qs in query_groups:
            for qi, q in enumerate(qs):
                for k in REQUIRED_QUERY:
                    if k not in q or q[k] in ("", None):
                        errors.append(
                            f"{path.name}: session[{si}].{group_name}[{qi}] missing {k}"
                        )
                qid = q.get("id")
                key = f"{session.get('session_id')}:{qid}"
                if key in seen_qid:
                    errors.append(f"{path.name}: duplicate query id {key}")
                seen_qid.add(key)
    return errors


def lint_dir(data_dir: Path) -> Tuple[bool, Dict[str, Any]]:
    files = sorted(data_dir.glob("*.json"))
    all_errors: List[str] = []
    total_events = 0
    total_queries = 0
    for path in files:
        data = json.loads(path.read_text(encoding="utf-8"))
        all_errors.extend(lint_suite(path, data))
        for session in data.get("sessions") or []:
            total_events += len(session.get("events") or [])
            total_events += len(session.get("guest_events") or [])
            total_queries += len(session.get("queries") or [])
            total_queries += len(session.get("pre_purge_queries") or [])
    return len(all_errors) == 0, {
        "files": len(files),
        "total_events": total_events,
        "total_queries": total_queries,
        "errors": all_errors,
    }
