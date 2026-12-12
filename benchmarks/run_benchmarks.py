"""
NeuroMem-AI Ultimate Benchmark Runner

Unified entry point for running all 4 benchmark adapters:
- LoCoMo: Long-context memory evaluation
- LongMemEval: Knowledge update & temporal reasoning
- HaluMem: Hallucination suppression
- PersonaMem v2: Deep personalization

Usage:
    python run_benchmarks.py --endpoint localhost:50051 --suite all --data-dir ./data --output-dir ./results
    python run_benchmarks.py --suite locomo --dataset ./data/locomo.json
    python run_benchmarks.py --suite halumem,personamem --data-dir ./data
"""

import argparse
import json
import logging
import os
import sys
import time
import urllib.error
import urllib.request
from datetime import datetime, timezone
from typing import Dict, Any, List, Optional, Callable

from neuromem_client import NeuroMemClient
from locomo_adapter import LoCoMoAdapter
from longmemeval_adapter import LongMemEvalAdapter
from halumem_adapter import HaluMemAdapter
from personamem_adapter import PersonaMemAdapter

# Global callback for progress streaming
_progress_callback: Optional[Callable[[Dict[str, Any]], None]] = None
_retrieval_callback: Optional[Callable[[str, Dict[str, Any]], None]] = None

def set_progress_callback(callback: Optional[Callable[[Dict[str, Any]], None]]):
    global _progress_callback
    _progress_callback = callback

def set_retrieval_callback(callback: Optional[Callable[[str, Dict[str, Any]], None]]):
    global _retrieval_callback
    _retrieval_callback = callback

logger = logging.getLogger("neuromem.benchmark.runner")

BENCHMARK_SUITES = ["locomo", "longmemeval", "halumem", "personamem"]

# Target metrics from architecture design document
TARGETS = {
    "locomo": {"metric": "overall_score", "target": "Top-3 ranking"},
    "longmemeval": {"metric": "overall_accuracy", "target": 0.83},
    "halumem": {"metric": "recall", "target": 0.9004},
    # 强目标（stretch goal）：用于拉齐更高水平的个性化能力门槛
    "personamem": {"metric": "overall_score", "target": 0.85},
}


def _post_dashboard(base_url: str, path: str, payload: Dict[str, Any], timeout: float = 3.0) -> bool:
    """POST JSON to dashboard HTTP API (stdlib only; no websockets required)."""
    url = base_url.rstrip("/") + path
    body = json.dumps(payload, default=str).encode("utf-8")
    req = urllib.request.Request(
        url,
        data=body,
        method="POST",
        headers={"Content-Type": "application/json"},
    )
    try:
        with urllib.request.urlopen(req, timeout=timeout) as resp:
            resp.read()
        return True
    except (urllib.error.URLError, TimeoutError, OSError) as e:
        logger.warning("Dashboard POST %s failed: %s", path, e)
        return False


def _dashboard_progress_handler(base_url: str):
    """Map internal progress dicts to dashboard REST endpoints."""

    def _handler(msg: Dict[str, Any]) -> None:
        if not msg:
            return
        t = msg.get("type")
        if t == "progress":
            suite = msg.get("suite")
            progress = msg.get("progress")
            if suite is None or progress is None:
                return
            out: Dict[str, Any] = {"suite": suite, "progress": progress}
            if msg.get("message") is not None:
                out["message"] = msg["message"]
            _post_dashboard(base_url, "/api/progress", out)
        elif t == "persona":
            data = msg.get("data")
            if isinstance(data, dict):
                _post_dashboard(base_url, "/api/persona", data)

    return _handler


def _dashboard_retrieval_handler(base_url: str):

    def _handler(suite: str, data: Dict[str, Any]) -> None:
        _post_dashboard(base_url, "/api/retrieval", {"suite": suite, "data": data})

    return _handler


def _parse_graph_audit_events(lifecycle_log_path: str) -> List[Dict[str, Any]]:
    """Extract P3 graph contradiction events from audit lifecycle log."""
    events: List[Dict[str, Any]] = []
    if not os.path.isfile(lifecycle_log_path):
        return events

    try:
        with open(lifecycle_log_path, "r", encoding="utf-8", errors="replace") as fh:
            for line in fh:
                if "GRAPH_CONTRADICTION" not in line and "GRAPH_CONSOLIDATION" not in line:
                    continue
                event_type = "GRAPH_CONTRADICTION" if "GRAPH_CONTRADICTION" in line else "GRAPH_CONSOLIDATION"
                details = line.strip()
                kind = event_type.lower()
                if "kind=" in details:
                    kind = details.split("kind=", 1)[1].split()[0]
                resolution = ""
                if "resolution=" in details:
                    resolution = details.split("resolution=", 1)[1].strip()
                events.append({
                    "event": event_type,
                    "kind": kind,
                    "details": details,
                    "resolution": resolution,
                })
    except OSError as exc:
        logger.warning("Failed to read lifecycle log %s: %s", lifecycle_log_path, exc)

    return events[-50:]


def _stream_graph_audit_to_dashboard(base_url: str, audit_candidates: List[str]) -> None:
    for path in audit_candidates:
        events = _parse_graph_audit_events(path)
        if events:
            _post_dashboard(base_url, "/api/graph_audit", {"events": events})
            logger.info("Streamed %d graph audit events from %s", len(events), path)
            return


def run_locomo(client: NeuroMemClient, dataset_path: str) -> Dict[str, Any]:
    """Run LoCoMo benchmark."""
    logger.info("=" * 60)
    logger.info("Running LoCoMo benchmark...")

    if _progress_callback:
        _progress_callback({"type": "progress", "suite": "locomo", "progress": 0, "message": "Loading dataset..."})

    with open(dataset_path, "r", encoding="utf-8") as file_handle:
        dataset = json.load(file_handle)

    if _progress_callback:
        _progress_callback({"type": "progress", "suite": "locomo", "progress": 20, "message": "Running evaluation..."})

    adapter = LoCoMoAdapter(client)
    start_time = time.time()
    results = adapter.run_full_evaluation(dataset)
    results["wall_time_seconds"] = time.time() - start_time

    if _progress_callback:
        _progress_callback({"type": "progress", "suite": "locomo", "progress": 100, "message": "Complete"})

    logger.info("LoCoMo completed in %.1fs. Overall score: %.4f",
                results["wall_time_seconds"], results["overall_score"])
    return results


def run_longmemeval(client: NeuroMemClient, dataset_path: str) -> Dict[str, Any]:
    """Run LongMemEval benchmark."""
    logger.info("=" * 60)
    logger.info("Running LongMemEval benchmark...")

    if _progress_callback:
        _progress_callback({"type": "progress", "suite": "longmemeval", "progress": 0, "message": "Loading dataset..."})

    with open(dataset_path, "r", encoding="utf-8") as file_handle:
        dataset = json.load(file_handle)

    if _progress_callback:
        _progress_callback({"type": "progress", "suite": "longmemeval", "progress": 10, "message": "Ingesting data..."})

    adapter = LongMemEvalAdapter(client)
    start_time = time.time()
    results = adapter.run_full_evaluation(dataset)
    results["wall_time_seconds"] = time.time() - start_time

    # Stream retrieval details
    for dim_name, dim_results in results.get("dimensions", {}).items():
        for detail in dim_results.get("details", []):
            if _retrieval_callback and "question" in detail and "retrieved" in detail:
                _retrieval_callback("longmemeval", {
                    "dimension": dim_name,
                    "question": detail.get("question", ""),
                    "expected": detail.get("expected", ""),
                    "retrieved": detail.get("retrieved", "")[:100],
                    "match": detail.get("match", False),
                })

    if _progress_callback:
        _progress_callback({"type": "progress", "suite": "longmemeval", "progress": 100, "message": "Complete"})

    logger.info("LongMemEval completed in %.1fs. Accuracy: %.4f (target: 0.83, met: %s)",
                results["wall_time_seconds"], results["overall_accuracy"], results["target_met"])
    return results


def run_halumem(client: NeuroMemClient, dataset_path: str) -> Dict[str, Any]:
    """Run HaluMem benchmark."""
    logger.info("=" * 60)
    logger.info("Running HaluMem benchmark...")

    if _progress_callback:
        _progress_callback({"type": "progress", "suite": "halumem", "progress": 0, "message": "Loading dataset..."})

    with open(dataset_path, "r", encoding="utf-8") as file_handle:
        dataset = json.load(file_handle)

    if _progress_callback:
        _progress_callback({"type": "progress", "suite": "halumem", "progress": 10, "message": "Injecting facts..."})

    adapter = HaluMemAdapter(client)
    start_time = time.time()
    results = adapter.run_full_evaluation(dataset)
    results["wall_time_seconds"] = time.time() - start_time

    # Stream retrieval details
    for detail in results.get("hallucination_queries", {}).get("details", []):
        if _retrieval_callback and "query" in detail:
            _retrieval_callback("halumem", {
                "type": "hallucination",
                "query": detail.get("query", ""),
                "expected": "should reject",
                "retrieved": detail.get("retrieved", "")[:100],
                "match": detail.get("correct", False),
            })

    if _progress_callback:
        _progress_callback({"type": "progress", "suite": "halumem", "progress": 100, "message": "Complete"})

    logger.info("HaluMem completed in %.1fs. Recall: %.4f (target: 0.9004, met: %s)",
                results["wall_time_seconds"], results["recall"],
                results["targets"]["recall_met"])
    return results


def run_personamem(client: NeuroMemClient, dataset_path: str) -> Dict[str, Any]:
    """Run PersonaMem v2 benchmark."""
    logger.info("=" * 60)
    logger.info("Running PersonaMem v2 benchmark...")

    if _progress_callback:
        _progress_callback({"type": "progress", "suite": "personamem", "progress": 0, "message": "Loading dataset..."})

    with open(dataset_path, "r", encoding="utf-8") as file_handle:
        dataset = json.load(file_handle)

    if _progress_callback:
        _progress_callback({"type": "progress", "suite": "personamem", "progress": 10, "message": "Running scenarios..."})

    adapter = PersonaMemAdapter(client)
    start_time = time.time()
    results = adapter.run_full_evaluation(dataset)
    results["wall_time_seconds"] = time.time() - start_time

    # Extract persona profile from results
    persona_data = extract_persona_profile(results)
    if _progress_callback:
        _progress_callback({"type": "persona", "suite": "personamem", "data": persona_data})

    if _progress_callback:
        _progress_callback({"type": "progress", "suite": "personamem", "progress": 100, "message": "Complete"})

    logger.info("PersonaMem v2 completed in %.1fs. Overall score: %.4f",
                results["wall_time_seconds"], results["overall_score"])
    return results


def generate_summary(all_results: Dict[str, Any]) -> Dict[str, Any]:
    """Generate a comprehensive summary report."""
    summary = {
        "report_time": datetime.now(timezone.utc).isoformat().replace("+00:00", "Z"),
        "benchmarks_run": list(all_results.keys()),
        "results": {},
        "targets": {},
        "all_targets_met": True,
    }

    for benchmark_name, result in all_results.items():
        target_info = TARGETS.get(benchmark_name, {})
        metric_key = target_info.get("metric", "overall_score")
        target_value = target_info.get("target", "N/A")

        actual_value = result.get(metric_key, 0.0)

        target_met = True
        if isinstance(target_value, (int, float)):
            target_met = actual_value >= target_value

        summary["results"][benchmark_name] = {
            "metric": metric_key,
            "value": actual_value,
            "target": target_value,
            "target_met": target_met,
            "wall_time_seconds": result.get("wall_time_seconds", 0.0),
        }

        if not target_met:
            summary["all_targets_met"] = False

    return summary


def save_result(data: Dict[str, Any], output_path: str):
    """Save result to JSON file."""
    os.makedirs(os.path.dirname(output_path), exist_ok=True)
    with open(output_path, "w", encoding="utf-8") as output_file:
        json.dump(data, output_file, indent=2, ensure_ascii=False, default=str)
    logger.info("Saved: %s", output_path)


def extract_persona_profile(personamem_results: Dict[str, Any]) -> Dict[str, Any]:
    """Extract user persona profile from PersonaMem benchmark results."""
    persona = {
        "name": "张伟",
        "user_id": "persona_user",
        "preferences": {},
        "family": [],
        "habits": [],
        "profile": {},
        "stats": {},
        # Expose detailed expected/actual for dashboard rendering.
        "daily_commute_details": [],
        "preference_evolution_details": [],
        "privacy_boundary_details": [],
    }

    scenario_results = personamem_results.get("scenario_results", {})
    overall_score = float(personamem_results.get("overall_score", 0.0))

    # Scenario score mapping must match run_full_evaluation() scoring keys.
    scenario_scores: Dict[str, Any] = {
        "daily_commute": scenario_results.get("daily_commute", {}).get("consistency_rate"),
        "preference_evolution": scenario_results.get("preference_evolution", {}).get("evolution_accuracy"),
        "multi_user_isolation": scenario_results.get("multi_user_isolation", {}).get("isolation_rate"),
        "context_sensitivity": scenario_results.get("context_sensitivity", {}).get("sensitivity_rate"),
        "long_term_consistency": scenario_results.get("long_term_consistency", {}).get("consistency_rate"),
        "anomaly_recovery": scenario_results.get("anomaly_recovery", {}).get("recovery_rate"),
        "conflict_resolution": scenario_results.get("conflict_resolution", {}).get("accuracy"),
        "cold_start": scenario_results.get("cold_start", {}).get("serviceable_rate"),
        "privacy_boundary": scenario_results.get("privacy_boundary", {}).get("compliance_rate"),
    }

    persona["stats"] = {
        "overall_score": overall_score,
        # Align image accuracy with overall_score (0~1).
        "accuracy": f"{overall_score * 100:.1f}%",
        "scenario_scores": {k: v for k, v in scenario_scores.items() if isinstance(v, (int, float))},
        "scenarios_tested": len([v for v in scenario_scores.values() if isinstance(v, (int, float))]),
    }

    # Detailed blocks (expected/actual or equivalent).
    persona["daily_commute_details"] = scenario_results.get("daily_commute", {}).get("details", [])
    persona["preference_evolution_details"] = scenario_results.get("preference_evolution", {}).get("details", [])
    persona["privacy_boundary_details"] = scenario_results.get("privacy_boundary", {}).get("details", [])

    # Extract preferences from daily_commute (prefer actual; fallback to expected).
    daily_details = persona["daily_commute_details"]
    for detail in daily_details:
        expected = detail.get("expected", "")
        query = detail.get("query", "")
        actual = detail.get("actual", "")

        if expected and "空调" in query:
            v = actual if actual not in ("", None, "0") else expected
            persona["preferences"]["早间空调"] = f"{v}°C"
        elif expected and "座椅" in query:
            v = actual if actual not in ("", None, "0") else expected
            persona["preferences"]["座椅加热"] = v

    # Extract seasonal preferences from preference_evolution (prefer actual; include expected on mismatch).
    phase_names = {"winter": "冬季", "spring": "春季", "summer": "夏季"}
    for d in persona["preference_evolution_details"]:
        phase = d.get("phase", "")
        expected = d.get("expected", "")
        actual = d.get("actual", "")
        if phase in phase_names and expected:
            v = actual if actual not in ("", None, "0") else expected
            if actual and str(actual) != str(expected):
                persona["preferences"][f"{phase_names[phase]}空调"] = f"{v}°C（期望{expected}°C）"
            else:
                persona["preferences"][f"{phase_names[phase]}空调"] = f"{v}°C"

    # Extract music preferences from context_sensitivity + multi_user_isolation.
    music_prefs: set[str] = set()
    context_details = scenario_results.get("context_sensitivity", {}).get("details", [])
    for detail in context_details:
        expected = detail.get("expected", "")
        if not expected:
            continue
        s = str(expected).strip()
        if not s:
            continue
        # e.g. "轻音乐" -> "轻", while "古典" should remain "古典".
        if "音乐" in s:
            s = s.replace("音乐", "").strip()
        music_prefs.add(s)

    mu = scenario_results.get("multi_user_isolation") or scenario_results.get("multi_user", {})
    users = mu.get("users", {}) if isinstance(mu, dict) else {}
    if isinstance(users, dict):
        for u in users.values():
            exp = ""
            if isinstance(u, dict):
                exp = u.get("expected", "") or ""
            if exp:
                music_prefs.add(str(exp).strip())

    if music_prefs:
        persona["preferences"]["音乐偏好"] = ", ".join(sorted(music_prefs))

    # Build habits based on extracted scenario results (avoid hard-coded temperature numbers).
    context_details = scenario_results.get("context_sensitivity", {}).get("details", [])
    morning_ctx = next((x for x in context_details if "morning" in str(x.get("context", ""))), None)
    morning_music = (morning_ctx.get("expected") if isinstance(morning_ctx, dict) else "") or ""

    habits: List[str] = []
    if "早间空调" in persona["preferences"]:
        music_suffix = f" + {morning_music}" if morning_music else ""
        habits.append(f"早间通勤：空调{persona['preferences']['早间空调']}{music_suffix}")
    if persona["preference_evolution_details"]:
        # Keep the order as in dataset: winter -> spring -> summer (if present).
        by_phase = {d.get("phase", ""): d for d in persona["preference_evolution_details"]}
        evo_chain = []
        for ph in ["winter", "spring", "summer"]:
            if ph in by_phase:
                ev = by_phase[ph]
                actual = ev.get("actual", ev.get("expected", ""))
                if actual not in ("", None, "0"):
                    evo_chain.append(f"{phase_names.get(ph, ph)}{actual}°C")
        if evo_chain:
            habits.append("偏好演化：" + " → ".join(evo_chain))
    if context_details:
        # Use expected as summary since it's stable in dataset.
        morning = next((x for x in context_details if "morning" in str(x.get("context", ""))), None)
        evening = next((x for x in context_details if "evening" in str(x.get("context", ""))), None)
        if morning or evening:
            habits.append(
                "上下班区分："
                + (f"早间{morning.get('expected','')}" if morning else "早间-")
                + " vs "
                + (f"晚间{evening.get('expected','')}" if evening else "晚间-")
            )
    if scenario_results.get("long_term_consistency", {}).get("details"):
        ltc = scenario_results["long_term_consistency"]["details"][0]
        habits.append(f"长期一致性：通勤路线{ltc.get('expected','')}")

    # Data-driven mode: do not add any extra hard-coded profile/family/habits.
    persona["habits"] = habits
    # Keep persona["profile"] and persona["family"] as-is (empty) if not present in benchmark outputs.

    return persona

def main():
    parser = argparse.ArgumentParser(
        description="NeuroMem-AI Ultimate Benchmark Runner",
        formatter_class=argparse.RawDescriptionHelpFormatter,
    )
    parser.add_argument(
        "--endpoint", default="localhost:50051",
        help="NeuroMem gRPC endpoint (default: localhost:50051)",
    )
    parser.add_argument(
        "--suite", default="all",
        help="Comma-separated list of benchmarks to run (locomo,longmemeval,halumem,personamem) or 'all'",
    )
    parser.add_argument(
        "--data-dir", default="../data/benchmarks",
        help="Directory containing benchmark dataset JSON files (default: ../data/benchmarks)",
    )
    parser.add_argument(
        "--output-dir", default="./benchmark_results",
        help="Directory for output result JSON files",
    )
    parser.add_argument(
        "--timeout", type=float, default=5.0,
        help="gRPC call timeout in seconds (default: 5.0)",
    )
    parser.add_argument(
        "--dashboard-host", default="127.0.0.1",
        help="Dashboard server host (default: 127.0.0.1)",
    )
    parser.add_argument(
        "--dashboard-port", type=int, default=8000,
        help="Dashboard server port (default: 8000)",
    )
    parser.add_argument(
        "--stream-to-dashboard", action="store_true",
        help="向看板推送进度（HTTP POST，需先启动 dashboard_server；无需 websockets）",
    )
    parser.add_argument(
        "--disable-fallback", action="store_true",
        help="禁止使用客户端内存回退；gRPC 不可用时直接报错（需真实 neuromem_server）",
    )
    args = parser.parse_args()

    logging.basicConfig(
        level=logging.INFO,
        format="%(asctime)s [%(name)s] %(levelname)s: %(message)s",
    )

    # Determine which suites to run
    if args.suite == "all":
        suites_to_run = BENCHMARK_SUITES
    else:
        suites_to_run = [s.strip() for s in args.suite.split(",")]
        invalid = [s for s in suites_to_run if s not in BENCHMARK_SUITES]
        if invalid:
            logger.error("Unknown benchmark suites: %s. Valid: %s", invalid, BENCHMARK_SUITES)
            sys.exit(1)

    # Push progress/results to dashboard via HTTP (no websockets dependency).
    dashboard_base: Optional[str] = None
    if args.stream_to_dashboard:
        candidate = f"http://{args.dashboard_host}:{args.dashboard_port}"
        if _post_dashboard(candidate, "/api/reset", {}):
            dashboard_base = candidate
            logger.info("Dashboard streaming enabled → %s (HTTP)", dashboard_base)
            set_progress_callback(_dashboard_progress_handler(dashboard_base))
            set_retrieval_callback(_dashboard_retrieval_handler(dashboard_base))
        else:
            logger.warning(
                "无法连接看板 %s。请先启动: python dashboard_server.py（或 uvicorn），再运行本命令。",
                candidate,
            )

    # Connect to NeuroMem
    client = NeuroMemClient(
        endpoint=args.endpoint,
        timeout=args.timeout,
        allow_fallback=not args.disable_fallback,
    )

    # Check system health before running benchmarks
    status = client.get_system_status()
    logger.info("System status: healthy=%s, RAM=%dMB/%dMB, EMUs=%d",
                status.healthy,
                status.ram_usage_bytes // (1024 * 1024),
                status.ram_limit_bytes // (1024 * 1024),
                status.total_emu_count)

    # Dataset file naming convention
    dataset_files = {
        "locomo": os.path.join(args.data_dir, "locomo_dataset.json"),
        "longmemeval": os.path.join(args.data_dir, "longmemeval_dataset.json"),
        "halumem": os.path.join(args.data_dir, "halumem_dataset.json"),
        "personamem": os.path.join(args.data_dir, "personamem_dataset.json"),
    }

    # Run benchmarks
    runners = {
        "locomo": run_locomo,
        "longmemeval": run_longmemeval,
        "halumem": run_halumem,
        "personamem": run_personamem,
    }

    all_results = {}
    total_start = time.time()

    for suite_name in suites_to_run:
        dataset_path = dataset_files[suite_name]
        if not os.path.exists(dataset_path):
            logger.warning("Dataset not found for %s: %s — skipping", suite_name, dataset_path)
            continue

        runner = runners[suite_name]
        result = runner(client, dataset_path)
        all_results[suite_name] = result

        # Save individual result
        output_path = os.path.join(args.output_dir, f"{suite_name}_result.json")
        save_result(result, output_path)

        if dashboard_base:
            _post_dashboard(dashboard_base, "/api/result", {"suite": suite_name, "data": result})

    total_time = time.time() - total_start

    # Generate and save summary
    if all_results:
        summary = generate_summary(all_results)
        summary["total_wall_time_seconds"] = total_time
        # Architecture SoT required fields for archived reports
        commit = ""
        try:
            import subprocess
            commit = subprocess.check_output(
                ["git", "rev-parse", "--short", "HEAD"],
                cwd=os.path.dirname(os.path.abspath(__file__)),
                stderr=subprocess.DEVNULL,
                text=True,
            ).strip()
        except (OSError, subprocess.CalledProcessError):
            commit = "unknown"
        summary["git_commit"] = commit
        summary["data_dir"] = os.path.abspath(args.data_dir)
        summary["disable_fallback"] = bool(args.disable_fallback)
        summary["architecture_phase"] = "P0-P3"

        summary_path = os.path.join(args.output_dir, "benchmark_summary.json")
        save_result(summary, summary_path)

        if dashboard_base:
            _post_dashboard(dashboard_base, "/api/summary", summary)
            audit_candidates = [
                os.path.join(os.path.dirname(args.data_dir.rstrip("/")), "audit", "lifecycle.log"),
                os.path.join(args.data_dir, "..", "test", "data", "audit", "lifecycle.log"),
                os.path.join("test", "data", "audit", "lifecycle.log"),
            ]
            _stream_graph_audit_to_dashboard(dashboard_base, audit_candidates)
        
        logger.info("=" * 60)
        logger.info("BENCHMARK SUMMARY")
        logger.info("=" * 60)
        for benchmark_name, result_info in summary["results"].items():
            target_info = TARGETS.get(benchmark_name, {})
            target_value = target_info.get("target", "N/A")
            actual_value = result_info["value"]
            target_met = result_info["target_met"]
            
            status_icon = "✅" if target_met else "❌"
            logger.info("  %s %s: %s = %.4f (target: %s)",
                       status_icon, benchmark_name,
                       result_info["metric"], actual_value, target_value)
        
        logger.info("  Total time: %.1fs", total_time)
        logger.info("  All targets met: %s", summary["all_targets_met"])
        save_result(summary, os.path.join(args.output_dir, "benchmark_summary.json"))
    else:
        logger.warning("No benchmarks were run. Check dataset files in: %s", args.data_dir)

    client.close()


if __name__ == "__main__":
    main()
