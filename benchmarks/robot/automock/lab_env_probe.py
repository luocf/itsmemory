#!/usr/bin/env python3
"""
Probe local lab environment for Robot MemStone P2 readiness.

Does not require GitHub login / dataset download — reports what is present vs missing.
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import socket
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Dict, List, Optional

ROOT = Path(__file__).resolve().parents[3]
OUT = ROOT / "benchmarks" / "benchmark_results" / "robot" / "lab_env_probe.json"
OUT_MD = ROOT / "benchmarks" / "benchmark_results" / "robot" / "LAB_ENV_REPORT.md"


def _port_open(host: str, port: int, timeout: float = 0.35) -> bool:
    try:
        with socket.create_connection((host, port), timeout=timeout):
            return True
    except OSError:
        return False


def _exists(path: Path) -> bool:
    try:
        return path.exists()
    except OSError:
        return False


def _check(item_id: str, title: str, ok: bool, detail: str, *, rm: str = "") -> Dict[str, Any]:
    return {
        "id": item_id,
        "title": title,
        "ok": bool(ok),
        "detail": detail,
        "rm": rm,
    }


def probe() -> Dict[str, Any]:
    items: List[Dict[str, Any]] = []

    server = ROOT / "build" / "neuromem_server"
    items.append(
        _check(
            "neuromem_server",
            "neuromem_server binary",
            server.is_file() and os.access(server, os.X_OK),
            str(server) if server.is_file() else "missing build/neuromem_server",
            rm="RM-Q12",
        )
    )
    items.append(
        _check(
            "grpc_50051",
            "gRPC :50051 listening",
            _port_open("127.0.0.1", 50051),
            "live E2E possible" if _port_open("127.0.0.1", 50051) else "no listener (start server for live)",
            rm="RM-Q12",
        )
    )

    # itsme shared lib
    itsme_candidates = [
        ROOT / "benchmarks" / "robot" / "itsme_plugins" / "native" / "libitsme.dylib",
        ROOT / "benchmarks" / "robot" / "itsme_plugins" / "native" / "libitsme.so",
        Path(os.environ.get("ITSME_LIB", "")),
        Path(os.environ.get("ITSME_ROOT", "")) / "build" / "libitsme.dylib",
        Path(os.environ.get("ITSME_ROOT", "")) / "build" / "libitsme.so",
        (ROOT.parent / "itsme" / "build" / "libitsme.dylib"),
        (ROOT.parent / "itsme" / "build" / "libitsme.so"),
    ]
    itsme_hit = next((p for p in itsme_candidates if p and str(p) not in (".", "") and p.is_file()), None)
    items.append(
        _check(
            "itsme_lib",
            "libitsme shared library",
            itsme_hit is not None,
            str(itsme_hit) if itsme_hit else "run ./scripts/build_itsme_native_dylib.sh or set ITSME_LIB",
            rm="RM-E04",
        )
    )

    face_root = os.environ.get("FACEID_DATASET_ROOT", "").strip()
    face_parent = (
        os.environ.get("FACEID_DATASETS_ROOT", "").strip()
        or os.environ.get("FACEID_DATASET_PARENT", "").strip()
    )
    synth = ROOT / "data" / "benchmarks" / "robot" / "faceid_synthetic" / "manifest.json"
    inv_md = ROOT / "benchmarks" / "benchmark_results" / "robot" / "FACEID_DATASETS.md"
    if face_root and Path(face_root).is_dir():
        face_ok, face_detail = True, face_root
    elif face_parent and Path(face_parent).is_dir():
        face_ok, face_detail = True, f"FACEID_DATASETS_ROOT={face_parent}"
    elif synth.is_file():
        face_ok, face_detail = True, f"synthetic stand-in: {synth.parent}"
    else:
        face_ok, face_detail = False, "unset — see scripts/lab_fetch_faceid_datasets.md"
    if inv_md.is_file() and face_ok:
        face_detail = f"{face_detail} · inventory={inv_md.name}"
    items.append(
        _check(
            "faceid_dataset",
            "FACEID_DATASET_ROOT / DATASETS_ROOT (or synthetic)",
            face_ok,
            face_detail,
            rm="RM-E08",
        )
    )

    live_root = os.environ.get("LIVENESS_DATASET_ROOT", "").strip()
    live_synth = ROOT / "data" / "benchmarks" / "robot" / "liveness_synthetic" / "liveness_protocol.json"
    if live_root and Path(live_root).is_dir():
        live_ok, live_detail = True, live_root
    elif live_synth.is_file():
        live_ok, live_detail = True, f"synthetic protocol: {live_synth.parent}"
    else:
        live_ok, live_detail = False, "unset — optional; run faceid inventory for stand-in"
    items.append(
        _check(
            "liveness_dataset",
            "LIVENESS_DATASET_ROOT (or synthetic protocol)",
            live_ok,
            live_detail,
            rm="RM-E08",
        )
    )

    inv_latest = (
        ROOT / "benchmarks" / "benchmark_results" / "robot" / "faceid_inventory" / "LATEST" / "FACEID_DATASETS.md"
    )
    items.append(
        _check(
            "faceid_inventory_artifact",
            "FACEID_DATASETS inventory LATEST",
            inv_latest.is_file() or inv_md.is_file(),
            str(inv_latest if inv_latest.is_file() else inv_md)
            if (inv_latest.is_file() or inv_md.is_file())
            else "run ./scripts/run_robot_faceid_inventory.sh",
            rm="RM-E08",
        )
    )

    ros2 = shutil.which("ros2") is not None
    colcon = shutil.which("colcon") is not None
    items.append(
        _check(
            "ros2_cli",
            "ros2 CLI",
            ros2,
            "found" if ros2 else "not on PATH (optional until robot PC)",
            rm="RM-E07",
        )
    )
    items.append(
        _check(
            "colcon",
            "colcon build tool",
            colcon,
            "found" if colcon else "not on PATH",
            rm="RM-E07",
        )
    )

    bridge = ROOT / "integrations" / "ros2" / "neuromem_robot_bridge" / "setup.py"
    items.append(
        _check(
            "ros_bridge_pkg",
            "neuromem_robot_bridge package",
            bridge.is_file(),
            str(bridge.relative_to(ROOT)) if bridge.is_file() else "missing",
            rm="RM-E02",
        )
    )

    # Self-hosted runner markers (best-effort)
    runner_home = Path.home() / "actions-runner"
    runner_svc = Path("/etc/systemd/system/actions.runner.*.service")
    runner_hint = runner_home.is_dir() or bool(list(Path("/etc/systemd/system").glob("actions.runner.*.service"))) if Path("/etc/systemd/system").is_dir() else runner_home.is_dir()
    items.append(
        _check(
            "gha_runner",
            "GitHub Actions self-hosted runner (heuristic)",
            runner_hint,
            f"~/actions-runner present={runner_home.is_dir()}" if True else "not detected",
            rm="RM-Q11",
        )
    )

    nightly_live = os.environ.get("ROBOT_NIGHTLY_LIVE", "").strip() in ("1", "true", "TRUE", "yes")
    items.append(
        _check(
            "nightly_live_var",
            "ROBOT_NIGHTLY_LIVE=1",
            nightly_live,
            "set" if nightly_live else "unset (repo/Actions variable on lab host)",
            rm="RM-Q11",
        )
    )

    # Software freeze / live smoke artifacts
    rc = ROOT / "benchmarks" / "benchmark_results" / "robot" / "rc_freeze" / "LATEST" / "RC_FREEZE.md"
    sw = ROOT / "benchmarks" / "benchmark_results" / "robot" / "software_ready" / "LATEST" / "SOFTWARE_READY.md"
    live_smoke = (
        ROOT / "benchmarks" / "benchmark_results" / "robot" / "live_smoke" / "LATEST" / "LIVE_SMOKE.md"
    )
    items.append(
        _check(
            "rc_freeze_artifact",
            "RC_FREEZE LATEST",
            rc.is_file(),
            str(rc) if rc.is_file() else "run ./scripts/run_robot_rc_freeze.sh",
            rm="RM-Q09",
        )
    )
    items.append(
        _check(
            "software_ready_artifact",
            "SOFTWARE_READY LATEST",
            sw.is_file(),
            str(sw) if sw.is_file() else "run ./scripts/run_robot_software_ready.sh",
            rm="RM-Q09",
        )
    )
    items.append(
        _check(
            "live_smoke_artifact",
            "LIVE_SMOKE LATEST",
            live_smoke.is_file(),
            str(live_smoke) if live_smoke.is_file() else "run ./scripts/run_robot_live_smoke.sh",
            rm="RM-Q12",
        )
    )

    n_ok = sum(1 for i in items if i["ok"])
    # Lab P2 blockers (subset that humans must fix) — synthetic faceid does not clear E08 open-set need
    p2_ids = {"gha_runner", "nightly_live_var", "colcon", "grpc_50051"}
    missing_p2 = [i["id"] for i in items if i["id"] in p2_ids and not i["ok"]]
    if not (face_root and Path(face_root).is_dir()):
        # still note open-set dataset as soft gap when only synthetic present
        if synth.is_file():
            pass
        else:
            missing_p2.append("faceid_dataset")

    return {
        "generated_at_utc": datetime.now(timezone.utc).isoformat(),
        "root": str(ROOT),
        "n_checks": len(items),
        "n_ok": n_ok,
        "n_missing": len(items) - n_ok,
        "missing_p2": missing_p2,
        "software_ok_enough": all(
            i["ok"] for i in items if i["id"] in ("ros_bridge_pkg", "software_ready_artifact", "rc_freeze_artifact")
        )
        or all(i["ok"] for i in items if i["id"] == "ros_bridge_pkg"),
        "items": items,
        "ok": True,  # probe itself always succeeds; missing lab deps are reported not failed
    }


def render_md(report: Dict[str, Any]) -> str:
    lines = [
        f"# LAB_ENV_REPORT",
        "",
        f"- **generated_at_utc:** `{report['generated_at_utc']}`",
        f"- **checks:** `{report['n_ok']}/{report['n_checks']} ok`",
        f"- **missing_p2:** `{report.get('missing_p2')}`",
        "",
        "| ID | Title | OK | Detail | RM |",
        "|----|-------|----|--------|----|",
    ]
    for i in report["items"]:
        lines.append(
            f"| `{i['id']}` | {i['title']} | {'✅' if i['ok'] else '❌'} | {i['detail']} | {i.get('rm') or '—'} |"
        )
    lines.extend(
        [
            "",
            "## Next (human / lab)",
            "1. Missing face dataset → `scripts/lab_fetch_faceid_datasets.md`",
            "2. Missing runner → docs/robot/30-Lab-Self-Hosted-Runner.md",
            "3. Missing server/live → build neuromem_server and open :50051",
            "4. Missing colcon/ros2 → robot PC ROS2 install + `./scripts/setup_neuromem_ros_ws.sh`",
            "",
            "Software RC does **not** require the ❌ rows above.",
            "",
        ]
    )
    return "\n".join(lines)


def main(argv: Optional[List[str]] = None) -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--write", action="store_true", default=True)
    ap.add_argument("--json", action="store_true")
    args = ap.parse_args(argv)
    report = probe()
    md = render_md(report)
    if args.write:
        OUT.parent.mkdir(parents=True, exist_ok=True)
        OUT.write_text(json.dumps(report, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
        OUT_MD.write_text(md, encoding="utf-8")
    if args.json:
        print(json.dumps(report, ensure_ascii=False, indent=2))
    else:
        print(md)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
