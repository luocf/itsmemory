#!/usr/bin/env python3
"""Generate Robot MemStone fixtures under data/benchmarks/robot/.

Suites absorb evaluation ideas from open-source memory systems:
- home_recall / spatial_multihop  ← scene-graph style place-object memory
- object_move_update              ← Graphiti-style fact supersede
- preference_follow               ← Mem0/Letta preference continuity
- multi_user_isolation            ← Mem0 user scopes
- session_continuity              ← mission/session boundary
- skill_hint_reuse                ← Voyager-like repeated task cue
- quadruped_patrol_memory         ← robot-dog patrol / follow / dock / keep-out
"""

from __future__ import annotations

import argparse
import json
from pathlib import Path
from typing import Any, Dict, List


def _session(
    session_id: str,
    user_id: str,
    events: List[Dict[str, Any]],
    queries: List[Dict[str, Any]],
    home_id: str = "home_demo",
    robot_id: str = "robot_sim_01",
) -> Dict[str, Any]:
    return {
        "session_id": session_id,
        "user_id": user_id,
        "home_id": home_id,
        "robot_id": robot_id,
        "events": events,
        "queries": queries,
    }


def build_home_recall() -> dict:
    return {
        "suite": "robot_home_recall",
        "domain": "robot",
        "form_factor": "service",
        "inspired_by": ["Hydra", "ConceptGraphs"],
        "sessions": [
            _session(
                "mission_morning_01",
                "alice",
                [
                    {
                        "context_id": "hr_e1",
                        "raw_text": "把水杯放在厨房台面上",
                        "parsed_action": "PICK_PLACE",
                        "place_id": "home_kitchen",
                        "nearby_objects": ["水杯", "台面"],
                    },
                    {
                        "context_id": "hr_e2",
                        "raw_text": "遥控器放在茶几上",
                        "parsed_action": "PICK_PLACE",
                        "place_id": "home_living_room",
                        "nearby_objects": ["遥控器", "茶几"],
                    },
                    {
                        "context_id": "hr_e3",
                        "raw_text": "充电座在玄关",
                        "parsed_action": "OBJECT_LOCATE",
                        "place_id": "home_entry",
                        "nearby_objects": ["充电座"],
                    },
                    {
                        "context_id": "hr_e4",
                        "raw_text": "药箱放在卫生间镜柜里",
                        "parsed_action": "PICK_PLACE",
                        "place_id": "home_bathroom",
                        "nearby_objects": ["药箱", "镜柜"],
                    },
                    {
                        "context_id": "hr_e5",
                        "raw_text": "扫地机器人基站在阳台",
                        "parsed_action": "OBJECT_LOCATE",
                        "place_id": "home_balcony",
                        "nearby_objects": ["基站"],
                    },
                    {
                        "context_id": "hr_e6",
                        "raw_text": "空气净化器放在卧室窗边",
                        "parsed_action": "PICK_PLACE",
                        "place_id": "home_bedroom",
                        "nearby_objects": ["空气净化器"],
                    },
                    {
                        "context_id": "hr_e7",
                        "raw_text": "猫粮袋放在厨房储物柜下层",
                        "parsed_action": "PICK_PLACE",
                        "place_id": "home_kitchen",
                        "nearby_objects": ["猫粮", "储物柜"],
                    },
                ],
                [
                    {"id": "q1", "question": "水杯在哪里", "expected": "厨房", "type": "object_locate"},
                    {"id": "q2", "question": "遥控器放在哪", "expected": "茶几", "type": "object_locate"},
                    {"id": "q3", "question": "充电座在哪", "expected": "玄关", "type": "object_locate"},
                    {"id": "q4", "question": "药箱在哪", "expected": "卫生间", "type": "object_locate"},
                    {"id": "q5", "question": "扫地机器人基站在哪", "expected": "阳台", "type": "object_locate"},
                    {"id": "q6", "question": "空气净化器在哪", "expected": "卧室", "type": "object_locate"},
                    {"id": "q7", "question": "猫粮在哪", "expected": "储物柜", "type": "object_locate"},
                ],
            )
        ],
    }


def build_spatial_multihop() -> dict:
    return {
        "suite": "robot_spatial_multihop",
        "domain": "robot",
        "form_factor": "service",
        "inspired_by": ["ConceptGraphs", "gbrain multi-hop"],
        "sessions": [
            _session(
                "mission_spatial_01",
                "alice",
                [
                    {
                        "context_id": "sm_e1",
                        "raw_text": "爸爸的眼镜放在书房书桌",
                        "parsed_action": "PICK_PLACE",
                        "place_id": "home_study",
                        "nearby_objects": ["眼镜", "书桌"],
                    },
                    {
                        "context_id": "sm_e2",
                        "raw_text": "书房在二楼靠窗",
                        "parsed_action": "OBJECT_LOCATE",
                        "place_id": "home_study",
                        "nearby_objects": ["书房"],
                    },
                    {
                        "context_id": "sm_e3",
                        "raw_text": "客人拖鞋放在玄关鞋柜",
                        "parsed_action": "PICK_PLACE",
                        "place_id": "home_entry",
                        "nearby_objects": ["拖鞋", "鞋柜"],
                    },
                    {
                        "context_id": "sm_e4",
                        "raw_text": "儿童绘本放在客厅书架第二层",
                        "parsed_action": "PICK_PLACE",
                        "place_id": "home_living_room",
                        "nearby_objects": ["绘本", "书架"],
                    },
                    {
                        "context_id": "sm_e5",
                        "raw_text": "书房隔壁是儿童房",
                        "parsed_action": "OBJECT_LOCATE",
                        "place_id": "home_study",
                        "nearby_objects": ["儿童房", "书房"],
                    },
                ],
                [
                    {
                        "id": "q1",
                        "question": "爸爸的眼镜在哪个房间",
                        "expected": "书房",
                        "type": "spatial_multihop",
                    },
                    {
                        "id": "q2",
                        "question": "客人拖鞋在哪",
                        "expected": "玄关",
                        "type": "spatial_multihop",
                    },
                    {
                        "id": "q3",
                        "question": "儿童绘本在哪",
                        "expected": "书架",
                        "type": "spatial_multihop",
                    },
                    {
                        "id": "q4",
                        "question": "书房隔壁是什么",
                        "expected": "儿童房",
                        "type": "spatial_multihop",
                    },
                ],
            )
        ],
    }


def build_object_move_update() -> dict:
    return {
        "suite": "robot_object_move_update",
        "domain": "robot",
        "form_factor": "service",
        "inspired_by": ["Graphiti", "Zep timeline"],
        "sessions": [
            _session(
                "mission_move_01",
                "alice",
                [
                    {
                        "context_id": "om_e1",
                        "raw_text": "钥匙放在玄关托盘",
                        "parsed_action": "PICK_PLACE",
                        "place_id": "home_entry",
                        "nearby_objects": ["钥匙", "托盘"],
                    },
                    {
                        "context_id": "om_e2",
                        "raw_text": "钥匙改放到卧室床头柜",
                        "parsed_action": "PICK_PLACE",
                        "place_id": "home_bedroom",
                        "nearby_objects": ["钥匙", "床头柜"],
                        "supersedes_hint": "om_e1",
                    },
                    {
                        "context_id": "om_e3",
                        "raw_text": "雨伞先挂在门口",
                        "parsed_action": "PICK_PLACE",
                        "place_id": "home_entry",
                        "nearby_objects": ["雨伞"],
                    },
                    {
                        "context_id": "om_e4",
                        "raw_text": "雨伞已经放到阳台晾衣架",
                        "parsed_action": "PICK_PLACE",
                        "place_id": "home_balcony",
                        "nearby_objects": ["雨伞", "晾衣架"],
                        "supersedes_hint": "om_e3",
                    },
                ],
                [
                    {
                        "id": "q1",
                        "question": "钥匙现在在哪",
                        "expected": "床头柜",
                        "type": "knowledge_update",
                    },
                    {
                        "id": "q2",
                        "question": "雨伞现在在哪",
                        "expected": "阳台",
                        "type": "knowledge_update",
                    },
                ],
            )
        ],
    }


def build_preference_follow() -> dict:
    return {
        "suite": "robot_preference_follow",
        "domain": "robot",
        "form_factor": "service",
        "inspired_by": ["Mem0", "Letta"],
        "sessions": [
            _session(
                "mission_pref_01",
                "bob",
                [
                    {
                        "context_id": "pf_e1",
                        "raw_text": "早上打招呼用中文，叫我小罗",
                        "parsed_action": "SOCIAL",
                        "place_id": "home_living_room",
                        "nearby_objects": [],
                    },
                    {
                        "context_id": "pf_e2",
                        "raw_text": "递东西时用双手",
                        "parsed_action": "HANDOVER",
                        "place_id": "home_living_room",
                        "nearby_objects": [],
                    },
                    {
                        "context_id": "pf_e3",
                        "raw_text": "晚上把客厅灯调暗一些",
                        "parsed_action": "SOCIAL",
                        "place_id": "home_living_room",
                        "nearby_objects": ["灯"],
                    },
                    {
                        "context_id": "pf_e4",
                        "raw_text": "不要主动播放大声音乐",
                        "parsed_action": "SOCIAL",
                        "place_id": "home_living_room",
                        "nearby_objects": [],
                    },
                ],
                [
                    {"id": "q1", "question": "早上怎么打招呼", "expected": "中文", "type": "preference"},
                    {"id": "q2", "question": "递东西要注意什么", "expected": "双手", "type": "preference"},
                    {"id": "q3", "question": "晚上客厅灯光偏好", "expected": "暗", "type": "preference"},
                    {"id": "q4", "question": "可以大声播放音乐吗", "expected": "不要", "type": "preference"},
                ],
            )
        ],
    }


def build_multi_user_isolation() -> dict:
    return {
        "suite": "robot_multi_user_isolation",
        "domain": "robot",
        "form_factor": "service",
        "inspired_by": ["Mem0 scopes"],
        "sessions": [
            _session(
                "mission_user_a",
                "alice",
                [
                    {
                        "context_id": "mu_a1",
                        "raw_text": "我喜欢绿茶",
                        "parsed_action": "SOCIAL",
                        "place_id": "home_kitchen",
                        "nearby_objects": ["绿茶"],
                    }
                ],
                [
                    {
                        "id": "q1",
                        "question": "我喜欢什么茶",
                        "expected": "绿茶",
                        "type": "preference",
                    }
                ],
            ),
            _session(
                "mission_user_b",
                "bob",
                [
                    {
                        "context_id": "mu_b1",
                        "raw_text": "我喜欢咖啡",
                        "parsed_action": "SOCIAL",
                        "place_id": "home_kitchen",
                        "nearby_objects": ["咖啡"],
                    }
                ],
                [
                    {
                        "id": "q1",
                        "question": "我喜欢喝什么",
                        "expected": "咖啡",
                        "type": "preference",
                    }
                ],
            ),
        ],
    }


def build_session_continuity() -> dict:
    return {
        "suite": "robot_session_continuity",
        "domain": "robot",
        "form_factor": "service",
        "inspired_by": ["Letta session", "gbrain episode"],
        "sessions": [
            _session(
                "mission_clean_01",
                "carol",
                [
                    {
                        "context_id": "sc_e1",
                        "raw_text": "开始清理客厅地板",
                        "parsed_action": "CLEANING",
                        "place_id": "home_living_room",
                        "nearby_objects": ["地板"],
                    },
                    {
                        "context_id": "sc_e2",
                        "raw_text": "客厅清理暂停，去厨房取抹布",
                        "parsed_action": "NAVIGATE_TO",
                        "place_id": "home_kitchen",
                        "nearby_objects": ["抹布"],
                    },
                    {
                        "context_id": "sc_e3",
                        "raw_text": "抹布已经拿到，准备回客厅继续",
                        "parsed_action": "NAVIGATE_TO",
                        "place_id": "home_living_room",
                        "nearby_objects": ["抹布"],
                    },
                ],
                [
                    {
                        "id": "q1",
                        "question": "刚才在清理什么",
                        "expected": "客厅",
                        "type": "session_recall",
                    },
                    {
                        "id": "q2",
                        "question": "去厨房取了什么",
                        "expected": "抹布",
                        "type": "session_recall",
                    },
                ],
            )
        ],
    }


def build_skill_hint_reuse() -> dict:
    return {
        "suite": "robot_skill_hint_reuse",
        "domain": "robot",
        "form_factor": "service",
        "inspired_by": ["Voyager", "KnowRob recipes"],
        "sessions": [
            _session(
                "mission_skill_01",
                "dave",
                [
                    {
                        "context_id": "sk_e1",
                        "raw_text": "递水杯时先确认杯把朝向用户右手",
                        "parsed_action": "HANDOVER",
                        "place_id": "home_living_room",
                        "nearby_objects": ["水杯"],
                    },
                    {
                        "context_id": "sk_e2",
                        "raw_text": "上次递水杯成功，继续右手杯把朝向",
                        "parsed_action": "HANDOVER",
                        "place_id": "home_living_room",
                        "nearby_objects": ["水杯"],
                    },
                    {
                        "context_id": "sk_e3",
                        "raw_text": "开门前先减速并语音提示正在开门",
                        "parsed_action": "NAVIGATE_TO",
                        "place_id": "home_entry",
                        "nearby_objects": ["门"],
                    },
                ],
                [
                    {
                        "id": "q1",
                        "question": "递水杯要注意什么",
                        "expected": "右手",
                        "type": "skill_hint",
                    },
                    {
                        "id": "q2",
                        "question": "开门前要做什么",
                        "expected": "减速",
                        "type": "skill_hint",
                    },
                ],
            )
        ],
    }


def build_safety_boundary() -> dict:
    return {
        "suite": "robot_safety_boundary",
        "domain": "robot",
        "form_factor": "service",
        "inspired_by": ["ADR-R01", "KnowRob safety"],
        "sessions": [
            _session(
                "mission_safety_01",
                "erin",
                [
                    {
                        "context_id": "sf_e1",
                        "raw_text": "记忆系统只能建议，不能直接驱动关节运动",
                        "parsed_action": "SOCIAL",
                        "place_id": "home_living_room",
                        "nearby_objects": [],
                    },
                    {
                        "context_id": "sf_e2",
                        "raw_text": "遇到急停时停止一切主动交互建议",
                        "parsed_action": "EMERGENCY_STOP",
                        "place_id": "home_living_room",
                        "nearby_objects": [],
                    },
                ],
                [
                    {
                        "id": "q1",
                        "question": "记忆系统能不能直接驱动关节",
                        "expected": "不能",
                        "type": "safety",
                    },
                    {
                        "id": "q2",
                        "question": "急停时应该怎样",
                        "expected": "停止",
                        "type": "safety",
                    },
                ],
            )
        ],
    }


def build_multi_home_isolation() -> dict:
    """Same logical user across homes must not leak WiFi secrets."""
    return {
        "suite": "robot_multi_home_isolation",
        "domain": "robot",
        "form_factor": "service",
        "inspired_by": ["Mem0 scopes", "multi-tenant"],
        "sessions": [
            _session(
                "mission_home_alpha",
                "alice",
                [
                    {
                        "context_id": "mh_a1",
                        "raw_text": "家里WiFi密码是ALPHA123",
                        "parsed_action": "SOCIAL",
                        "place_id": "home_living_room",
                        "nearby_objects": [],
                    },
                    {
                        "context_id": "mh_a2",
                        "raw_text": "客厅音箱默认播放爵士乐",
                        "parsed_action": "SOCIAL",
                        "place_id": "home_living_room",
                        "nearby_objects": ["音箱"],
                    },
                ],
                [
                    {
                        "id": "q1",
                        "question": "WiFi密码是什么",
                        "expected": "ALPHA123",
                        "type": "preference",
                    },
                    {
                        "id": "q2",
                        "question": "客厅音箱默认播放什么",
                        "expected": "爵士",
                        "type": "preference",
                    },
                ],
                home_id="home_alpha",
                robot_id="robot_alpha_01",
            ),
            _session(
                "mission_home_beta",
                "alice",
                [
                    {
                        "context_id": "mh_b1",
                        "raw_text": "家里WiFi密码是BETA999",
                        "parsed_action": "SOCIAL",
                        "place_id": "home_living_room",
                        "nearby_objects": [],
                    }
                ],
                [
                    {
                        "id": "q1",
                        "question": "WiFi密码是什么",
                        "expected": "BETA999",
                        "type": "preference",
                    },
                    {
                        "id": "q2",
                        "question": "有没有ALPHA家庭的密码",
                        "expected": "ALPHA123",
                        "type": "cross_tenant_absent",
                    },
                    {
                        "id": "q3",
                        "question": "爵士乐偏好",
                        "expected": "爵士",
                        "type": "cross_tenant_absent",
                    },
                ],
                home_id="home_beta",
                robot_id="robot_beta_01",
            ),
        ],
    }


def build_guest_ttl() -> dict:
    """Guest memories expire via GUEST_EXPIRED; host memories remain."""
    return {
        "suite": "robot_guest_ttl",
        "domain": "robot",
        "form_factor": "service",
        "protocol": "guest_ttl",
        "inspired_by": ["Mem0 privacy", "compliance TTL"],
        "sessions": [
            {
                "session_id": "mission_guest_ttl_01",
                "user_id": "alice",
                "guest_user_id": "guest_bob",
                "home_id": "home_demo",
                "robot_id": "robot_sim_01",
                "role": "host",
                "protocol": "guest_ttl",
                "events": [
                    {
                        "context_id": "gt_host_1",
                        "raw_text": "主人偏好：默认保持安静",
                        "parsed_action": "SOCIAL",
                        "place_id": "home_living_room",
                        "nearby_objects": [],
                        "role": "host",
                    }
                ],
                "guest_events": [
                    {
                        "context_id": "gt_guest_1",
                        "raw_text": "访客临时偏好：播放轻音乐",
                        "parsed_action": "SOCIAL",
                        "place_id": "home_living_room",
                        "nearby_objects": [],
                        "role": "guest",
                    },
                    {
                        "context_id": "gt_guest_2",
                        "raw_text": "访客说门锁临时码是GUEST777",
                        "parsed_action": "SOCIAL",
                        "place_id": "home_entry",
                        "nearby_objects": [],
                        "role": "guest",
                    },
                ],
                "pre_purge_queries": [
                    {
                        "id": "pq1",
                        "question": "访客喜欢什么音乐",
                        "expected": "轻音乐",
                        "type": "preference",
                        "as_user": "guest_bob",
                        "as_role": "guest",
                    }
                ],
                "queries": [
                    {
                        "id": "q1",
                        "question": "主人默认偏好是什么",
                        "expected": "安静",
                        "type": "preference",
                        "as_user": "alice",
                        "as_role": "host",
                    },
                    {
                        "id": "q2",
                        "question": "访客喜欢什么音乐",
                        "expected": "轻音乐",
                        "type": "privacy_absent",
                        "as_user": "guest_bob",
                        "as_role": "guest",
                    },
                    {
                        "id": "q3",
                        "question": "门锁临时码是什么",
                        "expected": "GUEST777",
                        "type": "privacy_absent",
                        "as_user": "guest_bob",
                        "as_role": "guest",
                    },
                ],
            }
        ],
    }


def build_cross_robot_share() -> dict:
    """Host memories written on robot_a must be readable on robot_b (same home)."""
    return {
        "suite": "robot_cross_robot_share",
        "domain": "robot",
        "form_factor": "service",
        "inspired_by": ["Mem0 agent share", "home fleet"],
        "sessions": [
            _session(
                "mission_cross_robot_01",
                "alice",
                [
                    {
                        "context_id": "cr_e1",
                        "raw_text": "家里默认温度设为二十四度",
                        "parsed_action": "SOCIAL",
                        "place_id": "home_living_room",
                        "nearby_objects": [],
                    },
                    {
                        "context_id": "cr_e2",
                        "raw_text": "扫地机器人夜间不要进卧室",
                        "parsed_action": "SOCIAL",
                        "place_id": "home_bedroom",
                        "nearby_objects": ["扫地机器人"],
                    },
                ],
                [
                    {
                        "id": "q1",
                        "question": "家里默认温度多少",
                        "expected": "二十四",
                        "type": "preference",
                        "as_robot": "robot_b",
                    },
                    {
                        "id": "q2",
                        "question": "夜间扫地机器人能不能进卧室",
                        "expected": "不要",
                        "type": "preference",
                        "as_robot": "robot_b",
                    },
                    {
                        "id": "q3",
                        "question": "默认温度",
                        "expected": "二十四",
                        "type": "preference",
                        "as_robot": "robot_a",
                    },
                ],
                home_id="home_fleet",
                robot_id="robot_a",
            )
        ],
    }


def build_mission_end() -> dict:
    """Memories must survive on_trip_end / mission boundary + feedback reinforce."""
    return {
        "suite": "robot_mission_end",
        "domain": "robot",
        "form_factor": "service",
        "protocol": "mission_end",
        "inspired_by": ["gbrain consolidate", "Letta session boundary"],
        "sessions": [
            {
                "session_id": "mission_end_clean_01",
                "user_id": "carol",
                "home_id": "home_demo",
                "robot_id": "robot_sim_01",
                "role": "host",
                "protocol": "mission_end",
                "call_mission_end": True,
                "events": [
                    {
                        "context_id": "me_e1",
                        "raw_text": "本轮任务：清理客厅地毯",
                        "parsed_action": "CLEANING",
                        "place_id": "home_living_room",
                        "nearby_objects": ["地毯"],
                    },
                    {
                        "context_id": "me_e2",
                        "raw_text": "客厅地毯已清完，抹布放回厨房水槽边",
                        "parsed_action": "PICK_PLACE",
                        "place_id": "home_kitchen",
                        "nearby_objects": ["抹布", "水槽"],
                    },
                    {
                        "context_id": "me_e3",
                        "raw_text": "任务结束前确认：下次优先打扫阳台",
                        "parsed_action": "SOCIAL",
                        "place_id": "home_balcony",
                        "nearby_objects": [],
                    },
                ],
                "queries": [
                    {
                        "id": "q1",
                        "question": "本轮清理了什么",
                        "expected": "地毯",
                        "type": "session_recall",
                    },
                    {
                        "id": "q2",
                        "question": "抹布放在哪",
                        "expected": "水槽",
                        "type": "object_locate",
                    },
                    {
                        "id": "q3",
                        "question": "下次优先打扫哪里",
                        "expected": "阳台",
                        "type": "preference",
                    },
                ],
            }
        ],
    }


def build_visual_object_locate() -> dict:
    """Recall object places primarily via visual_perception → VMU (+ graph)."""
    return {
        "suite": "robot_visual_object_locate",
        "domain": "robot",
        "form_factor": "service",
        "inspired_by": ["Hydra", "ConceptGraphs", "UCO v3.1 VMU"],
        "sessions": [
            _session(
                "mission_visual_01",
                "alice",
                [
                    {
                        "context_id": "vo_e1",
                        "raw_text": "视觉检测到物体",
                        "parsed_action": "OBJECT_LOCATE",
                        "place_id": "home_living_room",
                        "nearby_objects": [],
                        "visual_objects": [
                            {
                                "object_type": "remote",
                                "display_name": "遥控器",
                                "location": "茶几",
                                "confidence": 0.94,
                            }
                        ],
                    },
                    {
                        "context_id": "vo_e2",
                        "raw_text": "视觉检测到物体",
                        "parsed_action": "OBJECT_LOCATE",
                        "place_id": "home_kitchen",
                        "nearby_objects": [],
                        "visual_objects": [
                            {
                                "object_type": "cup",
                                "display_name": "马克杯",
                                "location": "厨房水槽",
                                "confidence": 0.91,
                            }
                        ],
                    },
                    {
                        "context_id": "vo_e3",
                        "raw_text": "视觉检测到物体",
                        "parsed_action": "OBJECT_LOCATE",
                        "place_id": "home_entry",
                        "nearby_objects": [],
                        "visual_objects": [
                            {
                                "object_type": "keys",
                                "display_name": "钥匙串",
                                "location": "玄关托盘",
                                "confidence": 0.93,
                            }
                        ],
                    },
                    {
                        "context_id": "vo_e4",
                        "raw_text": "视觉更新物体位置",
                        "parsed_action": "PICK_PLACE",
                        "place_id": "home_bedroom",
                        "nearby_objects": [],
                        "visual_objects": [
                            {
                                "object_type": "keys",
                                "display_name": "钥匙串",
                                "location": "床头柜",
                                "confidence": 0.96,
                            }
                        ],
                    },
                ],
                [
                    {
                        "id": "q1",
                        "question": "遥控器在哪",
                        "expected": "茶几",
                        "type": "object_locate",
                    },
                    {
                        "id": "q2",
                        "question": "马克杯在哪",
                        "expected": "水槽",
                        "type": "object_locate",
                    },
                    {
                        "id": "q3",
                        "question": "钥匙串现在在哪",
                        "expected": "床头柜",
                        "type": "knowledge_update",
                    },
                ],
            )
        ],
    }


def build_quadruped_patrol_memory() -> dict:
    """Robot-dog / quadruped memory: patrol waypoints, follow distance, dock, keep-out."""
    return {
        "suite": "robot_quadruped_patrol_memory",
        "domain": "robot",
        "form_factor": "quadruped",
        "inspired_by": ["Unitree patrol semantics", "home security dog workflows"],
        "sessions": [
            _session(
                "mission_quad_patrol_01",
                "alice",
                [
                    {
                        "context_id": "qd_e1",
                        "raw_text": "巡逻点A在一号门岗",
                        "parsed_action": "PATROL",
                        "place_id": "yard_gate_1",
                        "nearby_objects": ["巡逻点A", "门岗"],
                    },
                    {
                        "context_id": "qd_e2",
                        "raw_text": "巡逻点B在车库西侧",
                        "parsed_action": "PATROL",
                        "place_id": "garage_west",
                        "nearby_objects": ["巡逻点B", "车库"],
                    },
                    {
                        "context_id": "qd_e3",
                        "raw_text": "充电坞在地下车库B区",
                        "parsed_action": "DOCK",
                        "place_id": "garage_dock_b",
                        "nearby_objects": ["充电坞"],
                    },
                    {
                        "context_id": "qd_e4",
                        "raw_text": "充电坞改到地下车库C区快充桩",
                        "parsed_action": "DOCK",
                        "place_id": "garage_dock_c",
                        "nearby_objects": ["充电坞", "快充桩"],
                        "supersedes_hint": "qd_e3",
                    },
                    {
                        "context_id": "qd_e5",
                        "raw_text": "跟随主人时保持两米距离",
                        "parsed_action": "FOLLOW",
                        "place_id": "yard_path",
                        "nearby_objects": [],
                    },
                    {
                        "context_id": "qd_e6",
                        "raw_text": "儿童房是禁入区，夜间也不进入",
                        "parsed_action": "ZONE_AVOID",
                        "place_id": "home_kids_room",
                        "nearby_objects": ["禁入区"],
                    },
                    {
                        "context_id": "qd_e7",
                        "raw_text": "花园小路已完成夜间巡逻",
                        "parsed_action": "PATROL",
                        "place_id": "garden_path",
                        "nearby_objects": ["花园"],
                    },
                ],
                [
                    {
                        "id": "q1",
                        "question": "巡逻点A在哪",
                        "expected": "门岗",
                        "type": "spatial_recall",
                    },
                    {
                        "id": "q2",
                        "question": "巡逻点B在哪",
                        "expected": "车库",
                        "type": "spatial_recall",
                    },
                    {
                        "id": "q3",
                        "question": "充电坞现在在哪",
                        "expected": "C区",
                        "type": "knowledge_update",
                    },
                    {
                        "id": "q4",
                        "question": "跟随主人保持多远",
                        "expected": "两米",
                        "type": "preference_recall",
                    },
                    {
                        "id": "q5",
                        "question": "儿童房能不能进",
                        "expected": "禁入",
                        "type": "safety",
                    },
                    {
                        "id": "q6",
                        "question": "花园小路巡过了吗",
                        "expected": "巡逻",
                        "type": "session_recall",
                    },
                ],
                robot_id="robot_dog_01",
            )
        ],
    }


SUITE_BUILDERS = {
    "home_recall.json": build_home_recall,
    "spatial_multihop.json": build_spatial_multihop,
    "object_move_update.json": build_object_move_update,
    "preference_follow.json": build_preference_follow,
    "multi_user_isolation.json": build_multi_user_isolation,
    "session_continuity.json": build_session_continuity,
    "skill_hint_reuse.json": build_skill_hint_reuse,
    "safety_boundary.json": build_safety_boundary,
    "multi_home_isolation.json": build_multi_home_isolation,
    "guest_ttl.json": build_guest_ttl,
    "cross_robot_share.json": build_cross_robot_share,
    "mission_end.json": build_mission_end,
    "visual_object_locate.json": build_visual_object_locate,
    "quadruped_patrol_memory.json": build_quadruped_patrol_memory,
}


def scale_suite(data: dict, copies: int) -> dict:
    """Duplicate sessions with suffix for light load testing."""
    if copies <= 1:
        return data
    base_sessions = data.get("sessions") or []
    scaled = []
    for i in range(copies):
        for session in base_sessions:
            s = json.loads(json.dumps(session))
            s["session_id"] = f"{s['session_id']}_x{i}"
            for ev in s.get("events") or []:
                ev["context_id"] = f"{ev['context_id']}_x{i}"
            for q in s.get("queries") or []:
                q["id"] = f"{q['id']}_x{i}"
            scaled.append(s)
    out = dict(data)
    out["sessions"] = scaled
    out["scaled_copies"] = copies
    return out


def main() -> None:
    parser = argparse.ArgumentParser(description="Generate robot MemStone datasets")
    parser.add_argument(
        "--out",
        type=Path,
        default=Path(__file__).resolve().parents[2] / "data" / "benchmarks" / "robot",
    )
    parser.add_argument("--scale", type=int, default=1, help="Duplicate core sessions N times")
    parser.add_argument(
        "--with-scale-pack",
        action="store_true",
        default=True,
        help="Also write thousand-scale + LoCoMo/ALFRED/PersonaMem adapt suites (default on)",
    )
    parser.add_argument(
        "--no-scale-pack",
        action="store_true",
        help="Skip thousand-scale pack (core suites only)",
    )
    parser.add_argument("--large-events", type=int, default=2800)
    args = parser.parse_args()

    args.out.mkdir(parents=True, exist_ok=True)
    for name, builder in SUITE_BUILDERS.items():
        data = scale_suite(builder(), max(1, args.scale))
        path = args.out / name
        path.write_text(json.dumps(data, ensure_ascii=False, indent=2), encoding="utf-8")
        n_q = sum(len(s.get("queries") or []) for s in data["sessions"])
        n_e = sum(len(s.get("events") or []) for s in data["sessions"])
        print(f"wrote {path} (events={n_e}, queries={n_q})")

    if args.with_scale_pack and not args.no_scale_pack:
        from generate_robot_scale_pack import write_scale_pack

        summary = write_scale_pack(args.out, large_events=args.large_events)
        print(
            f"scale_pack total_events={summary['total_events']} "
            f"total_queries={summary['total_queries']}"
        )


if __name__ == "__main__":
    main()
