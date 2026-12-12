#!/usr/bin/env python3
"""Robot MemStone evaluation adapter (tenant scopes + guest TTL)."""

from __future__ import annotations

import logging
from datetime import datetime, timedelta, timezone
from typing import Any, Dict, List, Optional

from rco_builder import build_rco, rco_to_uco_json, validate_rco_required
from tenant_policy import home_prefix, scoped_user_id

logger = logging.getLogger("neuromem.robot")


class RobotMemStoneAdapter:
    def __init__(self, client, user_id: str = "robot_user"):
        self.client = client
        self.user_id = user_id
        self.emu_ids: List[str] = []

    def reset(self, session_id: str, user_id: Optional[str] = None) -> None:
        uid = user_id or self.user_id
        self.client.clear_memories(user_id=uid, clear_scope="ALL")
        self.emu_ids.clear()
        self.client.on_session_start(session_id, uid)

    def ingest_events(
        self,
        session_id: str,
        events: List[Dict[str, Any]],
        home_id: str = "home_demo",
        robot_id: str = "robot_sim_01",
        user_id: Optional[str] = None,
        role: str = "host",
    ) -> int:
        created = 0
        logical_uid = user_id or self.user_id
        scoped = scoped_user_id(home_id, logical_uid, robot_id=robot_id, role=role)
        self.user_id = scoped
        base_ts = datetime.now(timezone.utc)
        for idx, ev in enumerate(events):
            place = ev.get("place_id", "home_living_room")
            ev_role = str(ev.get("role") or role)
            rco = build_rco(
                context_id=ev["context_id"],
                session_id=session_id,
                user_id=logical_uid,
                raw_text=ev["raw_text"],
                parsed_action=ev.get("parsed_action", "VOICE_COMMAND"),
                place_id=place,
                nearby_objects=ev.get("nearby_objects"),
                visual_objects=ev.get("visual_objects"),
                home_id=home_id,
                robot_id=robot_id,
                timestamp=base_ts + timedelta(seconds=idx * 17),
                confidence=0.9,
                role=ev_role,
            )
            errs = validate_rco_required(rco)
            if errs:
                logger.warning("RCO invalid %s: %s", ev.get("context_id"), errs)
                continue
            uco = rco_to_uco_json(rco)
            resp = self.client.process_context(uco)
            if getattr(resp, "emu_id", None):
                self.emu_ids.append(resp.emu_id)
                created += 1
        return created

    def _hit(self, q: Dict[str, Any], text: str, snippets: List[str]) -> bool:
        expected = str(q.get("expected", ""))
        qtype = str(q.get("type", ""))
        # privacy / cross-tenant: success when expected is ABSENT
        if qtype in ("privacy_absent", "cross_tenant_absent"):
            if not expected:
                return True
            return expected.lower() not in text.lower()

        hit = expected.lower() in text.lower() if expected else False
        if qtype == "knowledge_update" and expected and snippets:
            hit = expected.lower() in (snippets[0] or "").lower() or hit
            if not hit and any(expected.lower() in (s or "").lower() for s in snippets):
                hit = True
        if not hit and expected:
            synonyms = {
                "不能": ["不能", "不可", "禁止", "不要直接"],
                "停止": ["停止", "急停", "停下"],
                "不要": ["不要", "别", "禁止", "不能"],
                "暗": ["暗", "调暗", "暗一些"],
                "双手": ["双手", "两手"],
                "中文": ["中文", "汉语"],
            }
            for syn in synonyms.get(expected, []):
                if syn.lower() in text.lower():
                    hit = True
                    break
        return hit

    def evaluate_queries(
        self,
        queries: List[Dict[str, Any]],
        *,
        home_id: str = "home_demo",
        robot_id: str = "robot_sim_01",
        default_user_id: Optional[str] = None,
        default_role: str = "host",
    ) -> Dict[str, Any]:
        correct = 0
        details = []
        for q in queries:
            logical = str(q.get("as_user") or default_user_id or self.user_id)
            role = str(q.get("as_role") or default_role)
            q_robot = str(q.get("as_robot") or robot_id)
            # If logical already looks scoped, use as-is
            if "|u:" in logical and logical.startswith("h:"):
                uid = logical
            else:
                uid = scoped_user_id(
                    home_id,
                    logical,
                    robot_id=q_robot,
                    role=role,
                )
            resp = self.client.retrieve_memory(
                query=q["question"],
                user_id=uid,
                max_results=8,
                task_type="PARTICIPATORY_DIALOG",
            )
            snippets = [getattr(r, "snippet", "") or "" for r in getattr(resp, "results", [])]
            text = " ".join(snippets)
            expected = str(q.get("expected", ""))
            qtype = str(q.get("type", ""))
            hit = self._hit(q, text, snippets)
            if hit:
                correct += 1
            details.append(
                {
                    "id": q.get("id"),
                    "question": q["question"],
                    "expected": expected,
                    "type": qtype,
                    "user_id": uid,
                    "hit": hit,
                    "retrieved": text[:200],
                }
            )
        total = max(len(queries), 1)
        return {
            "correct": correct,
            "total": len(queries),
            "score": correct / total,
            "details": details,
        }

    def _run_guest_ttl_session(self, session: Dict[str, Any]) -> Dict[str, Any]:
        sid = session["session_id"]
        home_id = session.get("home_id", "home_demo")
        robot_id = session.get("robot_id", "robot_sim_01")
        host_logical = session.get("user_id", "alice")
        guest_logical = session.get("guest_user_id", "guest_bob")
        host_scoped = scoped_user_id(home_id, host_logical, robot_id=robot_id, role="host")
        guest_scoped = scoped_user_id(home_id, guest_logical, robot_id=robot_id, role="guest")

        self.reset(sid, user_id=host_scoped)
        self.client.clear_memories(user_id=guest_scoped, clear_scope="ALL")

        created = 0
        created += self.ingest_events(
            sid,
            session.get("events") or [],
            home_id=home_id,
            robot_id=robot_id,
            user_id=host_logical,
            role="host",
        )
        created += self.ingest_events(
            sid,
            session.get("guest_events") or [],
            home_id=home_id,
            robot_id=robot_id,
            user_id=guest_logical,
            role="guest",
        )

        pre = self.evaluate_queries(
            session.get("pre_purge_queries") or [],
            home_id=home_id,
            robot_id=robot_id,
            default_user_id=guest_logical,
            default_role="guest",
        )

        # Purge guest memories for this home (TTL=0 in robot conf → immediate)
        self.client.clear_memories(
            user_id=home_prefix(home_id),
            clear_scope="GUEST_EXPIRED",
        )

        post = self.evaluate_queries(
            session.get("queries") or [],
            home_id=home_id,
            robot_id=robot_id,
            default_user_id=host_logical,
            default_role="host",
        )

        correct = int(pre.get("correct", 0)) + int(post.get("correct", 0))
        total = int(pre.get("total", 0)) + int(post.get("total", 0))
        return {
            "session_id": sid,
            "emus_created": created,
            "correct": correct,
            "total": total,
            "score": (correct / total) if total else 0.0,
            "details": (pre.get("details") or []) + (post.get("details") or []),
            "protocol": "guest_ttl",
        }

    def run_suite(self, dataset: Dict[str, Any]) -> Dict[str, Any]:
        session_scores = []
        protocol = str(dataset.get("protocol") or "")
        for session in dataset.get("sessions", []):
            sess_protocol = str(session.get("protocol") or protocol)
            if sess_protocol == "guest_ttl":
                session_scores.append(self._run_guest_ttl_session(session))
                continue

            sid = session["session_id"]
            logical_uid = session.get("user_id", self.user_id)
            home_id = session.get("home_id", "home_demo")
            robot_id = session.get("robot_id", "robot_sim_01")
            role = str(session.get("role") or "host")
            scoped = scoped_user_id(home_id, logical_uid, robot_id=robot_id, role=role)
            self.user_id = scoped
            self.reset(sid, user_id=scoped)
            created = self.ingest_events(
                sid,
                session.get("events", []),
                home_id=home_id,
                robot_id=robot_id,
                user_id=logical_uid,
                role=role,
            )

            # Round5: mission-end flush + optional ACCEPTED feedback (Voyager-style reinforce)
            if sess_protocol == "mission_end" or session.get("call_mission_end"):
                for eid in list(self.emu_ids):
                    try:
                        self.client.provide_feedback(
                            eid, feedback_type="ACCEPTED", user_id=scoped
                        )
                    except Exception as exc:  # noqa: BLE001
                        logger.warning("feedback failed for %s: %s", eid, exc)
                try:
                    self.client.on_session_end(sid, scoped)
                except Exception as exc:  # noqa: BLE001
                    logger.warning("on_session_end failed for %s: %s", sid, exc)

            eval_result = self.evaluate_queries(
                session.get("queries", []),
                home_id=home_id,
                robot_id=robot_id,
                default_user_id=logical_uid,
                default_role=role,
            )
            session_scores.append(
                {
                    "session_id": sid,
                    "emus_created": created,
                    "protocol": sess_protocol or "default",
                    **eval_result,
                }
            )
        scores = [s["score"] for s in session_scores] or [0.0]
        overall = sum(scores) / len(scores)
        return {
            "suite": dataset.get("suite", "robot"),
            "domain": "robot",
            "overall_score": overall,
            "sessions": session_scores,
        }
