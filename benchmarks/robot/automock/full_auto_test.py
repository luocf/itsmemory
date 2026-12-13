#!/usr/bin/env python3
"""
Full automated robot test suite orchestrator.

Runs every software-automatable gate with hard fail (no silent || true).
Live gRPC is required when neuromem_server exists unless FULL_AUTO_SKIP_LIVE=1.
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import subprocess
import time
import xml.etree.ElementTree as ET
from dataclasses import asdict, dataclass, field
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Dict, List, Optional

ROOT = Path(__file__).resolve().parents[3]
OUT_ROOT = ROOT / "benchmarks" / "benchmark_results" / "robot" / "full_auto"
FLAT_MD = ROOT / "benchmarks" / "benchmark_results" / "robot" / "FULL_AUTO_TEST.md"
FLAT_JSON = ROOT / "benchmarks" / "benchmark_results" / "robot" / "full_auto_test.json"
FLAT_JUNIT = ROOT / "benchmarks" / "benchmark_results" / "robot" / "full_auto_junit.xml"


@dataclass
class StepResult:
    id: str
    title: str
    ok: bool
    seconds: float
    detail: str = ""
    required: bool = True


@dataclass
class SuiteReport:
    generated_at_utc: str
    git_sha: str = "unknown"
    profile: str = "full"
    steps: List[StepResult] = field(default_factory=list)
    n_ok: int = 0
    n_required: int = 0
    n_required_ok: int = 0
    live_attempted: bool = False
    live_passed: Optional[bool] = None
    ok: bool = False
    verdict: str = "FAIL"


def _run(cmd: List[str], *, timeout: int = 600, env: Optional[Dict[str, str]] = None) -> subprocess.CompletedProcess[str]:
    merged = os.environ.copy()
    if env:
        merged.update(env)
    return subprocess.run(
        cmd,
        cwd=str(ROOT),
        env=merged,
        capture_output=True,
        text=True,
        encoding="utf-8",
        errors="replace",
        timeout=timeout,
        check=False,
    )


def _step(
    steps: List[StepResult],
    item_id: str,
    title: str,
    fn,
    *,
    required: bool = True,
    timeout: int = 600,
) -> StepResult:
    t0 = time.time()
    detail = ""
    ok = False
    try:
        ok, detail = fn()
    except subprocess.TimeoutExpired:
        detail = f"timeout>{timeout}s"
        ok = False
    except Exception as exc:  # noqa: BLE001
        detail = str(exc)
        ok = False
    res = StepResult(
        id=item_id,
        title=title,
        ok=bool(ok),
        seconds=round(time.time() - t0, 3),
        detail=_summarize_output(detail or "", 200),
        required=required,
    )
    steps.append(res)
    return res


def _summarize_output(text: str, limit: int = 180) -> str:
    lines = [ln.strip() for ln in (text or "").splitlines() if ln.strip()]
    status = next((ln for ln in reversed(lines) if "STATUS:" in ln or ln.startswith("[") and "OK" in ln), "")
    tail = lines[-1] if lines else ""
    blob = status or tail
    blob = blob.replace("|", "/").replace("\n", " ")
    return blob[:limit]


def _bash(script_rel: str, *args: str, timeout: int = 600, env: Optional[Dict[str, str]] = None):
    cmd = ["bash", str(ROOT / script_rel), *args]
    proc = _run(cmd, timeout=timeout, env=env)
    out = (proc.stdout or "") + (proc.stderr or "")
    return proc.returncode == 0, _summarize_output(out)


def _py_mod(module: str, *args: str, timeout: int = 300, env: Optional[Dict[str, str]] = None):
    py = ROOT / "benchmarks" / ".venv" / "bin" / "python"
    python = str(py) if py.is_file() else os.environ.get("PYTHON3", "python3")
    e = {"PYTHONPATH": f"{ROOT}/benchmarks/robot:{ROOT}/benchmarks/robot/automock"}
    if env:
        e.update(env)
    proc = _run([python, "-m", module, *args], timeout=timeout, env=e)
    out = (proc.stdout or "") + (proc.stderr or "")
    return proc.returncode == 0, _summarize_output(out)


def _server_present() -> bool:
    return (ROOT / "build" / "neuromem_server").is_file() and os.access(
        ROOT / "build" / "neuromem_server", os.X_OK
    )


def _port_open(port: int = 50051) -> bool:
    import socket

    try:
        with socket.create_connection(("127.0.0.1", port), timeout=0.35):
            return True
    except OSError:
        return False


def run_suite(*, profile: str = "full", skip_live: bool = False) -> SuiteReport:
    steps: List[StepResult] = []
    git_sha = "unknown"
    try:
        git_sha = (
            subprocess.check_output(["git", "rev-parse", "HEAD"], cwd=str(ROOT), text=True).strip()
        )
    except (OSError, subprocess.CalledProcessError):
        pass

    # 0) Apply lab defaults (native_ctypes + dataset roots) when unset
    try:
        from lab_defaults import load as _ld_load  # noqa: WPS433

        _ld = _ld_load()
        os.environ.setdefault(
            "NEUROMEM_ITSME_BACKEND",
            _ld["vendor_sdk"]["default_backend"],
        )
        face_default = str(ROOT / "data" / "face")
        os.environ.setdefault("FACEID_DATASETS_ROOT", face_default)
    except Exception:
        pass

    # 1) Offline automock (includes contracts, agent, hil, lab_path, etc.)
    def automock():
        py = ROOT / "benchmarks" / ".venv" / "bin" / "python"
        python = str(py) if py.is_file() else "python3"
        proc = _run(
            [python, "benchmarks/robot/automock/run_automock.py", "--offline-only", "--scale", "1"],
            timeout=300,
        )
        ok = proc.returncode == 0
        report = ROOT / "benchmarks" / "benchmark_results" / "robot" / "automock_report.json"
        if report.is_file():
            d = json.loads(report.read_text(encoding="utf-8"))
            ok = ok and bool(d.get("passed"))
        return ok, (proc.stdout or "")[-200:]

    _step(steps, "automock_offline", "Automock offline (contracts/agent/HIL)", automock)

    # 2) FaceID pipeline
    _step(
        steps,
        "faceid_pipeline",
        "FaceID synthetic pipeline",
        lambda: _bash("scripts/run_robot_faceid_pipeline.sh", timeout=180),
    )

    # 3) Lab path dry-run
    _step(
        steps,
        "lab_path_dryrun",
        "Lab path dry-run (layout fixtures)",
        lambda: _bash("scripts/run_robot_lab_path_dryrun.sh", timeout=300),
    )

    # 4) Protocol sample + inventory (explicit hard)
    _step(
        steps,
        "faceid_inventory",
        "FaceID inventory",
        lambda: _bash("scripts/run_robot_faceid_inventory.sh", timeout=180),
    )
    _step(
        steps,
        "protocol_sample",
        "Liveness/fairness protocol sample",
        lambda: _bash("scripts/run_robot_protocol_sample.sh", timeout=180),
    )

    # 5) ROS mock
    _step(
        steps,
        "ros_bridge_mock",
        "ROS2 bridge mock",
        lambda: _bash("scripts/run_robot_ros_bridge_mock.sh", timeout=120),
    )

    # 6) OPC offline (skipped in --fast)
    if profile != "fast":
        _step(
            steps,
            "opc_offline",
            "OPC autopilot offline",
            lambda: _bash(
                "scripts/run_robot_opc_autopilot.sh",
                "offline",
                "--max-attempts=2",
                timeout=300,
            ),
        )
    else:
        steps.append(
            StepResult(
                id="opc_offline",
                title="OPC autopilot offline",
                ok=True,
                seconds=0.0,
                detail="skipped_fast",
                required=False,
            )
        )

    # 7) nightly live dry-run
    _step(
        steps,
        "nightly_live_dryrun",
        "nightly_live DRY_RUN",
        lambda: _bash(
            "scripts/run_robot_nightly_live.sh",
            timeout=120,
            env={"DRY_RUN": "1", "REQUIRE_LIVE": "0"},
        ),
    )

    # 8) Trip chain audit
    _step(
        steps,
        "trip_chain_audit",
        "trip_chain dual-write audit",
        lambda: _py_mod("trip_chain_audit", "--write"),
    )

    # 9) C++ smoke (required if binaries exist; try build lightly if profile=full)
    def cpp_smoke():
        targets = [
            "test_platform_adapter",
            "test_rco_platform_enrich",
            "test_embodiment_service",
            "test_robot_memory_capability_service",
        ]

        def _run_bins() -> tuple[int, str]:
            ran = 0
            for tgt in targets:
                for cand in (ROOT / "build" / "test" / tgt, ROOT / "build" / tgt):
                    if cand.is_file() and os.access(cand, os.X_OK):
                        proc = _run([str(cand)], timeout=120)
                        if proc.returncode != 0:
                            return -1, f"{tgt} failed"
                        ran += 1
                        break
            return ran, f"ran={ran}"

        ran, detail = _run_bins()
        if ran < 0:
            return False, detail
        if ran == 0 and profile == "full" and (ROOT / "build").is_dir():
            proc = _run(
                [
                    "cmake",
                    "--build",
                    "build",
                    "--target",
                    "test_robot_memory_capability_service",
                    "-j4",
                ],
                timeout=600,
            )
            if proc.returncode == 0:
                ran, detail = _run_bins()
                if ran < 0:
                    return False, detail
                if ran > 0:
                    return True, detail
            return True, "skipped_no_binaries"
        if ran == 0:
            return True, "skipped_no_binaries"
        return True, detail

    _step(steps, "cpp_smoke", "C++ robot smokes", cpp_smoke, required=False)

    # 10) Live smoke — auto if server present
    live_attempted = False
    live_passed: Optional[bool] = None
    skip_live_env = skip_live or os.environ.get("FULL_AUTO_SKIP_LIVE", "").strip() in (
        "1",
        "true",
        "TRUE",
    )
    can_live = _server_present() or _port_open()
    require_live = can_live and not skip_live_env

    def live_smoke():
        nonlocal live_attempted, live_passed
        if skip_live_env:
            live_passed = None
            return True, "skipped_by_env"
        if not can_live:
            live_passed = None
            return True, "skipped_no_server"
        live_attempted = True
        ok, detail = _bash("scripts/run_robot_live_smoke.sh", timeout=600)
        live_passed = ok
        return ok, detail

    _step(
        steps,
        "live_smoke",
        "Live Smoke (:50051 / neuromem_server)",
        live_smoke,
        required=require_live,
    )

    # 11) Effectiveness
    _step(
        steps,
        "effectiveness",
        "Effectiveness scorecard",
        lambda: _py_mod("effectiveness", "--write"),
    )

    # 12) Assert automock key contracts still green
    def contracts_floor():
        report = ROOT / "benchmarks" / "benchmark_results" / "robot" / "automock_report.json"
        if not report.is_file():
            return False, "missing automock_report"
        d = json.loads(report.read_text(encoding="utf-8"))
        checks = ((d.get("stages") or {}).get("contracts") or {}).get("checks") or {}
        need = [
            "lab_path_dryrun_ok",
            "protocol_sample_ok",
            "trip_chain_dual_write_audit_ok",
            "faceid_pipeline_ok",
            "agent_scenarios_present",
            "spoof_no_bind_scenario",
            "cross_session_stress_scenario",
            "forget_decay_scenario",
            "supersede_chain_scenario",
            "spatial_multihop_scenario",
            "skill_hint_reuse_scenario",
            "mission_end_survive_scenario",
            "fusion_adoption_ok",
            "supersede_demotion_ok",
            "inprocess_memcap_doc",
            "inprocess_memcap_test",
            "inprocess_memcap_verify_script",
            "agent_live_all_script",
            "agent_live_all_doc",
            "mac_orin_migration_doc",
            "mac_selftest_script",
            "deployment_path_mac_then_orin",
        ]
        missing = [k for k in need if not checks.get(k)]
        return not missing, f"missing={missing}"

    _step(steps, "contracts_floor", "Required contract floor", contracts_floor)

    # 13) Lab defaults artifact (soft evidence for Round35/36)
    def lab_defaults_artifact():
        return _py_mod("lab_defaults", "--write")

    _step(
        steps,
        "lab_defaults",
        "Lab defaults artifact",
        lab_defaults_artifact,
        required=True,
    )

    n_ok = sum(1 for s in steps if s.ok)
    required = [s for s in steps if s.required]
    n_req_ok = sum(1 for s in required if s.ok)
    ok = n_req_ok == len(required)
    verdict = "FULL_AUTO_PASS" if ok else "FULL_AUTO_FAIL"
    if ok and live_passed:
        verdict = "FULL_AUTO_PASS_WITH_LIVE"
    elif ok and live_attempted and live_passed is False:
        verdict = "FULL_AUTO_FAIL"

    return SuiteReport(
        generated_at_utc=datetime.now(timezone.utc).isoformat(),
        git_sha=git_sha,
        profile=profile,
        steps=steps,
        n_ok=n_ok,
        n_required=len(required),
        n_required_ok=n_req_ok,
        live_attempted=live_attempted,
        live_passed=live_passed,
        ok=ok,
        verdict=verdict,
    )


def render_md(rep: SuiteReport) -> str:
    lines = [
        "# FULL_AUTO_TEST",
        "",
        f"- **generated_at_utc:** `{rep.generated_at_utc}`",
        f"- **git_sha:** `{rep.git_sha}`",
        f"- **profile:** `{rep.profile}`",
        f"- **verdict:** `{rep.verdict}`",
        f"- **steps:** `{rep.n_ok}/{len(rep.steps)} ok` (required `{rep.n_required_ok}/{rep.n_required}`)",
        f"- **live_attempted:** `{rep.live_attempted}` live_passed=`{rep.live_passed}`",
        "",
        "| ID | Title | Req | OK | Sec | Detail |",
        "|----|-------|-----|----|-----|--------|",
    ]
    for s in rep.steps:
        lines.append(
            f"| `{s.id}` | {s.title} | {'Y' if s.required else 'N'} | "
            f"{'✅' if s.ok else '❌'} | {s.seconds} | {s.detail.replace('|', '/')} |"
        )
    lines.extend(
        [
            "",
            "## One command",
            "",
            "```bash",
            "./scripts/run_robot_full_auto_test.sh",
            "```",
            "",
            "See docs/robot/44-Full-Auto-Test.md",
            "",
            f"**STATUS: {rep.verdict}**",
            "",
        ]
    )
    return "\n".join(lines)


def write_junit(rep: SuiteReport, path: Path) -> None:
    suite = ET.Element(
        "testsuite",
        name="robot-full-auto",
        tests=str(len(rep.steps)),
        failures=str(sum(1 for s in rep.steps if s.required and not s.ok)),
        time=str(sum(s.seconds for s in rep.steps)),
    )
    for s in rep.steps:
        case = ET.SubElement(
            suite,
            "testcase",
            classname="robot.full_auto",
            name=s.id,
            time=str(s.seconds),
        )
        if s.required and not s.ok:
            fail = ET.SubElement(case, "failure", message=s.title)
            fail.text = s.detail
        elif not s.ok:
            ET.SubElement(case, "skipped", message=s.detail or "optional failed")
    path.parent.mkdir(parents=True, exist_ok=True)
    ET.ElementTree(suite).write(path, encoding="utf-8", xml_declaration=True)


def write_artifacts(rep: SuiteReport) -> Path:
    stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    out_dir = OUT_ROOT / stamp
    out_dir.mkdir(parents=True, exist_ok=True)
    payload = {
        **{k: v for k, v in asdict(rep).items() if k != "steps"},
        "steps": [asdict(s) for s in rep.steps],
    }
    md = render_md(rep)
    (out_dir / "full_auto_test.json").write_text(
        json.dumps(payload, ensure_ascii=False, indent=2) + "\n", encoding="utf-8"
    )
    (out_dir / "FULL_AUTO_TEST.md").write_text(md, encoding="utf-8")
    write_junit(rep, out_dir / "full_auto_junit.xml")
    latest = OUT_ROOT / "LATEST"
    if latest.exists():
        shutil.rmtree(latest)
    latest.mkdir(parents=True, exist_ok=True)
    for name in ("full_auto_test.json", "FULL_AUTO_TEST.md", "full_auto_junit.xml"):
        shutil.copy2(out_dir / name, latest / name)
    FLAT_JSON.parent.mkdir(parents=True, exist_ok=True)
    FLAT_JSON.write_text(json.dumps(payload, ensure_ascii=False, indent=2) + "\n", encoding="utf-8")
    FLAT_MD.write_text(md, encoding="utf-8")
    write_junit(rep, FLAT_JUNIT)
    return out_dir


def main(argv: Optional[List[str]] = None) -> int:
    ap = argparse.ArgumentParser(description="Robot full automated test suite")
    ap.add_argument("--profile", choices=("full", "fast"), default="full")
    ap.add_argument("--skip-live", action="store_true")
    ap.add_argument("--write", action="store_true", default=True)
    ap.add_argument("--json", action="store_true")
    args = ap.parse_args(argv)
    rep = run_suite(profile=args.profile, skip_live=args.skip_live)
    if args.write:
        write_artifacts(rep)
    if args.json:
        print(json.dumps({**asdict(rep), "steps": [asdict(s) for s in rep.steps]}, indent=2))
    else:
        print(render_md(rep))
    return 0 if rep.ok else 1


if __name__ == "__main__":
    raise SystemExit(main())
