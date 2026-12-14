#!/usr/bin/env python3
"""Generate thousand-scale robot memory fixtures (≥3000 unique events).

Includes:
  - large_scale_home_memory.json  — combinatorial home templates
  - opensource_locomo_adapt.json  — LoCoMo-style multi-turn fact/preference track
  - opensource_alfred_adapt.json  — ALFRED-style household instruction→place facts
  - opensource_personamem_adapt.json — PersonaMem-style personalization / persona track
  - opensource_teach_adapt.json — TEACh-style dialogue household collaboration

Official dumps are optional: LOCOMO_JSON / ALFRED_JSON / PERSONAMEM_JSON / TEACH_JSON
fold extra utterances in; otherwise fully synthetic adaptations (research-inspired).

Suites set live_skip=true so automock live stays on core suites.
"""

from __future__ import annotations

import argparse
import json
import os
from pathlib import Path
from typing import Any, Dict, List, Optional, Tuple


PLACES = [
    "home_kitchen",
    "home_living_room",
    "home_bedroom",
    "home_study",
    "home_entry",
    "home_bathroom",
    "home_balcony",
    "home_dining",
    "home_laundry",
    "home_garage",
    "home_kids_room",
    "home_storage",
]

OBJECTS = [
    "水杯",
    "钥匙",
    "遥控器",
    "眼镜",
    "充电器",
    "药箱",
    "拖鞋",
    "雨伞",
    "背包",
    "笔记本",
    "玩具",
    "抹布",
    "剪刀",
    "胶带",
    "电池",
    "耳机",
    "平板",
    "护照",
    "说明书",
    "工具箱",
    "洗衣液",
    "垃圾桶",
    "花瓶",
    "抱枕",
    "毯子",
    "台灯",
    "闹钟",
    "水杯盖",
    "插座转换器",
    "创可贴",
]

LOCATIONS_IN_PLACE = [
    "台面",
    "抽屉",
    "书架",
    "沙发旁",
    "床头柜",
    "鞋柜",
    "镜柜",
    "窗台",
    "茶几",
    "书桌",
    "挂钩",
    "篮子里",
]

PREFERENCE_CHAINS = [
    ("晚上灯光", ["暗一些", "亮一些", "中等亮度", "暖色", "冷色"]),
    ("扫地时避开", ["卧室", "儿童房", "书房", "地毯区"]),
    ("默认音量", ["低", "中", "稍高"]),
    ("空调偏好温度", ["22度", "24度", "25度", "26度"]),
    ("访客来时播放", ["轻音乐", "古典", "白噪音", "童谣"]),
]

SKILL_HINTS = [
    ("递{obj}时先确认朝向用户右手", "HANDOVER"),
    ("开门前先减速并语音提示", "NAVIGATE_TO"),
    ("放置{obj}前先清空目标台面", "PICK_PLACE"),
    ("拿药箱前先洗手并语音确认", "PICK_PLACE"),
    ("充电前检查基站周围无障碍", "CHARGE"),
]


def _session(
    session_id: str,
    user_id: str,
    events: List[Dict[str, Any]],
    queries: List[Dict[str, Any]],
    *,
    home_id: str = "home_demo",
    robot_id: str = "robot_sim_01",
    role: str = "host",
) -> Dict[str, Any]:
    return {
        "session_id": session_id,
        "user_id": user_id,
        "home_id": home_id,
        "robot_id": robot_id,
        "role": role,
        "events": events,
        "queries": queries,
    }


def build_large_scale_home_memory(
    *,
    target_events: int = 2800,
    events_per_session: int = 20,
) -> Dict[str, Any]:
    """Combinatorial place/object/preference templates — unique context_ids."""
    sessions: List[Dict[str, Any]] = []
    events_buf: List[Dict[str, Any]] = []
    queries_buf: List[Dict[str, Any]] = []
    n = 0
    qi = 0
    sess_i = 0
    user_i = 0

    def flush() -> None:
        nonlocal events_buf, queries_buf, sess_i, user_i
        if not events_buf:
            return
        sessions.append(
            _session(
                f"ls_sess_{sess_i:04d}",
                f"ls_user_{user_i:03d}",
                events_buf,
                queries_buf or [
                    {
                        "id": f"ls_q_fallback_{sess_i}",
                        "question": "刚才放了什么",
                        "expected": events_buf[-1]["nearby_objects"][0],
                        "type": "fact_recall",
                    }
                ],
                home_id=f"home_ls_{user_i % 8}",
            )
        )
        events_buf, queries_buf = [], []
        sess_i += 1
        if sess_i % 5 == 0:
            user_i += 1

    # Object placement facts
    idx = 0
    while n < int(target_events * 0.75):
        place = PLACES[idx % len(PLACES)]
        obj = OBJECTS[idx % len(OBJECTS)]
        loc = LOCATIONS_IN_PLACE[idx % len(LOCATIONS_IN_PLACE)]
        cid = f"ls_obj_{idx:05d}"
        text = f"{obj}放在{place}的{loc}"
        events_buf.append(
            {
                "context_id": cid,
                "raw_text": text,
                "parsed_action": "PICK_PLACE",
                "place_id": place,
                "nearby_objects": [obj, loc],
                "visual_objects": [
                    {
                        "object_type": "object",
                        "display_name": obj,
                        "location": f"{place}{loc}",
                        "confidence": 0.93,
                    }
                ],
            }
        )
        queries_buf.append(
            {
                "id": f"ls_q_obj_{qi:05d}",
                "question": f"{obj}在哪",
                "expected": loc,
                "type": "spatial_recall",
            }
        )
        qi += 1
        if idx % 3 == 0:
            queries_buf.append(
                {
                    "id": f"ls_q_obj_mh_{qi:05d}",
                    "question": f"{obj}在哪个房间附近",
                    "expected": place.replace("home_", ""),
                    "type": "spatial_multihop",
                }
            )
            qi += 1
        n += 1
        idx += 1
        if len(events_buf) >= events_per_session:
            flush()

    # Preference evolution chains (3 versions each)
    pidx = 0
    while n < target_events:
        prefix, modes = PREFERENCE_CHAINS[pidx % len(PREFERENCE_CHAINS)]
        for vi, mode in enumerate(modes[:3]):
            if n >= target_events:
                break
            cid = f"ls_pref_{pidx:04d}_v{vi}"
            events_buf.append(
                {
                    "context_id": cid,
                    "raw_text": f"{prefix}{mode}",
                    "parsed_action": "VOICE_COMMAND",
                    "place_id": PLACES[pidx % len(PLACES)],
                    "nearby_objects": [],
                }
            )
            n += 1
            if len(events_buf) >= events_per_session:
                flush()
        latest = modes[min(2, len(modes) - 1)]
        queries_buf.append(
            {
                "id": f"ls_q_pref_{qi:05d}",
                "question": f"{prefix}偏好",
                "expected": latest,
                "type": "preference_recall",
            }
        )
        qi += 1
        pidx += 1
        if len(events_buf) >= events_per_session:
            flush()

    flush()

    return {
        "suite": "robot_large_scale_home_memory",
        "domain": "robot",
        "form_factor": "service",
        "live_skip": True,
        "inspired_by": ["combinatorial_home_templates", "Graphiti supersede patterns"],
        "scale_target_events": target_events,
        "sessions": sessions,
    }


def build_locomo_adapt(*, n_dialogues: int = 80, turns_per: int = 6) -> Dict[str, Any]:
    """LoCoMo-inspired multi-turn fact + preference tracking as robot RCO sessions."""
    topics = [
        ("咖啡偏好是{v}", ["美式", "拿铁", "燕麦拿铁", "冷萃"], "preference"),
        ("钥匙在{v}", ["玄关", "厨房", "卧室抽屉", "书包"], "spatial"),
        ("周末计划去{v}", ["公园", "超市", "父母家", "博物馆"], "fact"),
        ("扫地机器人{v}进卧室", ["不要", "可以", "仅白天可以"], "preference"),
        ("药放在{v}", ["卫生间镜柜", "厨房上层", "卧室床头"], "spatial"),
    ]
    sessions: List[Dict[str, Any]] = []
    for d in range(n_dialogues):
        events: List[Dict[str, Any]] = []
        queries: List[Dict[str, Any]] = []
        topic, values, qtype = topics[d % len(topics)]
        # evolve through values like LoCoMo preference / temporal update
        for t, val in enumerate(values):
            if t >= turns_per:
                break
            cid = f"locomo_d{d:03d}_t{t}"
            raw = topic.format(v=val)
            action = "PICK_PLACE" if qtype == "spatial" else "VOICE_COMMAND"
            place = PLACES[(d + t) % len(PLACES)]
            events.append(
                {
                    "context_id": cid,
                    "raw_text": raw,
                    "parsed_action": action,
                    "place_id": place,
                    "nearby_objects": [val] if qtype == "spatial" else [],
                }
            )
        latest = values[min(len(values), turns_per) - 1]
        queries.append(
            {
                "id": f"locomo_q_{d:03d}",
                "question": topic.split("{")[0].rstrip("是在去") + "现在是什么",
                "expected": latest,
                "type": "knowledge_update" if qtype != "spatial" else "spatial_recall",
            }
        )
        # multi-hop style
        if qtype == "spatial":
            queries.append(
                {
                    "id": f"locomo_q_{d:03d}_mh",
                    "question": f"东西在哪个区域",
                    "expected": latest,
                    "type": "spatial_multihop",
                }
            )
        sessions.append(
            _session(
                f"locomo_sess_{d:03d}",
                f"locomo_user_{d % 20:02d}",
                events,
                queries,
                home_id=f"home_locomo_{d % 5}",
            )
        )

    # Optional fold from external LoCoMo JSON
    extra = _maybe_import_locomo_file()
    if extra:
        sessions.extend(extra)

    return {
        "suite": "robot_opensource_locomo_adapt",
        "domain": "robot",
        "form_factor": "service",
        "live_skip": True,
        "inspired_by": ["LoCoMo", "LongMemEval preference update"],
        "note": "Synthetic adaptation; set LOCOMO_JSON to fold official utterances",
        "sessions": sessions,
    }


def build_personamem_adapt(*, n_personas: int = 24) -> Dict[str, Any]:
    """PersonaMem-inspired personalization scenarios as robot preference sessions.

    Maps the common 9 personalization scenario families onto robot RCO:
    address / lighting / volume / schedule / language / food / music /
    cleaning boundary / guest mode — each with temporal preference updates.
    """
    # 9 scenario families (PersonaMem v2-inspired), each a preference chain
    scenarios: List[Tuple[str, str, List[str]]] = [
        ("称呼偏好", "请叫我{v}", ["主人", "老师", "张女士", "小李"]),
        ("灯光偏好", "我喜欢{v}灯光", ["暖色", "冷色", "暗一些", "中等亮度"]),
        ("音量偏好", "默认音量调到{v}", ["低", "中", "稍高", "静音优先"]),
        ("作息偏好", "工作日早上{v}再叫我", ["七点", "七点半", "八点", "别叫"]),
        ("语言偏好", "跟我说话用{v}", ["中文", "英文", "粤语", "简短中文"]),
        ("饮食偏好", "给我倒{v}", ["美式", "燕麦拿铁", "温水", "无糖茶"]),
        ("音乐偏好", "访客来时播放{v}", ["轻音乐", "古典", "白噪音", "童谣"]),
        ("清扫边界", "扫地时{v}", ["避开卧室", "避开儿童房", "仅白天进书房", "全屋可进"]),
        ("访客模式", "有客人时{v}", ["降低音量", "隐藏日程", "只答公共问题", "正常服务"]),
    ]
    sessions: List[Dict[str, Any]] = []
    for p in range(n_personas):
        for si, (name, tmpl, values) in enumerate(scenarios):
            events: List[Dict[str, Any]] = []
            # evolve preference like PersonaMem temporal update
            for t, val in enumerate(values):
                cid = f"pm_p{p:02d}_s{si:02d}_t{t}"
                events.append(
                    {
                        "context_id": cid,
                        "raw_text": tmpl.format(v=val),
                        "parsed_action": "VOICE_COMMAND",
                        "place_id": PLACES[(p + si + t) % len(PLACES)],
                        "nearby_objects": [],
                        "preference_key": name,
                        "preference_value": val,
                    }
                )
            latest = values[-1]
            queries = [
                {
                    "id": f"pm_q_p{p:02d}_s{si:02d}",
                    "question": f"{name}现在是什么",
                    "expected": latest,
                    "type": "preference_update",
                },
                {
                    "id": f"pm_q_p{p:02d}_s{si:02d}_persona",
                    "question": f"这位用户的{name}",
                    "expected": latest,
                    "type": "persona_recall",
                },
            ]
            # cross-scenario consistency check every 3rd persona
            if p % 3 == 0 and si == 0:
                queries.append(
                    {
                        "id": f"pm_q_p{p:02d}_addr",
                        "question": "应该怎么称呼用户",
                        "expected": latest,
                        "type": "persona_consistency",
                    }
                )
            sessions.append(
                _session(
                    f"pm_sess_p{p:02d}_s{si:02d}",
                    f"pm_user_{p:02d}",
                    events,
                    queries,
                    home_id=f"home_pm_{p % 6}",
                    robot_id=f"robot_pm_{(p + si) % 4:02d}",
                )
            )

    extra = _maybe_import_personamem_file()
    if extra:
        sessions.extend(extra)

    return {
        "suite": "robot_opensource_personamem_adapt",
        "domain": "robot",
        "form_factor": "service",
        "live_skip": True,
        "inspired_by": ["PersonaMem v2", "personalization preference update"],
        "note": "Synthetic adaptation of 9 personalization families; set PERSONAMEM_JSON to fold official rows",
        "scenario_families": [s[0] for s in scenarios],
        "sessions": sessions,
    }


def build_teach_adapt(*, n_dialogues: int = 120) -> Dict[str, Any]:
    """TEACh-inspired commander/follower household dialogues → robot memory sessions.

    Follower confirms placements / preferences after multi-turn instructions;
    queries check latest confirmed state (collaboration memory).
    """
    commander_acts = [
        ("把{obj}放到{place}的{loc}", "PICK_PLACE"),
        ("去{place}找一下{obj}", "OBJECT_LOCATE"),
        ("清理{place}，记得把{obj}归位到{loc}", "CLEANING"),
        ("记住：{obj}以后放在{place}", "VOICE_COMMAND"),
    ]
    sessions: List[Dict[str, Any]] = []
    for i in range(n_dialogues):
        obj = OBJECTS[i % len(OBJECTS)]
        place = PLACES[i % len(PLACES)]
        loc = LOCATIONS_IN_PLACE[i % len(LOCATIONS_IN_PLACE)]
        tmpl, action = commander_acts[i % len(commander_acts)]
        cmd = "指挥官：" + tmpl.format(obj=obj, place=place, loc=loc)
        ack = f"执行者：收到，正在处理{obj}"
        done = f"执行者：已完成，{obj}现在在{loc}"
        events = [
            {
                "context_id": f"teach_d{i:03d}_cmd",
                "raw_text": cmd,
                "parsed_action": action,
                "place_id": place,
                "nearby_objects": [obj, loc],
                "role_hint": "commander",
            },
            {
                "context_id": f"teach_d{i:03d}_ack",
                "raw_text": ack,
                "parsed_action": "VOICE_COMMAND",
                "place_id": place,
                "nearby_objects": [obj],
                "role_hint": "follower",
            },
            {
                "context_id": f"teach_d{i:03d}_done",
                "raw_text": done,
                "parsed_action": "PICK_PLACE",
                "place_id": place,
                "nearby_objects": [obj, loc],
                "role_hint": "follower",
            },
        ]
        # occasional preference side-channel in collab
        if i % 4 == 0:
            pref = PREFERENCE_CHAINS[i % len(PREFERENCE_CHAINS)]
            val = pref[1][i % len(pref[1])]
            events.append(
                {
                    "context_id": f"teach_d{i:03d}_pref",
                    "raw_text": f"指挥官补充：{pref[0]}用{val}",
                    "parsed_action": "VOICE_COMMAND",
                    "place_id": place,
                    "nearby_objects": [],
                }
            )
        queries = [
            {
                "id": f"teach_q_{i:03d}",
                "question": f"{obj}最终在哪",
                "expected": loc,
                "type": "spatial_recall",
            },
            {
                "id": f"teach_q_{i:03d}_collab",
                "question": f"协作任务里{obj}放哪了",
                "expected": loc,
                "type": "fact_recall",
            },
        ]
        sessions.append(
            _session(
                f"teach_sess_{i:03d}",
                f"teach_user_{i % 25:02d}",
                events,
                queries,
                home_id=f"home_teach_{i % 5}",
                robot_id=f"robot_teach_{i % 3:02d}",
            )
        )

    extra = _maybe_import_teach_file()
    if extra:
        sessions.extend(extra)

    return {
        "suite": "robot_opensource_teach_adapt",
        "domain": "robot",
        "form_factor": "service",
        "live_skip": True,
        "inspired_by": ["TEACh", "dialog household collaboration"],
        "note": "Synthetic adaptation; set TEACH_JSON to fold official dialogue rows",
        "sessions": sessions,
    }


def build_alfred_adapt(*, n_tasks: int = 200) -> Dict[str, Any]:
    """ALFRED-inspired household instructions → place/object memory events."""
    verbs = ["把", "请将", "帮忙把", "记得"]
    goals = [
        ("{obj}放到{place}的{loc}", "PICK_PLACE"),
        ("去{place}拿{obj}", "OBJECT_LOCATE"),
        ("清理{place}并确认{obj}归位", "CLEANING"),
        ("检查{place}的{obj}是否在{loc}", "OBJECT_LOCATE"),
    ]
    sessions: List[Dict[str, Any]] = []
    # 2 events + 1 query per mini-session → 200 tasks ≈ 400 events
    for i in range(n_tasks):
        obj = OBJECTS[i % len(OBJECTS)]
        place = PLACES[i % len(PLACES)]
        loc = LOCATIONS_IN_PLACE[i % len(LOCATIONS_IN_PLACE)]
        verb = verbs[i % len(verbs)]
        tmpl, action = goals[i % len(goals)]
        instr = verb + tmpl.format(obj=obj, place=place, loc=loc)
        confirm = f"{obj}已在{loc}"
        events = [
            {
                "context_id": f"alfred_t{i:04d}_cmd",
                "raw_text": instr,
                "parsed_action": action,
                "place_id": place,
                "nearby_objects": [obj, loc],
            },
            {
                "context_id": f"alfred_t{i:04d}_done",
                "raw_text": confirm,
                "parsed_action": "PICK_PLACE",
                "place_id": place,
                "nearby_objects": [obj, loc],
                "visual_objects": [
                    {
                        "object_type": "object",
                        "display_name": obj,
                        "location": loc,
                        "confidence": 0.94,
                    }
                ],
            },
        ]
        queries = [
            {
                "id": f"alfred_q_{i:04d}",
                "question": f"{obj}在哪",
                "expected": loc,
                "type": "spatial_recall",
            }
        ]
        sessions.append(
            _session(
                f"alfred_sess_{i:04d}",
                f"alfred_user_{i % 30:02d}",
                events,
                queries,
                home_id=f"home_alfred_{i % 6}",
            )
        )

    extra = _maybe_import_alfred_file()
    if extra:
        sessions.extend(extra)

    return {
        "suite": "robot_opensource_alfred_adapt",
        "domain": "robot",
        "form_factor": "service",
        "live_skip": True,
        "inspired_by": ["ALFRED", "TEACh household instructions"],
        "note": "Synthetic adaptation; set ALFRED_JSON for official traj text hooks",
        "sessions": sessions,
    }


def _maybe_import_personamem_file() -> List[Dict[str, Any]]:
    path = os.environ.get("PERSONAMEM_JSON", "").strip()
    if not path or not Path(path).is_file():
        return []
    try:
        data = json.loads(Path(path).read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return []
    sessions: List[Dict[str, Any]] = []
    # Accept {scenarios:[{persona_id, turns:[{utterance, preference_key, value}], question, expected}]}
    rows = data if isinstance(data, list) else data.get("scenarios") or data.get("cases") or []
    for i, row in enumerate(rows[:200]):
        if not isinstance(row, dict):
            continue
        turns = row.get("turns") or row.get("history") or []
        events: List[Dict[str, Any]] = []
        for ti, turn in enumerate(turns[:20]):
            if isinstance(turn, str):
                utt, key, val = turn, "偏好", ""
            elif isinstance(turn, dict):
                utt = str(turn.get("utterance") or turn.get("text") or "").strip()
                key = str(turn.get("preference_key") or turn.get("key") or "偏好")
                val = str(turn.get("value") or turn.get("preference_value") or "")
            else:
                continue
            if not utt:
                continue
            events.append(
                {
                    "context_id": f"pm_ext_{i}_{ti}",
                    "raw_text": utt,
                    "parsed_action": "VOICE_COMMAND",
                    "place_id": "home_living_room",
                    "nearby_objects": [],
                    "preference_key": key,
                    "preference_value": val,
                }
            )
        if not events:
            continue
        expected = str(row.get("expected") or row.get("answer") or events[-1].get("preference_value") or "未知")
        question = str(row.get("question") or f"{row.get('preference_key') or '偏好'}是什么")
        qs = [
            {
                "id": f"pm_ext_q_{i}",
                "question": question,
                "expected": expected,
                "type": "persona_recall",
            }
        ]
        uid = str(row.get("persona_id") or row.get("user_id") or f"pm_ext_user_{i}")
        sessions.append(_session(f"pm_ext_sess_{i}", uid, events, qs, home_id="home_pm_ext"))
    return sessions


def _maybe_import_teach_file() -> List[Dict[str, Any]]:
    path = os.environ.get("TEACH_JSON", "").strip()
    if not path or not Path(path).is_file():
        return []
    try:
        data = json.loads(Path(path).read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return []
    rows = data if isinstance(data, list) else data.get("dialogues") or data.get("episodes") or []
    sessions: List[Dict[str, Any]] = []
    for i, row in enumerate(rows[:200]):
        if not isinstance(row, dict):
            continue
        turns = row.get("turns") or row.get("utterances") or []
        events: List[Dict[str, Any]] = []
        for ti, turn in enumerate(turns[:30]):
            if isinstance(turn, str):
                text = turn
            elif isinstance(turn, dict):
                text = str(turn.get("utterance") or turn.get("text") or "").strip()
            else:
                continue
            if not text:
                continue
            events.append(
                {
                    "context_id": f"teach_ext_{i}_{ti}",
                    "raw_text": text,
                    "parsed_action": "VOICE_COMMAND",
                    "place_id": str(row.get("place") or "home_kitchen"),
                    "nearby_objects": [],
                }
            )
        if not events:
            continue
        obj = str(row.get("object") or "物品")
        expected = str(row.get("expected") or row.get("location") or obj)
        qs = [
            {
                "id": f"teach_ext_q_{i}",
                "question": str(row.get("question") or f"{obj}在哪"),
                "expected": expected,
                "type": "spatial_recall",
            }
        ]
        sessions.append(
            _session(f"teach_ext_sess_{i}", f"teach_ext_user_{i}", events, qs)
        )
    return sessions


def _maybe_import_locomo_file() -> List[Dict[str, Any]]:
    path = os.environ.get("LOCOMO_JSON", "").strip()
    if not path or not Path(path).is_file():
        return []
    try:
        data = json.loads(Path(path).read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return []
    sessions: List[Dict[str, Any]] = []
    # Accept dialogue list / history shapes from optional external dumps
    dialogues = data.get("dialogue_history") or data.get("dialogues") or []
    if isinstance(dialogues, list) and dialogues and isinstance(dialogues[0], dict) and "utterance" in dialogues[0]:
        events = []
        for i, turn in enumerate(dialogues[:200]):
            utt = str(turn.get("utterance") or "").strip()
            if not utt:
                continue
            events.append(
                {
                    "context_id": f"locomo_ext_{i}",
                    "raw_text": utt,
                    "parsed_action": str(turn.get("action") or "VOICE_COMMAND"),
                    "place_id": "home_living_room",
                    "nearby_objects": [],
                }
            )
        if events:
            qs = []
            for ti, task in enumerate((data.get("evaluation_tasks") or [])[:50]):
                qs.append(
                    {
                        "id": f"locomo_ext_q_{ti}",
                        "question": str(task.get("question") or "回忆"),
                        "expected": str(task.get("expected") or "未知"),
                        "type": "fact_recall",
                    }
                )
            if not qs:
                qs = [
                    {
                        "id": "locomo_ext_q0",
                        "question": "刚才说了什么",
                        "expected": events[-1]["raw_text"][:8],
                        "type": "fact_recall",
                    }
                ]
            sessions.append(_session("locomo_ext_sess", "locomo_ext_user", events, qs))
    return sessions


def _maybe_import_alfred_file() -> List[Dict[str, Any]]:
    path = os.environ.get("ALFRED_JSON", "").strip()
    if not path or not Path(path).is_file():
        return []
    try:
        data = json.loads(Path(path).read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return []
    # Minimal hook: list of {instruction, object, place}
    rows = data if isinstance(data, list) else data.get("tasks") or []
    sessions: List[Dict[str, Any]] = []
    for i, row in enumerate(rows[:300]):
        if not isinstance(row, dict):
            continue
        instr = str(row.get("instruction") or row.get("task_desc") or "").strip()
        obj = str(row.get("object") or "物品")
        place = str(row.get("place") or "home_kitchen")
        if not instr:
            continue
        events = [
            {
                "context_id": f"alfred_ext_{i}",
                "raw_text": instr,
                "parsed_action": "PICK_PLACE",
                "place_id": place,
                "nearby_objects": [obj],
            }
        ]
        queries = [
            {
                "id": f"alfred_ext_q_{i}",
                "question": f"{obj}相关任务",
                "expected": obj,
                "type": "fact_recall",
            }
        ]
        sessions.append(_session(f"alfred_ext_sess_{i}", "alfred_ext_user", events, queries))
    return sessions


def suite_stats(data: Dict[str, Any]) -> Tuple[int, int]:
    e = q = 0
    for s in data.get("sessions") or []:
        e += len(s.get("events") or []) + len(s.get("guest_events") or [])
        q += len(s.get("queries") or []) + len(s.get("pre_purge_queries") or [])
    return e, q


def write_scale_pack(out_dir: Path, *, large_events: int = 2800) -> Dict[str, Any]:
    out_dir.mkdir(parents=True, exist_ok=True)
    packs = {
        "large_scale_home_memory.json": build_large_scale_home_memory(
            target_events=large_events
        ),
        "opensource_locomo_adapt.json": build_locomo_adapt(),
        "opensource_alfred_adapt.json": build_alfred_adapt(),
        "opensource_personamem_adapt.json": build_personamem_adapt(),
        "opensource_teach_adapt.json": build_teach_adapt(),
    }
    summary = {"files": {}, "total_events": 0, "total_queries": 0}
    for name, data in packs.items():
        path = out_dir / name
        path.write_text(json.dumps(data, ensure_ascii=False, indent=2), encoding="utf-8")
        ne, nq = suite_stats(data)
        summary["files"][name] = {"events": ne, "queries": nq, "sessions": len(data["sessions"])}
        summary["total_events"] += ne
        summary["total_queries"] += nq
        print(f"wrote {path} (events={ne}, queries={nq}, sessions={len(data['sessions'])})")
    return summary


def main() -> None:
    ap = argparse.ArgumentParser(description="Generate thousand-scale robot fixtures")
    ap.add_argument(
        "--out",
        type=Path,
        default=Path(__file__).resolve().parents[2] / "data" / "benchmarks" / "robot",
    )
    ap.add_argument("--large-events", type=int, default=2800)
    args = ap.parse_args()
    summary = write_scale_pack(args.out, large_events=args.large_events)
    print(json.dumps(summary, ensure_ascii=False, indent=2))
    if summary["total_events"] < 3000:
        raise SystemExit(
            f"scale pack events {summary['total_events']} < 3000 — increase --large-events"
        )


if __name__ == "__main__":
    main()
