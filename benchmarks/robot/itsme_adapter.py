#!/usr/bin/env python3
"""
itsme → NeuroMem FaceID adapter (identity only).

itsme remains a separate face-identity engine. NeuroMem only accepts opaque
face_id / display_name bindings — never embeddings or raw images.
"""

from __future__ import annotations

from dataclasses import asdict, dataclass, field
from typing import Any, Dict, List, Optional


@dataclass
class PersonaCard:
    """Minimal identity card produced by itsme (or a mock)."""

    face_id: str
    display_name: str = ""
    confidence: float = 1.0
    home_id: str = "home_demo"
    relationship: str = ""  # e.g. spouse / child — optional label only
    extras: Dict[str, Any] = field(default_factory=dict)

    def __post_init__(self) -> None:
        if not self.face_id or not str(self.face_id).strip():
            raise ValueError("PersonaCard.face_id required")
        # Hard rule: reject embedding-like payloads if mistakenly passed in extras
        banned = ("embedding", "feature_vector", "image_bytes", "raw_face")
        for key in list(self.extras.keys()):
            if key.lower() in banned or "embedding" in key.lower():
                raise ValueError(f"PersonaCard must not carry biometric payload: {key}")


def persona_to_rco_user_patch(card: PersonaCard) -> Dict[str, Any]:
    """
    Patch fragment for RCO `user` / passenger_details.
    Only opaque ids + display names — safe to persist references.
    """
    detail = {
        "face_id": str(card.face_id),
        "display_name": str(card.display_name or card.face_id),
        "confidence": float(card.confidence),
    }
    if card.relationship:
        detail["relationship"] = str(card.relationship)
    return {
        "face_id": detail["face_id"],
        "passenger_details": [detail],
        "humans_present": [detail["display_name"]],
    }


def mock_itsme_recognize(
    *,
    scene_hint: str = "",
    known: Optional[List[PersonaCard]] = None,
) -> List[PersonaCard]:
    """
    Offline mock: map simple scene hints to PersonaCards (no vision stack).
    Production: replace with real itsme SDK call that returns the same shape.
    """
    roster = known or [
        PersonaCard(face_id="face_alice_01", display_name="alice", relationship="host"),
        PersonaCard(face_id="face_spouse_01", display_name="小丽", relationship="spouse"),
        PersonaCard(face_id="face_guest_01", display_name="guest_bob", relationship="guest"),
    ]
    hint = (scene_hint or "").lower()
    if not hint:
        return list(roster[:1])
    hits: List[PersonaCard] = []
    for card in roster:
        tokens = {card.face_id.lower(), card.display_name.lower(), card.relationship.lower()}
        if any(t and t in hint for t in tokens):
            hits.append(card)
    return hits or list(roster[:1])


def assert_no_embeddings(payload: Dict[str, Any]) -> None:
    """Gate helper for automock / OPC: fail if biometric fields sneak in."""
    blob = str(payload).lower()
    for bad in ("embedding", "feature_vector", "image_bytes"):
        if bad in blob:
            raise AssertionError(f"biometric field leaked into NeuroMem payload: {bad}")


def card_as_dict(card: PersonaCard) -> Dict[str, Any]:
    return asdict(card)
