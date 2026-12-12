#!/usr/bin/env python3
"""Build Robot Context Object (RCO) JSON and map to cockpit-compatible UCO for R0."""

from __future__ import annotations

import json
from datetime import datetime, timezone
from typing import Any, Dict, List, Optional


from pathlib import Path


def _load_action_map() -> Dict[str, str]:
    """Prefer config/profiles/robot_actions.json; fall back to built-in map."""
    default = {
        "NAVIGATE_TO": "NAVIGATION",
        "PICK_PLACE": "ITEM_PLACEMENT",
        "HANDOVER": "VOICE_COMMAND",
        "PREFERENCE_QUERY": "VOICE_COMMAND",
        "OBJECT_LOCATE": "VOICE_COMMAND",
        "CLEANING": "VOICE_COMMAND",
        "CHARGE": "SYSTEM_ALERT",
        "SOCIAL": "VOICE_COMMAND",
        "VOICE_COMMAND": "VOICE_COMMAND",
        "EMERGENCY_STOP": "SYSTEM_ALERT",
    }
    profile = Path(__file__).resolve().parents[2] / "config" / "profiles" / "robot_actions.json"
    if not profile.is_file():
        return default
    try:
        data = json.loads(profile.read_text(encoding="utf-8"))
        for item in data.get("actions") or []:
            aid = item.get("id")
            mapped = item.get("maps_to")
            if aid and mapped:
                default[str(aid)] = str(mapped)
    except (OSError, json.JSONDecodeError):
        pass
    return default


# R0: map robot actions onto existing ParsedAction strings the C++ validator accepts.
ACTION_MAP = _load_action_map()


def build_rco(
    context_id: str,
    session_id: str,
    user_id: str,
    raw_text: str,
    parsed_action: str = "VOICE_COMMAND",
    place_id: str = "home_living_room",
    home_id: str = "home_demo",
    robot_id: str = "robot_sim_01",
    nearby_objects: Optional[List[str]] = None,
    visual_objects: Optional[List[Dict[str, Any]]] = None,
    battery_pct: float = 87.0,
    confidence: float = 0.9,
    timestamp: Optional[datetime] = None,
    role: str = "host",
) -> Dict[str, Any]:
    ts = timestamp or datetime.now(timezone.utc)
    resolved_role = role or "host"
    if resolved_role == "host" and str(user_id).startswith("guest_"):
        resolved_role = "guest"
    return {
        "schema_version": "robot-0.1",
        "context_id": context_id,
        "timestamp": ts.isoformat().replace("+00:00", "Z"),
        "session_id": session_id,
        "home_id": home_id,
        "robot_id": robot_id,
        "user": {
            "user_id": user_id,
            "role": resolved_role,
            "humans_present": [user_id],
        },
        "intent": {
            "raw_text": raw_text,
            "parsed_action": parsed_action,
            "confidence": confidence,
        },
        "spatial": {
            "place_id": place_id,
            "map_id": "home_map_v1",
            "nearby_objects": nearby_objects or [],
            "visual_objects": visual_objects or [],
        },
        "robot_state": {
            "battery_pct": battery_pct,
            "mode": "assisting",
            "emergency_stop": False,
        },
    }


def rco_to_uco_json(rco: Dict[str, Any]) -> str:
    """Compatibility bridge: Robot-UCO → ProcessContext UCO v3.0 JSON."""
    session_id = rco.get("session_id") or rco.get("trip_chain_id") or "session_unknown"
    intent = rco.get("intent") or {}
    user = rco.get("user") or {}
    spatial = rco.get("spatial") or {}
    robot_state = rco.get("robot_state") or {}
    place = spatial.get("place_id") or "home_unknown"
    action = ACTION_MAP.get(str(intent.get("parsed_action", "VOICE_COMMAND")), "VOICE_COMMAND")

    # Enrich raw_text with place/object hints so keyword/graph channels can latch.
    # Always include context_id so fingerprints/content stay unique across events
    # (avoids coarse VOICE_COMMAND|place collisions swallowing later preferences).
    raw = str(intent.get("raw_text", ""))
    ctx = str(rco.get("context_id") or "")
    objects = spatial.get("nearby_objects") or []
    if objects and all(o not in raw for o in objects):
        raw = f"{raw}（地点:{place}；附近:{','.join(objects)}）"
    elif place and place not in raw:
        raw = f"{raw}（地点:{place}）"
    if ctx and f"[ctx:{ctx}]" not in raw:
        raw = f"{raw} [ctx:{ctx}]"

    hour = datetime.now(timezone.utc).hour
    if hour < 6:
        tod = "early_morning"
    elif hour < 12:
        tod = "morning"
    elif hour < 18:
        tod = "afternoon"
    else:
        tod = "evening"

    uco = {
        "schema_version": "3.0",
        "context_id": rco.get("context_id", "ctx_robot"),
        "timestamp": rco.get("timestamp") or datetime.now(timezone.utc).isoformat().replace("+00:00", "Z"),
        "trip_chain_id": session_id,
        "user": {
            "user_id": user.get("user_id", "robot_user"),
            "passengers": user.get("humans_present") or [user.get("user_id", "robot_user")],
        },
        "intent": {
            "raw_text": raw,
            "parsed_action": action,
            "confidence": float(intent.get("confidence", 0.85)),
        },
        "environment": {
            "time_of_day": tod,
            "day_of_week": "weekday",
            "location": {"geo_cluster": place, "poi_nearby": []},
            "cabin": {
                "temperature_c": 23.0,
                "humidity_pct": 45,
                "light_level": "normal",
            },
        },
        "vehicle_state": {
            "speed_kmh": 0,
            "battery_soc_pct": int(robot_state.get("battery_pct", 80)),
            "current_app": "robot_memstone",
            "bluetooth_connected": False,
            "trip_duration_min": 0,
        },
        "affective_state": {
            "driver_mood": "neutral",
            "stress_level": 0.2,
        },
        "oem_extensions": {
            "domain": "robot",
            "home_id": rco.get("home_id"),
            "robot_id": rco.get("robot_id"),
            "role": (user.get("role") or "host"),
            "robot_action": intent.get("parsed_action"),
            "nearby_objects": objects,
        },
    }

    # Round6: map robot visual detections → UCO visual_perception (VMU path)
    visual_objects = spatial.get("visual_objects") or []
    cabin_objects = []
    for vo in visual_objects:
        if not isinstance(vo, dict):
            continue
        name = str(vo.get("display_name") or vo.get("name") or "")
        otype = str(vo.get("object_type") or name or "object")
        loc = str(vo.get("location") or vo.get("location_in_cabin") or place or "")
        if not name and not otype:
            continue
        cabin_objects.append(
            {
                "object_type": otype,
                "display_name": name or otype,
                "location_in_cabin": loc,
                "confidence": float(vo.get("confidence", 0.92)),
            }
        )
    if cabin_objects:
        uco["visual_perception"] = {"cabin_objects": cabin_objects}
        # Fold detections into raw_text so EMU/keyword channels can recall
        # object+place even when multimodal VMU merge is thin.
        hints = []
        for c in cabin_objects:
            name = str(c.get("display_name") or c.get("object_type") or "")
            loc = str(c.get("location_in_cabin") or "")
            if name and loc:
                hints.append(f"{name}在{loc}")
            elif name:
                hints.append(name)
        if hints:
            intent_raw = str((uco.get("intent") or {}).get("raw_text") or "")
            suffix = "；视觉：" + "，".join(hints)
            if suffix not in intent_raw:
                uco["intent"]["raw_text"] = intent_raw + suffix

    return json.dumps(uco, ensure_ascii=False)


def validate_rco_required(rco: Dict[str, Any]) -> List[str]:
    errors: List[str] = []
    for key in ("schema_version", "context_id", "timestamp", "session_id", "user", "intent"):
        if key not in rco:
            errors.append(f"missing:{key}")
    if rco.get("schema_version") != "robot-0.1":
        errors.append("schema_version must be robot-0.1")
    user = rco.get("user") or {}
    if not user.get("user_id"):
        errors.append("missing:user.user_id")
    intent = rco.get("intent") or {}
    if not intent.get("raw_text"):
        errors.append("missing:intent.raw_text")
    if not intent.get("parsed_action"):
        errors.append("missing:intent.parsed_action")
    return errors
