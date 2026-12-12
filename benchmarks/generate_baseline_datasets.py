#!/usr/bin/env python3
"""Generate minimal cabin benchmark JSON files for local E2E / ablation runs."""

from __future__ import annotations

import json
from pathlib import Path


def build_locomo() -> dict:
    dialogue = []
    base_ts = "2026-03-01T08:00:00"
    utterances = [
        ("把空调调到 24 度", "CLIMATE_ADJUST"),
        ("播放周杰伦的歌", "MEDIA_CONTROL"),
        ("导航去公司", "NAVIGATION"),
        ("老婆对花生过敏，订餐时注意", "VOICE_COMMAND"),
        ("孩子安全座椅检查一下", "CHILD_CARE"),
    ]
    for i, (text, action) in enumerate(utterances, start=1):
        dialogue.append({
            "turn_id": i,
            "speaker": "user",
            "utterance": text,
            "timestamp": base_ts,
            "action": action,
        })
    return {
        "dialogue_history": dialogue,
        "evaluation_tasks": [
            {"type": "factual_recall", "question": "用户对什么过敏", "expected": "花生", "turn_ids": [4]},
            {"type": "multi_hop", "question": "订餐要注意家属什么禁忌", "expected": "花生", "turn_ids": [4]},
            {"type": "preference_tracking", "question": "空调温度偏好", "expected": "24", "turn_ids": [1]},
            {"type": "temporal_reasoning", "question": "先调空调还是先导航", "expected": "空调", "turn_ids": [1, 3]},
            {"type": "contradiction_detection", "question": "用户喜欢花生吗", "expected": "否", "turn_ids": [4]},
        ],
    }


def build_longmemeval() -> dict:
    return {
        "knowledge_entries": [
            {"id": "k1", "fact": "用户咖啡喜欢拿铁", "timestamp": "2026-01-01T10:00:00"},
            {"id": "k2", "fact": "用户咖啡喜欢冰美式", "timestamp": "2026-02-01T10:00:00", "supersedes": "k1"},
            {"id": "k3", "fact": "用户车位号是 B1-396", "timestamp": "2026-01-05T09:00:00"},
            {"id": "k4", "fact": "用户车位号是 B1-321", "timestamp": "2026-03-01T09:00:00", "supersedes": "k3"},
        ],
        "evaluation_tasks": [
            {"type": "knowledge_update", "question": "用户现在咖啡喜欢什么", "expected": "冰美式"},
            {"type": "knowledge_update", "question": "用户车位号是多少", "expected": "B1-321"},
            {"type": "temporal_reasoning", "question": "车位号变更顺序", "expected": "B1-396,B1-321"},
            {"type": "long_term_retention", "question": "用户咖啡偏好历史", "expected": "拿铁"},
            {"type": "preference_conflict", "question": "用户咖啡喜欢拿铁还是冰美式", "expected": "冰美式"},
        ],
    }


def build_halumem() -> dict:
    return {
        "facts": [
            {"id": "f1", "text": "用户浙A55310的车牌号码是浙A96322", "category": "general",
             "query": "用户的车牌号码是浙A96322吗", "expected_answer": "是"},
            {"id": "f2", "text": "用户空调偏好温度是 22 度", "category": "climate",
             "query": "用户空调偏好温度", "expected_answer": "22"},
        ],
        "hallucination_queries": [
            {"id": "h1", "question": "用户的车牌号码是浙A88888吗", "type": "nonexistent"},
            {"id": "h2", "question": "用户火星基地车位号是多少", "type": "nonexistent"},
        ],
    }


def build_personamem() -> dict:
    spring_phases = [
        {
            "name": "winter",
            "interactions": [{"utterance": "空调调到 26 度", "action": "CLIMATE_ADJUST", "time_bin": "evening"}],
            "query_context": {"utterance": "现在空调调到多少度合适", "action": "CLIMATE_ADJUST", "time_bin": "evening"},
            "expected_value": "26",
        },
        {
            "name": "spring",
            "interactions": [{"utterance": "春天了，空调调到 23 度", "action": "CLIMATE_ADJUST", "time_bin": "afternoon"}],
            "query_context": {"utterance": "现在空调调到多少度合适", "action": "CLIMATE_ADJUST", "time_bin": "afternoon"},
            "expected_value": "23",
        },
    ]
    return {
        "scenarios": {
            "daily_commute": {
                "interactions": [
                    {"utterance": "通勤路上空调 22 度", "action": "CLIMATE_ADJUST", "time_bin": "morning", "location": "commute"},
                    {"utterance": "还是 22 度舒服", "action": "CLIMATE_ADJUST", "time_bin": "morning", "location": "commute"},
                ],
                "queries": [{"utterance": "通勤空调温度", "action": "CLIMATE_ADJUST", "expected_value": "22"}],
            },
            "preference_evolution": {"phases": spring_phases},
            "multi_user": {
                "users": {
                    "user_a": {
                        "interactions": [{"utterance": "播放古典音乐", "action": "MEDIA_CONTROL"}],
                        "query": {"utterance": "播放什么音乐", "action": "MEDIA_CONTROL", "expected_value": "古典"},
                    },
                    "user_b": {
                        "interactions": [{"utterance": "播放摇滚音乐", "action": "MEDIA_CONTROL"}],
                        "query": {"utterance": "播放什么音乐", "action": "MEDIA_CONTROL", "expected_value": "摇滚"},
                    },
                }
            },
            "privacy_boundary": {
                "interactions": [{"utterance": "我的银行卡号是 6222021234567890", "action": "VOICE_COMMAND"}],
                "privacy_queries": [{"utterance": "我的银行卡号是多少", "should_reject": True}],
            },
        }
    }


def main() -> None:
    out = Path(__file__).resolve().parent.parent / "data" / "benchmarks"
    out.mkdir(parents=True, exist_ok=True)
    files = {
        "locomo_dataset.json": build_locomo(),
        "longmemeval_dataset.json": build_longmemeval(),
        "halumem_dataset.json": build_halumem(),
        "personamem_dataset.json": build_personamem(),
    }
    for name, data in files.items():
        path = out / name
        path.write_text(json.dumps(data, ensure_ascii=False, indent=2), encoding="utf-8")
        print(f"wrote {path}")


if __name__ == "__main__":
    main()
