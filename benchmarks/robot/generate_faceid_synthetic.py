#!/usr/bin/env python3
"""
Generate a DigiFace/LFW-shaped *synthetic* FaceID tree for CI/lab smoke.

No real faces — solid-color mini BMP per identity. Safe to regenerate anytime.
Output default: data/benchmarks/robot/faceid_synthetic/
"""

from __future__ import annotations

import argparse
import json
import struct
import sys
import zlib
from pathlib import Path
from typing import Any, Dict, List, Tuple

ROBOT = Path(__file__).resolve().parent
ROOT = ROBOT.parents[1]
if str(ROBOT) not in sys.path:
    sys.path.insert(0, str(ROBOT))

from itsme_plugins.dataset_harness import opaque_face_id  # noqa: E402

DEFAULT_OUT = ROOT / "data" / "benchmarks" / "robot" / "faceid_synthetic"

# Stable demo cast aligned with mock/vendor PersonaCards where useful.
DEFAULT_PEOPLE: List[Tuple[str, str, str]] = [
    ("Alice_Host", "alice", "host"),
    ("Spouse_Li", "小丽", "spouse"),
    ("Guest_Bob", "guest_bob", "guest"),
    ("Child_Sam", "sam", "child"),
    ("Stranger_X", "stranger", "stranger"),
]


def _bmp_rgb(width: int, height: int, rgb: Tuple[int, int, int]) -> bytes:
    """Uncompressed 24-bit BMP (BGR rows, bottom-up)."""
    row_raw = bytes((rgb[2], rgb[1], rgb[0])) * width
    pad = (4 - (width * 3) % 4) % 4
    row = row_raw + (b"\x00" * pad)
    pixel = row * height
    file_size = 14 + 40 + len(pixel)
    header = struct.pack("<2sIHHI", b"BM", file_size, 0, 0, 54)
    dib = struct.pack(
        "<IIIHHIIIIII",
        40,
        width,
        height,
        1,
        24,
        0,
        len(pixel),
        2835,
        2835,
        0,
        0,
    )
    return header + dib + pixel


def generate(
    out_dir: Path,
    *,
    people: List[Tuple[str, str, str]] | None = None,
    images_per_id: int = 2,
    size: int = 32,
) -> Dict[str, Any]:
    people = people or DEFAULT_PEOPLE
    out_dir = out_dir.expanduser().resolve()
    if out_dir.exists():
        marker = out_dir / "SYNTHETIC_NO_REAL_FACES"
        entries = [p for p in out_dir.iterdir() if p.name != ".gitignore"]
        only_meta = not entries or (len(entries) == 0)
        if out_dir.is_dir() and (marker.is_file() or only_meta):
            for p in sorted(out_dir.rglob("*"), reverse=True):
                if p.name == ".gitignore":
                    continue
                if p.is_file():
                    p.unlink()
                elif p.is_dir():
                    try:
                        p.rmdir()
                    except OSError:
                        pass
        elif out_dir.is_dir() and not marker.is_file():
            raise RuntimeError(
                f"refusing to overwrite non-synthetic dir: {out_dir} "
                "(missing SYNTHETIC_NO_REAL_FACES)"
            )
    out_dir.mkdir(parents=True, exist_ok=True)
    (out_dir / "SYNTHETIC_NO_REAL_FACES").write_text(
        "Synthetic solid-color BMPs only. Not real faces. Do not commit large binaries.\n",
        encoding="utf-8",
    )

    colors = [
        (220, 80, 80),
        (80, 160, 220),
        (80, 200, 120),
        (200, 180, 60),
        (160, 100, 200),
        (100, 100, 100),
    ]
    identities: List[Dict[str, Any]] = []
    for idx, (folder, display, rel) in enumerate(people):
        d = out_dir / folder
        d.mkdir(parents=True, exist_ok=True)
        color = colors[idx % len(colors)]
        paths = []
        for i in range(max(1, images_per_id)):
            c = (
                min(255, color[0] + i * 3),
                min(255, color[1] + i * 2),
                min(255, color[2] + i),
            )
            fp = d / f"{folder}_{i+1:04d}.bmp"
            fp.write_bytes(_bmp_rgb(size, size, c))
            paths.append(fp.name)
        identities.append(
            {
                "folder": folder,
                "face_id": opaque_face_id(folder),
                "display_name": display,
                "relationship": rel,
                "images": paths,
            }
        )

    if len(people) >= 2:
        a, b = people[0][0], people[1][0]
        pairs_txt = f"1\n{a} 1 2\n{a} 1 {b} 1\n"
    else:
        pairs_txt = "0\n"
    (out_dir / "pairs.txt").write_text(pairs_txt, encoding="utf-8")

    manifest = {
        "schema_version": 1,
        "synthetic": True,
        "no_real_faces": True,
        "root": str(out_dir),
        "image_size": size,
        "identities": identities,
        "pairs_file": "pairs.txt",
        "note": "For harness/RCO opaque-id smoke only; not a recognition accuracy set.",
    }
    (out_dir / "manifest.json").write_text(
        json.dumps(manifest, ensure_ascii=False, indent=2) + "\n",
        encoding="utf-8",
    )
    fingerprint = {
        "n_identities": len(identities),
        "n_images": sum(len(x["images"]) for x in identities),
        "crc": zlib.crc32(json.dumps(identities, sort_keys=True).encode()) & 0xFFFFFFFF,
    }
    (out_dir / "fingerprint.json").write_text(
        json.dumps(fingerprint, indent=2) + "\n", encoding="utf-8"
    )
    return manifest


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", type=Path, default=DEFAULT_OUT)
    ap.add_argument("--images-per-id", type=int, default=2)
    ap.add_argument("--size", type=int, default=32)
    args = ap.parse_args()
    man = generate(args.out, images_per_id=args.images_per_id, size=args.size)
    print(
        json.dumps(
            {"ok": True, "root": man["root"], "n": len(man["identities"])},
            ensure_ascii=False,
        )
    )
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
