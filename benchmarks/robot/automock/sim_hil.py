#!/usr/bin/env python3
"""
Simulated robot HIL (hardware-in-the-loop) for NeuroMem MemStone.

Emulates middleware ↔ memory OS integration without real ROS/hardware:
  embodiment inject → session lifecycle → dialogue Agent remember/recall → checks.
"""

from __future__ import annotations

import json
import sys
from pathlib import Path
from typing import Any, Dict, List, Optional

_AUTO = Path(__file__).resolve().parent
_ROBOT = _AUTO.parent
_ROOT = _ROBOT.parents[1]
if str(_ROBOT) not in sys.path:
    sys.path.insert(0, str(_ROBOT))
if str(_AUTO) not in sys.path:
    sys.path.insert(0, str(_AUTO))
if str(_ROOT / "benchmarks") not in sys.path:
    sys.path.insert(0, str(_ROOT / "benchmarks"))

from dialogue_agent import (  # noqa: E402
    DialogueAgent,
    check_plan_against_expect,
    plan_turn,
    validate_scenario,
)
from tenant_policy import scoped_user_id  # noqa: E402

MISSION_DIR = _AUTO / "sim_hil_missions"
VALID_STEP_TYPES = {
    "assert_ready",
    "embodiment",
    "get_embodiment",
    "session_start",
    "session_end",
    "agent_turn",
    "sleep_ms",
}


def load_missions(directory: Path = MISSION_DIR) -> List[Dict[str, Any]]:
    missions: List[Dict[str, Any]] = []
    if not directory.is_dir():
        return missions
    for path in sorted(directory.glob("*.json")):
        doc = json.loads(path.read_text(encoding="utf-8"))
        doc["_path"] = str(path)
        missions.append(doc)
    return missions


def validate_mission(doc: Dict[str, Any]) -> List[str]:
    errs: List[str] = []
    if not doc.get("id"):
        errs.append("missing id")
    steps = doc.get("steps")
    if not isinstance(steps, list) or not steps:
        errs.append("steps must be non-empty list")
        return errs
    for i, step in enumerate(steps):
        sid = step.get("id") or f"step[{i}]"
        st = str(step.get("type") or "")
        if st not in VALID_STEP_TYPES:
            errs.append(f"{sid}: unknown type={st}")
            continue
        if st == "embodiment" and not isinstance(step.get("state"), dict):
            errs.append(f"{sid}: embodiment requires state object")
        if st == "get_embodiment" and "expect" in step and not isinstance(step["expect"], dict):
            errs.append(f"{sid}: expect must be object")
        if st == "session_start" and not step.get("session_id"):
            errs.append(f"{sid}: session_start needs session_id")
        if st == "agent_turn":
            # reuse dialogue turn schema subset
            fake = {
                "id": doc.get("id"),
                "session_id": step.get("session_id") or doc.get("session_id") or "tmp",
                "turns": [step.get("turn") or {}],
            }
            terr = validate_scenario(fake)
            errs.extend(f"{sid}: {e}" for e in terr if e != "missing id")
            if not step.get("turn"):
                errs.append(f"{sid}: agent_turn requires turn")
            else:
                plan = plan_turn((step.get("turn") or {}).get("policy") or {})
                mismatch = check_plan_against_expect(plan, (step.get("turn") or {}).get("expect") or {})
                errs.extend(f"{sid}: {m}" for m in mismatch)
    return errs


def run_offline_suite(directory: Path = MISSION_DIR) -> Dict[str, Any]:
    missions = load_missions(directory)
    results = []
    ok = bool(missions)
    for doc in missions:
        errs = validate_mission(doc)
        passed = not errs
        ok = ok and passed
        results.append({"id": doc.get("id"), "passed": passed, "errors": errs, "steps": len(doc.get("steps") or [])})
    return {
        "passed": ok,
        "mission_count": len(missions),
        "missions": results,
        "mission_dir": str(directory),
    }


class SimHilRunner:
    """Execute a mission against a live NeuroMemClient (simulated robot stack)."""

    def __init__(self, client: Any):
        self.client = client
        self.agent = DialogueAgent(client=client)
        self.ctx: Dict[str, Any] = {
            "session_id": "",
            "user_id": "alice",
            "role": "host",
            "home_id": "home_demo",
            "robot_id": "robot_sim_01",
            "scoped": "",
        }

    def run_mission(self, doc: Dict[str, Any]) -> Dict[str, Any]:
        schema_errs = validate_mission(doc)
        if schema_errs:
            return {"id": doc.get("id"), "passed": False, "schema_errors": schema_errs}

        self.ctx["home_id"] = str(doc.get("home_id") or self.ctx["home_id"])
        self.ctx["robot_id"] = str(doc.get("robot_id") or self.ctx["robot_id"])
        self.ctx["user_id"] = str(doc.get("user_id") or self.ctx["user_id"])
        self.ctx["role"] = str(doc.get("role") or self.ctx["role"])
        if doc.get("session_id"):
            self.ctx["session_id"] = str(doc["session_id"])

        step_results: List[Dict[str, Any]] = []
        all_ok = True
        for i, step in enumerate(doc.get("steps") or []):
            res = self._run_step(step, index=i)
            step_results.append(res)
            all_ok = all_ok and bool(res.get("ok"))
            if not res.get("ok") and doc.get("fail_fast", True):
                break
        return {
            "id": doc.get("id"),
            "passed": all_ok,
            "steps": step_results,
            "context": {
                "session_id": self.ctx["session_id"],
                "home_id": self.ctx["home_id"],
                "robot_id": self.ctx["robot_id"],
                "user_id": self.ctx["user_id"],
            },
        }

    def _scoped(self) -> str:
        return scoped_user_id(
            self.ctx["home_id"],
            self.ctx["user_id"],
            robot_id=self.ctx["robot_id"],
            role=self.ctx["role"],
        )

    def _run_step(self, step: Dict[str, Any], *, index: int) -> Dict[str, Any]:
        sid = str(step.get("id") or f"step_{index}")
        st = str(step.get("type"))
        errors: List[str] = []
        detail: Dict[str, Any] = {}
        try:
            if st == "assert_ready":
                status = self.client.get_system_status()
                detail = {
                    "healthy": status.healthy,
                    "ready": status.ready,
                    "domain": status.domain,
                    "platform_adapter_bound": status.platform_adapter_bound,
                    "build_version": status.build_version,
                }
                expect = step.get("expect") or {}
                if expect.get("ready", True) and not status.ready:
                    # Some builds expose ready only when adapter bound; accept healthy+bound
                    if not (status.healthy and status.platform_adapter_bound):
                        errors.append(
                            f"ready expected; got ready={status.ready} "
                            f"bound={status.platform_adapter_bound} healthy={status.healthy}"
                        )
                if "domain" in expect and status.domain and status.domain != expect["domain"]:
                    errors.append(f"domain want {expect['domain']} got {status.domain}")
                if expect.get("require_bound") and not status.platform_adapter_bound:
                    errors.append("platform_adapter_bound required")

            elif st == "embodiment":
                state = dict(step.get("state") or {})
                state.setdefault("home_id", self.ctx["home_id"])
                state.setdefault("robot_id", self.ctx["robot_id"])
                state.setdefault("user_id", self.ctx["user_id"])
                resp = self.client.update_embodiment_state(**state)
                detail = resp
                if int(resp.get("error_code") or 0) != 0:
                    errors.append(f"UpdateEmbodimentState error={resp}")
                for k, v in (step.get("expect") or {}).items():
                    if resp.get(k) != v and str(resp.get(k)) != str(v):
                        errors.append(f"embodiment.{k} want {v!r} got {resp.get(k)!r}")

            elif st == "get_embodiment":
                resp = self.client.get_embodiment_state()
                detail = resp
                if int(resp.get("error_code") or 0) != 0:
                    errors.append(f"GetEmbodimentState error={resp}")
                for k, v in (step.get("expect") or {}).items():
                    if resp.get(k) != v and str(resp.get(k)) != str(v):
                        errors.append(f"get_embodiment.{k} want {v!r} got {resp.get(k)!r}")

            elif st == "session_start":
                self.ctx["session_id"] = str(step["session_id"])
                if step.get("user_id"):
                    self.ctx["user_id"] = str(step["user_id"])
                if step.get("role"):
                    self.ctx["role"] = str(step["role"])
                scoped = self._scoped()
                self.ctx["scoped"] = scoped
                self.client.clear_memories(user_id=scoped, clear_scope="ALL")
                code = self.client.on_session_start(
                    self.ctx["session_id"],
                    scoped,
                    home_id=self.ctx["home_id"],
                    robot_id=self.ctx["robot_id"],
                )
                detail = {"error_code": code, "scoped": scoped}
                if code not in (0, None):
                    errors.append(f"OnSessionStart error_code={code}")

            elif st == "session_end":
                scoped = self.ctx.get("scoped") or self._scoped()
                resp = self.client.on_session_end(self.ctx["session_id"], scoped)
                detail = {
                    "error_code": getattr(resp, "error_code", 0),
                    "emus_flushed": getattr(resp, "emus_flushed", 0),
                }

            elif st == "agent_turn":
                turn = dict(step.get("turn") or {})
                # Wrap as mini scenario for DialogueAgent live executor
                mini = {
                    "id": f"{sid}_mini",
                    "session_id": self.ctx["session_id"] or turn.get("session_id") or "hil_session",
                    "home_id": self.ctx["home_id"],
                    "robot_id": self.ctx["robot_id"],
                    "user_id": turn.get("as_user") or self.ctx["user_id"],
                    "role": turn.get("as_role") or self.ctx["role"],
                    "turns": [turn],
                }
                # Don't clear between steps — HIL is continuous mission memory.
                # Execute single turn via internal helper without clearing.
                result = self._execute_agent_turn_keep_memory(mini, turn)
                detail = result
                if not result.get("ok"):
                    errors.extend(result.get("errors") or ["agent_turn failed"])

            elif st == "sleep_ms":
                import time

                time.sleep(max(0, int(step.get("ms") or 0)) / 1000.0)
                detail = {"ms": step.get("ms")}

            else:
                errors.append(f"unhandled type {st}")
        except Exception as exc:  # noqa: BLE001
            errors.append(f"exception:{exc}")

        return {"id": sid, "type": st, "ok": not errors, "errors": errors, "detail": detail}

    def _execute_agent_turn_keep_memory(
        self, mini: Dict[str, Any], turn: Dict[str, Any]
    ) -> Dict[str, Any]:
        """Like DialogueAgent live turn but without clearing LTM (mission continuity)."""
        home_id = mini["home_id"]
        robot_id = mini["robot_id"]
        logical = mini["user_id"]
        role = mini["role"]
        session_id = mini["session_id"]
        scoped = scoped_user_id(home_id, logical, robot_id=robot_id, role=role)
        tr = self.agent._execute_live_turn(  # noqa: SLF001 — intentional reuse
            turn,
            idx=0,
            session_id=session_id,
            home_id=home_id,
            robot_id=robot_id,
            logical=logical,
            role=role,
            scoped=scoped,
        )
        return {
            "ok": tr.ok,
            "errors": tr.errors,
            "emu_id": tr.emu_id,
            "decision_path": tr.decision_path,
            "retrieved": tr.retrieved_text[:240],
            "rpcs": tr.plan.rpcs,
            "persist_memory": tr.plan.persist_memory,
        }


def run_live_suite(
    client: Any,
    directory: Path = MISSION_DIR,
    mission_ids: Optional[List[str]] = None,
) -> Dict[str, Any]:
    runner = SimHilRunner(client)
    missions = load_missions(directory)
    if mission_ids:
        want = set(mission_ids)
        missions = [m for m in missions if m.get("id") in want]
    results = [runner.run_mission(m) for m in missions]
    passed = bool(missions) and all(r.get("passed") for r in results)
    return {
        "passed": passed,
        "mission_count": len(missions),
        "missions": results,
    }


if __name__ == "__main__":
    print(json.dumps(run_offline_suite(), ensure_ascii=False, indent=2))
