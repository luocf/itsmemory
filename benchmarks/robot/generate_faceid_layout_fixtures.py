#!/usr/bin/env python3
"""
Generate DigiFace/LFW/OULU/RFW *layout* fixtures for automated lab-path tests.

Tiny JPEG/PNG placeholders only — not real faces; safe to regenerate in CI.
Does not ingest anything into NeuroMem.
"""

from __future__ import annotations

import argparse
import json
import sys
from pathlib import Path
from typing import Any, Dict

ROOT = Path(__file__).resolve().parents[2]
ROBOT = Path(__file__).resolve().parent
OUT = ROBOT / "datasets" / "layout_fixtures"
if str(ROBOT) not in sys.path:
    sys.path.insert(0, str(ROBOT))

# Minimal JPEG (2 bytes SOI+EOI) / PNG signature — enough for harness image_count.
JPEG = b"\xff\xd8\xff\xd9"
PNG = b"\x89PNG\r\n\x1a\n\x00\x00\x00\rIHDR"


def _write(path: Path, data: bytes) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    path.write_bytes(data)


def build(out: Path = OUT) -> Dict[str, Any]:
    if out.exists():
        # rewrite cleanly
        pass
    out.mkdir(parents=True, exist_ok=True)

    # DigiFace-1M style identity dirs
    digi = out / "digiface1m"
    for i, name in enumerate(("id_001", "id_002", "id_003"), start=1):
        d = digi / name
        _write(d / f"{name}_01.png", PNG)
        _write(d / f"{name}_02.png", PNG)

    # LFW style + pairs.txt
    lfw = out / "lfw"
    for person, n in (("Alice_Fixture", 2), ("Bob_Fixture", 1)):
        d = lfw / person
        for i in range(1, n + 1):
            _write(d / f"{person}_{i:04d}.jpg", JPEG)
    (lfw / "pairs.txt").write_text(
        "1\nAlice_Fixture 1 2\nAlice_Fixture 1 Bob_Fixture 1\n",
        encoding="utf-8",
    )

    # OULU-NPU style liveness protocol
    oulu = out / "oulu_npu"
    oulu.mkdir(parents=True, exist_ok=True)
    oulu_proto = {
        "schema_version": 1,
        "dataset_id": "oulu_npu",
        "samples": [
            {
                "sample_id": "live_001",
                "label": "live",
                "path": "live/001.jpg",
                "protocol_fold": "1",
            },
            {
                "sample_id": "spoof_print_001",
                "label": "spoof",
                "attack": "print",
                "path": "spoof/print/001.jpg",
                "protocol_fold": "1",
            },
            {
                "sample_id": "spoof_replay_001",
                "label": "spoof",
                "attack": "replay",
                "path": "spoof/replay/001.jpg",
                "protocol_fold": "2",
            },
        ],
        "neuromem_policy": {
            "on_spoof": "do_not_bind_face_id",
            "persist": ["audit_event_optional"],
            "forbid": ["embedding", "image_bytes", "reid"],
        },
    }
    (oulu / "liveness_protocol.json").write_text(
        json.dumps(oulu_proto, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
    )
    _write(oulu / "live" / "001.jpg", JPEG)
    _write(oulu / "spoof" / "print" / "001.jpg", JPEG)
    _write(oulu / "spoof" / "replay" / "001.jpg", JPEG)

    # CelebA-Spoof stub (protocol only + one identity for inventory)
    celeba = out / "celeba_spoof"
    celeba.mkdir(parents=True, exist_ok=True)
    (celeba / "liveness_protocol.json").write_text(
        json.dumps({**oulu_proto, "dataset_id": "celeba_spoof"}, indent=2) + "\n",
        encoding="utf-8",
    )
    _write(celeba / "person_a" / "0001.jpg", JPEG)

    # RFW-style fairness protocol
    rfw = out / "rfw"
    rfw.mkdir(parents=True, exist_ok=True)
    from itsme_plugins.protocol_sample import fairness_template  # noqa: WPS433

    fair = fairness_template(n_per_cohort=2)
    fair["dataset_id"] = "rfw"
    fair["style"] = "rfw_like_cohorts"
    (rfw / "fairness_protocol.json").write_text(
        json.dumps(fair, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
    )

    readme = out / "README.md"
    if not readme.is_file():
        readme.write_text(
            "# Layout fixtures (generated)\n\n"
            "Run:\n\n"
            "```bash\n"
            "python3 benchmarks/robot/generate_faceid_layout_fixtures.py\n"
            "./scripts/run_robot_lab_path_dryrun.sh\n"
            "```\n\n"
            "Creates DigiFace/LFW/OULU/RFW **directory layouts** with tiny placeholder images for CI.\n"
            "Not real faces. Lab hosts should point `FACEID_DATASETS_ROOT` at real downloads "
            "with the same folder names.\n",
            encoding="utf-8",
        )

    manifest = {
        "schema_version": 1,
        "root": str(out),
        "datasets": ["digiface1m", "lfw", "oulu_npu", "celeba_spoof", "rfw"],
        "policy": "placeholders_only_no_biometrics_into_neuromem",
    }
    (out / "manifest.json").write_text(
        json.dumps(manifest, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
    )
    return manifest


def self_test() -> Dict[str, Any]:
    import os
    import tempfile

    with tempfile.TemporaryDirectory(prefix="layout_fx_") as tmp:
        man = build(Path(tmp))
        assert (Path(tmp) / "manifest.json").is_file()
        assert (Path(tmp) / "lfw" / "pairs.txt").is_file()
        assert (Path(tmp) / "oulu_npu" / "liveness_protocol.json").is_file()
        assert (Path(tmp) / "rfw" / "fairness_protocol.json").is_file()
        os.environ["FACEID_DATASETS_ROOT"] = tmp
        os.environ["LIVENESS_DATASET_ROOT"] = str(Path(tmp) / "oulu_npu")
        os.environ["FAIRNESS_DATASET_ROOT"] = str(Path(tmp) / "rfw")
        from itsme_plugins.faceid_inventory import inventory  # noqa: WPS433
        from itsme_plugins.protocol_sample import run_sample  # noqa: WPS433

        inv = inventory(write_synth_liveness=False)
        assert inv.get("n_external_ok", 0) >= 2, inv
        assert "lfw" in inv.get("p0_face_present", []) or "digiface1m" in inv.get(
            "p0_face_present", []
        ), inv
        assert inv.get("external_open_set") is True
        ps = run_sample(seed="layout-fixture")
        assert ps.get("ok"), ps
    return {"ok": True, "manifest_datasets": man["datasets"]}


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--out", type=str, default=str(OUT))
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("--json", action="store_true")
    args = ap.parse_args()
    if args.self_test:
        out = self_test()
        print(json.dumps(out, ensure_ascii=False, indent=2))
        return 0 if out.get("ok") else 1
    man = build(Path(args.out))
    print(json.dumps(man, ensure_ascii=False, indent=2) if args.json else f"wrote {man['root']}")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
