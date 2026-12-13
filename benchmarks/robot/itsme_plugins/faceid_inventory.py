#!/usr/bin/env python3
"""
Multi-dataset FaceID inventory for lab hosts (RM-E08).

Scans FACEID_DATASET_ROOT and/or FACEID_DATASETS_ROOT (parent of digiface1m/lfw/…).
Reports layout presence + opaque identity counts only — never embeddings/images into NeuroMem.
"""

from __future__ import annotations

import argparse
import json
import os
import tempfile
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Dict, List, Optional, Sequence

from itsme_plugins.dataset_harness import (
    catalog_summary,
    load_catalog,
    probe_dataset_root,
)
from itsme_plugins.liveness_harness import protocol_template, validate_protocol

ROOT = Path(__file__).resolve().parents[3]
OUT_ROOT = ROOT / "benchmarks" / "benchmark_results" / "robot" / "faceid_inventory"
SYNTH_FACE = ROOT / "data" / "benchmarks" / "robot" / "faceid_synthetic"
SYNTH_LIVE = ROOT / "data" / "benchmarks" / "robot" / "liveness_synthetic"

# Preferred P0 folder names under FACEID_DATASETS_ROOT
P0_FACE_IDS = ("digiface1m", "lfw", "celeba_spoof", "oulu_npu", "ijb_c")
P0_LIVE_IDS = ("celeba_spoof", "oulu_npu")


def _candidate_roots() -> List[Dict[str, str]]:
    out: List[Dict[str, str]] = []
    single = os.environ.get("FACEID_DATASET_ROOT", "").strip()
    ds_id = os.environ.get("FACEID_DATASET_ID", "").strip()
    if single:
        out.append({"kind": "FACEID_DATASET_ROOT", "path": single, "hint_id": ds_id})
    parent = (
        os.environ.get("FACEID_DATASETS_ROOT", "").strip()
        or os.environ.get("FACEID_DATASET_PARENT", "").strip()
    )
    if parent:
        out.append({"kind": "FACEID_DATASETS_ROOT", "path": parent, "hint_id": ""})
    return out


def _guess_id(path: Path, hint: str = "") -> str:
    if hint:
        return hint
    name = path.name.lower().replace("-", "_")
    for pid in P0_FACE_IDS:
        if pid in name or name.replace("_", "") == pid.replace("_", ""):
            return pid
    return name or "unknown"


def _probe_one(path: Path, dataset_id: str, *, source: str) -> Dict[str, Any]:
    probed = probe_dataset_root(path, dataset_id=dataset_id, max_identities=32, max_pairs=20)
    live_proto = path / "liveness_protocol.json"
    live_ok = False
    live_errs: List[str] = []
    if live_proto.is_file():
        try:
            doc = json.loads(live_proto.read_text(encoding="utf-8"))
            live_errs = validate_protocol(doc)
            live_ok = not live_errs
        except (OSError, json.JSONDecodeError) as exc:
            live_errs = [str(exc)]
    return {
        "dataset_id": dataset_id or probed.get("dataset_id") or path.name,
        "path": str(path),
        "source": source,
        "exists": path.is_dir(),
        "ok": bool(probed.get("ok")),
        "identities": int(probed.get("identities") or 0),
        "n_cards": len(probed.get("cards") or []),
        "n_pairs": len(probed.get("pairs") or []),
        "notes": list(probed.get("notes") or []),
        "liveness_protocol": live_ok,
        "liveness_errors": live_errs,
        # sample opaque ids only (cap)
        "sample_face_ids": [c.get("face_id") for c in (probed.get("cards") or [])[:5]],
    }


def ensure_liveness_synthetic() -> Path:
    """Write optional protocol-only stand-in (no face images)."""
    SYNTH_LIVE.mkdir(parents=True, exist_ok=True)
    proto = SYNTH_LIVE / "liveness_protocol.json"
    if not proto.is_file():
        doc = protocol_template("liveness_synthetic")
        # paths are placeholders — inventory does not require image files for protocol soft-pass
        proto.write_text(json.dumps(doc, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    marker = SYNTH_LIVE / "README.txt"
    if not marker.is_file():
        marker.write_text(
            "Synthetic liveness protocol stand-in. No biometric payloads.\n"
            "Replace with real OULU/CelebA-Spoof via LIVENESS_DATASET_ROOT.\n",
            encoding="utf-8",
        )
    return SYNTH_LIVE


def inventory(*, write_synth_liveness: bool = True) -> Dict[str, Any]:
    cat = load_catalog()
    summary = catalog_summary(cat)
    datasets: List[Dict[str, Any]] = []
    seen: set[str] = set()

    for cand in _candidate_roots():
        root = Path(cand["path"]).expanduser()
        if not root.exists():
            datasets.append(
                {
                    "dataset_id": cand.get("hint_id") or root.name,
                    "path": str(root),
                    "source": cand["kind"],
                    "exists": False,
                    "ok": False,
                    "identities": 0,
                    "n_cards": 0,
                    "n_pairs": 0,
                    "notes": ["path missing"],
                    "liveness_protocol": False,
                    "liveness_errors": [],
                    "sample_face_ids": [],
                }
            )
            continue
        if cand["kind"] == "FACEID_DATASETS_ROOT" and root.is_dir():
            # parent of known P0 folders
            children = [root / pid for pid in P0_FACE_IDS]
            # also scan immediate subdirs that look like datasets
            extra = [
                p
                for p in sorted(root.iterdir())
                if p.is_dir() and not p.name.startswith(".") and p not in children
            ]
            for child in children + extra:
                if not child.is_dir():
                    continue
                key = str(child.resolve())
                if key in seen:
                    continue
                seen.add(key)
                datasets.append(
                    _probe_one(child, _guess_id(child), source="FACEID_DATASETS_ROOT")
                )
        elif root.is_dir():
            key = str(root.resolve())
            if key not in seen:
                seen.add(key)
                datasets.append(
                    _probe_one(
                        root,
                        _guess_id(root, cand.get("hint_id") or ""),
                        source=cand["kind"],
                    )
                )

    synth_entry = None
    if SYNTH_FACE.is_dir() and (SYNTH_FACE / "manifest.json").is_file():
        synth_entry = _probe_one(SYNTH_FACE, "neuromem_synthetic", source="synthetic")
        datasets.append(synth_entry)

    live_root_env = os.environ.get("LIVENESS_DATASET_ROOT", "").strip()
    live_paths: List[Dict[str, Any]] = []
    if live_root_env and Path(live_root_env).is_dir():
        p = Path(live_root_env)
        proto = p / "liveness_protocol.json"
        errs: List[str] = []
        ok = False
        if proto.is_file():
            try:
                errs = validate_protocol(json.loads(proto.read_text(encoding="utf-8")))
                ok = not errs
            except (OSError, json.JSONDecodeError) as exc:
                errs = [str(exc)]
        live_paths.append(
            {
                "dataset_id": p.name,
                "path": str(p),
                "source": "LIVENESS_DATASET_ROOT",
                "ok": ok,
                "errors": errs,
            }
        )
    elif write_synth_liveness:
        sp = ensure_liveness_synthetic()
        proto = sp / "liveness_protocol.json"
        errs = validate_protocol(json.loads(proto.read_text(encoding="utf-8")))
        live_paths.append(
            {
                "dataset_id": "liveness_synthetic",
                "path": str(sp),
                "source": "synthetic",
                "ok": not errs,
                "errors": errs,
            }
        )

    external_ok = [d for d in datasets if d.get("ok") and d.get("source") != "synthetic"]
    p0_present = sorted(
        {
            d["dataset_id"]
            for d in datasets
            if d.get("ok") and d.get("dataset_id") in P0_FACE_IDS
        }
    )
    report: Dict[str, Any] = {
        "generated_at_utc": datetime.now(timezone.utc).isoformat(),
        "catalog": summary,
        "env": {
            "FACEID_DATASET_ROOT": os.environ.get("FACEID_DATASET_ROOT", ""),
            "FACEID_DATASETS_ROOT": os.environ.get("FACEID_DATASETS_ROOT", "")
            or os.environ.get("FACEID_DATASET_PARENT", ""),
            "FACEID_DATASET_ID": os.environ.get("FACEID_DATASET_ID", ""),
            "LIVENESS_DATASET_ROOT": live_root_env,
        },
        "datasets": datasets,
        "liveness": live_paths,
        "n_datasets_ok": sum(1 for d in datasets if d.get("ok")),
        "n_external_ok": len(external_ok),
        "p0_face_present": p0_present,
        "synthetic_ok": bool(synth_entry and synth_entry.get("ok")),
        "liveness_ok": any(x.get("ok") for x in live_paths),
        "external_open_set": bool(external_ok),
        "ok": True,
    }
    return report


def render_md(report: Dict[str, Any]) -> str:
    lines = [
        "# FACEID_DATASETS",
        "",
        f"- **generated_at_utc:** `{report['generated_at_utc']}`",
        f"- **datasets_ok:** `{report['n_datasets_ok']}` (external `{report['n_external_ok']}`)",
        f"- **p0_face_present:** `{report.get('p0_face_present')}`",
        f"- **synthetic_ok:** `{report.get('synthetic_ok')}`",
        f"- **liveness_ok:** `{report.get('liveness_ok')}`",
        f"- **external_open_set:** `{report.get('external_open_set')}`",
        "",
        "## Face recognition roots",
        "",
        "| ID | Source | OK | Identities | Cards | Pairs | Live proto | Path |",
        "|----|--------|----|------------|-------|-------|------------|------|",
    ]
    for d in report.get("datasets") or []:
        lines.append(
            f"| `{d.get('dataset_id')}` | {d.get('source')} | "
            f"{'✅' if d.get('ok') else '❌'} | {d.get('identities')} | "
            f"{d.get('n_cards')} | {d.get('n_pairs')} | "
            f"{'✅' if d.get('liveness_protocol') else '—'} | `{d.get('path')}` |"
        )
    lines.extend(
        [
            "",
            "## Liveness",
            "",
            "| ID | Source | OK | Path |",
            "|----|--------|----|------|",
        ]
    )
    for x in report.get("liveness") or []:
        lines.append(
            f"| `{x.get('dataset_id')}` | {x.get('source')} | "
            f"{'✅' if x.get('ok') else '❌'} | `{x.get('path')}` |"
        )
    env = report.get("env") or {}
    lines.extend(
        [
            "",
            "## Env",
            f"- FACEID_DATASET_ROOT=`{env.get('FACEID_DATASET_ROOT') or '(unset)'}`",
            f"- FACEID_DATASETS_ROOT=`{env.get('FACEID_DATASETS_ROOT') or '(unset)'}`",
            f"- LIVENESS_DATASET_ROOT=`{env.get('LIVENESS_DATASET_ROOT') or '(unset)'}`",
            "",
            "## Policy",
            "- Opaque `face_id` only; no embeddings / image bytes into NeuroMem or git.",
            "- See `scripts/lab_fetch_faceid_datasets.md` · `docs/robot/38-FaceID-Dataset-Inventory.md`.",
            "",
        ]
    )
    return "\n".join(lines)


def write_artifacts(report: Dict[str, Any]) -> Path:
    import shutil

    stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    out_dir = OUT_ROOT / stamp
    out_dir.mkdir(parents=True, exist_ok=True)
    md = render_md(report)
    payload = json.dumps(report, ensure_ascii=False, indent=2) + "\n"
    (out_dir / "faceid_inventory.json").write_text(payload, encoding="utf-8")
    (out_dir / "FACEID_DATASETS.md").write_text(md, encoding="utf-8")
    latest = OUT_ROOT / "LATEST"
    if latest.exists() or latest.is_symlink():
        if latest.is_dir() and not latest.is_symlink():
            shutil.rmtree(latest)
        else:
            latest.unlink()
    latest.mkdir(parents=True, exist_ok=True)
    for name in ("faceid_inventory.json", "FACEID_DATASETS.md"):
        shutil.copy2(out_dir / name, latest / name)
    flat = ROOT / "benchmarks" / "benchmark_results" / "robot"
    flat.mkdir(parents=True, exist_ok=True)
    (flat / "faceid_inventory.json").write_text(payload, encoding="utf-8")
    (flat / "FACEID_DATASETS.md").write_text(md, encoding="utf-8")
    return out_dir


def self_test() -> Dict[str, Any]:
    with tempfile.TemporaryDirectory(prefix="faceid_inv_") as tmp:
        parent = Path(tmp) / "datasets"
        lfw = parent / "lfw" / "Alice_X"
        lfw.mkdir(parents=True)
        (lfw / "0001.jpg").write_bytes(b"\xff\xd8\xff\xd9")
        (parent / "lfw" / "pairs.txt").write_text("1\nAlice_X 1 1\n", encoding="utf-8")
        digi = parent / "digiface1m" / "id_001"
        digi.mkdir(parents=True)
        (digi / "a.png").write_bytes(b"\x89PNG\r\n\x1a\n")
        oulu = parent / "oulu_npu"
        oulu.mkdir(parents=True)
        (oulu / "liveness_protocol.json").write_text(
            json.dumps(protocol_template("oulu_npu"), indent=2), encoding="utf-8"
        )
        os.environ["FACEID_DATASETS_ROOT"] = str(parent)
        os.environ.pop("FACEID_DATASET_ROOT", None)
        os.environ["LIVENESS_DATASET_ROOT"] = str(oulu)
        rep = inventory(write_synth_liveness=False)
        assert rep["n_external_ok"] >= 2, rep
        assert "lfw" in rep["p0_face_present"] or "digiface1m" in rep["p0_face_present"]
        assert rep["liveness_ok"] is True
        blob = json.dumps(rep).lower()
        for bad in ("embedding", "feature_vector", "image_bytes"):
            assert bad not in blob
    return {"ok": True, "n_external_ok": rep["n_external_ok"]}


def main(argv: Optional[Sequence[str]] = None) -> int:
    ap = argparse.ArgumentParser(description="FaceID multi-dataset inventory (opaque only)")
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("--write", action="store_true", help="write FACEID_DATASETS artifacts")
    ap.add_argument("--json", action="store_true")
    args = ap.parse_args(list(argv) if argv is not None else None)

    if args.self_test:
        out = self_test()
        print(json.dumps(out, ensure_ascii=False, indent=2))
        return 0 if out.get("ok") else 1

    report = inventory()
    if args.write:
        write_artifacts(report)
    if args.json:
        print(json.dumps(report, ensure_ascii=False, indent=2))
    else:
        print(render_md(report))
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
