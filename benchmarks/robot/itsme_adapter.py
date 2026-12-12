#!/usr/bin/env python3
"""
itsme → NeuroMem FaceID adapter (identity only).

itsme remains a separate face-identity engine. NeuroMem only accepts opaque
face_id / display_name bindings — never embeddings or raw images.

Production hook:
  export NEUROMEM_ITSME_BACKEND=mock|module:path.to.factory
  factory() -> object with recognize(scene_hint=..., **kwargs) -> List[PersonaCard]
"""

from __future__ import annotations

import importlib
import os
from dataclasses import asdict, dataclass, field
from typing import Any, Dict, List, Optional, Protocol, runtime_checkable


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
        banned = ("embedding", "feature_vector", "image_bytes", "raw_face")
        for key in list(self.extras.keys()):
            if key.lower() in banned or "embedding" in key.lower():
                raise ValueError(f"PersonaCard must not carry biometric payload: {key}")


@runtime_checkable
class ItsmeBackend(Protocol):
    def recognize(self, *, scene_hint: str = "", **kwargs: Any) -> List[PersonaCard]:
        ...


def persona_to_rco_user_patch(card: PersonaCard) -> Dict[str, Any]:
    """Patch fragment for RCO `user` / passenger_details (opaque ids only)."""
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


class MockItsmeBackend:
    """Default offline backend — no vision stack."""

    def __init__(self, known: Optional[List[PersonaCard]] = None):
        self.known = known or [
            PersonaCard(face_id="face_alice_01", display_name="alice", relationship="host"),
            PersonaCard(face_id="face_spouse_01", display_name="小丽", relationship="spouse"),
            PersonaCard(face_id="face_guest_01", display_name="guest_bob", relationship="guest"),
        ]

    def recognize(self, *, scene_hint: str = "", **kwargs: Any) -> List[PersonaCard]:
        hint = (scene_hint or "").lower()
        if not hint:
            return list(self.known[:1])
        hits: List[PersonaCard] = []
        for card in self.known:
            tokens = {card.face_id.lower(), card.display_name.lower(), card.relationship.lower()}
            if any(t and t in hint for t in tokens):
                hits.append(card)
        return hits or list(self.known[:1])


def mock_itsme_recognize(
    *,
    scene_hint: str = "",
    known: Optional[List[PersonaCard]] = None,
) -> List[PersonaCard]:
    """Backward-compatible helper used by docs / smoke tests."""
    return MockItsmeBackend(known=known).recognize(scene_hint=scene_hint)


def load_itsme_backend(spec: Optional[str] = None) -> ItsmeBackend:
    """
    Resolve backend from NEUROMEM_ITSME_BACKEND or explicit spec.

    Values:
      - mock (default)
      - module:fully.qualified.factory  (factory returns ItsmeBackend)
    """
    raw = (spec if spec is not None else os.environ.get("NEUROMEM_ITSME_BACKEND", "mock")).strip()
    if not raw or raw == "mock":
        return MockItsmeBackend()
    if raw.startswith("module:"):
        path = raw[len("module:") :]
        mod_name, _, attr = path.partition(":")
        if not attr:
            # module:pkg.mod.factory_fn
            mod_name, _, attr = path.rpartition(".")
        if not mod_name or not attr:
            raise ValueError(f"invalid module backend spec: {raw}")
        mod = importlib.import_module(mod_name)
        factory = getattr(mod, attr)
        backend = factory() if callable(factory) else factory
        if not isinstance(backend, ItsmeBackend):
            # duck-type: require recognize()
            if not hasattr(backend, "recognize"):
                raise TypeError(f"backend {backend!r} missing recognize()")
        return backend  # type: ignore[return-value]
    raise ValueError(f"unknown itsme backend: {raw}")


def recognize_persons(*, scene_hint: str = "", backend: Optional[ItsmeBackend] = None) -> List[PersonaCard]:
    """Production entry: always go through pluggable backend."""
    eng = backend or load_itsme_backend()
    cards = eng.recognize(scene_hint=scene_hint)
    for c in cards:
        assert_no_embeddings(asdict(c))
    return cards


def assert_no_embeddings(payload: Dict[str, Any]) -> None:
    blob = str(payload).lower()
    for bad in ("embedding", "feature_vector", "image_bytes"):
        if bad in blob:
            raise AssertionError(f"biometric field leaked into NeuroMem payload: {bad}")


def card_as_dict(card: PersonaCard) -> Dict[str, Any]:
    return asdict(card)
