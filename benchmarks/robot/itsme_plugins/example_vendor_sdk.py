#!/usr/bin/env python3
"""
Example vendor itsme SDK factory (drop-in for NEUROMEM_ITSME_BACKEND).

Replace VendorSdkClient.recognize_faces with the real itsme SDK call.
Must return PersonaCard-compatible identity only — never embeddings.
"""

from __future__ import annotations

from typing import Any, Dict, List, Optional

from itsme_adapter import PersonaCard


class VendorSdkClient:
    """Stand-in for a proprietary itsme client."""

    def __init__(self, api_key: str = "demo", endpoint: str = "https://itsme.example/v1"):
        self.api_key = api_key
        self.endpoint = endpoint

    def recognize_faces(
        self,
        *,
        scene_hint: str = "",
        frame_meta: Optional[Dict[str, Any]] = None,
    ) -> List[Dict[str, Any]]:
        """
        Vendor API shape (example). Real SDK should return opaque person ids.

        FORBIDDEN keys: embedding, feature_vector, image_bytes, raw_face
        """
        _ = frame_meta
        hint = scene_hint or ""
        catalog = [
            {"person_id": "face_alice_01", "name": "alice", "relation": "host", "score": 0.99},
            {"person_id": "face_spouse_01", "name": "小丽", "relation": "spouse", "score": 0.98},
            {"person_id": "face_guest_01", "name": "guest_bob", "relation": "guest", "score": 0.90},
        ]
        if "小丽" in hint or "spouse" in hint.lower():
            return [catalog[1]]
        if "guest" in hint.lower() or "bob" in hint.lower():
            return [catalog[2]]
        if "alice" in hint.lower() or "host" in hint.lower():
            return [catalog[0]]
        return [catalog[0]]


class VendorItsmeBackend:
    def __init__(self, client: Optional[VendorSdkClient] = None):
        self.client = client or VendorSdkClient()

    def recognize(self, *, scene_hint: str = "", **kwargs: Any) -> List[PersonaCard]:
        rows = self.client.recognize_faces(
            scene_hint=scene_hint,
            frame_meta=kwargs.get("frame_meta"),
        )
        cards: List[PersonaCard] = []
        for row in rows:
            cards.append(
                PersonaCard(
                    face_id=str(row["person_id"]),
                    display_name=str(row.get("name") or row["person_id"]),
                    confidence=float(row.get("score") or 1.0),
                    relationship=str(row.get("relation") or ""),
                )
            )
        return cards


def create_backend() -> VendorItsmeBackend:
    """Factory referenced by NEUROMEM_ITSME_BACKEND=module:...:create_backend"""
    return VendorItsmeBackend()
