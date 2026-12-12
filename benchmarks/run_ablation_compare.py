#!/usr/bin/env python3
"""
Run benchmark ablation matrix and write comparison JSON.

Modes:
  p0_off   — entity graph disabled (pre-P0 retrieval path)
  p0_on    — entity graph enabled, linear fusion
  p1_rrf   — graph + RRF fusion (default after P1)
"""

from __future__ import annotations

import argparse
import json
import os
import subprocess
import sys
import time
import urllib.error
import urllib.request
from pathlib import Path
from typing import Any, Dict

ROOT = Path(__file__).resolve().parent.parent
BENCH_DIR = ROOT / "benchmarks"
DATA_DIR = ROOT / "data" / "benchmarks"
OUT_DIR = BENCH_DIR / "benchmark_results" / "ablation"
SERVER_BIN = ROOT / "build" / "neuromem_server"
SERVER_CONFIG = ROOT / "config" / "neuromem.conf"
GENERATE_DATA = BENCH_DIR / "generate_baseline_datasets.py"
VENV_PYTHON = BENCH_DIR / ".venv" / "bin" / "python"
TEST_DATA_DIR = ROOT / "test" / "data"

MODES = {
    "p0_off": {"NEUROMEM_ENTITY_GRAPH": "0", "NEUROMEM_CAR_USE_RRF": "0"},
    "p0_on": {"NEUROMEM_ENTITY_GRAPH": "1", "NEUROMEM_CAR_USE_RRF": "0"},
    "p1_rrf": {"NEUROMEM_ENTITY_GRAPH": "1", "NEUROMEM_CAR_USE_RRF": "1"},
}


def wait_grpc(endpoint: str, timeout_s: float = 30.0) -> bool:
    host, port = endpoint.split(":")
    import socket

    deadline = time.time() + timeout_s
    while time.time() < deadline:
        try:
            with socket.create_connection((host, int(port)), timeout=1.0):
                return True
        except OSError:
            time.sleep(0.3)
    return False


def python_exe() -> str:
    if VENV_PYTHON.is_file():
        return str(VENV_PYTHON)
    return sys.executable


def clean_test_data() -> None:
    import shutil

    if TEST_DATA_DIR.is_dir():
        shutil.rmtree(TEST_DATA_DIR)
    TEST_DATA_DIR.mkdir(parents=True, exist_ok=True)


def free_port(port: int = 50051) -> None:
    """Best-effort kill of listeners on the gRPC port (macOS/Linux)."""
    try:
        out = subprocess.check_output(
            ["lsof", "-nP", f"-iTCP:{port}", "-sTCP:LISTEN", "-t"],
            text=True,
            stderr=subprocess.DEVNULL,
        )
    except (subprocess.CalledProcessError, FileNotFoundError):
        return
    pids = {p.strip() for p in out.splitlines() if p.strip()}
    for pid in pids:
        try:
            os.kill(int(pid), 15)
        except (OSError, ValueError):
            pass
    time.sleep(1.0)
    for pid in pids:
        try:
            os.kill(int(pid), 0)  # still alive?
            os.kill(int(pid), 9)
        except (OSError, ValueError):
            pass
    time.sleep(0.5)


def start_server(env: Dict[str, str], log_path: Path) -> subprocess.Popen:
    free_port(50051)
    run_env = os.environ.copy()
    run_env.update(env)
    run_env["NEUROMEM_ENV"] = "test"
    run_env.setdefault("HOME", str(Path.home()))
    cmd = [str(SERVER_BIN)]
    if SERVER_CONFIG.is_file():
        cmd.extend(["--config", str(SERVER_CONFIG)])
    # Never use PIPE here: server logs fill the OS buffer and deadlock RPCs.
    log_path.parent.mkdir(parents=True, exist_ok=True)
    log_fh = open(log_path, "w", encoding="utf-8")
    proc = subprocess.Popen(
        cmd,
        cwd=str(ROOT),
        env=run_env,
        stdout=log_fh,
        stderr=subprocess.STDOUT,
    )
    proc._ablation_log_fh = log_fh  # type: ignore[attr-defined]
    if not wait_grpc("127.0.0.1:50051"):
        proc.terminate()
        log_fh.close()
        raise RuntimeError(f"neuromem_server failed to start (see {log_path})")
    return proc


def run_benchmarks(
    output_dir: Path, data_dir: Path, timeout_s: int = 600
) -> Dict[str, Any]:
    output_dir.mkdir(parents=True, exist_ok=True)
    cmd = [
        python_exe(),
        str(BENCH_DIR / "run_benchmarks.py"),
        "--endpoint",
        "localhost:50051",
        "--suite",
        "all",
        "--data-dir",
        str(data_dir),
        "--output-dir",
        str(output_dir),
        "--disable-fallback",
    ]
    subprocess.run(cmd, cwd=str(BENCH_DIR), check=True, timeout=timeout_s)
    summary_path = output_dir / "benchmark_summary.json"
    if not summary_path.is_file():
        raise FileNotFoundError(summary_path)
    return json.loads(summary_path.read_text(encoding="utf-8"))


def extract_scores(summary: Dict[str, Any]) -> Dict[str, float]:
    scores: Dict[str, float] = {}
    for suite, info in summary.get("results", {}).items():
        scores[suite] = float(info.get("value", 0.0))
    scores["all_targets_met"] = 1.0 if summary.get("all_targets_met") else 0.0
    return scores


def main() -> None:
    parser = argparse.ArgumentParser(description="Ablation benchmark comparison")
    parser.add_argument("--modes", default="p0_off,p0_on,p1_rrf", help="Comma-separated modes")
    parser.add_argument(
        "--data-dir",
        type=Path,
        default=DATA_DIR,
        help="Benchmark JSON directory (default: data/benchmarks; use .../scaled for L1)",
    )
    parser.add_argument(
        "--out-dir",
        type=Path,
        default=OUT_DIR,
        help="Ablation output directory",
    )
    parser.add_argument("--skip-build", action="store_true")
    parser.add_argument(
        "--skip-generate",
        action="store_true",
        help="Skip regenerate of L0 baseline datasets (required for --data-dir scaled)",
    )
    args = parser.parse_args()
    data_dir: Path = args.data_dir.resolve()
    out_dir: Path = args.out_dir.resolve()
    if not data_dir.is_dir():
        print(f"Missing data dir: {data_dir}", file=sys.stderr)
        sys.exit(1)

    if not args.skip_build and SERVER_BIN.parent.is_dir():
        subprocess.run(
            ["cmake", "--build", str(ROOT / "build"), "--target", "neuromem_server", "-j8"],
            cwd=str(ROOT),
            check=True,
        )

    if not SERVER_BIN.is_file():
        print(f"Missing server binary: {SERVER_BIN}", file=sys.stderr)
        sys.exit(1)

    if not args.skip_generate:
        subprocess.run([python_exe(), str(GENERATE_DATA)], cwd=str(ROOT), check=True)

    comparison: Dict[str, Any] = {
        "generated_at": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "data_dir": str(data_dir),
        "modes": {},
    }

    for mode in [m.strip() for m in args.modes.split(",") if m.strip()]:
        if mode not in MODES:
            print(f"Unknown mode: {mode}", file=sys.stderr)
            sys.exit(1)
        print(f"\n=== Running mode: {mode} ===", flush=True)
        clean_test_data()
        log_path = out_dir / f"server_{mode}.log"
        proc = start_server(MODES[mode], log_path)
        try:
            out = out_dir / mode
            summary = run_benchmarks(out, data_dir)
            comparison["modes"][mode] = {
                "env": MODES[mode],
                "summary": summary,
                "scores": extract_scores(summary),
            }
        finally:
            proc.terminate()
            try:
                proc.wait(timeout=10)
            except subprocess.TimeoutExpired:
                proc.kill()
                proc.wait(timeout=5)
            log_fh = getattr(proc, "_ablation_log_fh", None)
            if log_fh is not None:
                log_fh.close()

    # Delta table vs p0_off (or first mode if baseline absent)
    base_mode = "p0_off" if "p0_off" in comparison["modes"] else next(iter(comparison["modes"]), "")
    base = comparison["modes"].get(base_mode, {}).get("scores", {})
    deltas: Dict[str, Dict[str, float]] = {}
    for mode, payload in comparison["modes"].items():
        deltas[mode] = {}
        for suite, val in payload.get("scores", {}).items():
            if suite in base:
                deltas[mode][suite] = round(val - base[suite], 4)

    comparison["delta_base_mode"] = base_mode
    comparison["delta_vs_p0_off"] = deltas

    out_dir.mkdir(parents=True, exist_ok=True)
    out_path = out_dir / "ablation_comparison.json"
    out_path.write_text(json.dumps(comparison, ensure_ascii=False, indent=2), encoding="utf-8")
    print(f"\nWrote {out_path}")
    print(json.dumps(comparison["delta_vs_p0_off"], ensure_ascii=False, indent=2))


if __name__ == "__main__":
    main()
