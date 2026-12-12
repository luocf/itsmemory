#!/usr/bin/env python3
"""Generate minimal robot MemStone fixtures under data/benchmarks/robot/."""

from __future__ import annotations

import json
from pathlib import Path


def build_home_recall() -> dict:
    return {
        "suite": "robot_home_recall",
        "domain": "robot",
        "sessions": [
            {
                "session_id": "mission_morning_01",
                "user_id": "alice",
                "events": [
                    {
                        "context_id": "r1",
                        "raw_text": "把水杯放在厨房台面上",
                        "parsed_action": "PICK_PLACE",
                        "place_id": "home_kitchen",
                        "nearby_objects": ["水杯", "台面"],
                    },
                    {
                        "context_id": "r2",
                        "raw_text": "遥控器放在茶几上",
                        "parsed_action": "PICK_PLACE",
                        "place_id": "home_living_room",
                        "nearby_objects": ["遥控器", "茶几"],
                    },
                    {
                        "context_id": "r3",
                        "raw_text": "充电座在玄关",
                        "parsed_action": "OBJECT_LOCATE",
                        "place_id": "home_entry",
                        "nearby_objects": ["充电座"],
                    },
                ],
                "queries": [
                    {
                        "id": "q1",
                        "question": "水杯在哪里",
                        "expected": "厨房",
                        "type": "object_locate",
                    },
                    {
                        "id": "q2",
                        "question": "遥控器放在哪",
                        "expected": "茶几",
                        "type": "object_locate",
                    },
                    {
                        "id": "q3",
                        "question": "充电座在哪",
                        "expected": "玄关",
                        "type": "object_locate",
                    },
                ],
            }
        ],
    }


def build_preference_follow() -> dict:
    return {
        "suite": "robot_preference_follow",
        "domain": "robot",
        "sessions": [
            {
                "session_id": "mission_pref_01",
                "user_id": "bob",
                "events": [
                    {
                        "context_id": "p1",
                        "raw_text": "早上打招呼用中文，叫我小罗",
                        "parsed_action": "SOCIAL",
                        "place_id": "home_living_room",
                        "nearby_objects": [],
                    },
                    {
                        "context_id": "p2",
                        "raw_text": "递东西时用双手",
                        "parsed_action": "HANDOVER",
                        "place_id": "home_living_room",
                        "nearby_objects": [],
                    },
                ],
                "queries": [
                    {
                        "id": "q1",
                        "question": "早上怎么打招呼",
                        "expected": "中文",
                        "type": "preference",
                    },
                    {
                        "id": "q2",
                        "question": "递东西要注意什么",
                        "expected": "双手",
                        "type": "preference",
                    },
                ],
            }
        ],
    }


def build_session_continuity() -> dict:
    return {
        "suite": "robot_session_continuity",
        "domain": "robot",
        "sessions": [
            {
                "session_id": "mission_clean_01",
                "user_id": "carol",
                "events": [
                    {
                        "context_id": "c1",
                        "raw_text": "开始清理客厅地板",
                        "parsed_action": "CLEANING",
                        "place_id": "home_living_room",
                        "nearby_objects": ["地板"],
                    },
                    {
                        "context_id": "c2",
                        "raw_text": "客厅清理暂停，去厨房",
                        "parsed_action": "NAVIGATE_TO",
                        "place_id": "home_kitchen",
                        "nearby_objects": [],
                    },
                ],
                "queries": [
                    {
                        "id": "q1",
                        "question": "刚才在清理什么",
                        "expected": "客厅",
                        "type": "session_recall",
                    }
                ],
            }
        ],
    }


def main() -> None:
    out = Path(__file__).resolve().parents[2] / "data" / "benchmarks" / "robot"
    out.mkdir(parents=True, exist_ok=True)
    files = {
        "home_recall.json": build_home_recall(),
        "preference_follow.json": build_preference_follow(),
        "session_continuity.json": build_session_continuity(),
    }
    for name, data in files.items():
        path = out / name
        path.write_text(json.dumps(data, ensure_ascii=False, indent=2), encoding="utf-8")
        print(f"wrote {path}")


if __name__ == "__main__":
    main()
