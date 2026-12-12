#!/usr/bin/env python3
"""
Liveness / anti-spoof *protocol* harness (metadata only).

Does not download CelebA-Spoof / OULU. Provides a stable JSON protocol shape
for lab folders and CI self-test — NeuroMem still never stores biometric payloads.
"""

from __future__ import annotations

import argparse
import json
import os
import tempfile
from pathlib import Path
from typing import Any, Dict, List, Optional

from itsme_adapter import assert_no_embeddings

CATALOG = Path(__file__).resolve().parents[1] / "datasets" / "open_datasets_catalog.json"


def load_liveness_catalog() -> List[Dict[str, Any]]:
    data = json.loads(CATALOG.read_text(encoding="utf-8"))
    return list((data.get("categories") or {}).get("liveness") or [])


def protocol_template(dataset_id: str = "oulu_npu") -> Dict[str, Any]:
    return {
        "schema_version": 1,
        "dataset_id": dataset_id,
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
        ],
        "neuromem_policy": {
            "on_spoof": "do_not_bind_face_id",
            "persist": ["audit_event_optional"],
            "forbid": ["embedding", "image_bytes", "reid"],
        },
    }


def validate_protocol(doc: Dict[str, Any]) -> List[str]:
    errs: List[str] = []
    if doc.get("schema_version") != 1:
        errs.append("schema_version must be 1")
    samples = doc.get("samples")
    if not isinstance(samples, list) or len(samples) < 2:
        errs.append("samples need ≥2 entries")
    labels = {str(s.get("label")) for s in (samples or []) if isinstance(s, dict)}
    if "live" not in labels or "spoof" not in labels:
        errs.append("need both live and spoof labels")
    policy = doc.get("neuromem_policy") or {}
    forbid = policy.get("forbid") or []
    for bad in ("embedding", "image_bytes"):
        if bad not in forbid:
            errs.append(f"neuromem_policy.forbid missing {bad}")
    # Samples must not carry biometric payloads (policy text may name forbidden keys).
    for s in samples or []:
        if not isinstance(s, dict):
            continue
        try:
            assert_no_embeddings({k: v for k, v in s.items() if k not in ("path", "sample_id")})
        except AssertionError as exc:
            errs.append(str(exc))
        for banned in ("embedding", "feature_vector", "image_bytes", "reid"):
            if banned in s:
                errs.append(f"sample carries forbidden field {banned}")
    return errs


def probe_root(root: Path) -> Dict[str, Any]:
    root = root.expanduser().resolve()
    protocol = root / "liveness_protocol.json"
    out: Dict[str, Any] = {
        "root": str(root),
        "exists": root.is_dir(),
        "protocol_path": str(protocol) if protocol.is_file() else None,
        "ok": False,
        "errors": [],
        "catalog_n": len(load_liveness_catalog()),
    }
    if not root.is_dir():
        out["errors"].append("root missing")
        return out
    if not protocol.is_file():
        out["errors"].append("liveness_protocol.json missing")
        return out
    doc = json.loads(protocol.read_text(encoding="utf-8"))
    errs = validate_protocol(doc)
    out["errors"] = errs
    out["ok"] = not errs
    out["n_samples"] = len(doc.get("samples") or [])
    return out


def self_test() -> Dict[str, Any]:
    cat = load_liveness_catalog()
    assert len(cat) >= 3
    tmpl = protocol_template()
    assert not validate_protocol(tmpl)
    with tempfile.TemporaryDirectory(prefix="liveness_") as tmp:
        root = Path(tmp)
        (root / "liveness_protocol.json").write_text(
            json.dumps(tmpl, ensure_ascii=False, indent=2), encoding="utf-8"
        )
        probed = probe_root(root)
        assert probed["ok"], probed
    # env optional
    env_root = os.environ.get("LIVENESS_DATASET_ROOT", "").strip()
    env = {"skipped": True, "ok": True}
    if env_root:
        env = probe_root(Path(env_root))
        env["skipped"] = False
    return {"ok": True, "catalog_n": len(cat), "env_probe": env}


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("--root", type=str, default="")
    ap.add_argument("--write-template", type=str, default="")
    ap.add_argument("--json", action="store_true")
    args = ap.parse_args()
    if args.write_template:
        path = Path(args.write_template)
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(json.dumps(protocol_template(), ensure_ascii=False, indent=2) + "\n")
        print(f"wrote {path}")
        return 0
    if args.self_test:
        out = self_test()
        print(json.dumps(out, ensure_ascii=False, indent=2) if args.json else f"liveness_self_test_ok {out}")
        return 0 if out.get("ok") else 1
    root = args.root or os.environ.get("LIVENESS_DATASET_ROOT", "")
    if not root:
        out = {"skipped": True, "ok": True, "reason": "LIVENESS_DATASET_ROOT unset"}
        print(json.dumps(out, ensure_ascii=False, indent=2))
        return 0
    out = probe_root(Path(root))
    print(json.dumps(out, ensure_ascii=False, indent=2))
    return 0 if out.get("ok") else 2


if __name__ == "__main__":
    raise SystemExit(main())
