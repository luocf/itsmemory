#!/usr/bin/env python3
"""
One-shot lab follow-up automation (Round36).

Automates everything software can: defaults env, dataset stage/fetch,
itsme dylib best-effort, ROS ws/colcon best-effort, inventory + full_auto.
Emits LAB_BOOTSTRAP.md with remaining human-gated items (L5 runner, licensed dumps, DROP deferred).
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import time
from dataclasses import asdict, dataclass, field
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Dict, List, Optional

ROOT = Path(__file__).resolve().parents[3]
OUT_MD = ROOT / "benchmarks" / "benchmark_results" / "robot" / "LAB_BOOTSTRAP.md"
OUT_JSON = ROOT / "benchmarks" / "benchmark_results" / "robot" / "lab_bootstrap.json"
DEFAULTS = ROOT / "benchmarks" / "robot" / "datasets" / "lab_defaults.json"


@dataclass
class Step:
    id: str
    ok: bool
    seconds: float
    detail: str = ""
    required: bool = True


@dataclass
class Report:
    generated_at_utc: str
    git_sha: str = "unknown"
    steps: List[Step] = field(default_factory=list)
    human_remaining: List[str] = field(default_factory=list)
    env: Dict[str, str] = field(default_factory=dict)
    ok: bool = False
    verdict: str = "FAIL"


def _run(
    cmd: List[str],
    *,
    timeout: int = 600,
    env: Optional[Dict[str, str]] = None,
    cwd: Optional[Path] = None,
) -> subprocess.CompletedProcess[str]:
    merged = os.environ.copy()
    if env:
        merged.update(env)
    return subprocess.run(
        cmd,
        cwd=str(cwd or ROOT),
        env=merged,
        capture_output=True,
        text=True,
        timeout=timeout,
        check=False,
    )


def _py() -> str:
    v = ROOT / "benchmarks" / ".venv" / "bin" / "python"
    return str(v) if v.is_file() else os.environ.get("PYTHON3", "python3")


def _load_defaults() -> Dict[str, Any]:
    return json.loads(DEFAULTS.read_text(encoding="utf-8"))


def _apply_env(face_root: Path) -> Dict[str, str]:
    doc = _load_defaults()
    backend = doc["vendor_sdk"]["default_backend"]
    env = {
        "NEUROMEM_ITSME_BACKEND": backend,
        "FACEID_DATASETS_ROOT": str(face_root),
        "LIVENESS_DATASET_ROOT": os.environ.get("LIVENESS_DATASET_ROOT", str(face_root / "oulu_npu")),
        "FAIRNESS_DATASET_ROOT": os.environ.get("FAIRNESS_DATASET_ROOT", str(face_root / "rfw")),
        "PYTHONPATH": f"{ROOT}/benchmarks/robot:{ROOT}/benchmarks/robot/automock:{os.environ.get('PYTHONPATH', '')}",
    }
    for k, v in env.items():
        os.environ[k] = v
    return env


def run_bootstrap(
    *,
    skip_fetch: bool = False,
    skip_full_auto: bool = False,
    accept_license: bool = False,
    face_root: Optional[Path] = None,
) -> Report:
    steps: List[Step] = []
    human: List[str] = []
    git_sha = "unknown"
    try:
        git_sha = subprocess.check_output(
            ["git", "rev-parse", "HEAD"], cwd=str(ROOT), text=True
        ).strip()
    except (OSError, subprocess.CalledProcessError):
        pass

    face = face_root or Path(
        os.environ.get("FACEID_DATASETS_ROOT", str(ROOT / "data" / "face"))
    )
    env = _apply_env(face)
    doc = _load_defaults()

    def add(sid: str, title_unused: str, fn, *, required: bool = True, timeout: int = 600) -> Step:
        t0 = time.time()
        try:
            ok, detail = fn()
        except subprocess.TimeoutExpired:
            ok, detail = False, f"timeout>{timeout}s"
        except Exception as exc:  # noqa: BLE001
            ok, detail = False, str(exc)
        st = Step(id=sid, ok=bool(ok), seconds=round(time.time() - t0, 3), detail=str(detail)[:200], required=required)
        steps.append(st)
        return st

    # 1) defaults sanity
    def defaults_ok():
        assert doc["trip_chain_drop"]["execute_drop_now"] is False
        assert "native_ctypes" in doc["vendor_sdk"]["default_backend"]
        return True, doc["vendor_sdk"]["default_backend"]

    add("lab_defaults", "", defaults_ok)

    # 2) DROP explicitly skipped
    add(
        "drop_deferred",
        "",
        lambda: (True, "execute_drop_now=false per policy"),
    )
    human.append("DROP trip_chain_id: deferred until post-RC observation (policy)")

    # 3) dataset fetch / stand-in (LFW network only when --accept-license)
    def fetch_stage():
        if skip_fetch:
            return True, "skipped"
        args = [
            _py(),
            "-m",
            "lab_fetch",
            "--root",
            str(face),
            "--stand-in",
            "--write",
        ]
        if accept_license:
            args.append("--accept-license")
        else:
            args.append("--stand-in-only")
            human.append(
                "许可人脸集: 未传 --accept-license，仅用 layout stand-in；"
                "复核条款后运行 ./scripts/lab_fetch_faceid_datasets.sh --accept-license"
            )
        proc = _run(args, timeout=600, env=env)
        out = (proc.stdout or "") + (proc.stderr or "")
        jf = ROOT / "benchmarks" / "benchmark_results" / "robot" / "lab_fetch.json"
        if jf.is_file():
            try:
                human.extend(json.loads(jf.read_text(encoding="utf-8")).get("human_remaining") or [])
            except json.JSONDecodeError:
                pass
        return proc.returncode == 0, out[-180:].replace("\n", " ")

    add("faceid_fetch_or_standin", "", fetch_stage, required=True)

    # 4) itsme dylib best-effort
    def itsme_dylib():
        script = ROOT / "scripts" / "build_itsme_native_dylib.sh"
        if not script.is_file():
            return True, "no_script"
        proc = _run(["bash", str(script)], timeout=180, env=env)
        if proc.returncode == 0:
            return True, "built"
        return True, f"skipped:{(proc.stderr or proc.stdout or '')[-120:].replace(chr(10), ' ')}"

    add("itsme_dylib", "", itsme_dylib, required=False)

    # 5) ROS ws / colcon
    def ros_ws():
        script = ROOT / "scripts" / "setup_neuromem_ros_ws.sh"
        proc = _run(["bash", str(script)], timeout=600, env=env)
        out = (proc.stdout or "") + (proc.stderr or "")
        if "colcon found" in out and proc.returncode == 0:
            return True, "colcon_built"
        if proc.returncode == 0:
            human.append("真 colcon: 本机无 ROS2/colcon — 仅 layout；装 ROS 后重跑 setup_neuromem_ros_ws.sh")
            return True, "layout_only"
        return False, out[-160:].replace("\n", " ")

    add("ros_ws_colcon", "", ros_ws, required=True)

    # 6) inventory
    def inventory():
        proc = _run(
            ["bash", str(ROOT / "scripts" / "run_robot_faceid_inventory.sh")],
            timeout=180,
            env=env,
        )
        return proc.returncode == 0, ((proc.stdout or "") + (proc.stderr or ""))[-120:].replace("\n", " ")

    add("faceid_inventory", "", inventory, required=True)

    # 7) lab env probe (soft)
    def probe():
        proc = _run(
            ["bash", str(ROOT / "scripts" / "run_robot_lab_env_probe.sh")],
            timeout=120,
            env=env,
        )
        return True, f"rc={proc.returncode}"

    add("lab_env_probe", "", probe, required=False)

    # 8) full auto
    def full_auto():
        if skip_full_auto:
            return True, "skipped"
        proc = _run(
            ["bash", str(ROOT / "scripts" / "run_robot_full_auto_test.sh"), "--skip-live"],
            timeout=900,
            env={**env, "FULL_AUTO_SKIP_LIVE": "1"},
        )
        out = (proc.stdout or "") + (proc.stderr or "")
        return proc.returncode == 0, out[-160:].replace("\n", " ")

    add("full_auto_skip_live", "", full_auto, required=not skip_full_auto)

    # L5 always human
    human.append(
        "Self-hosted L5: 注册 GitHub runner (labels self-hosted,neuromem) + ROBOT_NIGHTLY_LIVE=1"
        " — 见 docs/robot/30-Lab-Self-Hosted-Runner.md"
    )
    if not shutil.which("colcon"):
        # already noted above possibly
        pass
    # dedupe human
    seen = set()
    human_u: List[str] = []
    for h in human:
        if h not in seen:
            seen.add(h)
            human_u.append(h)

    req = [s for s in steps if s.required]
    ok = all(s.ok for s in req)
    report = Report(
        generated_at_utc=datetime.now(timezone.utc).isoformat(),
        git_sha=git_sha,
        steps=steps,
        human_remaining=human_u,
        env={k: env[k] for k in ("NEUROMEM_ITSME_BACKEND", "FACEID_DATASETS_ROOT")},
        ok=ok,
        verdict="LAB_BOOTSTRAP_PASS" if ok else "LAB_BOOTSTRAP_FAIL",
    )
    return report


def render_md(report: Report) -> str:
    lines = [
        "# LAB_BOOTSTRAP — 后续任务自动化",
        "",
        f"- **utc:** `{report.generated_at_utc}`",
        f"- **git:** `{report.git_sha[:12]}`",
        f"- **verdict:** `{report.verdict}`",
        f"- **env:** `{report.env}`",
        "",
        "| step | ok | sec | detail |",
        "|------|----|-----|--------|",
    ]
    for s in report.steps:
        req = "" if s.required else " (soft)"
        lines.append(
            f"| `{s.id}`{req} | `{s.ok}` | {s.seconds} | {(s.detail or '').replace('|', '/')} |"
        )
    lines.extend(["", "## 仍需人工（无法软件伪造）", ""])
    for h in report.human_remaining:
        lines.append(f"- {h}")
    lines.extend(
        [
            "",
            "## 一键入口",
            "",
            "```bash",
            "./scripts/run_robot_lab_bootstrap.sh --accept-license",
            "```",
            "",
        ]
    )
    return "\n".join(lines)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--write", action="store_true")
    ap.add_argument("--skip-fetch", action="store_true")
    ap.add_argument("--skip-full-auto", action="store_true")
    ap.add_argument("--accept-license", action="store_true")
    ap.add_argument("--root", type=Path, default=None)
    args = ap.parse_args()
    report = run_bootstrap(
        skip_fetch=args.skip_fetch,
        skip_full_auto=args.skip_full_auto,
        accept_license=args.accept_license,
        face_root=args.root,
    )
    md = render_md(report)
    if args.write:
        OUT_MD.parent.mkdir(parents=True, exist_ok=True)
        OUT_MD.write_text(md, encoding="utf-8")
        payload = asdict(report)
        OUT_JSON.write_text(json.dumps(payload, ensure_ascii=False, indent=2), encoding="utf-8")
    print(md)
    return 0 if report.ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
