#!/usr/bin/env python3
"""
Native itsme C-ABI backend (ctypes) for NeuroMem FaceID.

Loads libitsme (.dylib/.so) and maps ItsMePersonaCard → opaque PersonaCard only.
Never forwards reid / keypoints / embeddings into NeuroMem.

Env:
  ITSME_ROOT          default sibling ../itsme or absolute checkout
  ITSME_LIB           explicit path to libitsme.dylib / libitsme.so
  ITSME_MODEL_DIR     ONNX model directory (default: $ITSME_ROOT/models)
  ITSME_FACE_MODEL_ID default w600k_mbf
  ITSME_FACE_DIM      default 512
  ITSME_LOAD_MODELS   1/0 — call itsme_load_models on create (default 1 if dir exists)

Factory:
  NEUROMEM_ITSME_BACKEND=module:itsme_plugins.native_ctypes:create_backend
"""

from __future__ import annotations

import ctypes
import os
import time
from pathlib import Path
from typing import Any, List, Optional, Sequence

from itsme_adapter import PersonaCard

ITSME_ABI_VERSION = 8
ITSME_OK = 0
ITSME_ERROR_MODEL_NOT_LOADED = 9

# Verified against itsme include/itsme/types.h on arm64/x86_64 (sizeof=2720).
_PERSONA_CARD_SIZE = 2720


class ItsMeConfig(ctypes.Structure):
    _fields_ = [
        ("struct_size", ctypes.c_uint32),
        ("abi_version", ctypes.c_uint32),
        ("face_model_id", ctypes.c_char_p),
        ("face_embedding_dim", ctypes.c_int32),
        ("enable_auto_enroll", ctypes.c_int32),
        ("enable_voice", ctypes.c_int32),
    ]


class ItsMePersonaCard(ctypes.Structure):
    _fields_ = [
        ("abi_version", ctypes.c_uint32),
        ("struct_size", ctypes.c_uint32),
        ("user_id", ctypes.c_char * 64),
        ("display_name", ctypes.c_char * 64),
        ("confidence", ctypes.c_float),
        ("is_known", ctypes.c_int32),
        ("is_live", ctypes.c_int32),
        ("modality", ctypes.c_int32),
        ("gender", ctypes.c_int32),
        ("estimated_age", ctypes.c_int32),
        ("face_box", ctypes.c_float * 4),
        ("keypoints", ctypes.c_float * (17 * 3)),
        ("pose", ctypes.c_int32),
        ("keypoints_valid", ctypes.c_int32),
        ("reid", ctypes.c_float * 512),
        ("reid_valid", ctypes.c_int32),
        ("camera_trail", (ctypes.c_char * 32) * 8),
        ("trail_len", ctypes.c_uint32),
        ("lip_openness", ctypes.c_float),
        ("voice_quality", ctypes.c_float),
        ("is_speaking", ctypes.c_int32),
        ("quality_rejected", ctypes.c_int32),
        ("track_id", ctypes.c_int32),
    ]


assert ctypes.sizeof(ItsMePersonaCard) == _PERSONA_CARD_SIZE, (
    f"ItsMePersonaCard ABI mismatch: {ctypes.sizeof(ItsMePersonaCard)} != {_PERSONA_CARD_SIZE}"
)


def _default_itsme_root() -> Path:
    env = os.environ.get("ITSME_ROOT", "").strip()
    if env:
        return Path(env).expanduser().resolve()
    # …/iMemStone/benchmarks/robot/itsme_plugins → parents[3]=iMemStone → sibling itsme
    here = Path(__file__).resolve()
    sibling = here.parents[3].parent / "itsme"
    if sibling.is_dir():
        return sibling
    return Path("/Users/luocf/Desktop/worspace/2026Project/itsme")


def resolve_itsme_lib(explicit: Optional[str] = None) -> Path:
    if explicit:
        return Path(explicit).expanduser().resolve()
    env_lib = os.environ.get("ITSME_LIB", "").strip()
    if env_lib:
        return Path(env_lib).expanduser().resolve()
    root = _default_itsme_root()
    plugin_native = Path(__file__).resolve().parent / "native"
    candidates = [
        plugin_native / "libitsme.dylib",
        plugin_native / "libitsme.so",
        root / "build" / "libitsme.dylib",
        root / "build" / "libitsme.so",
        root / "build" / "libitsme.8.dylib",
        Path("/usr/local/lib/libitsme.dylib"),
        Path("/usr/local/lib/libitsme.so"),
    ]
    for c in candidates:
        if c.is_file():
            return c
    raise FileNotFoundError(
        "libitsme not found. Build shared target in itsme "
        "(cmake --build build --target itsme_shared) or set ITSME_LIB."
    )


def _c_str(buf: bytes) -> str:
    return buf.split(b"\x00", 1)[0].decode("utf-8", errors="replace").strip()


def persona_card_from_native(card: ItsMePersonaCard) -> Optional[PersonaCard]:
    """Strip biometrics — only opaque identity fields leave this boundary."""
    uid = _c_str(bytes(card.user_id))
    if not uid:
        # Unknown / quality-rejected track: skip unless display_name present as guest label
        name = _c_str(bytes(card.display_name))
        if not name:
            return None
        uid = f"face_unknown_{int(card.track_id)}"
    name = _c_str(bytes(card.display_name)) or uid
    extras = {
        "is_known": bool(card.is_known),
        "is_live": int(card.is_live),
        "modality": int(card.modality),
        "track_id": int(card.track_id),
        "quality_rejected": bool(card.quality_rejected),
    }
    # Explicitly never copy reid / keypoints / face_box into extras.
    return PersonaCard(
        face_id=uid,
        display_name=name,
        confidence=float(card.confidence),
        extras=extras,
    )


class NativeItsmeLib:
    def __init__(self, lib_path: Optional[str] = None):
        path = resolve_itsme_lib(lib_path)
        self.path = path
        self._dll = ctypes.CDLL(str(path))
        self._bind()

    def _bind(self) -> None:
        dll = self._dll
        dll.itsme_create.argtypes = [
            ctypes.POINTER(ItsMeConfig),
            ctypes.POINTER(ctypes.c_void_p),
        ]
        dll.itsme_create.restype = ctypes.c_int

        dll.itsme_destroy.argtypes = [ctypes.c_void_p]
        dll.itsme_destroy.restype = None

        dll.itsme_load_models.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
        dll.itsme_load_models.restype = ctypes.c_int

        dll.itsme_set_power_mode.argtypes = [ctypes.c_void_p, ctypes.c_int32]
        dll.itsme_set_power_mode.restype = ctypes.c_int

        dll.itsme_analyze_rgb.argtypes = [
            ctypes.c_void_p,
            ctypes.POINTER(ctypes.c_uint8),
            ctypes.c_int32,
            ctypes.c_int32,
            ctypes.c_int32,
            ctypes.c_int64,
            ctypes.c_int64,
            ctypes.POINTER(ItsMePersonaCard),
            ctypes.c_uint32,
            ctypes.POINTER(ctypes.c_uint32),
        ]
        dll.itsme_analyze_rgb.restype = ctypes.c_int

        dll.itsme_enroll_embedding.argtypes = [
            ctypes.c_void_p,
            ctypes.c_char_p,
            ctypes.c_char_p,
            ctypes.c_char_p,
            ctypes.POINTER(ctypes.c_float),
            ctypes.c_int32,
        ]
        dll.itsme_enroll_embedding.restype = ctypes.c_int


class NativeItsmeBackend:
    """Production-shaped backend: RGB frame → opaque PersonaCard list."""

    def __init__(
        self,
        *,
        lib_path: Optional[str] = None,
        model_dir: Optional[str] = None,
        face_model_id: str = "",
        face_dim: int = 0,
        load_models: Optional[bool] = None,
        max_cards: int = 8,
    ):
        self._lib = NativeItsmeLib(lib_path)
        self.max_cards = max(1, int(max_cards))
        self.face_model_id = (
            face_model_id
            or os.environ.get("ITSME_FACE_MODEL_ID", "w600k_mbf").strip()
            or "w600k_mbf"
        )
        self.face_dim = int(face_dim or os.environ.get("ITSME_FACE_DIM", "512") or 512)
        root = _default_itsme_root()
        self.model_dir = Path(
            model_dir
            or os.environ.get("ITSME_MODEL_DIR", "").strip()
            or (root / "models")
        ).expanduser()
        if load_models is None:
            flag = os.environ.get("ITSME_LOAD_MODELS", "").strip()
            if flag:
                load_models = flag not in ("0", "false", "False", "no")
            else:
                load_models = self.model_dir.is_dir()
        self._load_models = bool(load_models)
        self._handle = ctypes.c_void_p()
        self._model_id_buf = self.face_model_id.encode("utf-8")
        self._frame_id = 0
        self._create_engine()

    def _create_engine(self) -> None:
        cfg = ItsMeConfig(
            struct_size=ctypes.sizeof(ItsMeConfig),
            abi_version=ITSME_ABI_VERSION,
            face_model_id=self._model_id_buf,
            face_embedding_dim=self.face_dim,
            enable_auto_enroll=0,
            enable_voice=0,
        )
        rc = self._lib._dll.itsme_create(ctypes.byref(cfg), ctypes.byref(self._handle))
        if rc != ITSME_OK or not self._handle:
            raise RuntimeError(f"itsme_create failed: {rc}")
        self._lib._dll.itsme_set_power_mode(self._handle, 1)  # Active
        if self._load_models:
            rc = self._lib._dll.itsme_load_models(
                self._handle, str(self.model_dir).encode("utf-8")
            )
            if rc != ITSME_OK:
                # Allow create without models for enroll/submit paths; analyze_rgb needs them.
                self._models_ok = False
            else:
                self._models_ok = True
        else:
            self._models_ok = False

    def close(self) -> None:
        if self._handle:
            self._lib._dll.itsme_destroy(self._handle)
            self._handle = ctypes.c_void_p()

    def __del__(self) -> None:  # noqa: D401
        try:
            self.close()
        except Exception:
            pass

    def analyze_rgb(
        self,
        rgb: Sequence[int] | bytes | bytearray | memoryview,
        width: int,
        height: int,
        *,
        stride: int = 0,
        now_ms: Optional[int] = None,
    ) -> List[PersonaCard]:
        if not self._handle:
            raise RuntimeError("itsme handle closed")
        w, h = int(width), int(height)
        if w <= 0 or h <= 0:
            raise ValueError("width/height must be positive")
        raw = bytes(rgb)
        expect = w * h * 3 if int(stride or 0) <= 0 else int(stride) * h
        if len(raw) < expect:
            raise ValueError(f"rgb buffer too small: {len(raw)} < {expect}")
        buf = (ctypes.c_uint8 * len(raw)).from_buffer_copy(raw)
        cards = (ItsMePersonaCard * self.max_cards)()
        out_count = ctypes.c_uint32(0)
        self._frame_id += 1
        ts = int(now_ms if now_ms is not None else time.time() * 1000)
        rc = self._lib._dll.itsme_analyze_rgb(
            self._handle,
            buf,
            w,
            h,
            int(stride),
            ctypes.c_int64(self._frame_id),
            ctypes.c_int64(ts),
            cards,
            ctypes.c_uint32(self.max_cards),
            ctypes.byref(out_count),
        )
        if rc == ITSME_ERROR_MODEL_NOT_LOADED:
            raise RuntimeError(
                "itsme models not loaded; set ITSME_MODEL_DIR and ITSME_LOAD_MODELS=1"
            )
        if rc != ITSME_OK:
            raise RuntimeError(f"itsme_analyze_rgb failed: {rc}")
        return self._map_cards(cards, int(out_count.value))

    def _map_cards(
        self, cards: Any, count: int
    ) -> List[PersonaCard]:
        out: List[PersonaCard] = []
        for i in range(min(count, self.max_cards)):
            mapped = persona_card_from_native(cards[i])
            if mapped is not None:
                out.append(mapped)
        return out

    def recognize(self, *, scene_hint: str = "", **kwargs: Any) -> List[PersonaCard]:
        """
        ItsmeBackend protocol entry.

        Prefer kwargs['rgb'] + width/height for live frames.
        Without a frame: return empty (do not invent ids from scene_hint).
        """
        _ = scene_hint
        rgb = kwargs.get("rgb")
        if rgb is None:
            frame_meta = kwargs.get("frame_meta") or {}
            rgb = frame_meta.get("rgb")
            width = int(kwargs.get("width") or frame_meta.get("width") or 0)
            height = int(kwargs.get("height") or frame_meta.get("height") or 0)
            stride = int(kwargs.get("stride") or frame_meta.get("stride") or 0)
        else:
            width = int(kwargs.get("width") or 0)
            height = int(kwargs.get("height") or 0)
            stride = int(kwargs.get("stride") or 0)
        if rgb is None or width <= 0 or height <= 0:
            return []
        return self.analyze_rgb(rgb, width, height, stride=stride)


def create_backend() -> NativeItsmeBackend:
    """Factory for NEUROMEM_ITSME_BACKEND=module:itsme_plugins.native_ctypes:create_backend"""
    return NativeItsmeBackend()


def abi_self_check() -> dict:
    """Offline check used by automock — no dylib required beyond struct size."""
    return {
        "persona_card_sizeof": ctypes.sizeof(ItsMePersonaCard),
        "persona_card_expected": _PERSONA_CARD_SIZE,
        "config_sizeof": ctypes.sizeof(ItsMeConfig),
        "abi_version": ITSME_ABI_VERSION,
        "ok": ctypes.sizeof(ItsMePersonaCard) == _PERSONA_CARD_SIZE,
    }
