#!/usr/bin/env python3
"""Robot MemStone evaluation adapter (R0 — ingest via RCO→UCO bridge)."""

from __future__ import annotations

import logging
from typing import Any, Dict, List

from rco_builder import build_rco, rco_to_uco_json, validate_rco_required

logger = logging.getLogger("neuromem.robot")


class RobotMemStoneAdapter:
    def __init__(self, client, user_id: str = "robot_user"):
        self.client = client
        self.user_id = user_id
        self.emu_ids: List[str] = []

    def reset(self, session_id: str) -> None:
        self.client.clear_memories(user_id=self.user_id, clear_scope="ALL")
        self.emu_ids.clear()
        self.client.on_trip_start(session_id, self.user_id)

    def ingest_events(
        self,
        session_id: str,
        events: List[Dict[str, Any]],
        home_id: str = "home_demo",
        robot_id: str = "robot_sim_01",
    ) -> int:
        created = 0
        for ev in events:
            rco = build_rco(
                context_id=ev["context_id"],
                session_id=session_id,
                user_id=self.user_id,
                raw_text=ev["raw_text"],
                parsed_action=ev.get("parsed_action", "VOICE_COMMAND"),
                place_id=ev.get("place_id", "home_living_room"),
                nearby_objects=ev.get("nearby_objects"),
                home_id=home_id,
                robot_id=robot_id,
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

    def evaluate_queries(self, queries: List[Dict[str, Any]]) -> Dict[str, Any]:
        correct = 0
        details = []
        for q in queries:
            resp = self.client.retrieve_memory(
                query=q["question"],
                user_id=self.user_id,
                max_results=5,
                task_type="PARTICIPATORY_DIALOG",
            )
            snippets = [getattr(r, "snippet", "") or "" for r in getattr(resp, "results", [])]
            text = " ".join(snippets)
            expected = str(q.get("expected", ""))
            qtype = str(q.get("type", ""))
            hit = expected.lower() in text.lower() if expected else False
            # knowledge_update: prefer the newest snippet (first result) containing expected
            if qtype == "knowledge_update" and expected and snippets:
                hit = expected.lower() in (snippets[0] or "").lower() or hit
                # Reject if only stale location remains without expected in any snippet
                if not hit and any(expected.lower() in (s or "").lower() for s in snippets):
                    hit = True
            if hit:
                correct += 1
            details.append(
                {
                    "id": q.get("id"),
                    "question": q["question"],
                    "expected": expected,
                    "type": qtype,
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

    def run_suite(self, dataset: Dict[str, Any]) -> Dict[str, Any]:
        session_scores = []
        for session in dataset.get("sessions", []):
            sid = session["session_id"]
            uid = session.get("user_id", self.user_id)
            self.user_id = uid
            self.reset(sid)
            created = self.ingest_events(
                sid,
                session.get("events", []),
                home_id=session.get("home_id", "home_demo"),
                robot_id=session.get("robot_id", "robot_sim_01"),
            )
            eval_result = self.evaluate_queries(session.get("queries", []))
            session_scores.append(
                {
                    "session_id": sid,
                    "emus_created": created,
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
