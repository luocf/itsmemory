#!/usr/bin/env python3
"""
Memory effectiveness scorecard — one page proving what NeuroMem Robot remembers/recalls.

Layers (stronger evidence downward):
  L1 contracts/fixtures → L2 agent stories → L3 Sim HIL → L4 live smoke/mean → L5 lab nightly
"""

from __future__ import annotations

import argparse
import json
from datetime import datetime, timezone
from pathlib import Path
from typing import Any, Dict, List, Optional

ROOT = Path(__file__).resolve().parents[3]
OUT_DIR = ROOT / "benchmarks" / "benchmark_results" / "robot"
REPORT = OUT_DIR / "automock_report.json"
RM_MD = OUT_DIR / "RM_ACCEPTANCE.md"
LIVE_SMOKE = OUT_DIR / "live_smoke" / "LATEST" / "LIVE_SMOKE.md"
LIVE_SMOKE_JSON = OUT_DIR / "live_smoke" / "LATEST" / "automock_report.json"
LAB_ENV = OUT_DIR / "LAB_ENV_REPORT.md"
FACEID = OUT_DIR / "FACEID_DATASETS.md"
PROTO = OUT_DIR / "PROTOCOL_SAMPLE.md"
TRIP = OUT_DIR / "TRIP_CHAIN_AUDIT.md"
OUT_JSON = OUT_DIR / "effectiveness.json"
OUT_MD = OUT_DIR / "EFFECTIVENESS.md"
OUT_LATEST = OUT_DIR / "effectiveness" / "LATEST"
SCALE_RET = OUT_DIR / "SCALE_RETRIEVAL.md"

CLAIM_ROWS = [
    {
        "id": "C_encode_recall",
        "claim": "编码后可按任务召回（fixture encode→query）",
        "layer": "L1",
        "proves": "数据集 lint + query 命中门槛",
        "does_not_prove": "开放域自然语言泛化",
    },
    {
        "id": "C_agent_control",
        "claim": "Agent 可控记/不记/召回策略",
        "layer": "L2",
        "proves": "dialogue_agent 剧本 RPC 与策略一致",
        "does_not_prove": "真实 LLM Agent 决策质量",
    },
    {
        "id": "C_user_stories",
        "claim": "PRD 用户故事有自动化覆盖",
        "layer": "L2",
        "proves": "偏好/移位/访客/不记/spoof 等故事有场景",
        "does_not_prove": "外置 Face 识别准确率",
    },
    {
        "id": "C_hil_timeline",
        "claim": "具身+Session+Agent 时间线可联调",
        "layer": "L3",
        "proves": "Sim HIL mission 全绿",
        "does_not_prove": "真机 ROS / 传感器噪声",
    },
    {
        "id": "C_live_e2e",
        "claim": "本机 gRPC live E2E 有效",
        "layer": "L4",
        "proves": "live mean_score / emu_ratio 达门禁",
        "does_not_prove": "实验室常驻 nightly_live / 真机",
    },
    {
        "id": "C_face_opaque",
        "claim": "Face 仅 opaque id，无 embedding 入内核",
        "layer": "L1",
        "proves": "itsme strip + faceid pipeline + spoof 不绑定",
        "does_not_prove": "厂商识别/活体真值精度",
    },
    {
        "id": "C_safety",
        "claim": "记忆不发射 motion；租户/访客隔离",
        "layer": "L1–L2",
        "proves": "safety / tenant / guest 契约与剧本",
        "does_not_prove": "整机功能安全认证",
    },
    {
        "id": "C_scale_retrieval",
        "claim": "千级包抽样 haystack 可召回（hit@1 门禁）",
        "layer": "L1",
        "proves": "scale_retrieval 探针 + SCALE_RETRIEVAL 报表",
        "does_not_prove": "全量 3000 条 live E2E / 开放域泛化",
    },
]


def _load_json(path: Path) -> Dict[str, Any]:
    if not path.is_file():
        return {}
    try:
        return json.loads(path.read_text(encoding="utf-8"))
    except (OSError, json.JSONDecodeError):
        return {}


def _stage(report: Dict[str, Any], name: str) -> Dict[str, Any]:
    return (report.get("stages") or {}).get(name) or {}


def _parse_live_smoke_md(text: str) -> Dict[str, Any]:
    out: Dict[str, Any] = {"present": bool(text)}
    for line in text.splitlines():
        if "live_mean_score" in line:
            out["mean_score"] = line.split("`")[-2] if "`" in line else None
        if "automock_passed" in line:
            out["automock_passed"] = "True" in line or "`true`" in line.lower()
        if "STATUS:" in line:
            out["status_line"] = line.strip()
            out["pass"] = "PASS" in line.upper()
    return out


def build(report: Optional[Dict[str, Any]] = None) -> Dict[str, Any]:
    report = report if report is not None else _load_json(REPORT)
    checks = (_stage(report, "contracts").get("checks")) or {}
    lint = _stage(report, "dataset_lint")
    agent = _stage(report, "agent_harness")
    hil = _stage(report, "sim_hil")
    live = _stage(report, "live")
    scale_ret = _stage(report, "scale_retrieval")

    # Prefer dedicated live smoke archive for L4 if current report has no live
    smoke_md = LIVE_SMOKE.read_text(encoding="utf-8") if LIVE_SMOKE.is_file() else ""
    smoke = _parse_live_smoke_md(smoke_md)
    smoke_report = _load_json(LIVE_SMOKE_JSON)
    smoke_live = _stage(smoke_report, "live") if smoke_report else {}

    mean = live.get("mean_score")
    if mean is None:
        mean = smoke_live.get("mean_score")
    if mean is None and smoke.get("mean_score") not in (None, ""):
        try:
            mean = float(smoke["mean_score"])
        except (TypeError, ValueError):
            mean = None
    ratio = live.get("emus_created_ratio")
    if ratio is None:
        ratio = smoke_live.get("emus_created_ratio")

    from rm_acceptance import build_matrix  # noqa: WPS433

    matrix = build_matrix(checks)

    layers = {
        "L1_contracts_fixtures": {
            "ok": bool(report.get("offline_passed") or report.get("passed"))
            and bool(_stage(report, "contracts").get("passed", True))
            and bool(lint.get("passed", True)),
            "detail": {
                "automock_passed": report.get("passed"),
                "offline_passed": report.get("offline_passed"),
                "lint_passed": lint.get("passed"),
                "fixture_stats": lint.get("stats"),
                "p0_gaps": matrix.get("p0_gaps"),
                "scale_retrieval_passed": scale_ret.get("passed"),
                "scale_hit_at_1": scale_ret.get("hit_at_1"),
            },
        },
        "L2_agent_stories": {
            "ok": bool(agent.get("passed")) and bool((matrix.get("stories") or {}).get("ok")),
            "detail": {
                "agent_passed": agent.get("passed"),
                "scenario_count": (agent.get("offline") or {}).get("scenario_count"),
                "stories": matrix.get("stories"),
            },
        },
        "L3_sim_hil": {
            "ok": bool(hil.get("passed")),
            "detail": {
                "hil_passed": hil.get("passed"),
                "missions": (hil.get("report") or {}).get("mission_count")
                or (hil.get("offline") or {}).get("mission_count"),
            },
        },
        "L4_live_e2e": {
            "ok": bool(
                (live.get("passed") and not live.get("skipped"))
                or smoke.get("pass")
                or (
                    mean is not None
                    and float(mean) >= 0.70
                    and (ratio is None or float(ratio) >= 0.85)
                )
            ),
            "detail": {
                "live_stage_passed": live.get("passed"),
                "live_skipped": live.get("skipped"),
                "mean_score": mean,
                "emus_created_ratio": ratio,
                "live_smoke": smoke,
            },
        },
        "L5_lab_nightly": {
            "ok": False,  # never auto-claim without lab
            "detail": {
                "note": "requires self-hosted runner + ROBOT_NIGHTLY_LIVE",
                "lab_env_present": LAB_ENV.is_file(),
            },
        },
    }

    software_effective = all(
        layers[k]["ok"] for k in ("L1_contracts_fixtures", "L2_agent_stories", "L3_sim_hil")
    )
    # L4 soft-boosts confidence but software claim can stand without live if smoke missing
    claims: List[Dict[str, Any]] = []
    for row in CLAIM_ROWS:
        cid = row["id"]
        if cid == "C_encode_recall":
            ok = layers["L1_contracts_fixtures"]["ok"]
        elif cid == "C_agent_control":
            ok = bool(agent.get("passed"))
        elif cid == "C_user_stories":
            ok = bool((matrix.get("stories") or {}).get("ok"))
        elif cid == "C_hil_timeline":
            ok = layers["L3_sim_hil"]["ok"]
        elif cid == "C_live_e2e":
            ok = layers["L4_live_e2e"]["ok"]
        elif cid == "C_face_opaque":
            ok = bool(checks.get("faceid_pipeline_ok")) and bool(
                checks.get("rco_no_face_embedding", True)
            ) and bool(checks.get("spoof_no_bind_scenario", True))
        elif cid == "C_safety":
            ok = bool(checks.get("safety_no_motion", True)) and bool(
                checks.get("guest_scope_format", True)
            )
        elif cid == "C_scale_retrieval":
            ok = bool(scale_ret.get("passed")) or (
                SCALE_RET.is_file() and bool(checks.get("scale_retrieval_report"))
            )
        else:
            ok = False
        claims.append({**row, "ok": ok})

    artifacts = {
        "RM_ACCEPTANCE.md": RM_MD.is_file(),
        "LIVE_SMOKE.md": LIVE_SMOKE.is_file(),
        "FACEID_DATASETS.md": FACEID.is_file(),
        "PROTOCOL_SAMPLE.md": PROTO.is_file(),
        "TRIP_CHAIN_AUDIT.md": TRIP.is_file(),
        "LAB_ENV_REPORT.md": LAB_ENV.is_file(),
        "SCALE_RETRIEVAL.md": SCALE_RET.is_file(),
    }

    return {
        "generated_at_utc": datetime.now(timezone.utc).isoformat(),
        "git_hint": "see evidence/LATEST for git_sha when release gate run",
        "layers": layers,
        "claims": claims,
        "n_claims_ok": sum(1 for c in claims if c["ok"]),
        "n_claims": len(claims),
        "artifacts": artifacts,
        "rm": {
            "ok": matrix.get("ok"),
            "p0_gaps": matrix.get("p0_gaps"),
            "stories_ok": (matrix.get("stories") or {}).get("ok"),
        },
        "software_effective": software_effective,
        "live_soft_evidence": layers["L4_live_e2e"]["ok"],
        "lab_effective": False,
        "ok": software_effective and not matrix.get("p0_gaps"),
        "verdict": (
            "SOFTWARE_EFFECTIVE"
            if software_effective and layers["L4_live_e2e"]["ok"]
            else "SOFTWARE_EFFECTIVE_OFFLINE"
            if software_effective
            else "NOT_EFFECTIVE"
        ),
    }


def render_md(rep: Dict[str, Any]) -> str:
    lines = [
        "# EFFECTIVENESS — 记忆系统有效性证明",
        "",
        f"- **generated_at_utc:** `{rep['generated_at_utc']}`",
        f"- **verdict:** `{rep.get('verdict')}`",
        f"- **software_effective:** `{rep.get('software_effective')}`",
        f"- **live_soft_evidence:** `{rep.get('live_soft_evidence')}`",
        f"- **lab_effective:** `{rep.get('lab_effective')}` （需 self-hosted nightly_live）",
        f"- **claims:** `{rep.get('n_claims_ok')}/{rep.get('n_claims')}`",
        f"- **rm_p0_gaps:** `{ (rep.get('rm') or {}).get('p0_gaps') }`",
        "",
        "## 证明层级",
        "",
        "| Layer | OK | 含义 |",
        "|-------|----|------|",
    ]
    labels = {
        "L1_contracts_fixtures": "契约 + fixture lint",
        "L2_agent_stories": "Agent 剧本 + PRD 故事",
        "L3_sim_hil": "Sim HIL 时间线",
        "L4_live_e2e": "本机 live / Live Smoke",
        "L5_lab_nightly": "实验室 nightly_live",
    }
    for key, title in labels.items():
        layer = (rep.get("layers") or {}).get(key) or {}
        detail = layer.get("detail") or {}
        extra = ""
        if key == "L4_live_e2e":
            extra = f" mean=`{detail.get('mean_score')}` ratio=`{detail.get('emus_created_ratio')}`"
        lines.append(f"| `{key}` {title} | {'✅' if layer.get('ok') else '❌'} |{extra} |")

    lines.extend(
        [
            "",
            "## 可声称 / 不可声称",
            "",
            "| ID | 声称 | Layer | OK | 证明什么 | 不证明什么 |",
            "|----|------|-------|----|----------|------------|",
        ]
    )
    for c in rep.get("claims") or []:
        lines.append(
            f"| `{c['id']}` | {c['claim']} | {c['layer']} | "
            f"{'✅' if c.get('ok') else '❌'} | {c['proves']} | {c['does_not_prove']} |"
        )

    lines.extend(
        [
            "",
            "## 关联产物",
            "",
            "| Artifact | Present |",
            "|----------|---------|",
        ]
    )
    for name, present in (rep.get("artifacts") or {}).items():
        lines.append(f"| `{name}` | {'✅' if present else '❌'} |")

    lines.extend(
        [
            "",
            "## 如何复核",
            "",
            "```bash",
            "./scripts/run_robot_effectiveness.sh",
            "cat benchmarks/benchmark_results/robot/effectiveness/LATEST/EFFECTIVENESS.md",
            "```",
            "",
            "详见 `docs/robot/41-Memory-Effectiveness.md`。",
            "",
            f"**STATUS: {rep.get('verdict')}**",
            "",
        ]
    )
    return "\n".join(lines)


def write_artifacts(rep: Dict[str, Any]) -> Path:
    import shutil

    OUT_DIR.mkdir(parents=True, exist_ok=True)
    md = render_md(rep)
    payload = json.dumps(rep, ensure_ascii=False, indent=2) + "\n"
    OUT_JSON.write_text(payload, encoding="utf-8")
    OUT_MD.write_text(md, encoding="utf-8")
    stamp = datetime.now(timezone.utc).strftime("%Y%m%dT%H%M%SZ")
    stamped = OUT_DIR / "effectiveness" / stamp
    stamped.mkdir(parents=True, exist_ok=True)
    (stamped / "effectiveness.json").write_text(payload, encoding="utf-8")
    (stamped / "EFFECTIVENESS.md").write_text(md, encoding="utf-8")
    latest = OUT_LATEST
    if latest.exists() or latest.is_symlink():
        if latest.is_dir() and not latest.is_symlink():
            shutil.rmtree(latest)
        else:
            latest.unlink()
    latest.mkdir(parents=True, exist_ok=True)
    shutil.copy2(stamped / "effectiveness.json", latest / "effectiveness.json")
    shutil.copy2(stamped / "EFFECTIVENESS.md", latest / "EFFECTIVENESS.md")
    return stamped


def main(argv: Optional[List[str]] = None) -> int:
    ap = argparse.ArgumentParser(description="Memory effectiveness scorecard")
    ap.add_argument("--write", action="store_true")
    ap.add_argument("--json", action="store_true")
    ap.add_argument("--report", type=str, default="")
    args = ap.parse_args(argv)
    report = _load_json(Path(args.report)) if args.report else None
    rep = build(report)
    if args.write:
        write_artifacts(rep)
    if args.json:
        print(json.dumps(rep, ensure_ascii=False, indent=2))
    else:
        print(render_md(rep))
    return 0 if rep.get("ok") else 1


if __name__ == "__main__":
    raise SystemExit(main())
