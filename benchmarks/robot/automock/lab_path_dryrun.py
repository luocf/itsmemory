#!/usr/bin/env python3
"""
Lab-path dry-run: exercise DigiFace/LFW/OULU/RFW layout fixtures + gate scripts.

Proves the automation path works before real datasets / self-hosted runner arrive.
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import sys
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Dict, List, Optional

ROOT = Path(__file__).resolve().parents[3]
ROBOT = ROOT / "benchmarks" / "robot"
FIXTURES = ROBOT / "datasets" / "layout_fixtures"
OUT_ROOT = ROOT / "benchmarks" / "benchmark_results" / "robot" / "lab_path_dryrun"
FLAT_JSON = ROOT / "benchmarks" / "benchmark_results" / "robot" / "lab_path_dryrun.json"
FLAT_MD = ROOT / "benchmarks" / "benchmark_results" / "robot" / "LAB_PATH_DRYRUN.md"


def _check(item_id: str, title: str, ok: bool, detail: str = "") -> Dict[str, Any]:
    return {"id": item_id, "title": title, "ok": bool(ok), "detail": detail}


def _ensure_fixtures() -> Path:
    sys.path.insert(0, str(ROBOT))
    from generate_faceid_layout_fixtures import build  # noqa: WPS433

    build(FIXTURES)
    return FIXTURES


def run_dryrun(*, skip_subprocess: bool = False) -> Dict[str, Any]:
    items: List[Dict[str, Any]] = []
    fx = _ensure_fixtures()
    items.append(
        _check(
            "layout_fixtures",
            "layout fixtures generated",
            (fx / "manifest.json").is_file(),
            str(fx.relative_to(ROOT)),
        )
    )

    env = os.environ.copy()
    env["FACEID_DATASETS_ROOT"] = str(fx)
    env["LIVENESS_DATASET_ROOT"] = str(fx / "oulu_npu")
    env["FAIRNESS_DATASET_ROOT"] = str(fx / "rfw")
    env["PYTHONPATH"] = f"{ROBOT}:{env.get('PYTHONPATH', '')}"

    # Inventory under fixture root
    sys.path.insert(0, str(ROBOT))
    os.environ["FACEID_DATASETS_ROOT"] = str(fx)
    os.environ["LIVENESS_DATASET_ROOT"] = str(fx / "oulu_npu")
    os.environ["FAIRNESS_DATASET_ROOT"] = str(fx / "rfw")
    from itsme_plugins.faceid_inventory import inventory  # noqa: WPS433
    from itsme_plugins.protocol_sample import run_sample  # noqa: WPS433

    inv = inventory(write_synth_liveness=False)
    items.append(
        _check(
            "external_open_set",
            "inventory external_open_set",
            bool(inv.get("external_open_set")),
            f"p0={inv.get('p0_face_present')} n_ext={inv.get('n_external_ok')}",
        )
    )
    items.append(
        _check(
            "p0_face_hit",
            "P0 face datasets present in inventory",
            bool(set(inv.get("p0_face_present") or []) & {"lfw", "digiface1m"}),
            str(inv.get("p0_face_present")),
        )
    )
    ps = run_sample(seed="lab-path-dryrun")
    items.append(
        _check(
            "protocol_sample_external",
            "liveness+fairness sample on fixtures",
            bool(ps.get("ok")),
            f"live_root={ps.get('liveness_root')} fair={ps.get('fairness_root')}",
        )
    )
    items.append(
        _check(
            "liveness_oulu_fixture",
            "OULU fixture protocol ok",
            bool((ps.get("liveness") or {}).get("ok")),
            (ps.get("liveness") or {}).get("dataset_id", ""),
        )
    )
    items.append(
        _check(
            "fairness_rfw_fixture",
            "RFW fixture fairness ok",
            bool((ps.get("fairness") or {}).get("ok")),
            str((ps.get("fairness") or {}).get("cohorts")),
        )
    )

    # Script / package presence (lab plan anchors)
    scripts = {
        "nightly_live_script": ROOT / "scripts" / "run_robot_nightly_live.sh",
        "lab_prepare_script": ROOT / "scripts" / "lab_prepare_self_hosted.sh",
        "ros_ws_script": ROOT / "scripts" / "setup_neuromem_ros_ws.sh",
        "faceid_inventory_script": ROOT / "scripts" / "run_robot_faceid_inventory.sh",
        "effectiveness_script": ROOT / "scripts" / "run_robot_effectiveness.sh",
    }
    for sid, path in scripts.items():
        items.append(_check(sid, path.name, path.is_file(), str(path.relative_to(ROOT))))

    bridge = ROOT / "integrations" / "ros2" / "neuromem_robot_bridge" / "setup.py"
    items.append(
        _check("ros_bridge_ament", "colcon package layout (setup.py)", bridge.is_file(), str(bridge.relative_to(ROOT)))
    )
    vendor = ROBOT / "itsme_plugins" / "example_vendor_sdk.py"
    items.append(
        _check("vendor_sdk_example", "example vendor itsme SDK", vendor.is_file(), str(vendor.relative_to(ROOT)))
    )

    # Optional: generator self-test subprocess
    if not skip_subprocess:
        py = ROOT / "benchmarks" / ".venv" / "bin" / "python"
        python = str(py) if py.is_file() else sys.executable
        try:
            proc = subprocess.run(
                [python, str(ROBOT / "generate_faceid_layout_fixtures.py"), "--self-test"],
                cwd=str(ROOT),
                env=env,
                capture_output=True,
                text=True,
                timeout=60,
                check=False,
            )
            items.append(
                _check(
                    "fixture_self_test",
                    "generate_faceid_layout_fixtures --self-test",
                    proc.returncode == 0,
                    (proc.stdout or proc.stderr or "")[-200:],
                )
            )
        except (OSError, subprocess.TimeoutExpired) as exc:
            items.append(_check("fixture_self_test", "fixture self-test", False, str(exc)))

    n_ok = sum(1 for i in items if i["ok"])
    required = {
        "layout_fixtures",
        "external_open_set",
        "p0_face_hit",
        "protocol_sample_external",
        "nightly_live_script",
        "ros_bridge_ament",
        "vendor_sdk_example",
    }
    missing = [i["id"] for i in items if i["id"] in required and not i["ok"]]
    return {
        "generated_at_utc": datetime.now(timezone.utc).isoformat(),
        "fixtures_root": str(fx),
        "n_ok": n_ok,
        "n_checks": len(items),
        "items": items,
        "missing_required": missing,
        "inventory_summary": {
            "n_external_ok": inv.get("n_external_ok"),
            "p0_face_present": inv.get("p0_face_present"),
            "external_open_set": inv.get("external_open_set"),
        },
        "ok": not missing,
        "note": "Dry-run uses layout fixtures — not a substitute for real DigiFace/LFW download or self-hosted L5.",
    }


def render_md(rep: Dict[str, Any]) -> str:
    lines = [
        "# LAB_PATH_DRYRUN",
        "",
        f"- **generated_at_utc:** `{rep['generated_at_utc']}`",
        f"- **checks:** `{rep['n_ok']}/{rep['n_checks']} ok`",
        f"- **missing_required:** `{rep.get('missing_required')}`",
        f"- **fixtures_root:** `{rep.get('fixtures_root')}`",
        f"- **ok:** `{rep.get('ok')}`",
        "",
        f"> {rep.get('note')}",
        "",
        "| ID | Title | OK | Detail |",
        "|----|-------|----|--------|",
    ]
    for i in rep["items"]:
        lines.append(
            f"| `{i['id']}` | {i['title']} | {'✅' if i['ok'] else '❌'} | {i['detail']} |"
        )
    inv = rep.get("inventory_summary") or {}
    lines.extend(
        [
            "",
            "## Inventory under fixtures",
            f"- external_open_set=`{inv.get('external_open_set')}`",
            f"- p0_face_present=`{inv.get('p0_face_present')}`",
            f"- n_external_ok=`{inv.get('n_external_ok')}`",
            "",
            "## Next (human / lab)",
            "1. Download real sets → same folder names under FACEID_DATASETS_ROOT",
            "2. Install self-hosted runner → `./scripts/lab_prepare_self_hosted.sh`",
            "3. `ROBOT_NIGHTLY_LIVE=1 ./scripts/run_robot_nightly_live.sh`",
            "4. Optional: `./scripts/setup_neuromem_ros_ws.sh` + colcon on robot PC",
            "",
            "See docs/robot/42-Lab-Path-DryRun.md",
            "",
            f"**STATUS: {'LAB_PATH_DRYRUN PASS' if rep.get('ok') else 'LAB_PATH_DRYRUN FAIL'}**",
            "",
        ]
    )
    return "\n".join(lines)


def write_artifacts(rep: Dict[str, Any]) -> Path:
    stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    out_dir = OUT_ROOT / stamp
    out_dir.mkdir(parents=True, exist_ok=True)
    md = render_md(rep)
    payload = json.dumps(rep, ensure_ascii=False, indent=2) + "\n"
    (out_dir / "lab_path_dryrun.json").write_text(payload, encoding="utf-8")
    (out_dir / "LAB_PATH_DRYRUN.md").write_text(md, encoding="utf-8")
    latest = OUT_ROOT / "LATEST"
    if latest.exists() or latest.is_symlink():
        if latest.is_dir() and not latest.is_symlink():
            shutil.rmtree(latest)
        else:
            latest.unlink()
    latest.mkdir(parents=True, exist_ok=True)
    for name in ("lab_path_dryrun.json", "LAB_PATH_DRYRUN.md"):
        shutil.copy2(out_dir / name, latest / name)
    FLAT_JSON.parent.mkdir(parents=True, exist_ok=True)
    FLAT_JSON.write_text(payload, encoding="utf-8")
    FLAT_MD.write_text(md, encoding="utf-8")
    return out_dir


def main(argv: Optional[List[str]] = None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--write", action="store_true")
    ap.add_argument("--json", action="store_true")
    ap.add_argument("--skip-subprocess", action="store_true")
    args = ap.parse_args(argv)
    rep = run_dryrun(skip_subprocess=args.skip_subprocess)
    if args.write:
        write_artifacts(rep)
    if args.json:
        print(json.dumps(rep, ensure_ascii=False, indent=2))
    else:
        print(render_md(rep))
    return 0 if rep.get("ok") else 1


if __name__ == "__main__":
    raise SystemExit(main())
