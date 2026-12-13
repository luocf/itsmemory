#!/usr/bin/env python3
"""
Liveness + fairness protocol sampling (RM P3 backlog).

Produces stratified live/spoof draws and RFW-style cohort spot-checks.
Outputs metadata/opaque face_id only — never embeddings or image bytes into NeuroMem.
"""

from __future__ import annotations

import argparse
import hashlib
import json
import os
import random
import tempfile
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Dict, List, Optional, Sequence

from itsme_adapter import assert_no_embeddings
from itsme_plugins.dataset_harness import opaque_face_id
from itsme_plugins.liveness_harness import (
    protocol_template,
    validate_protocol,
)

ROOT = Path(__file__).resolve().parents[3]
OUT_ROOT = ROOT / "benchmarks" / "benchmark_results" / "robot" / "protocol_sample"
SYNTH_LIVE = ROOT / "data" / "benchmarks" / "robot" / "liveness_synthetic"
SYNTH_FAIR = ROOT / "data" / "benchmarks" / "robot" / "fairness_synthetic"

# RFW-style cohort labels used only in eval reports (not NeuroMem memory fields).
RFW_COHORTS = ("african", "asian", "caucasian", "indian")


def _stable_rng(seed: str) -> random.Random:
    digest = hashlib.sha256(seed.encode("utf-8")).hexdigest()
    return random.Random(int(digest[:16], 16))


def _rich_liveness_synthetic() -> Dict[str, Any]:
    doc = protocol_template("liveness_synthetic")
    doc["samples"] = [
        {"sample_id": "live_001", "label": "live", "path": "live/001.jpg", "protocol_fold": "1"},
        {"sample_id": "live_002", "label": "live", "path": "live/002.jpg", "protocol_fold": "1"},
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
        {
            "sample_id": "spoof_screen_001",
            "label": "spoof",
            "attack": "screen",
            "path": "spoof/screen/001.jpg",
            "protocol_fold": "2",
        },
    ]
    return doc


def ensure_liveness_synthetic() -> Path:
    SYNTH_LIVE.mkdir(parents=True, exist_ok=True)
    proto = SYNTH_LIVE / "liveness_protocol.json"
    need_write = not proto.is_file()
    if proto.is_file():
        try:
            cur = json.loads(proto.read_text(encoding="utf-8"))
            need_write = len(cur.get("samples") or []) < 4
        except (OSError, json.JSONDecodeError):
            need_write = True
    if need_write:
        proto.write_text(
            json.dumps(_rich_liveness_synthetic(), ensure_ascii=False, indent=2) + "\n",
            encoding="utf-8",
        )
    return SYNTH_LIVE


def fairness_template(*, n_per_cohort: int = 3) -> Dict[str, Any]:
    pairs: List[Dict[str, Any]] = []
    for cohort in RFW_COHORTS:
        for i in range(1, n_per_cohort + 1):
            name = f"{cohort}_person_{i:02d}"
            fid = opaque_face_id(name)
            pairs.append(
                {
                    "pair_id": f"{cohort}_{i:02d}",
                    "cohort": cohort,
                    "matched": True,
                    "a_face_id": fid,
                    "b_face_id": fid,
                    "a_name": name,
                    "b_name": name,
                }
            )
            # one mismatch within cohort for balance
            if i == 1:
                other = f"{cohort}_person_xx"
                pairs.append(
                    {
                        "pair_id": f"{cohort}_mismatch",
                        "cohort": cohort,
                        "matched": False,
                        "a_face_id": fid,
                        "b_face_id": opaque_face_id(other),
                        "a_name": name,
                        "b_name": other,
                    }
                )
    return {
        "schema_version": 1,
        "dataset_id": "fairness_synthetic",
        "style": "rfw_like_cohorts",
        "cohorts": list(RFW_COHORTS),
        "pairs": pairs,
        "neuromem_policy": {
            "persist": ["opaque_face_id_optional"],
            "forbid": ["embedding", "image_bytes", "reid", "demographic_as_memory"],
            "note": "cohort labels stay in eval reports only",
        },
    }


def ensure_fairness_synthetic() -> Path:
    SYNTH_FAIR.mkdir(parents=True, exist_ok=True)
    path = SYNTH_FAIR / "fairness_protocol.json"
    if not path.is_file():
        path.write_text(
            json.dumps(fairness_template(), ensure_ascii=False, indent=2) + "\n",
            encoding="utf-8",
        )
    readme = SYNTH_FAIR / "README.txt"
    if not readme.is_file():
        readme.write_text(
            "Synthetic RFW-style fairness cohorts (opaque face_id only).\n"
            "Replace with real RFW via FAIRNESS_DATASET_ROOT.\n",
            encoding="utf-8",
        )
    return SYNTH_FAIR


def validate_fairness(doc: Dict[str, Any]) -> List[str]:
    errs: List[str] = []
    if doc.get("schema_version") != 1:
        errs.append("schema_version must be 1")
    pairs = doc.get("pairs")
    if not isinstance(pairs, list) or len(pairs) < 4:
        errs.append("pairs need ≥4 entries")
    cohorts = {str(p.get("cohort")) for p in (pairs or []) if isinstance(p, dict)}
    if len(cohorts) < 2:
        errs.append("need ≥2 cohorts")
    policy = doc.get("neuromem_policy") or {}
    forbid = policy.get("forbid") or []
    for bad in ("embedding", "image_bytes"):
        if bad not in forbid:
            errs.append(f"neuromem_policy.forbid missing {bad}")
    for p in pairs or []:
        if not isinstance(p, dict):
            continue
        try:
            assert_no_embeddings(
                {k: v for k, v in p.items() if k not in ("a_name", "b_name", "pair_id", "cohort")}
            )
        except AssertionError as exc:
            errs.append(str(exc))
        for banned in ("embedding", "feature_vector", "image_bytes", "reid"):
            if banned in p:
                errs.append(f"pair carries forbidden field {banned}")
        for key in ("a_face_id", "b_face_id"):
            fid = str(p.get(key) or "")
            if not fid.startswith("face_"):
                errs.append(f"{key} must be opaque face_* id")
    return errs


def load_liveness_doc() -> tuple[Dict[str, Any], str]:
    env = os.environ.get("LIVENESS_DATASET_ROOT", "").strip()
    if env and (Path(env) / "liveness_protocol.json").is_file():
        root = Path(env)
        doc = json.loads((root / "liveness_protocol.json").read_text(encoding="utf-8"))
        return doc, str(root)
    root = ensure_liveness_synthetic()
    doc = json.loads((root / "liveness_protocol.json").read_text(encoding="utf-8"))
    return doc, str(root)


def load_fairness_doc() -> tuple[Dict[str, Any], str]:
    env = os.environ.get("FAIRNESS_DATASET_ROOT", "").strip()
    if env:
        root = Path(env)
        for name in ("fairness_protocol.json", "rfw_pairs.json", "protocol.json"):
            cand = root / name
            if cand.is_file():
                doc = json.loads(cand.read_text(encoding="utf-8"))
                return doc, str(root)
    root = ensure_fairness_synthetic()
    doc = json.loads((root / "fairness_protocol.json").read_text(encoding="utf-8"))
    return doc, str(root)


def sample_liveness(
    doc: Dict[str, Any],
    *,
    n_live: int = 2,
    n_spoof: int = 2,
    seed: str = "robot-protocol-sample",
) -> Dict[str, Any]:
    errs = validate_protocol(doc)
    samples = [s for s in (doc.get("samples") or []) if isinstance(s, dict)]
    live = [s for s in samples if s.get("label") == "live"]
    spoof = [s for s in samples if s.get("label") == "spoof"]
    rng = _stable_rng(seed + "|liveness")
    draw_live = rng.sample(live, k=min(n_live, len(live))) if live else []
    # prefer diverse attacks
    by_attack: Dict[str, List[Dict[str, Any]]] = {}
    for s in spoof:
        by_attack.setdefault(str(s.get("attack") or "unknown"), []).append(s)
    draw_spoof: List[Dict[str, Any]] = []
    attacks = list(by_attack.keys())
    rng.shuffle(attacks)
    for atk in attacks:
        if len(draw_spoof) >= n_spoof:
            break
        pool = by_attack[atk]
        draw_spoof.append(rng.choice(pool))
    while len(draw_spoof) < min(n_spoof, len(spoof)):
        cand = rng.choice(spoof)
        if cand not in draw_spoof:
            draw_spoof.append(cand)
        else:
            break
    # strip to eval-safe fields
    def _slim(s: Dict[str, Any]) -> Dict[str, Any]:
        return {
            "sample_id": s.get("sample_id"),
            "label": s.get("label"),
            "attack": s.get("attack"),
            "protocol_fold": s.get("protocol_fold"),
            "path": s.get("path"),
        }

    out = {
        "ok": not errs and bool(draw_live) and bool(draw_spoof),
        "errors": errs,
        "dataset_id": doc.get("dataset_id"),
        "n_protocol_samples": len(samples),
        "n_live_drawn": len(draw_live),
        "n_spoof_drawn": len(draw_spoof),
        "attacks_covered": sorted({str(s.get("attack") or "unknown") for s in draw_spoof}),
        "drawn_live": [_slim(s) for s in draw_live],
        "drawn_spoof": [_slim(s) for s in draw_spoof],
        "policy": doc.get("neuromem_policy") or {},
    }
    for bad in ("embedding", "feature_vector", "image_bytes"):
        for row in out["drawn_live"] + out["drawn_spoof"]:
            assert bad not in json.dumps(row).lower()
    return out


def sample_fairness(
    doc: Dict[str, Any],
    *,
    n_per_cohort: int = 1,
    seed: str = "robot-protocol-sample",
) -> Dict[str, Any]:
    errs = validate_fairness(doc)
    pairs = [p for p in (doc.get("pairs") or []) if isinstance(p, dict)]
    by_cohort: Dict[str, List[Dict[str, Any]]] = {}
    for p in pairs:
        by_cohort.setdefault(str(p.get("cohort") or "unknown"), []).append(p)
    rng = _stable_rng(seed + "|fairness")
    drawn: List[Dict[str, Any]] = []
    for cohort, pool in sorted(by_cohort.items()):
        take = min(n_per_cohort, len(pool))
        for p in rng.sample(pool, k=take):
            drawn.append(
                {
                    "pair_id": p.get("pair_id"),
                    "cohort": cohort,
                    "matched": bool(p.get("matched")),
                    "a_face_id": p.get("a_face_id"),
                    "b_face_id": p.get("b_face_id"),
                }
            )
    return {
        "ok": not errs and len(drawn) >= 2,
        "errors": errs,
        "dataset_id": doc.get("dataset_id"),
        "style": doc.get("style"),
        "n_pairs": len(pairs),
        "cohorts": sorted(by_cohort.keys()),
        "n_drawn": len(drawn),
        "drawn": drawn,
        "policy": doc.get("neuromem_policy") or {},
    }


def run_sample(*, seed: Optional[str] = None) -> Dict[str, Any]:
    seed = seed or os.environ.get("PROTOCOL_SAMPLE_SEED", "robot-protocol-sample")
    live_doc, live_root = load_liveness_doc()
    fair_doc, fair_root = load_fairness_doc()
    live = sample_liveness(live_doc, seed=seed)
    fair = sample_fairness(fair_doc, seed=seed)
    report = {
        "generated_at_utc": datetime.now(timezone.utc).isoformat(),
        "seed": seed,
        "liveness_root": live_root,
        "fairness_root": fair_root,
        "liveness": live,
        "fairness": fair,
        "ok": bool(live.get("ok")) and bool(fair.get("ok")),
        "neuromem_binding_rule": "on_spoof → do_not_bind_face_id; cohort labels never persist",
    }
    return report


def render_md(report: Dict[str, Any]) -> str:
    live = report.get("liveness") or {}
    fair = report.get("fairness") or {}
    lines = [
        "# PROTOCOL_SAMPLE",
        "",
        f"- **generated_at_utc:** `{report.get('generated_at_utc')}`",
        f"- **seed:** `{report.get('seed')}`",
        f"- **ok:** `{report.get('ok')}`",
        f"- **binding_rule:** {report.get('neuromem_binding_rule')}",
        "",
        "## Liveness stratified draw",
        "",
        f"- root: `{report.get('liveness_root')}`",
        f"- dataset: `{live.get('dataset_id')}`",
        f"- drawn: live={live.get('n_live_drawn')} spoof={live.get('n_spoof_drawn')} "
        f"attacks={live.get('attacks_covered')}",
        "",
        "| sample_id | label | attack | fold |",
        "|-----------|-------|--------|------|",
    ]
    for s in (live.get("drawn_live") or []) + (live.get("drawn_spoof") or []):
        lines.append(
            f"| `{s.get('sample_id')}` | {s.get('label')} | {s.get('attack') or '—'} | "
            f"{s.get('protocol_fold') or '—'} |"
        )
    lines.extend(
        [
            "",
            "## Fairness cohort spot-check (RFW-style)",
            "",
            f"- root: `{report.get('fairness_root')}`",
            f"- dataset: `{fair.get('dataset_id')}` style=`{fair.get('style')}`",
            f"- cohorts: `{fair.get('cohorts')}` drawn={fair.get('n_drawn')}",
            "",
            "| pair_id | cohort | matched | a_face_id | b_face_id |",
            "|---------|--------|---------|-----------|-----------|",
        ]
    )
    for p in fair.get("drawn") or []:
        lines.append(
            f"| `{p.get('pair_id')}` | {p.get('cohort')} | {p.get('matched')} | "
            f"`{p.get('a_face_id')}` | `{p.get('b_face_id')}` |"
        )
    lines.extend(
        [
            "",
            "## Policy",
            "- Opaque `face_id` only; no embeddings / image bytes.",
            "- Cohort labels are eval-report metadata, not NeuroMem memory fields.",
            "- See `docs/robot/39-Protocol-Sample.md`.",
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
    (out_dir / "protocol_sample.json").write_text(payload, encoding="utf-8")
    (out_dir / "PROTOCOL_SAMPLE.md").write_text(md, encoding="utf-8")
    latest = OUT_ROOT / "LATEST"
    if latest.exists() or latest.is_symlink():
        if latest.is_dir() and not latest.is_symlink():
            shutil.rmtree(latest)
        else:
            latest.unlink()
    latest.mkdir(parents=True, exist_ok=True)
    for name in ("protocol_sample.json", "PROTOCOL_SAMPLE.md"):
        shutil.copy2(out_dir / name, latest / name)
    flat = ROOT / "benchmarks" / "benchmark_results" / "robot"
    flat.mkdir(parents=True, exist_ok=True)
    (flat / "protocol_sample.json").write_text(payload, encoding="utf-8")
    (flat / "PROTOCOL_SAMPLE.md").write_text(md, encoding="utf-8")
    return out_dir


def self_test() -> Dict[str, Any]:
    with tempfile.TemporaryDirectory(prefix="proto_sample_") as tmp:
        live_root = Path(tmp) / "live"
        live_root.mkdir()
        live_doc = protocol_template("oulu_npu")
        live_doc["samples"].append(
            {
                "sample_id": "spoof_replay_x",
                "label": "spoof",
                "attack": "replay",
                "path": "spoof/replay/x.jpg",
                "protocol_fold": "2",
            }
        )
        (live_root / "liveness_protocol.json").write_text(
            json.dumps(live_doc, indent=2), encoding="utf-8"
        )
        fair_root = Path(tmp) / "fair"
        fair_root.mkdir()
        (fair_root / "fairness_protocol.json").write_text(
            json.dumps(fairness_template(n_per_cohort=2), indent=2), encoding="utf-8"
        )
        os.environ["LIVENESS_DATASET_ROOT"] = str(live_root)
        os.environ["FAIRNESS_DATASET_ROOT"] = str(fair_root)
        rep = run_sample(seed="self-test")
        assert rep["ok"], rep
        assert rep["liveness"]["n_live_drawn"] >= 1
        assert rep["liveness"]["n_spoof_drawn"] >= 1
        assert len(rep["fairness"]["cohorts"]) >= 2
        for p in rep["fairness"]["drawn"]:
            assert str(p["a_face_id"]).startswith("face_")
        # drawn rows must not embed biometric keywords
        for row in rep["liveness"]["drawn_live"] + rep["liveness"]["drawn_spoof"]:
            blob = json.dumps(row).lower()
            for bad in ("embedding", "feature_vector", "image_bytes"):
                assert bad not in blob
    return {"ok": True, "n_fairness_drawn": rep["fairness"]["n_drawn"]}


def main(argv: Optional[Sequence[str]] = None) -> int:
    ap = argparse.ArgumentParser(description="Liveness/fairness protocol sampler")
    ap.add_argument("--self-test", action="store_true")
    ap.add_argument("--write", action="store_true")
    ap.add_argument("--seed", type=str, default="")
    ap.add_argument("--json", action="store_true")
    args = ap.parse_args(list(argv) if argv is not None else None)

    if args.self_test:
        out = self_test()
        print(json.dumps(out, ensure_ascii=False, indent=2))
        return 0 if out.get("ok") else 1

    report = run_sample(seed=args.seed or None)
    if args.write:
        write_artifacts(report)
    if args.json:
        print(json.dumps(report, ensure_ascii=False, indent=2))
    else:
        print(render_md(report))
    return 0 if report.get("ok") else 2


if __name__ == "__main__":
    raise SystemExit(main())
