#!/usr/bin/env python3
"""
FaceID pipeline smoke: synthetic (or local) dataset → opaque PersonaCard → RCO patch.

Never persists embeddings. Optional native lib create/destroy when present.
"""

from __future__ import annotations

import argparse
import json
import os
import sys
from pathlib import Path
from typing import Any, Dict, List, Optional

ROBOT = Path(__file__).resolve().parents[1]
ROOT = ROBOT.parents[1]
if str(ROBOT) not in sys.path:
    sys.path.insert(0, str(ROBOT))

from itsme_adapter import (  # noqa: E402
    PersonaCard,
    assert_no_embeddings,
    persona_to_rco_user_patch,
)
from itsme_plugins.dataset_harness import probe_dataset_root  # noqa: E402

SYNTH_DIR = ROOT / "data" / "benchmarks" / "robot" / "faceid_synthetic"
OUT_REPORT = ROOT / "benchmarks" / "benchmark_results" / "robot" / "faceid_pipeline_report.json"


def ensure_synthetic(out: Path = SYNTH_DIR) -> Dict[str, Any]:
    from generate_faceid_synthetic import generate  # noqa: WPS433

    man_path = out / "manifest.json"
    if man_path.is_file() and (out / "SYNTHETIC_NO_REAL_FACES").is_file():
        return json.loads(man_path.read_text(encoding="utf-8"))
    return generate(out)


def cards_from_manifest(manifest: Dict[str, Any]) -> List[PersonaCard]:
    cards: List[PersonaCard] = []
    for row in manifest.get("identities") or []:
        cards.append(
            PersonaCard(
                face_id=str(row["face_id"]),
                display_name=str(row.get("display_name") or row["face_id"]),
                confidence=1.0,
                relationship=str(row.get("relationship") or ""),
                extras={"folder": row.get("folder"), "synthetic": True},
            )
        )
    return cards


def run_pipeline(
    *,
    root: Optional[Path] = None,
    ensure: bool = True,
) -> Dict[str, Any]:
    report: Dict[str, Any] = {
        "ok": False,
        "synthetic_ensured": False,
        "probe": {},
        "patches": [],
        "native_create_ok": None,
        "notes": [],
    }
    use_root = root
    manifest = None
    if use_root is None:
        if ensure:
            manifest = ensure_synthetic()
            report["synthetic_ensured"] = True
            use_root = Path(manifest["root"])
        else:
            use_root = SYNTH_DIR

    if manifest is None:
        man_path = use_root / "manifest.json"
        if man_path.is_file():
            manifest = json.loads(man_path.read_text(encoding="utf-8"))

    probe = probe_dataset_root(use_root, dataset_id="faceid_synthetic", max_identities=32)
    report["probe"] = {
        "ok": probe.get("ok"),
        "identities": probe.get("identities"),
        "n_cards": len(probe.get("cards") or []),
        "n_pairs": len(probe.get("pairs") or []),
        "notes": probe.get("notes"),
    }

    cards = cards_from_manifest(manifest) if manifest else []
    if not cards and probe.get("cards"):
        cards = [
            PersonaCard(
                face_id=c["face_id"],
                display_name=c.get("display_name") or c["face_id"],
                confidence=1.0,
            )
            for c in probe["cards"]
        ]

    patches = []
    for c in cards:
        patch = persona_to_rco_user_patch(c)
        assert_no_embeddings(patch)
        patches.append(patch)
    report["patches"] = patches
    report["n_patches"] = len(patches)

    # Optional: native engine create/destroy (no analyze on solid BMP — not faces)
    try:
        from itsme_plugins.native_ctypes import NativeItsmeBackend, resolve_itsme_lib

        resolve_itsme_lib()
        eng = NativeItsmeBackend(load_models=False)
        try:
            empty = eng.recognize(scene_hint="synthetic")
            report["native_create_ok"] = empty == []
        finally:
            eng.close()
    except Exception as exc:  # noqa: BLE001
        report["native_create_ok"] = None
        report["notes"].append(f"native skipped: {exc}")

    patch_blob = json.dumps(patches).lower()
    leak = any(x in patch_blob for x in ("embedding", "feature_vector", "image_bytes"))
    report["ok"] = bool(probe.get("ok")) and len(patches) >= 2 and not leak
    if leak:
        report["notes"].append("biometric leak detected in RCO patches")
    return report


def main(argv: Optional[List[str]] = None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", type=str, default="")
    ap.add_argument("--no-ensure", action="store_true")
    ap.add_argument("--write-report", action="store_true", default=True)
    ap.add_argument("--json", action="store_true")
    args = ap.parse_args(argv)
    root = Path(args.root) if args.root else None
    if root is None and os.environ.get("FACEID_DATASET_ROOT"):
        # external dataset: do not auto-generate synthetic into that path
        root = Path(os.environ["FACEID_DATASET_ROOT"])
        ensure = False
    else:
        ensure = not args.no_ensure
    report = run_pipeline(root=root, ensure=ensure)
    if args.write_report:
        OUT_REPORT.parent.mkdir(parents=True, exist_ok=True)
        OUT_REPORT.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        report["report_path"] = str(OUT_REPORT)
    print(json.dumps(report, ensure_ascii=False, indent=2 if args.json else None))
    return 0 if report.get("ok") else 1


if __name__ == "__main__":
    raise SystemExit(main())
