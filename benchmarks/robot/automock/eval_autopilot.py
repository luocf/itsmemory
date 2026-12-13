#!/usr/bin/env python3
"""
OPC Eval Autopilot — detect → classify → safe-heal → retest.

Designed for one-person-company throughput:
- Automatically finds gate regressions
- Applies only *safe* remediations (data/tools/env), never silent code rewrite
- Re-runs until green or until remaining issues need a human (you)
"""

from __future__ import annotations

import argparse
import json
import os
import shutil
import socket
import subprocess
import sys
import time
from dataclasses import asdict, dataclass, field
from pathlib import Path
from typing import Any, Dict, List, Optional

ROOT = Path(__file__).resolve().parents[3]
AUTO = Path(__file__).resolve().parent
ROBOT = AUTO.parent
OUT_DIR = ROOT / "benchmarks" / "benchmark_results" / "robot"
REPORT_PATH = OUT_DIR / "automock_report.json"
AUTOPILOT_DIR = OUT_DIR / "opc_autopilot"
SIM_HIL_REPORT = OUT_DIR / "sim_hil_report.json"


@dataclass
class Finding:
    stage: str
    code: str
    severity: str  # blocker | major | minor
    summary: str
    healable: bool
    heal_action: str = ""
    evidence: Dict[str, Any] = field(default_factory=dict)


@dataclass
class HealResult:
    action: str
    ok: bool
    detail: str = ""


def _run(cmd: List[str], *, timeout: Optional[int] = None) -> subprocess.CompletedProcess[str]:
    return subprocess.run(
        cmd,
        cwd=str(ROOT),
        text=True,
        capture_output=True,
        timeout=timeout,
    )


def port_open(host: str, port: int) -> bool:
    try:
        with socket.create_connection((host, port), timeout=0.5):
            return True
    except OSError:
        return False


def load_report(path: Path = REPORT_PATH) -> Dict[str, Any]:
    if not path.is_file():
        return {}
    return json.loads(path.read_text(encoding="utf-8"))


def triage(report: Dict[str, Any]) -> List[Finding]:
    findings: List[Finding] = []
    if not report:
        findings.append(
            Finding(
                stage="report",
                code="MISSING_REPORT",
                severity="blocker",
                summary="automock_report.json missing — suite did not produce a report",
                healable=True,
                heal_action="RERUN_OFFLINE",
            )
        )
        return findings

    if report.get("passed"):
        return findings

    stages = report.get("stages") or {}

    gen = stages.get("generate") or {}
    if not gen.get("passed"):
        findings.append(
            Finding(
                stage="generate",
                code="GENERATE_FAILED",
                severity="blocker",
                summary="dataset generation failed or produced zero files",
                healable=True,
                heal_action="REGENERATE_DATASETS",
                evidence=gen,
            )
        )

    contracts = stages.get("contracts") or {}
    if not contracts.get("passed"):
        failed = [k for k, v in (contracts.get("checks") or {}).items() if not v]
        healable = bool(failed) and set(failed).issubset(
            {
                "dialogue_agent_module",
                "agent_scenarios_present",
                "sim_hil_module",
                "sim_hil_missions_present",
                "sim_hil_doc",
                "sim_hil_runner_script",
                "release_gate_script",
                "memory_control_doc",
                "evidence_acceptance_doc",
                "production_readiness_doc",
                "robot_state_publisher",
                "grpc_bridge_script",
                "eval_platform_server",
                "eval_platform_html",
                "eval_platform_case_catalog",
                "eval_platform_runner_script",
                "eval_platform_doc",
                "itsme_adapter_module",
                "itsme_faceid_doc",
                "faceid_scenario_present",
                "rco_face_id_opaque",
                "rco_no_face_embedding",
                "itsme_backend_pluggable",
                "ros2_bridge_node",
                "ros2_bridge_mock_script",
                "ros2_bridge_doc",
                "ros2_bridge_mock_ok",
                "nightly_live_script",
                "itsme_vendor_plugin_ok",
                "itsme_vendor_plugin_module",
                "itsme_native_plugin_module",
                "itsme_native_abi_ok",
                "itsme_native_strip_biometrics",
                "itsme_native_backend_ok",
                "itsme_native_build_script",
                "open_datasets_catalog_present",
                "open_datasets_catalog_ok",
                "open_datasets_doc",
                "faceid_dataset_harness_ok",
                "faceid_dataset_probe_script",
                "faceid_dataset_probe_optional",
                "faceid_pipeline_ok",
                "faceid_pipeline_script",
                "faceid_synth_generator",
                "faceid_synth_manifest_ok",
                "eval_platform_faceid_cases",
                "session_id_public_only",
                "trip_chain_id_not_required",
                "software_ready_script",
                "software_ready_doc",
                "robot_memory_prd_doc",
                "prd_story_coverage_ok",
                "rm_acceptance_ok",
                "rm_acceptance_report",
                "rc_freeze_script",
                "rc_freeze_doc",
                "liveness_harness_ok",
                "lab_env_probe_ok",
                "lab_env_probe_script",
                "lab_env_probe_doc",
                "trip_chain_migration_doc",
                "live_smoke_script",
                "live_smoke_doc",
                "faceid_inventory_module",
                "faceid_inventory_script",
                "faceid_inventory_doc",
                "faceid_inventory_ok",
                "faceid_inventory_liveness_soft",
                "protocol_sample_module",
                "protocol_sample_script",
                "protocol_sample_doc",
                "protocol_sample_ok",
                "protocol_sample_fairness_ok",
                "protocol_sample_liveness_ok",
                "spoof_no_bind_scenario",
                "trip_chain_audit_module",
                "trip_chain_audit_doc",
                "trip_chain_dual_write_audit_ok",
                "trip_chain_column_not_dropped",
                "effectiveness_module",
                "effectiveness_script",
                "effectiveness_doc",
                "lab_path_dryrun_module",
                "lab_path_dryrun_script",
                "lab_path_dryrun_doc",
                "layout_fixtures_generator",
                "lab_path_dryrun_ok",
                "lab_path_external_open_set",
                "ci_local_script",
                "ci_hardening_doc",
                "ci_workflow_present",
                "ci_workflow_lab_path",
                "ci_workflow_full_auto",
                "ci_workflow_dryrun_job",
                "full_auto_module",
                "full_auto_script",
                "full_auto_doc",
                "ros2_bridge_setup_py",
                "ros2_bridge_ament_resource",
                "ros2_bridge_launch",
                "lab_prepare_script",
                "lab_runner_doc",
                "lab_gate_script",
                "ros_ws_setup_script",
            }
        )
        # missing scripts/docs are not auto-created; mark manual unless empty fail due to import
        findings.append(
            Finding(
                stage="contracts",
                code="CONTRACT_CHECKS_FAILED",
                severity="blocker",
                summary=f"contract checks failed: {failed}",
                healable=False,
                heal_action="MANUAL_RESTORE_ASSETS",
                evidence={"failed_checks": failed, "note": "do not invent missing product docs/code"},
            )
        )

    lint = stages.get("dataset_lint") or {}
    if not lint.get("passed"):
        stats = lint.get("stats") or {}
        errors = stats.get("errors") or []
        # stale/missing data → regenerate; schema content errors → manual fixture/generator fix
        only_count = not errors and (
            int(stats.get("files") or 0) < 13
            or int(stats.get("total_events") or 0) < 44
            or int(stats.get("total_queries") or 0) < 39
        )
        findings.append(
            Finding(
                stage="dataset_lint",
                code="DATASET_LINT_FAILED",
                severity="blocker",
                summary=f"dataset lint failed ({len(errors)} errors)",
                healable=True if (only_count or errors) else True,
                heal_action="REGENERATE_DATASETS" if only_count or not errors else "REGENERATE_THEN_MANUAL_IF_PERSIST",
                evidence={"stats": stats, "errors_sample": errors[:12]},
            )
        )

    agent = stages.get("agent_harness") or {}
    if not agent.get("passed"):
        offline = agent.get("offline") or {}
        findings.append(
            Finding(
                stage="agent_harness",
                code="AGENT_HARNESS_FAILED",
                severity="blocker",
                summary="dialogue Agent scenario offline gate failed",
                healable=False,
                heal_action="MANUAL_FIX_AGENT_SCENARIO",
                evidence={
                    "scenario_count": offline.get("scenario_count"),
                    "decision_path_asserts_ok": agent.get("decision_path_asserts_ok"),
                    "scenarios": offline.get("scenarios"),
                },
            )
        )

    hil = stages.get("sim_hil") or {}
    if not hil.get("passed"):
        findings.append(
            Finding(
                stage="sim_hil",
                code="SIM_HIL_OFFLINE_FAILED",
                severity="blocker",
                summary="Sim HIL mission schema/offline gate failed",
                healable=False,
                heal_action="MANUAL_FIX_HIL_MISSION",
                evidence=hil.get("offline") or hil,
            )
        )

    live = stages.get("live") or {}
    if live and not live.get("skipped") and not live.get("passed"):
        findings.append(
            Finding(
                stage="live",
                code="LIVE_GATE_FAILED",
                severity="blocker",
                summary=(
                    f"live gate failed mean={live.get('mean_score')} "
                    f"emu_ratio={live.get('emus_created_ratio')} "
                    f"agent={live.get('agent_harness_passed')} hil={live.get('sim_hil_passed')}"
                ),
                healable=True,
                heal_action="RESTART_SERVER_AND_RERUN_LIVE",
                evidence={
                    "mean_score": live.get("mean_score"),
                    "emus_created_ratio": live.get("emus_created_ratio"),
                    "agent_harness": live.get("agent_harness"),
                    "sim_hil": live.get("sim_hil"),
                },
            )
        )
    elif live.get("skipped") and live.get("reason"):
        findings.append(
            Finding(
                stage="live",
                code="LIVE_SKIPPED_NO_SERVER",
                severity="major",
                summary=f"live skipped: {live.get('reason')}",
                healable=True,
                heal_action="START_SERVER_RUN_SIM_HIL",
                evidence=live,
            )
        )

    if not findings and not report.get("passed"):
        findings.append(
            Finding(
                stage="unknown",
                code="UNKNOWN_FAILURE",
                severity="blocker",
                summary="report.passed=false but no stage classifier matched",
                healable=True,
                heal_action="RERUN_OFFLINE",
                evidence={"stages": list(stages.keys())},
            )
        )
    return findings


def heal(findings: List[Finding], *, endpoint: str, allow_start_server: bool) -> List[HealResult]:
    actions_done: List[HealResult] = []
    planned = []
    for f in findings:
        if f.healable and f.heal_action:
            planned.append(f.heal_action)
    # unique preserve order
    seen = set()
    ordered = []
    for a in planned:
        if a not in seen:
            seen.add(a)
            ordered.append(a)

    for action in ordered:
        if action in ("REGENERATE_DATASETS", "REGENERATE_THEN_MANUAL_IF_PERSIST"):
            data_dir = ROOT / "data" / "benchmarks" / "robot"
            data_dir.mkdir(parents=True, exist_ok=True)
            # wipe stale fixtures then regenerate
            for p in data_dir.glob("*.json"):
                try:
                    p.unlink()
                except OSError:
                    pass
            py = _python()
            cp = _run(
                [
                    py,
                    str(ROBOT / "generate_robot_datasets.py"),
                    "--out",
                    str(data_dir),
                    "--scale",
                    "1",
                ],
                timeout=120,
            )
            lint = _run([py, str(AUTO / "dataset_lint.py"), str(data_dir)], timeout=60)
            ok = cp.returncode == 0 and lint.returncode == 0
            actions_done.append(
                HealResult(
                    action=action,
                    ok=ok,
                    detail=f"generate_rc={cp.returncode} lint_rc={lint.returncode}",
                )
            )

        elif action == "RERUN_OFFLINE":
            actions_done.append(HealResult(action=action, ok=True, detail="will retest"))

        elif action in ("START_SERVER_RUN_SIM_HIL", "RESTART_SERVER_AND_RERUN_LIVE"):
            if not allow_start_server:
                actions_done.append(
                    HealResult(action=action, ok=False, detail="server start disabled")
                )
                continue
            host, port_s = endpoint.split(":")
            if not port_open(host, int(port_s)):
                server_bin = ROOT / "build" / "neuromem_server"
                if not server_bin.is_file():
                    actions_done.append(
                        HealResult(action=action, ok=False, detail="neuromem_server binary missing")
                    )
                    continue
                data_dir = ROOT / "data" / "robot_runtime_opc_autopilot"
                if data_dir.exists():
                    shutil.rmtree(data_dir, ignore_errors=True)
                data_dir.mkdir(parents=True, exist_ok=True)
                conf = Path("/tmp/neuromem_robot_opc_autopilot.conf")
                src = (ROOT / "config" / "neuromem_robot.conf").read_text(encoding="utf-8")
                conf.write_text(
                    src.replace(
                        "data_dir = ./data/robot_runtime",
                        f"data_dir = {data_dir}",
                    ),
                    encoding="utf-8",
                )
                log = Path("/tmp/neuromem_opc_autopilot.log")
                proc = subprocess.Popen(
                    [str(server_bin), "--config", str(conf), "--adapter", "robot"],
                    cwd=str(ROOT),
                    stdout=open(log, "w"),
                    stderr=subprocess.STDOUT,
                )
                # wait listen
                up = False
                for _ in range(40):
                    if port_open(host, int(port_s)):
                        up = True
                        break
                    time.sleep(0.25)
                actions_done.append(
                    HealResult(
                        action=action,
                        ok=up,
                        detail=f"pid={proc.pid} up={up} log={log}",
                    )
                )
            else:
                actions_done.append(
                    HealResult(action=action, ok=True, detail="server already listening")
                )

        elif action.startswith("MANUAL_"):
            actions_done.append(
                HealResult(action=action, ok=False, detail="requires human / Cursor agent edit")
            )

        else:
            actions_done.append(HealResult(action=action, ok=False, detail="unknown heal action"))

    # always ensure key scripts executable (safe)
    for rel in (
        "scripts/run_robot_tests.sh",
        "scripts/run_robot_precommit_gate.sh",
        "scripts/run_robot_sim_hil.sh",
        "scripts/run_robot_opc_autopilot.sh",
        "scripts/run_robot_release_gate.sh",
        "scripts/run_robot_eval_platform.sh",
        "scripts/run_robot_nightly.sh",
        "scripts/run_robot_nightly_live.sh",
        "scripts/run_robot_ros_bridge_mock.sh",
        "scripts/run_robot_lab_gate.sh",
        "scripts/setup_neuromem_ros_ws.sh",
        "scripts/lab_prepare_self_hosted.sh",
    ):
        p = ROOT / rel
        if p.is_file():
            try:
                p.chmod(p.stat().st_mode | 0o111)
            except OSError:
                pass

    return actions_done


def _python() -> str:
    venv = ROOT / "benchmarks" / ".venv" / "bin" / "python"
    if venv.is_file():
        return str(venv)
    return sys.executable or "python3"


def run_offline() -> int:
    cp = _run([_python(), str(AUTO / "run_automock.py"), "--offline-only", "--scale", "1"], timeout=300)
    # still surface automock stdout on failure
    if cp.returncode != 0:
        sys.stderr.write(cp.stdout[-4000:] if cp.stdout else "")
        sys.stderr.write(cp.stderr[-2000:] if cp.stderr else "")
    return cp.returncode


def run_live(endpoint: str) -> int:
    cp = _run(
        [
            _python(),
            str(AUTO / "run_automock.py"),
            "--live",
            "--scale",
            "1",
            "--endpoint",
            endpoint,
        ],
        timeout=600,
    )
    if cp.returncode != 0:
        sys.stderr.write(cp.stdout[-4000:] if cp.stdout else "")
        sys.stderr.write(cp.stderr[-2000:] if cp.stderr else "")
    return cp.returncode


def run_sim_hil_script() -> int:
    script = ROOT / "scripts" / "run_robot_sim_hil.sh"
    cp = _run(["bash", str(script)], timeout=600)
    return cp.returncode


def write_pack(payload: Dict[str, Any]) -> Path:
    AUTOPILOT_DIR.mkdir(parents=True, exist_ok=True)
    stamp = time.strftime("%Y%m%dT%H%M%SZ", time.gmtime())
    path = AUTOPILOT_DIR / f"autopilot_{stamp}.json"
    path.write_text(json.dumps(payload, ensure_ascii=False, indent=2), encoding="utf-8")
    latest = AUTOPILOT_DIR / "LATEST.json"
    latest.write_text(json.dumps(payload, ensure_ascii=False, indent=2), encoding="utf-8")
    # human markdown summary
    md = AUTOPILOT_DIR / "LATEST_SUMMARY.md"
    lines = [
        f"# OPC Autopilot Summary ({payload.get('finished_at')})",
        "",
        f"- **passed:** `{payload.get('passed')}`",
        f"- **attempts:** `{payload.get('attempts')}`",
        f"- **mode:** `{payload.get('mode')}`",
        "",
        "## Findings",
    ]
    findings = payload.get("final_findings") or []
    if not findings:
        lines.append("- none (green)")
    for f in findings:
        lines.append(
            f"- **{f.get('code')}** [{f.get('severity')}] `{f.get('stage')}` — {f.get('summary')} "
            f"(healable={f.get('healable')} → `{f.get('heal_action')}`)"
        )
    lines.append("")
    lines.append("## Heal actions")
    for attempt in payload.get("history") or []:
        lines.append(f"### attempt {attempt.get('attempt')}")
        for h in attempt.get("heals") or []:
            lines.append(f"- `{h.get('action')}` ok={h.get('ok')} — {h.get('detail')}")
    lines.append("")
    lines.append("## Next for human (OPC)")
    manual = [f for f in findings if not f.get("healable") or str(f.get("heal_action", "")).startswith("MANUAL_")]
    if not manual and payload.get("passed"):
        lines.append("- ship / commit; run release gate if tagging")
    for f in manual:
        lines.append(f"- fix `{f.get('code')}`: {f.get('summary')}")
    md.write_text("\n".join(lines) + "\n", encoding="utf-8")
    return path


def main() -> int:
    parser = argparse.ArgumentParser(description="OPC eval autopilot (detect/heal/retest)")
    parser.add_argument("--mode", choices=["offline", "live", "sim-hil", "all"], default="offline")
    parser.add_argument("--max-attempts", type=int, default=3)
    parser.add_argument("--endpoint", default="127.0.0.1:50051")
    parser.add_argument("--no-start-server", action="store_true")
    args = parser.parse_args()

    history: List[Dict[str, Any]] = []
    final_findings: List[Finding] = []
    passed = False

    for attempt in range(1, max(1, args.max_attempts) + 1):
        print(f"[opc-autopilot] attempt {attempt}/{args.max_attempts} mode={args.mode}")
        rc = 0
        if args.mode in ("offline", "all"):
            rc = run_offline()
        if args.mode == "live" or (args.mode == "all" and rc == 0):
            host, port_s = args.endpoint.split(":")
            if not port_open(host, int(port_s)) and not args.no_start_server:
                # prefer sim-hil launcher which starts server
                print("[opc-autopilot] no server — running sim-hil launcher")
                run_sim_hil_script()
            rc = run_live(args.endpoint) or rc
        if args.mode == "sim-hil":
            rc = run_sim_hil_script()

        report = load_report()
        # if sim-hil only, also consider sim_hil_report
        if args.mode == "sim-hil" and SIM_HIL_REPORT.is_file():
            hil = json.loads(SIM_HIL_REPORT.read_text(encoding="utf-8"))
            if not report:
                report = {"passed": hil.get("passed"), "stages": {"sim_hil_live": hil}}
            else:
                report.setdefault("stages", {})["sim_hil_live_file"] = hil
                if hil.get("passed") is False:
                    report["passed"] = False

        findings = triage(report)
        # also treat non-zero rc without findings
        if rc != 0 and not findings:
            findings.append(
                Finding(
                    stage="runner",
                    code="NONZERO_EXIT",
                    severity="blocker",
                    summary=f"runner exit={rc}",
                    healable=True,
                    heal_action="RERUN_OFFLINE" if args.mode == "offline" else "START_SERVER_RUN_SIM_HIL",
                )
            )

        heals: List[HealResult] = []
        if findings:
            heals = heal(
                findings,
                endpoint=args.endpoint,
                allow_start_server=not args.no_start_server,
            )

        history.append(
            {
                "attempt": attempt,
                "runner_rc": rc,
                "report_passed": report.get("passed"),
                "findings": [asdict(f) for f in findings],
                "heals": [asdict(h) for h in heals],
            }
        )
        final_findings = findings

        if report.get("passed") and rc == 0 and not findings:
            passed = True
            break

        # stop if nothing healable succeeded
        if findings and not any(h.ok for h in heals):
            print("[opc-autopilot] no successful heal — stopping for human")
            break
        if findings and all(not f.healable for f in findings):
            print("[opc-autopilot] only manual findings — stopping for human")
            break

    payload = {
        "finished_at": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "mode": args.mode,
        "attempts": len(history),
        "passed": passed,
        "endpoint": args.endpoint,
        "history": history,
        "final_findings": [asdict(f) for f in final_findings],
        "report_path": str(REPORT_PATH),
        "opc_note": (
            "Safe heals only: regenerate fixtures, chmod scripts, start local server. "
            "Code/logic defects are classified MANUAL for the human/Cursor agent."
        ),
    }
    pack = write_pack(payload)
    print(json.dumps({"passed": passed, "pack": str(pack), "findings": len(final_findings)}, ensure_ascii=False))
    print(f"[opc-autopilot] summary: {AUTOPILOT_DIR / 'LATEST_SUMMARY.md'}")
    return 0 if passed else 1


if __name__ == "__main__":
    raise SystemExit(main())
