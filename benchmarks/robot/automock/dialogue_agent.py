#!/usr/bin/env python3
"""
Scripted dialogue Agent harness for Robot MemStone.

Agent owns: remember? / recall when?
Memory OS owns: encoding, CAR retrieval mechanics, forgetting.
"""

from __future__ import annotations

import json
import sys
from dataclasses import dataclass, field
from pathlib import Path
from typing import Any, Dict, List, Optional, Sequence

_ROBOT = Path(__file__).resolve().parents[1]
if str(_ROBOT) not in sys.path:
    sys.path.insert(0, str(_ROBOT))

from rco_builder import build_rco, rco_to_uco_json, validate_rco_required  # noqa: E402
from tenant_policy import scoped_user_id  # noqa: E402

SCENARIO_DIR = Path(__file__).resolve().parent / "agent_scenarios"
VALID_RECALL = {"never", "always", "if_needed"}
VALID_DECISION_PATHS = {
    "SKILL_FAST_PATH",
    "PREDICTION_ERROR",
    "COGNITIVE_OFFLOADING",
    "NORMAL_RETRIEVAL",
}


@dataclass
class TurnPlan:
    rpcs: List[str] = field(default_factory=list)
    remember: bool = False
    recall: str = "never"
    end_session: bool = False
    start_session: bool = False
    clear_memories: bool = False
    persist_memory: bool = True


@dataclass
class TurnResult:
    turn_id: str
    plan: TurnPlan
    emu_id: str = ""
    retrieved_text: str = ""
    retrieved_snippets: List[str] = field(default_factory=list)
    decision_path: str = ""
    errors: List[str] = field(default_factory=list)
    ok: bool = True


def load_scenarios(directory: Path = SCENARIO_DIR) -> List[Dict[str, Any]]:
    scenarios: List[Dict[str, Any]] = []
    if not directory.is_dir():
        return scenarios
    for path in sorted(directory.glob("*.json")):
        doc = json.loads(path.read_text(encoding="utf-8"))
        doc["_path"] = str(path)
        scenarios.append(doc)
    return scenarios


def validate_scenario(doc: Dict[str, Any]) -> List[str]:
    errs: List[str] = []
    if not doc.get("id"):
        errs.append("missing id")
    if not doc.get("session_id"):
        errs.append("missing session_id")
    turns = doc.get("turns")
    if not isinstance(turns, list) or not turns:
        errs.append("turns must be non-empty list")
        return errs
    for i, turn in enumerate(turns):
        tid = turn.get("id") or f"turn[{i}]"
        if not turn.get("utterance"):
            errs.append(f"{tid}: missing utterance")
        policy = turn.get("policy") or {}
        if "remember" not in policy:
            errs.append(f"{tid}: policy.remember required")
        recall = str(policy.get("recall", "never"))
        if recall not in VALID_RECALL:
            errs.append(f"{tid}: recall must be one of {sorted(VALID_RECALL)}")
        expect = turn.get("expect") or {}
        if "rpc" in expect and not isinstance(expect["rpc"], list):
            errs.append(f"{tid}: expect.rpc must be list")
        if "decision_path_in" in expect:
            allowed = expect.get("decision_path_in")
            if not isinstance(allowed, list) or not allowed:
                errs.append(f"{tid}: decision_path_in must be non-empty list")
            elif any(p not in VALID_DECISION_PATHS for p in allowed):
                errs.append(f"{tid}: decision_path_in has unknown path")
        as_role = turn.get("as_role")
        if as_role is not None and as_role not in ("host", "guest"):
            errs.append(f"{tid}: invalid as_role")
    return errs


def plan_turn(policy: Dict[str, Any]) -> TurnPlan:
    """Map Agent policy → RPC sequence (control surface under test)."""
    remember = bool(policy.get("remember", False))
    recall = str(policy.get("recall", "never"))
    end_session = bool(policy.get("end_session", False))
    start_session = bool(policy.get("start_session", False))
    clear_memories = bool(policy.get("clear_memories", False))
    rpcs: List[str] = []
    persist_memory = True

    # Session lifecycle / forget before encode-recall (Agent control surface).
    if clear_memories:
        rpcs.append("ClearMemories")
    if start_session:
        rpcs.append("OnSessionStart")

    # Explicit recall before optional write (common Q&A pattern).
    if recall == "always":
        rpcs.append("RetrieveMemory")

    if remember:
        rpcs.append("ProcessContext")
        persist_memory = True
        # if_needed with remember: Central Executive may retrieve inside ProcessContext
    elif recall == "if_needed":
        # Query/route via ProcessContext without LTM persist (persist_memory=false).
        rpcs.append("ProcessContext")
        persist_memory = False

    if end_session:
        rpcs.append("OnSessionEnd")

    return TurnPlan(
        rpcs=rpcs,
        remember=remember,
        recall=recall,
        end_session=end_session,
        start_session=start_session,
        clear_memories=clear_memories,
        persist_memory=persist_memory,
    )


def check_turn_surface(turn: Dict[str, Any], expect: Dict[str, Any]) -> List[str]:
    """Surface constraints independent of RPC plan (e.g. spoof → no face bind)."""
    errs: List[str] = []
    if expect.get("forbid_face_bind"):
        if turn.get("face_id"):
            errs.append("forbid_face_bind violated: face_id present")
        details = turn.get("passenger_details")
        if details:
            errs.append("forbid_face_bind violated: passenger_details present")
    return errs


def check_plan_against_expect(plan: TurnPlan, expect: Dict[str, Any]) -> List[str]:
    errs: List[str] = []
    if "rpc" in expect:
        want = list(expect["rpc"])
        if plan.rpcs != want:
            errs.append(f"rpc mismatch: got {plan.rpcs} want {want}")
    if expect.get("no_write"):
        # no_write allows ProcessContext only when persist_memory=false
        if "ProcessContext" in plan.rpcs and plan.persist_memory:
            errs.append("no_write violated: ProcessContext would persist")
    if expect.get("must_write") and (
        "ProcessContext" not in plan.rpcs or not plan.persist_memory
    ):
        errs.append("must_write violated: persisting ProcessContext missing")
    if expect.get("must_recall") and "RetrieveMemory" not in plan.rpcs:
        # Implicit recall via ProcessContext(persist=false) also counts when flagged
        if not (
            expect.get("allow_implicit_recall")
            and "ProcessContext" in plan.rpcs
            and not plan.persist_memory
        ):
            errs.append("must_recall violated: RetrieveMemory missing")
    if expect.get("persist_false") and plan.persist_memory:
        errs.append("persist_false violated")
    if expect.get("persist_true") and not plan.persist_memory:
        errs.append("persist_true violated")
    return errs


class DialogueAgent:
    """Scripted Agent: decides remember/recall, then drives NeuroMem client."""

    def __init__(self, client: Any = None):
        self.client = client
        self.trace: List[TurnResult] = []

    def decide(self, turn: Dict[str, Any]) -> TurnPlan:
        return plan_turn(turn.get("policy") or {})

    def run_offline_scenario(self, doc: Dict[str, Any]) -> Dict[str, Any]:
        schema_errs = validate_scenario(doc)
        turn_results: List[Dict[str, Any]] = []
        ok = not schema_errs
        for turn in doc.get("turns") or []:
            plan = self.decide(turn)
            expect = turn.get("expect") or {}
            mismatch = check_plan_against_expect(plan, expect) + check_turn_surface(
                turn, expect
            )
            turn_ok = not mismatch
            ok = ok and turn_ok
            turn_results.append(
                {
                    "id": turn.get("id"),
                    "plan_rpcs": plan.rpcs,
                    "expect_rpc": expect.get("rpc"),
                    "errors": mismatch,
                    "ok": turn_ok,
                }
            )
        return {
            "id": doc.get("id"),
            "passed": ok,
            "schema_errors": schema_errs,
            "turns": turn_results,
        }

    def run_live_scenario(self, doc: Dict[str, Any]) -> Dict[str, Any]:
        if self.client is None:
            return {"id": doc.get("id"), "passed": False, "errors": ["no client"]}

        schema_errs = validate_scenario(doc)
        if schema_errs:
            return {"id": doc.get("id"), "passed": False, "schema_errors": schema_errs}

        home_id = str(doc.get("home_id") or "home_demo")
        robot_id = str(doc.get("robot_id") or "robot_sim_01")
        logical = str(doc.get("user_id") or "alice")
        role = str(doc.get("role") or "host")
        session_id = str(doc["session_id"])
        scoped = scoped_user_id(home_id, logical, robot_id=robot_id, role=role)

        # Clear default + any users referenced in turns (multi-user isolation).
        users_to_clear = {(logical, role)}
        for turn in doc.get("turns") or []:
            users_to_clear.add(
                (
                    str(turn.get("as_user") or logical),
                    str(turn.get("as_role") or role),
                )
            )
        for uid, urole in users_to_clear:
            sid = scoped_user_id(home_id, uid, robot_id=robot_id, role=urole)
            self.client.clear_memories(user_id=sid, clear_scope="ALL")
        self.client.on_session_start(session_id, scoped)
        current_session = session_id

        results: List[TurnResult] = []
        all_ok = True
        for idx, turn in enumerate(doc.get("turns") or []):
            turn_logical = str(turn.get("as_user") or logical)
            turn_role = str(turn.get("as_role") or role)
            turn_scoped = scoped_user_id(
                home_id, turn_logical, robot_id=robot_id, role=turn_role
            )
            turn_session = str(turn.get("session_id") or current_session)
            # Cross-session: close previous, open next (unless turn itself starts session).
            if turn_session != current_session:
                try:
                    self.client.on_session_end(current_session, turn_scoped)
                except Exception:  # noqa: BLE001
                    pass
                if not bool((turn.get("policy") or {}).get("start_session")):
                    self.client.on_session_start(turn_session, turn_scoped)
                current_session = turn_session
            tr = self._execute_live_turn(
                turn,
                idx=idx,
                session_id=current_session,
                home_id=home_id,
                robot_id=robot_id,
                logical=turn_logical,
                role=turn_role,
                scoped=turn_scoped,
            )
            results.append(tr)
            all_ok = all_ok and tr.ok
            if tr.plan.end_session:
                # Session closed inside turn; next turn may open another.
                pass

        self.trace.extend(results)
        return {
            "id": doc.get("id"),
            "passed": all_ok,
            "user_id": scoped,
            "turns": [
                {
                    "id": r.turn_id,
                    "rpcs": r.plan.rpcs,
                    "emu_id": r.emu_id,
                    "decision_path": r.decision_path,
                    "retrieved": r.retrieved_text[:240],
                    "errors": r.errors,
                    "ok": r.ok,
                }
                for r in results
            ],
        }

    def _execute_live_turn(
        self,
        turn: Dict[str, Any],
        *,
        idx: int,
        session_id: str,
        home_id: str,
        robot_id: str,
        logical: str,
        role: str,
        scoped: str,
    ) -> TurnResult:
        plan = self.decide(turn)
        expect = turn.get("expect") or {}
        errs = check_plan_against_expect(plan, expect) + check_turn_surface(turn, expect)
        tr = TurnResult(turn_id=str(turn.get("id") or f"t{idx}"), plan=plan, errors=list(errs))

        utterance = str(turn["utterance"])
        parsed = str(turn.get("parsed_action") or "VOICE_COMMAND")
        place = str(turn.get("place_id") or "home_living_room")

        try:
            if "ClearMemories" in plan.rpcs:
                scope = str(turn.get("clear_scope") or "ALL")
                self.client.clear_memories(user_id=scoped, clear_scope=scope)

            if "OnSessionStart" in plan.rpcs:
                self.client.on_session_start(session_id, scoped)

            if "RetrieveMemory" in plan.rpcs:
                resp = self.client.retrieve_memory(
                    query=utterance,
                    user_id=scoped,
                    max_results=8,
                    task_type="PARTICIPATORY_DIALOG",
                )
                snippets = [getattr(r, "snippet", "") or "" for r in getattr(resp, "results", [])]
                tr.retrieved_snippets = [s for s in snippets if s]
                tr.retrieved_text = " ".join(tr.retrieved_snippets)

            if "ProcessContext" in plan.rpcs:
                rco = build_rco(
                    context_id=f"{session_id}_{tr.turn_id}",
                    session_id=session_id,
                    user_id=logical,
                    raw_text=utterance,
                    parsed_action=parsed,
                    place_id=place,
                    nearby_objects=turn.get("nearby_objects"),
                    visual_objects=turn.get("visual_objects"),
                    home_id=home_id,
                    robot_id=robot_id,
                    role=role,
                    confidence=0.92,
                    persist_memory=plan.persist_memory,
                    face_id=turn.get("face_id"),
                    passenger_details=turn.get("passenger_details"),
                )
                verr = validate_rco_required(rco)
                if verr:
                    tr.errors.append(f"rco_invalid:{verr}")
                else:
                    resp = self.client.process_context(rco_to_uco_json(rco))
                    tr.emu_id = getattr(resp, "emu_id", "") or ""
                    tr.decision_path = getattr(resp, "decision_path", "") or ""
                    if expect.get("emu_created") and not tr.emu_id:
                        tr.errors.append("emu_created expected but empty emu_id")
                    if expect.get("persist_false") and tr.emu_id:
                        tr.errors.append("persist_false violated: emu_id present")
                    allowed_paths = expect.get("decision_path_in")
                    if allowed_paths is not None:
                        if tr.decision_path not in set(allowed_paths):
                            tr.errors.append(
                                f"decision_path {tr.decision_path!r} not in {allowed_paths}"
                            )
                    elif tr.decision_path and tr.decision_path not in VALID_DECISION_PATHS:
                        tr.errors.append(f"unknown decision_path={tr.decision_path}")

            if "OnSessionEnd" in plan.rpcs:
                self.client.on_session_end(session_id, scoped)
        except Exception as exc:  # noqa: BLE001 — harness must record failures
            tr.errors.append(f"rpc_exception:{exc}")

        contains = expect.get("contains")
        if contains:
            needle = str(contains).lower()
            hay = (tr.retrieved_text or "").lower()
            # After a write-only turn, optional self-check via retrieve
            if "RetrieveMemory" not in plan.rpcs and expect.get("verify_recall_after_write"):
                try:
                    resp = self.client.retrieve_memory(
                        query=str(expect.get("verify_query") or utterance),
                        user_id=scoped,
                        max_results=8,
                        task_type="PARTICIPATORY_DIALOG",
                    )
                    snippets = [
                        getattr(r, "snippet", "") or "" for r in getattr(resp, "results", [])
                    ]
                    tr.retrieved_snippets = [s for s in snippets if s]
                    hay = " ".join(tr.retrieved_snippets).lower()
                    tr.retrieved_text = " ".join(tr.retrieved_snippets)
                except Exception as exc:  # noqa: BLE001
                    tr.errors.append(f"verify_recall_exception:{exc}")
            if needle not in hay:
                tr.errors.append(f"contains miss: {contains!r} not in retrieved")

        absent = expect.get("absent")
        if absent:
            needles = absent if isinstance(absent, list) else [absent]
            # absent_scope: top1 = active latest-fact window only (default for
            # ranking evolution); all = entire joined retrieval haystack.
            scope = str(expect.get("absent_scope") or "top1").lower()
            if scope in ("top", "top1", "first") and tr.retrieved_snippets:
                hay = tr.retrieved_snippets[0].lower()
            else:
                hay = (tr.retrieved_text or "").lower()
            for n in needles:
                if str(n).lower() in hay:
                    tr.errors.append(f"absent violated: found {n!r}")

        contains_all = expect.get("contains_all")
        if contains_all:
            hay = (tr.retrieved_text or "").lower()
            for n in contains_all:
                if str(n).lower() not in hay:
                    tr.errors.append(f"contains_all miss: {n!r}")

        if expect.get("empty_recall"):
            if (tr.retrieved_text or "").strip():
                tr.errors.append("empty_recall violated: retrieved non-empty")

        if expect.get("no_write") and tr.emu_id:
            tr.errors.append("no_write violated: emu_id present")

        tr.ok = not tr.errors
        return tr


def run_offline_suite(directory: Path = SCENARIO_DIR) -> Dict[str, Any]:
    agent = DialogueAgent()
    scenarios = load_scenarios(directory)
    results = [agent.run_offline_scenario(s) for s in scenarios]
    passed = bool(scenarios) and all(r["passed"] for r in results)
    return {
        "passed": passed,
        "scenario_count": len(scenarios),
        "scenarios": results,
        "scenario_dir": str(directory),
    }


def run_live_suite(
    client: Any,
    directory: Path = SCENARIO_DIR,
    scenario_ids: Optional[Sequence[str]] = None,
) -> Dict[str, Any]:
    agent = DialogueAgent(client=client)
    scenarios = load_scenarios(directory)
    if scenario_ids:
        want = set(scenario_ids)
        scenarios = [s for s in scenarios if s.get("id") in want]
    results = [agent.run_live_scenario(s) for s in scenarios]
    passed = bool(scenarios) and all(r.get("passed") for r in results)
    return {
        "passed": passed,
        "scenario_count": len(scenarios),
        "scenarios": results,
    }


if __name__ == "__main__":
    print(json.dumps(run_offline_suite(), ensure_ascii=False, indent=2))
