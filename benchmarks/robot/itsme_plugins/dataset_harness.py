#!/usr/bin/env python3
"""
Open FaceID dataset harness → opaque PersonaCard only.

Discovers identity folders / LFW-style pairs under FACEID_DATASET_ROOT.
Never loads embeddings into NeuroMem payloads.

Self-test (no external data):
  python3 -m itsme_plugins.dataset_harness --self-test
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import re
import tempfile
from pathlib import Path
from typing import Any, Dict, List, Optional, Sequence

from dataclasses import asdict

from itsme_adapter import PersonaCard, assert_no_embeddings, persona_to_rco_user_patch

IMAGE_EXTS = {".jpg", ".jpeg", ".png", ".bmp", ".webp", ".ppm"}
CATALOG_PATH = Path(__file__).resolve().parents[1] / "datasets" / "open_datasets_catalog.json"


def load_catalog(path: Optional[Path] = None) -> Dict[str, Any]:
    p = path or CATALOG_PATH
    return json.loads(p.read_text(encoding="utf-8"))


def catalog_summary(cat: Optional[Dict[str, Any]] = None) -> Dict[str, Any]:
    data = cat or load_catalog()
    cats = data.get("categories") or {}
    return {
        "schema_version": data.get("schema_version"),
        "face_recognition": len(cats.get("face_recognition") or []),
        "liveness": len(cats.get("liveness") or []),
        "robot_memory": len(cats.get("robot_memory") or []),
        "avoid": len(cats.get("avoid") or []),
        "p0_face": [
            x["id"]
            for x in (cats.get("face_recognition") or [])
            if x.get("priority") == "P0"
        ],
        "p0_liveness": [
            x["id"] for x in (cats.get("liveness") or []) if x.get("priority") == "P0"
        ],
    }


def opaque_face_id(identity_name: str) -> str:
    """Stable opaque id — not a biometric, just a deterministic label."""
    raw = re.sub(r"[^a-zA-Z0-9_\-]+", "_", identity_name.strip())[:40].strip("_")
    digest = hashlib.sha1(identity_name.encode("utf-8")).hexdigest()[:10]
    base = raw.lower() or "person"
    return f"face_{base}_{digest}"


def _is_image(path: Path) -> bool:
    return path.is_file() and path.suffix.lower() in IMAGE_EXTS


def list_identity_dirs(root: Path) -> List[Path]:
    if not root.is_dir():
        return []
    dirs = [p for p in sorted(root.iterdir()) if p.is_dir() and not p.name.startswith(".")]
    # LFW sometimes has images directly under identity dirs
    with_images = []
    for d in dirs:
        if any(_is_image(x) for x in d.iterdir() if x.is_file()):
            with_images.append(d)
        else:
            # one more level (e.g. split/train/identity)
            nested = [
                c
                for c in d.iterdir()
                if c.is_dir() and any(_is_image(x) for x in c.iterdir() if x.is_file())
            ]
            if nested:
                with_images.extend(nested)
    return with_images


def identities_to_cards(
    identity_dirs: Sequence[Path],
    *,
    max_identities: int = 32,
    relationship: str = "",
) -> List[PersonaCard]:
    cards: List[PersonaCard] = []
    for d in list(identity_dirs)[: max(0, int(max_identities))]:
        name = d.name
        n_img = sum(1 for x in d.iterdir() if _is_image(x))
        cards.append(
            PersonaCard(
                face_id=opaque_face_id(name),
                display_name=name.replace("_", " "),
                confidence=1.0,
                relationship=relationship,
                extras={"source_identity": name, "image_count": n_img, "dataset_local": True},
            )
        )
    for c in cards:
        assert_no_embeddings(asdict(c))
    return cards


def parse_lfw_pairs(pairs_path: Path, *, max_pairs: int = 100) -> List[Dict[str, Any]]:
    """
    LFW pairs.txt subset parser.
    Format after header: matched lines `name n1 n2`; mismatched `name1 n1 name2 n2`.
    """
    lines = pairs_path.read_text(encoding="utf-8", errors="replace").splitlines()
    if not lines:
        return []
    start = 1 if lines[0].strip().isdigit() or "\t" not in lines[0] and len(lines[0].split()) <= 2 else 0
    # classic: first line is fold count
    if lines and re.match(r"^\d+(\s+\d+)?$", lines[0].strip()):
        start = 1
    out: List[Dict[str, Any]] = []
    for line in lines[start:]:
        parts = line.strip().split()
        if len(parts) == 3:
            name, n1, n2 = parts
            out.append(
                {
                    "matched": True,
                    "a_id": opaque_face_id(name),
                    "b_id": opaque_face_id(name),
                    "a_name": name,
                    "b_name": name,
                    "a_idx": int(n1),
                    "b_idx": int(n2),
                }
            )
        elif len(parts) == 4:
            name1, n1, name2, n2 = parts
            out.append(
                {
                    "matched": False,
                    "a_id": opaque_face_id(name1),
                    "b_id": opaque_face_id(name2),
                    "a_name": name1,
                    "b_name": name2,
                    "a_idx": int(n1),
                    "b_idx": int(n2),
                }
            )
        if len(out) >= max_pairs:
            break
    return out


def probe_dataset_root(
    root: Path,
    *,
    dataset_id: str = "",
    max_identities: int = 32,
    max_pairs: int = 50,
) -> Dict[str, Any]:
    root = root.expanduser().resolve()
    result: Dict[str, Any] = {
        "root": str(root),
        "dataset_id": dataset_id or os.environ.get("FACEID_DATASET_ID", ""),
        "exists": root.is_dir(),
        "identities": 0,
        "cards": [],
        "pairs": [],
        "ok": False,
        "notes": [],
    }
    if not root.is_dir():
        result["notes"].append("root missing")
        return result

    id_dirs = list_identity_dirs(root)
    # LFW often: root/lfw/identity or root/identity
    if not id_dirs:
        for cand in (root / "lfw", root / "lfw_funneled", root / "images"):
            if cand.is_dir():
                id_dirs = list_identity_dirs(cand)
                if id_dirs:
                    result["notes"].append(f"using nested {cand.name}")
                    break

    cards = identities_to_cards(id_dirs, max_identities=max_identities)
    result["identities"] = len(id_dirs)
    result["cards"] = [
        {
            "face_id": c.face_id,
            "display_name": c.display_name,
            "image_count": (c.extras or {}).get("image_count"),
        }
        for c in cards
    ]

    pairs_file = None
    for name in ("pairs.txt", "pairs_lfw.txt"):
        for cand in (root / name, root.parent / name):
            if cand.is_file():
                pairs_file = cand
                break
        if pairs_file:
            break
    if pairs_file:
        result["pairs"] = parse_lfw_pairs(pairs_file, max_pairs=max_pairs)
        result["notes"].append(f"pairs from {pairs_file.name}")

    # RCO patches must stay embedding-free
    for c in cards[:3]:
        patch = persona_to_rco_user_patch(c)
        assert_no_embeddings(patch)

    result["ok"] = bool(cards) or bool(result["pairs"])
    if not result["ok"]:
        result["notes"].append("no identity dirs or pairs found")
    return result


def self_test() -> Dict[str, Any]:
    cat = load_catalog()
    summary = catalog_summary(cat)
    assert summary["face_recognition"] >= 5
    assert summary["liveness"] >= 3
    assert summary["robot_memory"] >= 2
    assert "lfw" in summary["p0_face"] or "digiface1m" in summary["p0_face"]

    with tempfile.TemporaryDirectory(prefix="faceid_harness_") as tmp:
        root = Path(tmp)
        for person, n in (("Alice_Demo", 2), ("Bob_Guest", 1)):
            d = root / person
            d.mkdir()
            for i in range(n):
                # minimal valid jpeg header bytes are unnecessary — empty png-named file is enough for count
                (d / f"{person}_{i+1:04d}.jpg").write_bytes(b"\xff\xd8\xff\xd9")
        pairs = root / "pairs.txt"
        pairs.write_text("1\nAlice_Demo 1 2\nAlice_Demo 1 Bob_Guest 1\n", encoding="utf-8")
        probed = probe_dataset_root(root, dataset_id="synthetic_self_test", max_identities=8)
        assert probed["ok"], probed
        assert probed["identities"] == 2, probed
        assert len(probed["cards"]) == 2
        assert all(c["face_id"].startswith("face_") for c in probed["cards"])
        assert len(probed["pairs"]) == 2
        assert probed["pairs"][0]["matched"] is True
        assert probed["pairs"][1]["matched"] is False
        # biometric leak guard
        blob = json.dumps(probed).lower()
        for bad in ("embedding", "feature_vector", "image_bytes"):
            assert bad not in blob

    return {"catalog": summary, "probe_ok": True, "ok": True}


def optional_env_probe() -> Dict[str, Any]:
    root = os.environ.get("FACEID_DATASET_ROOT", "").strip()
    if not root:
        return {"skipped": True, "ok": True, "reason": "FACEID_DATASET_ROOT unset"}
    max_id = int(os.environ.get("FACEID_MAX_IDENTITIES", "32"))
    probed = probe_dataset_root(
        Path(root),
        dataset_id=os.environ.get("FACEID_DATASET_ID", ""),
        max_identities=max_id,
    )
    probed["skipped"] = False
    return probed


def main(argv: Optional[Sequence[str]] = None) -> int:
    ap = argparse.ArgumentParser(description="FaceID open-dataset harness (opaque ids only)")
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("--catalog-summary", action="store_true")
    ap.add_argument("--root", type=str, default="")
    ap.add_argument("--dataset-id", type=str, default="")
    ap.add_argument("--max-identities", type=int, default=32)
    ap.add_argument("--json", action="store_true")
    args = ap.parse_args(list(argv) if argv is not None else None)

    if args.self_test:
        out = self_test()
        print(json.dumps(out, ensure_ascii=False, indent=2) if args.json else f"self_test_ok {out}")
        return 0
    if args.catalog_summary:
        out = catalog_summary()
        print(json.dumps(out, ensure_ascii=False, indent=2))
        return 0

    root = args.root or os.environ.get("FACEID_DATASET_ROOT", "")
    if not root:
        out = optional_env_probe()
        print(json.dumps(out, ensure_ascii=False, indent=2))
        return 0 if out.get("ok") else 1

    out = probe_dataset_root(
        Path(root),
        dataset_id=args.dataset_id,
        max_identities=args.max_identities,
    )
    print(json.dumps(out, ensure_ascii=False, indent=2))
    return 0 if out.get("ok") else 2


if __name__ == "__main__":
    raise SystemExit(main())
