#!/usr/bin/env python3
"""
Robot MemStone Eval Platform — browser UI for automated test + evaluation.

Not a thin script wrapper: operators run suites, watch stages, triage findings,
trigger OPC autopilot (safe heal → retest), and read evidence from one console.
"""

from __future__ import annotations

import argparse
import asyncio
import json
import logging
import os
import subprocess
import sys
import threading
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Dict, List, Optional, Set

from contextlib import asynccontextmanager

from fastapi import FastAPI, WebSocket, WebSocketDisconnect
from fastapi.responses import FileResponse, HTMLResponse, JSONResponse
import uvicorn

ROOT = Path(__file__).resolve().parents[3]
PLATFORM_DIR = Path(__file__).resolve().parent
sys.path.insert(0, str(PLATFORM_DIR))
from case_catalog import build_catalog, get_case  # noqa: E402

HTML_PATH = PLATFORM_DIR / "eval_platform.html"
OUT_DIR = ROOT / "benchmarks" / "benchmark_results" / "robot"
REPORT_PATH = OUT_DIR / "automock_report.json"
OPC_DIR = OUT_DIR / "opc_autopilot"
OPC_LATEST = OPC_DIR / "LATEST.json"
OPC_SUMMARY = OPC_DIR / "LATEST_SUMMARY.md"
SIM_HIL_REPORT = OUT_DIR / "sim_hil_report.json"
EVIDENCE_LATEST = OUT_DIR / "evidence" / "LATEST"
NIGHTLY_LATEST = OUT_DIR / "nightly" / "LATEST"
NIGHTLY_LIVE_LATEST = OUT_DIR / "nightly_live" / "LATEST"
SOFTWARE_READY_LATEST = OUT_DIR / "software_ready" / "LATEST"
RC_FREEZE_LATEST = OUT_DIR / "rc_freeze" / "LATEST"
RM_ACCEPTANCE = OUT_DIR / "RM_ACCEPTANCE.md"
LAB_ENV_REPORT = OUT_DIR / "LAB_ENV_REPORT.md"
LIVE_SMOKE_LATEST = OUT_DIR / "live_smoke" / "LATEST"
FACEID_INVENTORY_LATEST = OUT_DIR / "faceid_inventory" / "LATEST"
PROTOCOL_SAMPLE_LATEST = OUT_DIR / "protocol_sample" / "LATEST"
EFFECTIVENESS_LATEST = OUT_DIR / "effectiveness" / "LATEST"
LAB_PATH_DRYRUN_LATEST = OUT_DIR / "lab_path_dryrun" / "LATEST"
CI_LOCAL_LATEST = OUT_DIR / "ci_local" / "LATEST"
FULL_AUTO_LATEST = OUT_DIR / "full_auto" / "LATEST"
LAB_GATE_LATEST = OUT_DIR / "lab_gate" / "LATEST"
ROUNDS_DIR = OUT_DIR / "rounds"

logger = logging.getLogger("neuromem.robot.eval_platform")

clients: Set[WebSocket] = set()
_run_lock = threading.Lock()
_state: Dict[str, Any] = {
    "running": False,
    "mode": None,
    "started_at": None,
    "finished_at": None,
    "exit_code": None,
    "log_lines": [],
    "generation": 0,
}
_app_loop: Optional[asyncio.AbstractEventLoop] = None


@asynccontextmanager
async def lifespan(app: FastAPI):
    global _app_loop
    _app_loop = asyncio.get_running_loop()
    yield
    _app_loop = None


app = FastAPI(title="MemStone Robot Eval Platform", version="1.0", lifespan=lifespan)


def _python() -> str:
    venv = ROOT / "benchmarks" / ".venv" / "bin" / "python"
    if venv.is_file():
        return str(venv)
    return sys.executable or "python3"


def _now() -> str:
    return datetime.now(timezone.utc).strftime("%Y-%m-%dT%H:%M:%SZ")


def _load_json(path: Path) -> Dict[str, Any]:
    if not path.is_file():
        return {}
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return {}


def _broadcast_sync(message: Dict[str, Any]) -> None:
    if not clients:
        return
    loop = _app_loop
    if loop is None or not loop.is_running():
        return
    asyncio.run_coroutine_threadsafe(_broadcast(message), loop)


async def _broadcast(message: Dict[str, Any]) -> None:
    dead: List[WebSocket] = []
    for ws in list(clients):
        try:
            await ws.send_json(message)
        except Exception:
            dead.append(ws)
    for ws in dead:
        clients.discard(ws)


def _append_log(line: str) -> None:
    line = line.rstrip("\n")
    if not line:
        return
    _state["log_lines"].append(line)
    if len(_state["log_lines"]) > 2000:
        _state["log_lines"] = _state["log_lines"][-1500:]
    _broadcast_sync({"type": "log", "line": line, "ts": _now()})


def _command_for_mode(mode: str) -> List[str]:
    py = _python()
    if mode == "offline":
        return [py, str(ROOT / "benchmarks/robot/automock/run_automock.py"), "--offline-only", "--scale", "1"]
    if mode == "live":
        return [py, str(ROOT / "benchmarks/robot/automock/run_automock.py"), "--live", "--scale", "1"]
    if mode == "opc":
        return ["bash", str(ROOT / "scripts/run_robot_opc_autopilot.sh"), "offline"]
    if mode == "opc-all":
        return ["bash", str(ROOT / "scripts/run_robot_opc_autopilot.sh"), "all"]
    if mode == "sim-hil":
        return ["bash", str(ROOT / "scripts/run_robot_sim_hil.sh")]
    if mode == "precommit":
        return ["bash", str(ROOT / "scripts/run_robot_precommit_gate.sh")]
    if mode == "nightly":
        return ["bash", str(ROOT / "scripts/run_robot_nightly.sh")]
    if mode == "nightly-live":
        return ["bash", str(ROOT / "scripts/run_robot_nightly_live.sh")]
    if mode == "ros-bridge-mock":
        return ["bash", str(ROOT / "scripts/run_robot_ros_bridge_mock.sh")]
    if mode == "lab-gate":
        return ["bash", str(ROOT / "scripts/run_robot_lab_gate.sh")]
    if mode == "software-ready":
        return ["bash", str(ROOT / "scripts/run_robot_software_ready.sh")]
    if mode == "faceid-pipeline":
        return ["bash", str(ROOT / "scripts/run_robot_faceid_pipeline.sh")]
    if mode == "rc-freeze":
        return ["bash", str(ROOT / "scripts/run_robot_rc_freeze.sh")]
    if mode == "lab-env":
        return ["bash", str(ROOT / "scripts/run_robot_lab_env_probe.sh")]
    if mode == "live-smoke":
        return ["bash", str(ROOT / "scripts/run_robot_live_smoke.sh")]
    if mode == "faceid-inventory":
        return ["bash", str(ROOT / "scripts/run_robot_faceid_inventory.sh")]
    if mode == "protocol-sample":
        return ["bash", str(ROOT / "scripts/run_robot_protocol_sample.sh")]
    if mode == "effectiveness":
        return ["bash", str(ROOT / "scripts/run_robot_effectiveness.sh")]
    if mode == "lab-path-dryrun":
        return ["bash", str(ROOT / "scripts/run_robot_lab_path_dryrun.sh")]
    if mode == "ci-local":
        return ["bash", str(ROOT / "scripts/run_robot_ci_local.sh")]
    if mode == "full-auto":
        return ["bash", str(ROOT / "scripts/run_robot_full_auto_test.sh")]
    raise ValueError(f"unknown mode: {mode}")


def build_ops() -> Dict[str, Any]:
    """Evidence / nightly / rounds pointers for UI ops strip."""
    evidence = None
    if EVIDENCE_LATEST.is_dir():
        manifest = EVIDENCE_LATEST / "EVIDENCE_MANIFEST.json"
        evidence = {
            "path": str(EVIDENCE_LATEST),
            "has_manifest": manifest.is_file(),
            "manifest": _load_json(manifest) if manifest.is_file() else {},
        }
    nightly = None
    if NIGHTLY_LATEST.is_dir():
        summary = NIGHTLY_LATEST / "NIGHTLY_SUMMARY.md"
        nightly = {
            "path": str(NIGHTLY_LATEST),
            "summary_md": summary.read_text(encoding="utf-8") if summary.is_file() else "",
        }
    nightly_live = None
    if NIGHTLY_LIVE_LATEST.is_dir():
        summary_l = NIGHTLY_LIVE_LATEST / "NIGHTLY_LIVE_SUMMARY.md"
        nightly_live = {
            "path": str(NIGHTLY_LIVE_LATEST),
            "summary_md": summary_l.read_text(encoding="utf-8") if summary_l.is_file() else "",
        }
    lab_gate = None
    if LAB_GATE_LATEST.is_dir():
        ready = LAB_GATE_LATEST / "LAB_READY.md"
        lab_gate = {
            "path": str(LAB_GATE_LATEST),
            "ready_md": ready.read_text(encoding="utf-8") if ready.is_file() else "",
        }
    software_ready = None
    if SOFTWARE_READY_LATEST.is_dir():
        sw = SOFTWARE_READY_LATEST / "SOFTWARE_READY.md"
        software_ready = {
            "path": str(SOFTWARE_READY_LATEST),
            "ready_md": sw.read_text(encoding="utf-8") if sw.is_file() else "",
        }
    rc_freeze = None
    if RC_FREEZE_LATEST.is_dir():
        rc = RC_FREEZE_LATEST / "RC_FREEZE.md"
        rc_freeze = {
            "path": str(RC_FREEZE_LATEST),
            "ready_md": rc.read_text(encoding="utf-8") if rc.is_file() else "",
        }
    rm_acceptance_md = ""
    if RM_ACCEPTANCE.is_file():
        rm_acceptance_md = RM_ACCEPTANCE.read_text(encoding="utf-8")
    lab_env_md = ""
    if LAB_ENV_REPORT.is_file():
        lab_env_md = LAB_ENV_REPORT.read_text(encoding="utf-8")
    live_smoke = None
    if LIVE_SMOKE_LATEST.is_dir():
        ls = LIVE_SMOKE_LATEST / "LIVE_SMOKE.md"
        live_smoke = {
            "path": str(LIVE_SMOKE_LATEST),
            "ready_md": ls.read_text(encoding="utf-8") if ls.is_file() else "",
        }
    faceid_inv = None
    if FACEID_INVENTORY_LATEST.is_dir():
        fim = FACEID_INVENTORY_LATEST / "FACEID_DATASETS.md"
        faceid_inv = {
            "path": str(FACEID_INVENTORY_LATEST),
            "ready_md": fim.read_text(encoding="utf-8") if fim.is_file() else "",
        }
    elif (OUT_DIR / "FACEID_DATASETS.md").is_file():
        faceid_inv = {
            "path": str(OUT_DIR / "FACEID_DATASETS.md"),
            "ready_md": (OUT_DIR / "FACEID_DATASETS.md").read_text(encoding="utf-8"),
        }
    protocol_sample = None
    if PROTOCOL_SAMPLE_LATEST.is_dir():
        psm = PROTOCOL_SAMPLE_LATEST / "PROTOCOL_SAMPLE.md"
        protocol_sample = {
            "path": str(PROTOCOL_SAMPLE_LATEST),
            "ready_md": psm.read_text(encoding="utf-8") if psm.is_file() else "",
        }
    elif (OUT_DIR / "PROTOCOL_SAMPLE.md").is_file():
        protocol_sample = {
            "path": str(OUT_DIR / "PROTOCOL_SAMPLE.md"),
            "ready_md": (OUT_DIR / "PROTOCOL_SAMPLE.md").read_text(encoding="utf-8"),
        }
    effectiveness = None
    if EFFECTIVENESS_LATEST.is_dir():
        em = EFFECTIVENESS_LATEST / "EFFECTIVENESS.md"
        effectiveness = {
            "path": str(EFFECTIVENESS_LATEST),
            "ready_md": em.read_text(encoding="utf-8") if em.is_file() else "",
        }
    elif (OUT_DIR / "EFFECTIVENESS.md").is_file():
        effectiveness = {
            "path": str(OUT_DIR / "EFFECTIVENESS.md"),
            "ready_md": (OUT_DIR / "EFFECTIVENESS.md").read_text(encoding="utf-8"),
        }
    lab_path = None
    if LAB_PATH_DRYRUN_LATEST.is_dir():
        lpm = LAB_PATH_DRYRUN_LATEST / "LAB_PATH_DRYRUN.md"
        lab_path = {
            "path": str(LAB_PATH_DRYRUN_LATEST),
            "ready_md": lpm.read_text(encoding="utf-8") if lpm.is_file() else "",
        }
    elif (OUT_DIR / "LAB_PATH_DRYRUN.md").is_file():
        lab_path = {
            "path": str(OUT_DIR / "LAB_PATH_DRYRUN.md"),
            "ready_md": (OUT_DIR / "LAB_PATH_DRYRUN.md").read_text(encoding="utf-8"),
        }
    ci_local = None
    if CI_LOCAL_LATEST.is_dir():
        cim = CI_LOCAL_LATEST / "CI_LOCAL.md"
        ci_local = {
            "path": str(CI_LOCAL_LATEST),
            "ready_md": cim.read_text(encoding="utf-8") if cim.is_file() else "",
        }
    full_auto = None
    if FULL_AUTO_LATEST.is_dir():
        fam = FULL_AUTO_LATEST / "FULL_AUTO_TEST.md"
        full_auto = {
            "path": str(FULL_AUTO_LATEST),
            "ready_md": fam.read_text(encoding="utf-8") if fam.is_file() else "",
        }
    elif (OUT_DIR / "FULL_AUTO_TEST.md").is_file():
        full_auto = {
            "path": str(OUT_DIR / "FULL_AUTO_TEST.md"),
            "ready_md": (OUT_DIR / "FULL_AUTO_TEST.md").read_text(encoding="utf-8"),
        }
    rounds: List[Dict[str, Any]] = []
    if ROUNDS_DIR.is_dir():
        for p in sorted(ROUNDS_DIR.glob("round_*"), reverse=True)[:8]:
            if p.is_dir():
                report = p / "ROUND_REPORT.md"
                rounds.append(
                    {
                        "id": p.name,
                        "path": str(p),
                        "has_report": report.is_file(),
                    }
                )
    return {
        "evidence_latest": evidence,
        "nightly_latest": nightly,
        "nightly_live_latest": nightly_live,
        "lab_gate_latest": lab_gate,
        "software_ready_latest": software_ready,
        "rc_freeze_latest": rc_freeze,
        "rm_acceptance_md": rm_acceptance_md,
        "lab_env_md": lab_env_md,
        "live_smoke_latest": live_smoke,
        "faceid_inventory_latest": faceid_inv,
        "protocol_sample_latest": protocol_sample,
        "effectiveness_latest": effectiveness,
        "lab_path_dryrun_latest": lab_path,
        "ci_local_latest": ci_local,
        "full_auto_latest": full_auto,
        "rounds": rounds,
    }


def _run_job(mode: str) -> None:
    cmd = _command_for_mode(mode)
    _append_log(f"$ {' '.join(cmd)}")
    _broadcast_sync({"type": "run_started", "mode": mode, "generation": _state["generation"]})
    try:
        proc = subprocess.Popen(
            cmd,
            cwd=str(ROOT),
            stdout=subprocess.PIPE,
            stderr=subprocess.STDOUT,
            text=True,
            bufsize=1,
            env={**os.environ, "PYTHONUNBUFFERED": "1"},
        )
        assert proc.stdout is not None
        for line in proc.stdout:
            _append_log(line)
        rc = proc.wait()
        _state["exit_code"] = rc
        _append_log(f"[platform] finished mode={mode} exit={rc}")
    except Exception as exc:  # noqa: BLE001
        _state["exit_code"] = 1
        _append_log(f"[platform] ERROR: {exc}")
    finally:
        _state["running"] = False
        _state["finished_at"] = _now()
        snap = build_snapshot()
        _broadcast_sync(
            {
                "type": "run_finished",
                "mode": mode,
                "exit_code": _state["exit_code"],
                "snapshot": snap,
                "generation": _state["generation"],
            }
        )


def build_snapshot() -> Dict[str, Any]:
    report = _load_json(REPORT_PATH)
    opc = _load_json(OPC_LATEST)
    hil = _load_json(SIM_HIL_REPORT)
    summary_md = ""
    if OPC_SUMMARY.is_file():
        try:
            summary_md = OPC_SUMMARY.read_text(encoding="utf-8")
        except OSError:
            summary_md = ""

    stages = (report.get("stages") or {}) if report else {}
    stage_cards = []
    for name in (
        "generate",
        "contracts",
        "dataset_lint",
        "agent_harness",
        "sim_hil",
        "live",
    ):
        st = stages.get(name) or {}
        if not st and name != "live":
            continue
        passed = st.get("passed")
        skipped = st.get("skipped")
        status = "skipped" if skipped else ("pass" if passed else ("fail" if st else "idle"))
        stage_cards.append(
            {
                "id": name,
                "status": status,
                "detail": {
                    k: st.get(k)
                    for k in (
                        "files",
                        "mean_score",
                        "scenario_count",
                        "reason",
                        "lint_ok",
                    )
                    if k in st
                },
            }
        )

    findings = opc.get("final_findings") or []
    history = opc.get("history") or []
    packs = []
    if OPC_DIR.is_dir():
        for p in sorted(OPC_DIR.glob("autopilot_*.json"), reverse=True)[:12]:
            packs.append({"name": p.name, "mtime": p.stat().st_mtime})

    catalog = build_catalog(report if report else {})

    return {
        "server_time": _now(),
        "running": _state["running"],
        "mode": _state["mode"],
        "started_at": _state["started_at"],
        "finished_at": _state["finished_at"],
        "exit_code": _state["exit_code"],
        "generation": _state["generation"],
        "report_passed": report.get("passed") if report else None,
        "report_path": str(REPORT_PATH) if REPORT_PATH.is_file() else None,
        "stages": stage_cards,
        "raw_stages": stages,
        "catalog": {
            "counts": catalog.get("counts"),
            "cases": catalog.get("cases"),
        },
        "opc": {
            "passed": opc.get("passed"),
            "attempts": opc.get("attempts"),
            "mode": opc.get("mode"),
            "finished_at": opc.get("finished_at"),
            "findings": findings,
            "history": history,
            "summary_md": summary_md,
            "packs": packs,
        },
        "sim_hil": {
            "passed": hil.get("passed"),
            "missions": hil.get("missions") or hil.get("results"),
        },
        "ops": build_ops(),
        "log_tail": _state["log_lines"][-200:],
        "endpoints": {
            "cockpit_dashboard": "http://127.0.0.1:8000",
            "this": "http://127.0.0.1:8100",
        },
    }


@app.get("/")
async def index():
    if HTML_PATH.is_file():
        return FileResponse(HTML_PATH)
    return HTMLResponse("<h1>eval_platform.html missing</h1>", status_code=500)


@app.get("/api/health")
async def health():
    return {"ok": True, "service": "robot-eval-platform", "time": _now()}


@app.get("/api/snapshot")
async def snapshot():
    return build_snapshot()


@app.get("/api/report")
async def report():
    data = _load_json(REPORT_PATH)
    if not data:
        return JSONResponse({"error": "no report"}, status_code=404)
    return data


@app.get("/api/opc/summary")
async def opc_summary():
    if not OPC_SUMMARY.is_file():
        return JSONResponse({"error": "no summary"}, status_code=404)
    return {"markdown": OPC_SUMMARY.read_text(encoding="utf-8")}


@app.get("/api/cases")
async def api_cases(kind: Optional[str] = None):
    """List test/eval cases (dataset / agent / sim_hil), merged with latest results."""
    catalog = build_catalog(_load_json(REPORT_PATH) or {})
    if kind:
        if kind not in catalog["cases"]:
            return JSONResponse({"error": f"unknown kind {kind}"}, status_code=400)
        return {"kind": kind, "counts": catalog["counts"].get(kind), "cases": catalog["cases"][kind]}
    return catalog


@app.get("/api/cases/{kind}/{case_id}")
async def api_case_detail(kind: str, case_id: str):
    """Case definition + execution process + effects for UI drill-down."""
    detail = get_case(kind, case_id, _load_json(REPORT_PATH) or {})
    if not detail:
        return JSONResponse({"error": "case not found"}, status_code=404)
    return detail


@app.get("/api/ops")
async def api_ops():
    return build_ops()


@app.get("/api/ops/nightly/summary")
async def api_nightly_summary():
    path = NIGHTLY_LATEST / "NIGHTLY_SUMMARY.md"
    if not path.is_file():
        return JSONResponse({"error": "no nightly summary"}, status_code=404)
    return {"markdown": path.read_text(encoding="utf-8"), "path": str(path)}


@app.post("/api/run")
async def start_run(payload: Dict[str, Any]):
    mode = str(payload.get("mode") or "offline")
    allowed = {
        "offline",
        "live",
        "opc",
        "opc-all",
        "sim-hil",
        "precommit",
        "nightly",
        "nightly-live",
        "ros-bridge-mock",
        "lab-gate",
        "software-ready",
        "faceid-pipeline",
        "rc-freeze",
        "lab-env",
        "live-smoke",
        "faceid-inventory",
        "protocol-sample",
        "effectiveness",
        "lab-path-dryrun",
        "ci-local",
        "full-auto",
    }
    if mode not in allowed:
        return JSONResponse({"error": f"mode must be one of {sorted(allowed)}"}, status_code=400)
    if not _run_lock.acquire(blocking=False):
        return JSONResponse({"error": "a run is already in progress", "running": True}, status_code=409)
    if _state["running"]:
        _run_lock.release()
        return JSONResponse({"error": "a run is already in progress"}, status_code=409)

    _state["running"] = True
    _state["mode"] = mode
    _state["started_at"] = _now()
    _state["finished_at"] = None
    _state["exit_code"] = None
    _state["log_lines"] = []
    _state["generation"] += 1
    _run_lock.release()

    thread = threading.Thread(target=_run_job, args=(mode,), daemon=True)
    thread.start()
    return {"status": "started", "mode": mode, "generation": _state["generation"]}


@app.websocket("/ws")
async def ws_endpoint(websocket: WebSocket):
    await websocket.accept()
    clients.add(websocket)
    await websocket.send_json({"type": "snapshot", "data": build_snapshot()})
    try:
        while True:
            raw = await websocket.receive_text()
            try:
                msg = json.loads(raw)
            except json.JSONDecodeError:
                continue
            if msg.get("type") == "ping":
                await websocket.send_json({"type": "pong", "ts": _now()})
            elif msg.get("type") == "refresh":
                await websocket.send_json({"type": "snapshot", "data": build_snapshot()})
    except WebSocketDisconnect:
        clients.discard(websocket)
    except Exception:
        clients.discard(websocket)


def main() -> None:
    logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(message)s")
    parser = argparse.ArgumentParser(description="MemStone Robot Eval Platform UI")
    parser.add_argument("--host", default="127.0.0.1")
    parser.add_argument("--port", type=int, default=8100)
    args = parser.parse_args()
    try:
        import websockets  # noqa: F401
    except ImportError:
        logger.error("pip install websockets uvicorn fastapi  (or benchmarks/requirements.txt)")
        sys.exit(1)
    logger.info("MemStone Eval Platform → http://%s:%d", args.host, args.port)
    uvicorn.run(app, host=args.host, port=args.port, log_level="info")


if __name__ == "__main__":
    main()
