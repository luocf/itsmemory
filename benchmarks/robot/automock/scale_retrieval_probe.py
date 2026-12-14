#!/usr/bin/env python3
"""Sample thousand-scale fixtures and score retrieval hit@1 (Round45 / G2).

Runs a stratified subset so offline gates stay minutes-not-hours.
Writes SCALE_RETRIEVAL.json + .md under benchmark_results/robot/.
"""

from __future__ import annotations

import argparse
import json
import sys
import time
from pathlib import Path
from typing import Any, Dict, List

ROOT = Path(__file__).resolve().parents[3]
ROBOT = Path(__file__).resolve().parents[1]
AUTO = Path(__file__).resolve().parent
sys.path.insert(0, str(ROBOT))
sys.path.insert(0, str(ROBOT.parent))
sys.path.insert(0, str(AUTO))

DATA_DIR = ROOT / "data" / "benchmarks" / "robot"
OUT_DIR = ROOT / "benchmarks" / "benchmark_results" / "robot"

SCALE_FILES = (
    "large_scale_home_memory.json",
    "opensource_locomo_adapt.json",
    "opensource_alfred_adapt.json",
    "opensource_personamem_adapt.json",
    "opensource_teach_adapt.json",
)


def _subsample_suite(
    data: Dict[str, Any],
    *,
    max_sessions: int,
    stride: int = 1,
) -> Dict[str, Any]:
    sessions = data.get("sessions") or []
    picked: List[Dict[str, Any]] = []
    for i, session in enumerate(sessions):
        if i % max(1, stride) != 0:
            continue
        # keep at most one query per session to bound retrieve calls
        s = dict(session)
        qs = list(s.get("queries") or [])
        if qs:
            s["queries"] = [qs[0]]
        picked.append(s)
        if len(picked) >= max_sessions:
            break
    out = dict(data)
    out["sessions"] = picked
    out["probe_subsample"] = {
        "max_sessions": max_sessions,
        "stride": stride,
        "original_sessions": len(sessions),
        "sampled_sessions": len(picked),
    }
    return out


def run_probe(
    *,
    data_dir: Path = DATA_DIR,
    out_dir: Path = OUT_DIR,
    endpoint: str = "localhost:50051",
    allow_fallback: bool = True,
    max_sessions_per_suite: int = 12,
    min_hit_rate: float = 0.55,
) -> Dict[str, Any]:
    from neuromem_client import NeuroMemClient
    from robot_adapter import RobotMemStoneAdapter

    client = NeuroMemClient(endpoint=endpoint, allow_fallback=allow_fallback)
    adapter = RobotMemStoneAdapter(client)
    suite_rows: Dict[str, Any] = {}
    total_correct = 0
    total_q = 0
    t0 = time.time()

    for name in SCALE_FILES:
        path = data_dir / name
        if not path.is_file():
            suite_rows[name] = {"skipped": True, "reason": "missing"}
            continue
        raw = json.loads(path.read_text(encoding="utf-8"))
        stride = 8 if "large_scale" in name else 3
        probe_ds = _subsample_suite(raw, max_sessions=max_sessions_per_suite, stride=stride)
        result = adapter.run_suite(probe_ds)
        correct = sum(int(s.get("correct") or 0) for s in result.get("sessions") or [])
        total = sum(int(s.get("total") or 0) for s in result.get("sessions") or [])
        hit = (correct / total) if total else 0.0
        suite_rows[name] = {
            "overall_score": result.get("overall_score"),
            "hit_at_1": hit,
            "correct": correct,
            "total": total,
            "subsample": probe_ds.get("probe_subsample"),
            "emus_created": sum(int(s.get("emus_created") or 0) for s in result.get("sessions") or []),
        }
        total_correct += correct
        total_q += total

    client.close()
    elapsed = time.time() - t0
    hit_rate = (total_correct / total_q) if total_q else 0.0
    passed = total_q > 0 and hit_rate >= float(min_hit_rate)

    report = {
        "generated_at": time.strftime("%Y-%m-%dT%H:%M:%SZ", time.gmtime()),
        "round": "Round45",
        "gap": "G2",
        "endpoint": endpoint,
        "allow_fallback": allow_fallback,
        "max_sessions_per_suite": max_sessions_per_suite,
        "min_hit_rate": min_hit_rate,
        "hit_at_1": hit_rate,
        "correct": total_correct,
        "total": total_q,
        "elapsed_sec": round(elapsed, 3),
        "passed": passed,
        "suites": suite_rows,
    }

    out_dir.mkdir(parents=True, exist_ok=True)
    (out_dir / "SCALE_RETRIEVAL.json").write_text(
        json.dumps(report, ensure_ascii=False, indent=2), encoding="utf-8"
    )
    lines = [
        "# Scale pack retrieval probe (Round45)",
        "",
        f"- **hit@1:** `{hit_rate:.3f}` ({total_correct}/{total_q})",
        f"- **min_hit_rate:** `{min_hit_rate}`",
        f"- **passed:** `{passed}`",
        f"- **elapsed_sec:** `{elapsed:.2f}`",
        f"- **fallback_allowed:** `{allow_fallback}`",
        "",
        "| Suite | hit@1 | correct/total | sampled sessions |",
        "|-------|-------|---------------|------------------|",
    ]
    for name, row in suite_rows.items():
        if row.get("skipped"):
            lines.append(f"| `{name}` | — | skipped | — |")
            continue
        sub = row.get("subsample") or {}
        lines.append(
            f"| `{name}` | {float(row.get('hit_at_1') or 0):.3f} | "
            f"{row.get('correct')}/{row.get('total')} | {sub.get('sampled_sessions')} |"
        )
    lines.append("")
    lines.append("抽样跑 `robot_adapter.run_suite`；千级全量仍 `live_skip`，本探针只证明 haystack 子集召回。")
    (out_dir / "SCALE_RETRIEVAL.md").write_text("\n".join(lines) + "\n", encoding="utf-8")
    return report


def main() -> int:
    ap = argparse.ArgumentParser(description="Thousand-scale retrieval probe")
    ap.add_argument("--endpoint", default="localhost:50051")
    ap.add_argument("--allow-fallback", action="store_true", default=True)
    ap.add_argument("--no-fallback", action="store_true")
    ap.add_argument("--max-sessions", type=int, default=12)
    ap.add_argument("--min-hit-rate", type=float, default=0.55)
    ap.add_argument("--out-dir", type=Path, default=OUT_DIR)
    args = ap.parse_args()
    report = run_probe(
        out_dir=args.out_dir,
        endpoint=args.endpoint,
        allow_fallback=not args.no_fallback,
        max_sessions_per_suite=args.max_sessions,
        min_hit_rate=args.min_hit_rate,
    )
    print(json.dumps(report, ensure_ascii=False, indent=2))
    return 0 if report.get("passed") else 1


if __name__ == "__main__":
    raise SystemExit(main())
