#!/usr/bin/env python3
"""
从默认四套基准 JSON 生成更大规模的「车载场景」测试集（结构不变，仅扩量）。

前置：已存在 `data/benchmarks/*_dataset.json`（可用 `data/benchmarks/convert_datasets.py --generate-test-data` 生成）。

用法：
  python3 benchmarks/generate_scaled_datasets.py --out data/benchmarks/scaled

然后：
  python3 benchmarks/run_benchmarks.py --data-dir data/benchmarks/scaled --disable-fallback
"""

from __future__ import annotations

import argparse
import copy
import json
from datetime import datetime, timedelta
from pathlib import Path
from typing import Any, Dict, List


def _deepcopy(d: Dict[str, Any]) -> Dict[str, Any]:
    return copy.deepcopy(d)


def expand_locomo(d: Dict[str, Any], extra_turns: int, extra_tasks: int) -> None:
    dialogue = d.get("dialogue_history", [])
    if not dialogue:
        return
    last_id = max(t.get("turn_id", 0) for t in dialogue)
    base_ts = datetime(2026, 3, 1, 8, 0, 0)
    templates = [
        "导航到最近的快充站，电量低于 30% 了",
        "把氛围灯调成暖白色",
        "提醒我到家前 10 分钟开空调",
        "今天想走文一西路，避开紫金港隧道",
        "后排儿童锁帮我确认一下",
        "播放播客《科技早知道》最新一期",
        "车窗除雾打开，前挡有点起雾",
        "座椅通风调到二档",
        "帮我记一下：周末要带小明去复查",
        "李娜说不吃香菜，餐厅备注写一下",
    ]
    for i in range(extra_turns):
        tid = last_id + 1 + i
        ts = (base_ts + timedelta(days=i // 3, hours=i % 8)).strftime("%Y-%m-%dT%H:%M:%SZ")
        dialogue.append(
            {
                "turn_id": tid,
                "speaker": "user",
                "utterance": templates[i % len(templates)],
                "timestamp": ts,
                "location": "杭州",
            }
        )
    tasks: List[Dict[str, Any]] = list(d.get("evaluation_tasks", []))
    for j in range(extra_tasks):
        ref_turn = last_id + 1 + (j * 3) % max(extra_turns, 1)
        ut = ""
        for row in dialogue:
            if row.get("turn_id") == ref_turn:
                ut = row.get("utterance", "")
                break
        if "导航" in ut:
            exp = "导航"
        elif "氛围灯" in ut or "灯光" in ut:
            exp = "氛围灯"
        elif "车窗" in ut or "除雾" in ut:
            exp = "车窗"
        elif "座椅" in ut:
            exp = "座椅"
        elif "播客" in ut or "播放" in ut:
            exp = "播客"
        else:
            exp = "座舱"
        tasks.append(
            {
                "type": "factual_recall",
                "question": f"[扩展] 第 {ref_turn} 轮用户主要诉求涉及什么？",
                "expected": exp,
                "turn_ids": [ref_turn],
            }
        )
    d["dialogue_history"] = dialogue
    d["evaluation_tasks"] = tasks
    meta = d.setdefault("meta", {})
    meta["total_turns"] = len(dialogue)
    meta["total_tasks"] = len(tasks)
    meta["scaled_note"] = f"expanded +{extra_turns} turns, +{extra_tasks} tasks"


def _next_string_ids(existing: List[Dict[str, Any]], prefix: str, count: int) -> List[str]:
    """Allocate ids like k5/f3 that do not collide with existing string/int ids."""
    used = {str(e.get("id", "")) for e in existing}
    n = 1
    out: List[str] = []
    while len(out) < count:
        cand = f"{prefix}{n}"
        if cand not in used:
            out.append(cand)
            used.add(cand)
        n += 1
    return out


def expand_longmemeval(d: Dict[str, Any], extra_entries: int) -> None:
    entries = d.get("knowledge_entries", [])
    if not entries:
        return
    new_ids = _next_string_ids(entries, "k", extra_entries)
    cats = ["preference", "health", "family", "vehicle", "work"]
    for i, eid in enumerate(new_ids):
        day = 5 + (i % 24)
        entries.append(
            {
                "id": eid,
                "fact": f"[扩展知识 {i+1}] 用户习惯在每月 {day} 日检查胎压",
                "timestamp": f"2026-02-{(i % 27) + 1:02d}T10:00:00",
                "category": cats[i % len(cats)],
            }
        )
    tasks: List[Dict[str, Any]] = list(d.get("evaluation_tasks", []))
    for j in range(min(extra_entries, 20)):
        day = 5 + (j % 24)
        tasks.append(
            {
                "type": "long_term_retention",
                "question": f"[扩展{j+1}] 用户习惯在每月几号检查胎压？",
                "expected": f"{day} 日",
                "entry_age": "late",
            }
        )
    d["knowledge_entries"] = entries
    d["evaluation_tasks"] = tasks
    meta = d.setdefault("meta", {})
    meta["total_knowledge"] = len(entries)
    meta["total_tasks"] = len(tasks)
    meta["scaled_note"] = f"expanded +{extra_entries} knowledge"


def expand_halumem(d: Dict[str, Any], extra_facts: int, extra_hallu: int) -> None:
    """HaluMem 适配器使用 facts(text/query/expected_answer) + hallucination_queries。"""
    facts = d.get("facts", [])
    new_ids = _next_string_ids(facts, "f", extra_facts)
    for i, fid in enumerate(new_ids):
        txt = f"[扩展事实 {i+1}] 用户习惯雨天开启自动雨刮灵敏度中档"
        facts.append(
            {
                "id": fid,
                "text": txt,
                "query": f"用户雨天雨刮习惯是什么？（扩展 {i+1}）",
                "expected_answer": "自动雨刮灵敏度中档",
                "category": "general",
            }
        )
    hallu = list(d.get("hallucination_queries", []))
    for j in range(extra_hallu):
        hallu.append(
            {
                "question": f"[扩展幻觉探测 {j+1}] 用户火星基地车位号是多少？",
                "type": "nonexistent",
            }
        )
    d["facts"] = facts
    d["hallucination_queries"] = hallu
    meta = d.setdefault("meta", {})
    meta["total_facts"] = len(facts)
    meta["total_hallu_queries"] = len(hallu)
    meta["scaled_note"] = f"expanded +{extra_facts} facts, +{extra_hallu} hallucination_queries"


def expand_personamem(d: Dict[str, Any], extra_scenarios: int) -> None:
    """适配器要求 scenarios 为 dict（各场景名 -> 数据）。通过复制 daily_commute 增加压力键。"""
    scenarios = d.get("scenarios", {})
    if not isinstance(scenarios, dict):
        return
    base = scenarios.get("daily_commute")
    if not base:
        return
    for i in range(extra_scenarios):
        scenarios[f"daily_commute_stress_{i}"] = copy.deepcopy(base)
    d["scenarios"] = scenarios
    meta = d.setdefault("meta", {})
    meta["total_scenarios"] = len(scenarios)
    meta["scaled_note"] = f"expanded +{extra_scenarios} duplicate commute scenarios"


def main() -> None:
    p = argparse.ArgumentParser(description="Scale cabin benchmark JSON datasets")
    p.add_argument(
        "--source",
        type=Path,
        default=Path(__file__).resolve().parent.parent / "data" / "benchmarks",
        help="Directory containing default *_dataset.json files",
    )
    p.add_argument(
        "--out",
        type=Path,
        default=Path(__file__).resolve().parent.parent / "data" / "benchmarks" / "scaled",
        help="Output directory (created if missing)",
    )
    p.add_argument("--locomo-extra-turns", type=int, default=48)
    p.add_argument("--locomo-extra-tasks", type=int, default=10)
    p.add_argument("--longmem-extra-knowledge", type=int, default=24)
    p.add_argument("--halu-extra-facts", type=int, default=12)
    p.add_argument("--halu-extra-hallu", type=int, default=15, help="Extra hallucination_queries rows")
    p.add_argument("--persona-extra-scenarios", type=int, default=8)
    args = p.parse_args()

    args.out.mkdir(parents=True, exist_ok=True)

    files = [
        ("locomo_dataset.json", lambda data: expand_locomo(data, args.locomo_extra_turns, args.locomo_extra_tasks)),
        ("longmemeval_dataset.json", lambda data: expand_longmemeval(data, args.longmem_extra_knowledge)),
        ("halumem_dataset.json", lambda data: expand_halumem(data, args.halu_extra_facts, args.halu_extra_hallu)),
        ("personamem_dataset.json", lambda data: expand_personamem(data, args.persona_extra_scenarios)),
    ]

    for name, fn in files:
        src = args.source / name
        if not src.is_file():
            print(f"skip missing: {src}")
            continue
        data = json.loads(src.read_text(encoding="utf-8"))
        data = _deepcopy(data)
        fn(data)
        dst = args.out / name
        dst.write_text(json.dumps(data, ensure_ascii=False, indent=2), encoding="utf-8")
        print(f"wrote {dst}")

    print("\n下一步（看板 + 基准）：")
    print("  终端1: cd benchmarks && python3 dashboard_server.py --host 127.0.0.1 --port 8000")
    print("  浏览器: http://127.0.0.1:8000/")
    print("  终端2: cd benchmarks && python3 run_benchmarks.py --suite all --data-dir ../data/benchmarks/scaled --disable-fallback --stream-to-dashboard")


if __name__ == "__main__":
    main()
