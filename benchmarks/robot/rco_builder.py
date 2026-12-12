#!/usr/bin/env python3
"""Build Robot Context Object (RCO) JSON for ProcessContext (robot-0.1 first-class)."""

from __future__ import annotations

import json
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Dict, List, Optional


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


# Kept for tests/diagnostics; C++ now maps actions via robot_actions.json.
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
    persist_memory: bool = True,
    face_id: Optional[str] = None,
    passenger_details: Optional[List[Dict[str, Any]]] = None,
) -> Dict[str, Any]:
    ts = timestamp or datetime.now(timezone.utc)
    resolved_role = role or "host"
    if resolved_role == "host" and str(user_id).startswith("guest_"):
        resolved_role = "guest"

    hour = ts.hour
    if hour < 6:
        tod = "early_morning"
    elif hour < 12:
        tod = "morning"
    elif hour < 18:
        tod = "afternoon"
    else:
        tod = "evening"

    user_block: Dict[str, Any] = {
        "user_id": user_id,
        "role": resolved_role,
        "humans_present": [user_id],
    }
    # Identity only (itsme): opaque face_id / display_name — never embeddings.
    details = list(passenger_details or [])
    if face_id and not details:
        details = [{"face_id": str(face_id), "display_name": str(user_id)}]
    if details:
        cleaned = []
        for d in details:
            if not isinstance(d, dict):
                continue
            fid = str(d.get("face_id") or "").strip()
            if not fid:
                continue
            cleaned.append(
                {
                    "face_id": fid,
                    "display_name": str(d.get("display_name") or fid),
                    **(
                        {"relationship": str(d["relationship"])}
                        if d.get("relationship")
                        else {}
                    ),
                    **(
                        {"confidence": float(d["confidence"])}
                        if d.get("confidence") is not None
                        else {}
                    ),
                }
            )
        if cleaned:
            user_block["passenger_details"] = cleaned
            user_block["face_id"] = cleaned[0]["face_id"]
            user_block["humans_present"] = [
                str(x.get("display_name") or x.get("face_id")) for x in cleaned
            ]

    return {
        "schema_version": "robot-0.1",
        "context_id": context_id,
        "timestamp": ts.isoformat().replace("+00:00", "Z"),
        "session_id": session_id,
        "home_id": home_id,
        "robot_id": robot_id,
        "persist_memory": bool(persist_memory),
        "memory": {"persist": bool(persist_memory)},
        "user": user_block,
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
        "environment": {
            "time_of_day": tod,
            "day_of_week": "weekday",
            "light_level": "normal",
        },
    }


def enrich_rco_for_ingest(rco: Dict[str, Any]) -> Dict[str, Any]:
    """Fold place/object/visual hints into raw_text for keyword/graph channels."""
    out = json.loads(json.dumps(rco, ensure_ascii=False))  # deep copy via JSON
    intent = out.setdefault("intent", {})
    spatial = out.get("spatial") or {}
    place = spatial.get("place_id") or "home_unknown"
    raw = str(intent.get("raw_text", ""))
    ctx = str(out.get("context_id") or "")
    objects = spatial.get("nearby_objects") or []

    if objects and all(o not in raw for o in objects):
        raw = f"{raw}（地点:{place}；附近:{','.join(objects)}）"
    elif place and place not in raw:
        raw = f"{raw}（地点:{place}）"
    if ctx and f"[ctx:{ctx}]" not in raw:
        raw = f"{raw} [ctx:{ctx}]"

    visual_objects = spatial.get("visual_objects") or []
    scene_objects = []
    hints = []
    for vo in visual_objects:
        if not isinstance(vo, dict):
            continue
        name = str(vo.get("display_name") or vo.get("name") or "")
        otype = str(vo.get("object_type") or name or "object")
        loc = str(vo.get("location") or vo.get("location_in_cabin") or place or "")
        if not name and not otype:
            continue
        scene_objects.append(
            {
                "object_type": otype,
                "display_name": name or otype,
                "location": loc,
                "confidence": float(vo.get("confidence", 0.92)),
            }
        )
        if name and loc:
            hints.append(f"{name}在{loc}")
        elif name:
            hints.append(name)

    if scene_objects:
        out["visual_perception"] = {"scene_objects": scene_objects}
        if hints:
            suffix = "；视觉：" + "，".join(hints)
            if suffix not in raw:
                raw = raw + suffix

    intent["raw_text"] = raw
    out["intent"] = intent
    return out


def rco_to_uco_json(rco: Dict[str, Any]) -> str:
    """Serialize enriched RCO for ProcessContext (robot-0.1 first-class, no cabin shim)."""
    return json.dumps(enrich_rco_for_ingest(rco), ensure_ascii=False)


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
