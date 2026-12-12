#!/usr/bin/env python3
"""
Case catalog for MemStone Eval Platform.

Merges fixture definitions (datasets / agent scenarios / Sim HIL missions)
with latest execution results so the UI can show process + effect per case.
"""

from __future__ import annotations

import json
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple

ROOT = Path(__file__).resolve().parents[3]
AUTO = ROOT / "benchmarks" / "robot" / "automock"
DATA_DIR = ROOT / "data" / "benchmarks" / "robot"
OUT_DIR = ROOT / "benchmarks" / "benchmark_results" / "robot"
REPORT_PATH = OUT_DIR / "automock_report.json"
SIM_HIL_REPORT = OUT_DIR / "sim_hil_report.json"
SCENARIO_DIR = AUTO / "agent_scenarios"
MISSION_DIR = AUTO / "sim_hil_missions"


def _load_json(path: Path) -> Any:
    if not path.is_file():
        return None
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return None


def _status_from_bool(ok: Optional[bool], *, ran: bool) -> str:
    if not ran:
        return "pending"
    if ok is True:
        return "pass"
    if ok is False:
        return "fail"
    return "unknown"


def _live_suite_index(report: Dict[str, Any]) -> Dict[str, Any]:
    live = (report.get("stages") or {}).get("live") or {}
    suites = live.get("suites") or {}
    by_name: Dict[str, Any] = {}
    for key, val in suites.items():
        # keys may be filename or suite name
        by_name[str(key)] = val
        if isinstance(val, dict) and val.get("suite"):
            by_name[str(val["suite"])] = val
    return by_name


def _agent_result_index(report: Dict[str, Any]) -> Tuple[Dict[str, Any], Dict[str, Any]]:
    agent = (report.get("stages") or {}).get("agent_harness") or {}
    offline = {s.get("id"): s for s in ((agent.get("offline") or {}).get("scenarios") or []) if s.get("id")}
    live_block = agent.get("live") or ((report.get("stages") or {}).get("live") or {}).get("agent_harness") or {}
    live = {s.get("id"): s for s in (live_block.get("scenarios") or live_block.get("turns") or []) if isinstance(s, dict) and s.get("id")}
    # live suite shape from dialogue_agent.run_live_suite
    if not live and isinstance(live_block, dict):
        for s in live_block.get("scenarios") or []:
            if s.get("id"):
                live[s["id"]] = s
    return offline, live


def _hil_result_index(report: Dict[str, Any], hil_file: Dict[str, Any]) -> Tuple[Dict[str, Any], Dict[str, Any]]:
    hil = (report.get("stages") or {}).get("sim_hil") or {}
    offline = {m.get("id"): m for m in ((hil.get("offline") or {}).get("missions") or []) if m.get("id")}
    live_block = hil.get("live") or ((report.get("stages") or {}).get("live") or {}).get("sim_hil") or hil_file or {}
    live = {}
    for m in live_block.get("missions") or []:
        if isinstance(m, dict) and m.get("id"):
            live[m["id"]] = m
    return offline, live


def list_dataset_cases(report: Optional[Dict[str, Any]] = None) -> List[Dict[str, Any]]:
    report = report if report is not None else (_load_json(REPORT_PATH) or {})
    live_idx = _live_suite_index(report)
    cases: List[Dict[str, Any]] = []
    if not DATA_DIR.is_dir():
        return cases
    for path in sorted(DATA_DIR.glob("*.json")):
        doc = _load_json(path)
        if not isinstance(doc, dict):
            continue
        suite = str(doc.get("suite") or path.stem)
        sessions = doc.get("sessions") or []
        n_events = 0
        n_queries = 0
        for sess in sessions:
            n_events += len(sess.get("events") or []) + len(sess.get("guest_events") or [])
            n_queries += len(sess.get("queries") or []) + len(sess.get("pre_purge_queries") or [])
        live = live_idx.get(path.name) or live_idx.get(suite)
        score = None
        ran = False
        ok: Optional[bool] = None
        if isinstance(live, dict) and "overall_score" in live:
            ran = True
            score = float(live.get("overall_score") or 0.0)
            ok = score >= 0.99 or score >= 1.0 - 1e-9
            # soft: any completed live counts; mark fail only if score clearly low
            if score < 0.8:
                ok = False
            elif score >= 0.8:
                ok = True
        cases.append(
            {
                "kind": "dataset",
                "id": suite,
                "file": path.name,
                "title": suite,
                "description": f"inspired_by={doc.get('inspired_by') or []}",
                "status": _status_from_bool(ok, ran=ran),
                "summary": {
                    "sessions": len(sessions),
                    "events": n_events,
                    "queries": n_queries,
                    "overall_score": score,
                    "protocol": doc.get("protocol"),
                },
            }
        )
    return cases


def get_dataset_case(case_id: str, report: Optional[Dict[str, Any]] = None) -> Optional[Dict[str, Any]]:
    report = report if report is not None else (_load_json(REPORT_PATH) or {})
    live_idx = _live_suite_index(report)
    path = None
    doc = None
    for p in sorted(DATA_DIR.glob("*.json")):
        d = _load_json(p)
        if not isinstance(d, dict):
            continue
        suite = str(d.get("suite") or p.stem)
        if suite == case_id or p.stem == case_id or p.name == case_id:
            path, doc = p, d
            break
    if doc is None or path is None:
        return None

    live = live_idx.get(path.name) or live_idx.get(str(doc.get("suite")))
    live_sessions = {}
    if isinstance(live, dict):
        for s in live.get("sessions") or []:
            live_sessions[s.get("session_id")] = s

    process: List[Dict[str, Any]] = []
    effects: List[Dict[str, Any]] = []
    for sess in doc.get("sessions") or []:
        sid = sess.get("session_id")
        live_sess = live_sessions.get(sid) or {}
        for ev in sess.get("events") or []:
            process.append(
                {
                    "phase": "encode",
                    "session_id": sid,
                    "step_id": ev.get("context_id"),
                    "action": ev.get("parsed_action"),
                    "place_id": ev.get("place_id"),
                    "raw_text": ev.get("raw_text"),
                    "nearby_objects": ev.get("nearby_objects"),
                }
            )
        for ev in sess.get("guest_events") or []:
            process.append(
                {
                    "phase": "encode_guest",
                    "session_id": sid,
                    "step_id": ev.get("context_id"),
                    "action": ev.get("parsed_action"),
                    "place_id": ev.get("place_id"),
                    "raw_text": ev.get("raw_text"),
                    "role": "guest",
                }
            )
        detail_by_qid = {d.get("id"): d for d in (live_sess.get("details") or []) if d.get("id")}
        for q in (sess.get("pre_purge_queries") or []) + (sess.get("queries") or []):
            det = detail_by_qid.get(q.get("id")) or {}
            effects.append(
                {
                    "query_id": q.get("id"),
                    "session_id": sid,
                    "question": q.get("question"),
                    "expected": q.get("expected"),
                    "type": q.get("type"),
                    "hit": det.get("hit"),
                    "retrieved": det.get("retrieved"),
                    "ran": bool(det),
                }
            )
        if live_sess:
            process.append(
                {
                    "phase": "live_session_result",
                    "session_id": sid,
                    "emus_created": live_sess.get("emus_created"),
                    "score": live_sess.get("score"),
                    "correct": live_sess.get("correct"),
                    "total": live_sess.get("total"),
                    "protocol": live_sess.get("protocol"),
                }
            )

    score = live.get("overall_score") if isinstance(live, dict) else None
    ran = score is not None
    ok = None
    if ran:
        ok = float(score) >= 0.8
    return {
        "kind": "dataset",
        "id": str(doc.get("suite") or path.stem),
        "file": path.name,
        "title": str(doc.get("suite") or path.stem),
        "description": doc.get("inspired_by"),
        "status": _status_from_bool(ok, ran=ran),
        "definition": {
            "suite": doc.get("suite"),
            "domain": doc.get("domain"),
            "protocol": doc.get("protocol"),
            "inspired_by": doc.get("inspired_by"),
            "session_count": len(doc.get("sessions") or []),
        },
        "process": process,
        "effects": effects,
        "execution": {
            "live": live if isinstance(live, dict) else None,
            "overall_score": score,
        },
    }


def list_agent_cases(report: Optional[Dict[str, Any]] = None) -> List[Dict[str, Any]]:
    report = report if report is not None else (_load_json(REPORT_PATH) or {})
    offline_idx, live_idx = _agent_result_index(report)
    cases: List[Dict[str, Any]] = []
    if not SCENARIO_DIR.is_dir():
        return cases
    for path in sorted(SCENARIO_DIR.glob("*.json")):
        doc = _load_json(path)
        if not isinstance(doc, dict):
            continue
        cid = str(doc.get("id") or path.stem)
        off = offline_idx.get(cid)
        live = live_idx.get(cid)
        ran = bool(off or live)
        ok = None
        if live is not None:
            ok = bool(live.get("passed"))
        elif off is not None:
            ok = bool(off.get("passed"))
        cases.append(
            {
                "kind": "agent",
                "id": cid,
                "file": path.name,
                "title": cid,
                "description": doc.get("description") or "",
                "status": _status_from_bool(ok, ran=ran),
                "summary": {
                    "turns": len(doc.get("turns") or []),
                    "offline_passed": None if off is None else off.get("passed"),
                    "live_passed": None if live is None else live.get("passed"),
                },
            }
        )
    return cases


def get_agent_case(case_id: str, report: Optional[Dict[str, Any]] = None) -> Optional[Dict[str, Any]]:
    report = report if report is not None else (_load_json(REPORT_PATH) or {})
    offline_idx, live_idx = _agent_result_index(report)
    doc = None
    path = None
    for p in sorted(SCENARIO_DIR.glob("*.json")):
        d = _load_json(p)
        if isinstance(d, dict) and (d.get("id") == case_id or p.stem == case_id):
            doc, path = d, p
            break
    if doc is None:
        return None

    off = offline_idx.get(str(doc.get("id")))
    live = live_idx.get(str(doc.get("id")))
    off_turns = {t.get("id"): t for t in ((off or {}).get("turns") or [])}
    live_turns = {t.get("id"): t for t in ((live or {}).get("turns") or [])}

    process: List[Dict[str, Any]] = []
    effects: List[Dict[str, Any]] = []
    for turn in doc.get("turns") or []:
        tid = turn.get("id")
        policy = turn.get("policy") or {}
        expect = turn.get("expect") or {}
        ot = off_turns.get(tid) or {}
        lt = live_turns.get(tid) or {}
        process.append(
            {
                "phase": "agent_turn",
                "step_id": tid,
                "utterance": turn.get("utterance"),
                "policy": policy,
                "place_id": turn.get("place_id"),
                "parsed_action": turn.get("parsed_action"),
                "plan_rpcs": ot.get("plan_rpcs") or lt.get("rpcs"),
                "expect_rpc": expect.get("rpc"),
                "offline_ok": ot.get("ok"),
                "live_ok": lt.get("ok"),
            }
        )
        effects.append(
            {
                "step_id": tid,
                "expect": expect,
                "offline_errors": ot.get("errors") or [],
                "live_errors": lt.get("errors") or [],
                "emu_id": lt.get("emu_id"),
                "decision_path": lt.get("decision_path"),
                "retrieved": lt.get("retrieved"),
                "offline_ok": ot.get("ok"),
                "live_ok": lt.get("ok"),
                "ran_offline": bool(ot),
                "ran_live": bool(lt),
            }
        )

    ok = None
    ran = bool(off or live)
    if live is not None:
        ok = bool(live.get("passed"))
    elif off is not None:
        ok = bool(off.get("passed"))

    return {
        "kind": "agent",
        "id": doc.get("id"),
        "file": path.name if path else None,
        "title": doc.get("id"),
        "description": doc.get("description"),
        "status": _status_from_bool(ok, ran=ran),
        "definition": {
            "session_id": doc.get("session_id"),
            "home_id": doc.get("home_id"),
            "robot_id": doc.get("robot_id"),
            "user_id": doc.get("user_id"),
            "role": doc.get("role"),
        },
        "process": process,
        "effects": effects,
        "execution": {"offline": off, "live": live},
    }


def list_hil_cases(report: Optional[Dict[str, Any]] = None) -> List[Dict[str, Any]]:
    report = report if report is not None else (_load_json(REPORT_PATH) or {})
    hil_file = _load_json(SIM_HIL_REPORT) or {}
    offline_idx, live_idx = _hil_result_index(report, hil_file if isinstance(hil_file, dict) else {})
    cases: List[Dict[str, Any]] = []
    if not MISSION_DIR.is_dir():
        return cases
    for path in sorted(MISSION_DIR.glob("*.json")):
        doc = _load_json(path)
        if not isinstance(doc, dict):
            continue
        cid = str(doc.get("id") or path.stem)
        off = offline_idx.get(cid)
        live = live_idx.get(cid)
        ran = bool(off or live)
        ok = None
        if live is not None:
            ok = bool(live.get("passed"))
        elif off is not None:
            ok = bool(off.get("passed"))
        cases.append(
            {
                "kind": "sim_hil",
                "id": cid,
                "file": path.name,
                "title": cid,
                "description": doc.get("description") or "",
                "status": _status_from_bool(ok, ran=ran),
                "summary": {
                    "steps": len(doc.get("steps") or []),
                    "offline_passed": None if off is None else off.get("passed"),
                    "live_passed": None if live is None else live.get("passed"),
                },
            }
        )
    return cases


def get_hil_case(case_id: str, report: Optional[Dict[str, Any]] = None) -> Optional[Dict[str, Any]]:
    report = report if report is not None else (_load_json(REPORT_PATH) or {})
    hil_file = _load_json(SIM_HIL_REPORT) or {}
    offline_idx, live_idx = _hil_result_index(report, hil_file if isinstance(hil_file, dict) else {})
    doc = None
    path = None
    for p in sorted(MISSION_DIR.glob("*.json")):
        d = _load_json(p)
        if isinstance(d, dict) and (d.get("id") == case_id or p.stem == case_id):
            doc, path = d, p
            break
    if doc is None:
        return None

    off = offline_idx.get(str(doc.get("id")))
    live = live_idx.get(str(doc.get("id")))
    live_steps = {s.get("id"): s for s in ((live or {}).get("steps") or []) if isinstance(s, dict)}

    process: List[Dict[str, Any]] = []
    effects: List[Dict[str, Any]] = []
    for step in doc.get("steps") or []:
        sid = step.get("id")
        st = step.get("type")
        ls = live_steps.get(sid) or {}
        process.append(
            {
                "phase": st,
                "step_id": sid,
                "definition": {
                    k: step.get(k)
                    for k in ("state", "turn", "expect", "session_id", "user_id", "ms")
                    if k in step
                },
                "live_ok": ls.get("ok"),
            }
        )
        effects.append(
            {
                "step_id": sid,
                "type": st,
                "expect": step.get("expect"),
                "ok": ls.get("ok") if ls else (None if live is None else None),
                "errors": ls.get("errors") or [],
                "detail": ls.get("detail"),
                "ran_live": bool(ls),
                "offline_mission_passed": None if off is None else off.get("passed"),
            }
        )

    ok = None
    ran = bool(off or live)
    if live is not None:
        ok = bool(live.get("passed"))
    elif off is not None:
        ok = bool(off.get("passed"))

    return {
        "kind": "sim_hil",
        "id": doc.get("id"),
        "file": path.name if path else None,
        "title": doc.get("id"),
        "description": doc.get("description"),
        "status": _status_from_bool(ok, ran=ran),
        "definition": {
            "session_id": doc.get("session_id"),
            "home_id": doc.get("home_id"),
            "robot_id": doc.get("robot_id"),
            "fail_fast": doc.get("fail_fast"),
        },
        "process": process,
        "effects": effects,
        "execution": {"offline": off, "live": live},
    }


def build_catalog(report: Optional[Dict[str, Any]] = None) -> Dict[str, Any]:
    report = report if report is not None else (_load_json(REPORT_PATH) or {})
    datasets = list_dataset_cases(report)
    agents = list_agent_cases(report)
    hil = list_hil_cases(report)

    def _count(items: List[Dict[str, Any]]) -> Dict[str, int]:
        c = {"total": len(items), "pass": 0, "fail": 0, "pending": 0, "unknown": 0}
        for it in items:
            st = it.get("status") or "unknown"
            c[st] = c.get(st, 0) + 1
        return c

    return {
        "generated_from_report": bool(report),
        "report_passed": report.get("passed") if report else None,
        "counts": {
            "dataset": _count(datasets),
            "agent": _count(agents),
            "sim_hil": _count(hil),
        },
        "cases": {
            "dataset": datasets,
            "agent": agents,
            "sim_hil": hil,
        },
    }


def get_case(kind: str, case_id: str, report: Optional[Dict[str, Any]] = None) -> Optional[Dict[str, Any]]:
    report = report if report is not None else (_load_json(REPORT_PATH) or {})
    if kind == "dataset":
        return get_dataset_case(case_id, report)
    if kind == "agent":
        return get_agent_case(case_id, report)
    if kind in ("sim_hil", "hil"):
        return get_hil_case(case_id, report)
    return None
