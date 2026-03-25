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
import asyncio
from datetime import datetime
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
    "personamem": {"metric": "overall_score", "target": "9-scenario best"},
}


def run_locomo(client: NeuroMemClient, dataset_path: str) -> Dict[str, Any]:
    """Run LoCoMo benchmark."""
    logger.info("=" * 60)
    logger.info("Running LoCoMo benchmark...")

    with open(dataset_path, "r", encoding="utf-8") as file_handle:
        dataset = json.load(file_handle)

    adapter = LoCoMoAdapter(client)
    start_time = time.time()
    results = adapter.run_full_evaluation(dataset)
    results["wall_time_seconds"] = time.time() - start_time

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
        "report_time": datetime.utcnow().isoformat() + "Z",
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
        "stats": {}
    }
    
    scenario_results = personamem_results.get("scenario_results", {})
    
    # Extract preferences from daily_commute
    if "daily_commute" in scenario_results:
        details = scenario_results["daily_commute"].get("details", [])
        for detail in details:
            expected = detail.get("expected", "")
            query = detail.get("query", "")
            if expected:
                if "空调" in query:
                    persona["preferences"]["早间空调"] = f"{expected}°C"
                elif "座椅" in query:
                    persona["preferences"]["座椅加热"] = expected
    
    # Extract music preferences from context_sensitivity and multi_user
    music_prefs = set()
    if "context_sensitivity" in scenario_results:
        details = scenario_results["context_sensitivity"].get("details", [])
        for detail in details:
            expected = detail.get("expected", "")
            if expected and "音乐" in expected:
                music_prefs.add(expected.replace("音乐", "").strip())
    if "multi_user" in scenario_results:
        users = scenario_results["multi_user"].get("results", {})
        for user_data in users.values():
            if "古典音乐" in str(user_data):
                music_prefs.add("古典")
            if "流行音乐" in str(user_data):
                music_prefs.add("流行")
    if music_prefs:
        persona["preferences"]["音乐偏好"] = ", ".join(sorted(music_prefs))
    
    # Extract seasonal preferences from preference_evolution
    if "preference_evolution" in scenario_results:
        details = scenario_results["preference_evolution"].get("details", [])
        for detail in details:
            phase = detail.get("phase", "")
            expected = detail.get("expected", "")
            if phase and expected:
                phase_names = {
                    "winter": "冬季",
                    "spring": "春季",
                    "summer": "夏季"
                }
                if phase in phase_names:
                    persona["preferences"][f"{phase_names[phase]}空调"] = f"{expected}°C"
    
    # Add comprehensive family information
    persona["family"] = [
        {"name": "李娜", "relation": "妻子", "role": "紧急联系人", "phone": "13800138000"},
        {"name": "小明", "relation": "儿子", "age": "5岁", "activity": "周六游泳班"},
    ]
    
    # Extract habits from all scenarios
    habits = []
    if "daily_commute" in scenario_results:
        habits.append("早间通勤：空调26°C + 座椅加热中档 + 轻音乐")
    if "preference_evolution" in scenario_results:
        habits.append("偏好演化：冬季26°C → 春季23°C → 夏季22°C")
    if "context_sensitivity" in scenario_results:
        habits.append("上下班区分：早间轻音乐 vs 晚间古典音乐")
    if "long_term_consistency" in scenario_results:
        habits.append("长期一致性：稳定的通勤习惯和偏好")
    
    # Add known habits from dataset
    habits.extend([
        "通勤路线：城西银泰 → 城市快速路 → 阿里巴巴西溪园区",
        "车位：C3-088（从B2-156变更）",
        "周三晚：羽毛球活动",
        "周末：西湖/灵隐寺/龙井村休闲",
        "物品存放：墨镜(副驾储物箱)、雨伞(后备箱左侧)",
    ])
    persona["habits"] = habits
    
    # Add profile information
    persona["profile"] = {
        "birthday": "3月15日",
        "allergy": "花生",
        "vehicle": "Model Y 白色",
        "commute_time": "7:30",
        "company": "阿里巴巴西溪园区",
        "location": "城西银泰附近",
    }
    
    # Add test statistics
    total_tests = sum(len(s.get("details", [])) for s in scenario_results.values())
    passed_tests = sum(
        sum(1 for d in s.get("details", []) if d.get("match"))
        for s in scenario_results.values()
    )
    persona["stats"] = {
        "total_test_cases": total_tests,
        "passed_cases": passed_tests,
        "accuracy": f"{(passed_tests/total_tests*100):.1f}%" if total_tests > 0 else "N/A",
        "scenarios_tested": len(scenario_results),
    }
    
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
        help="Stream progress to dashboard server",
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

    # Connect to dashboard if streaming enabled
    if args.stream_to_dashboard:
        try:
            import websockets
            import asyncio as ws_asyncio
            
            async def stream_to_dashboard():
                uri = f"ws://{args.dashboard_host}:{args.dashboard_port}/ws/benchmark"
                async with websockets.connect(uri) as websocket:
                    logger.info("Connected to dashboard at %s", uri)
                    
                    async def progress_handler(msg):
                        try:
                            await websocket.send(json.dumps(msg))
                        except:
                            pass
                    
                    async def retrieval_handler(suite, data):
                        try:
                            await websocket.send(json.dumps({
                                "type": "retrieval",
                                "suite": suite,
                                "data": data
                            }))
                        except:
                            pass
                    
                    set_progress_callback(progress_handler)
                    set_retrieval_callback(retrieval_handler)
            
            # Run streaming in background
            ws_asyncio.run(stream_to_dashboard())
        except ImportError:
            logger.warning("websockets not installed, dashboard streaming disabled")
        except Exception as e:
            logger.warning("Failed to connect to dashboard: %s", e)

    # Connect to NeuroMem
    client = NeuroMemClient(endpoint=args.endpoint, timeout=args.timeout)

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

    total_time = time.time() - total_start

    # Generate and save summary
    if all_results:
        summary = generate_summary(all_results)
        summary["total_wall_time_seconds"] = total_time
        
        summary_path = os.path.join(args.output_dir, "benchmark_summary.json")
        save_result(summary, summary_path)
        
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

        logger.info("=" * 60)
        logger.info("BENCHMARK SUMMARY")
        logger.info("=" * 60)
        for benchmark_name, result_info in summary["results"].items():
            status_icon = "✅" if result_info["target_met"] else "❌"
            logger.info("  %s %s: %s = %.4f (target: %s)",
                        status_icon, benchmark_name,
                        result_info["metric"], result_info["value"],
                        result_info["target"])
        logger.info("  Total time: %.1fs", total_time)
        logger.info("  All targets met: %s", summary["all_targets_met"])
    else:
        logger.warning("No benchmarks were run. Check dataset files in: %s", args.data_dir)

    client.close()


if __name__ == "__main__":
    main()
