#!/usr/bin/env python3
"""Fetch / stage FaceID lab datasets (LFW auto; DigiFace/OULU/RFW stand-in or manual)."""

from __future__ import annotations

import argparse
import json
import shutil
import tarfile
import urllib.error
import urllib.request
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Dict, List, Optional

ROOT = Path(__file__).resolve().parents[3]
DEFAULT_MANIFEST = ROOT / "benchmarks" / "robot" / "datasets" / "fetch_manifest.json"
LAYOUT = ROOT / "benchmarks" / "robot" / "datasets" / "layout_fixtures"
OUT_MD = ROOT / "benchmarks" / "benchmark_results" / "robot" / "LAB_FETCH.md"
OUT_JSON = ROOT / "benchmarks" / "benchmark_results" / "robot" / "lab_fetch.json"


def _ensure_layout() -> None:
    if (LAYOUT / "digiface1m").is_dir() and (LAYOUT / "lfw").is_dir():
        return
    import sys

    sys.path.insert(0, str(ROOT / "benchmarks" / "robot"))
    from generate_faceid_layout_fixtures import build  # noqa: WPS433

    build(LAYOUT)


def _download(url: str, dest: Path, timeout: int = 120) -> None:
    dest.parent.mkdir(parents=True, exist_ok=True)
    req = urllib.request.Request(
        url,
        headers={
            "User-Agent": "Mozilla/5.0 (compatible; iMemStone-lab-fetch/1.0; research)",
            "Accept": "*/*",
        },
    )
    with urllib.request.urlopen(req, timeout=timeout) as resp, dest.open("wb") as f:
        shutil.copyfileobj(resp, f)


def _download_with_mirrors(spec: Dict[str, Any], dest: Path, timeout: int = 120) -> str:
    urls = [spec["url"], *list(spec.get("mirrors") or [])]
    errors: List[str] = []
    for url in urls:
        try:
            print(f"[lab-fetch] downloading {url}")
            _download(url, dest, timeout=timeout)
            return url
        except (urllib.error.URLError, urllib.error.HTTPError, TimeoutError, OSError) as exc:
            errors.append(f"{url}: {exc}")
    raise OSError("; ".join(errors))


def _extract_tgz(archive: Path, dest: Path) -> None:
    dest.mkdir(parents=True, exist_ok=True)
    with tarfile.open(archive, "r:gz") as tar:
        tar.extractall(path=dest)


def _copy_tree(src: Path, dst: Path) -> None:
    if dst.exists():
        shutil.rmtree(dst)
    shutil.copytree(src, dst)


def fetch_lfw(root: Path, files: List[Dict[str, Any]]) -> Dict[str, Any]:
    dest = root / "lfw"
    dest.mkdir(parents=True, exist_ok=True)
    detail: List[str] = []
    # Real dump already present (not a software stand-in)
    if not (dest / "STAND_IN.txt").is_file():
        nested = dest / "lfw"
        has_pairs = (dest / "pairs.txt").is_file() or (nested / "pairs.txt").is_file()
        has_ids = nested.is_dir() or any(
            p.is_dir() for p in dest.iterdir() if p.name not in ("__MACOSX",)
        )
        if has_pairs and has_ids:
            return {
                "id": "lfw",
                "ok": True,
                "mode": "cached",
                "path": str(dest),
                "detail": "already present",
            }

    for spec in files:
        name = spec["name"]
        path = dest / name
        try:
            used = _download_with_mirrors(spec, path)
            detail.append(f"got {name} via {used}")
        except OSError as exc:
            return {
                "id": "lfw",
                "ok": False,
                "mode": "download_failed",
                "path": str(dest),
                "detail": f"{name}: {exc}",
            }
        if spec.get("extract") == "tgz":
            _extract_tgz(path, dest)
            detail.append(f"extracted {name}")
    # Move pairs.txt next to identity tree if nested
    nested = dest / "lfw"
    pairs = dest / "pairs.txt"
    if nested.is_dir() and pairs.is_file() and not (nested / "pairs.txt").is_file():
        shutil.copy2(pairs, nested / "pairs.txt")
    # Drop stand-in marker if we replaced with real dump
    marker = dest / "STAND_IN.txt"
    if marker.is_file():
        marker.unlink()
    return {"id": "lfw", "ok": True, "mode": "downloaded", "path": str(dest), "detail": "; ".join(detail)}


def stage_stand_in(dataset_id: str, root: Path, *, write_protocol: bool = False) -> Dict[str, Any]:
    _ensure_layout()
    src = LAYOUT / dataset_id
    if not src.is_dir():
        return {
            "id": dataset_id,
            "ok": False,
            "mode": "stand_in_missing",
            "path": str(root / dataset_id),
            "detail": f"missing layout fixture {src}",
        }
    dst = root / dataset_id
    _copy_tree(src, dst)
    note = dst / "STAND_IN.txt"
    note.write_text(
        "Software layout stand-in (tiny placeholders), NOT the licensed full dataset.\n"
        f"Replace with real {dataset_id} under this directory when available.\n"
        f"generated_at_utc={datetime.now(timezone.utc).isoformat()}\n",
        encoding="utf-8",
    )
    if write_protocol:
        # keep any protocol from fixture
        pass
    return {
        "id": dataset_id,
        "ok": True,
        "mode": "stand_in",
        "path": str(dst),
        "detail": f"copied from {src}",
    }


def run(
    *,
    root: Path,
    manifest: Path,
    accept_license: bool,
    lfw_only: bool,
    stand_in: bool,
    stand_in_only: bool = False,
) -> Dict[str, Any]:
    if not accept_license and not stand_in_only:
        raise SystemExit("pass --accept-license or --stand-in-only")
    doc = json.loads(manifest.read_text(encoding="utf-8"))
    root.mkdir(parents=True, exist_ok=True)
    results: List[Dict[str, Any]] = []
    human: List[str] = []

    lfw_spec = doc["datasets"]["lfw"]
    if stand_in_only or not accept_license:
        results.append(stage_stand_in("lfw", root))
        human.append("LFW: stand-in only — pass --accept-license to download from UMass")
    else:
        results.append(fetch_lfw(root, lfw_spec["files"]))
        if not results[-1]["ok"] and stand_in:
            results[-1] = stage_stand_in("lfw", root)
            human.append("LFW download failed — using layout stand-in; retry with network")

    if not lfw_only:
        digi = doc["datasets"]["digiface1m"]
        if digi.get("auto_fetch"):
            pass  # reserved
        if stand_in:
            results.append(stage_stand_in("digiface1m", root))
            human.append(
                f"DigiFace: place licensed subset at {root / 'digiface1m'} (see {digi.get('homepage')})"
            )
        else:
            results.append(
                {
                    "id": "digiface1m",
                    "ok": False,
                    "mode": "manual",
                    "path": str(root / "digiface1m"),
                    "detail": digi.get("manual_hint", ""),
                }
            )
            human.append(digi.get("manual_hint", "DigiFace manual"))

        for key in ("oulu_npu", "rfw"):
            spec = doc["datasets"][key]
            if stand_in:
                results.append(
                    stage_stand_in(key, root, write_protocol=bool(spec.get("write_protocol_stub")))
                )
                human.append(f"{key}: registration/download still required for real accuracy")
            else:
                results.append(
                    {
                        "id": key,
                        "ok": False,
                        "mode": "manual",
                        "path": str(root / key),
                        "detail": spec.get("reason", ""),
                    }
                )
                human.append(f"{key}: {spec.get('reason')}")

    report = {
        "generated_at_utc": datetime.now(timezone.utc).isoformat(),
        "root": str(root),
        "results": results,
        "human_remaining": human,
        "ok": all(r.get("ok") for r in results),
    }
    return report


def render_md(report: Dict[str, Any]) -> str:
    lines = [
        "# LAB_FETCH — FaceID 数据集拉取/占位",
        "",
        f"- **utc:** `{report.get('generated_at_utc')}`",
        f"- **root:** `{report.get('root')}`",
        f"- **ok:** `{report.get('ok')}`",
        "",
        "| id | ok | mode | path | detail |",
        "|----|----|------|------|--------|",
    ]
    for r in report.get("results") or []:
        lines.append(
            f"| `{r.get('id')}` | `{r.get('ok')}` | `{r.get('mode')}` | `{r.get('path')}` | {(r.get('detail') or '')[:80]} |"
        )
    lines.extend(["", "## 仍需人工", ""])
    for h in report.get("human_remaining") or []:
        lines.append(f"- {h}")
    if not report.get("human_remaining"):
        lines.append("- （无）")
    lines.append("")
    return "\n".join(lines)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--root", type=Path, required=True)
    ap.add_argument("--manifest", type=Path, default=DEFAULT_MANIFEST)
    ap.add_argument("--accept-license", action="store_true")
    ap.add_argument("--stand-in-only", action="store_true", help="no network; copy layout fixtures only")
    ap.add_argument("--lfw-only", action="store_true")
    ap.add_argument("--stand-in", action="store_true", default=True)
    ap.add_argument("--no-stand-in", action="store_true")
    ap.add_argument("--write", action="store_true")
    args = ap.parse_args()
    stand_in = not args.no_stand_in
    report = run(
        root=args.root,
        manifest=args.manifest,
        accept_license=args.accept_license,
        lfw_only=args.lfw_only,
        stand_in=stand_in,
        stand_in_only=args.stand_in_only,
    )
    md = render_md(report)
    if args.write:
        OUT_MD.parent.mkdir(parents=True, exist_ok=True)
        OUT_MD.write_text(md, encoding="utf-8")
        OUT_JSON.write_text(json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8")
    print(md)
    return 0 if report.get("ok") else 1


if __name__ == "__main__":
    raise SystemExit(main())
