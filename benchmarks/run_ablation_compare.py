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


def start_server(env: Dict[str, str]) -> subprocess.Popen:
    run_env = os.environ.copy()
    run_env.update(env)
    run_env["NEUROMEM_ENV"] = "test"
    run_env.setdefault("HOME", str(Path.home()))
    proc = subprocess.Popen(
        [str(SERVER_BIN)],
        cwd=str(ROOT),
        env=run_env,
        stdout=subprocess.PIPE,
        stderr=subprocess.STDOUT,
    )
    if not wait_grpc("127.0.0.1:50051"):
        proc.terminate()
        raise RuntimeError("neuromem_server failed to start")
    return proc


def run_benchmarks(output_dir: Path, timeout_s: int = 600) -> Dict[str, Any]:
    output_dir.mkdir(parents=True, exist_ok=True)
    cmd = [
        python_exe(),
        str(BENCH_DIR / "run_benchmarks.py"),
        "--endpoint",
        "localhost:50051",
        "--suite",
        "all",
        "--data-dir",
        str(DATA_DIR),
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
    parser.add_argument("--skip-build", action="store_true")
    args = parser.parse_args()

    if not args.skip_build and SERVER_BIN.parent.is_dir():
        subprocess.run(
            ["cmake", "--build", str(ROOT / "build"), "--target", "neuromem_server", "-j8"],
            cwd=str(ROOT),
            check=True,
        )

    if not SERVER_BIN.is_file():
        print(f"Missing server binary: {SERVER_BIN}", file=sys.stderr)
        sys.exit(1)

    subprocess.run([python_exe(), str(GENERATE_DATA)], cwd=str(ROOT), check=True)

    comparison: Dict[str, Any] = {
        "generated_at": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "data_dir": str(DATA_DIR),
        "modes": {},
    }

    for mode in [m.strip() for m in args.modes.split(",") if m.strip()]:
        if mode not in MODES:
            print(f"Unknown mode: {mode}", file=sys.stderr)
            sys.exit(1)
        print(f"\n=== Running mode: {mode} ===", flush=True)
        clean_test_data()
        proc = start_server(MODES[mode])
        try:
            out = OUT_DIR / mode
            summary = run_benchmarks(out)
            comparison["modes"][mode] = {
                "env": MODES[mode],
                "summary": summary,
                "scores": extract_scores(summary),
            }
        finally:
            proc.terminate()
            proc.wait(timeout=10)

    # Delta table vs p0_off
    base = comparison["modes"].get("p0_off", {}).get("scores", {})
    deltas: Dict[str, Dict[str, float]] = {}
    for mode, payload in comparison["modes"].items():
        deltas[mode] = {}
        for suite, val in payload.get("scores", {}).items():
            if suite in base:
                deltas[mode][suite] = round(val - base[suite], 4)

    comparison["delta_vs_p0_off"] = deltas

    OUT_DIR.mkdir(parents=True, exist_ok=True)
    out_path = OUT_DIR / "ablation_comparison.json"
    out_path.write_text(json.dumps(comparison, ensure_ascii=False, indent=2), encoding="utf-8")
    print(f"\nWrote {out_path}")
    print(json.dumps(comparison["delta_vs_p0_off"], ensure_ascii=False, indent=2))


if __name__ == "__main__":
    main()
