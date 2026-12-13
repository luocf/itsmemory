#!/usr/bin/env python3
"""Emit frozen lab default decisions (face sets / SDK / colcon / DROP policy)."""

from __future__ import annotations

import argparse
import json
from pathlib import Path
from typing import Any, Dict

ROOT = Path(__file__).resolve().parents[3]
DEFAULTS = ROOT / "benchmarks" / "robot" / "datasets" / "lab_defaults.json"
OUT_MD = ROOT / "benchmarks" / "benchmark_results" / "robot" / "LAB_DEFAULTS.md"


def load() -> Dict[str, Any]:
    return json.loads(DEFAULTS.read_text(encoding="utf-8"))


def shell_exports(doc: Dict[str, Any] | None = None, *, face_root: str = "") -> str:
    """Bash export lines for Round35 defaults."""
    d = doc or load()
    backend = d["vendor_sdk"]["default_backend"]
    root = face_root or "${FACEID_DATASETS_ROOT:-$PWD/data/face}"
    return "\n".join(
        [
            f'export NEUROMEM_ITSME_BACKEND="{backend}"',
            f'export FACEID_DATASETS_ROOT="{root}"',
            f'export LIVENESS_DATASET_ROOT="${{LIVENESS_DATASET_ROOT:-{root}/oulu_npu}}"',
            f'export FAIRNESS_DATASET_ROOT="${{FAIRNESS_DATASET_ROOT:-{root}/rfw}}"',
        ]
    )


def render_md(doc: Dict[str, Any]) -> str:
    face = doc["face_datasets"]
    sdk = doc["vendor_sdk"]
    col = doc["colcon"]
    drop = doc["trip_chain_drop"]
    lines = [
        "# LAB_DEFAULTS — 已选定最优默认方案",
        "",
        f"- **schema:** `{doc.get('schema_version')}` decided=`{doc.get('decided_at')}`",
        f"- **doc:** `{doc.get('doc')}`",
        "",
        "## 许可人脸集",
        f"- **主集：** `{face['primary']['id']}` — {face['primary']['why']}",
        f"- **辅集：** `{face['secondary']['id']}` — {face['secondary']['why']}",
        f"- **活体：** `{face['liveness']['id']}`（fallback `{face['liveness']['fallback']}`）",
        f"- **公平性：** `{face['fairness']['id']}`",
        f"- **禁止：** {', '.join(face.get('avoid') or [])}",
        "",
        "## 厂商 SDK",
        f"- **默认后端：** `{sdk['default_backend']}`",
        f"- **CI 回退：** `{sdk['ci_fallback']}`",
        f"- **原因：** {sdk['why']}",
        "",
        "## 真 colcon",
        f"- **包：** `{col['package']}`",
        f"- **命令：** `{col['build']}` via `{col['setup_script']}`",
        f"- **原因：** {col['why']}",
        "",
        "## DROP trip_chain_id",
        f"- **现在执行 DROP：** `{drop['execute_drop_now']}`",
        f"- **策略：** `{drop['strategy']}`",
        f"- **原因：** {drop['why']}",
        f"- **何时再做：** {drop['next_when']}",
        "",
        "## Self-hosted L5（公司政策不做）",
        f"- **execute_now:** `{(doc.get('self_hosted_l5') or {}).get('execute_now')}`",
        f"- **策略：** `{(doc.get('self_hosted_l5') or {}).get('strategy')}`",
        f"- **原因：** {(doc.get('self_hosted_l5') or {}).get('why')}",
        f"- **宣称边界：** {(doc.get('self_hosted_l5') or {}).get('claim_boundary')}",
        "",
        "## 部署路径 Mac → Orin",
    ]
    dep = doc.get("deployment_path") or {}
    mac = dep.get("mac") or {}
    orin = dep.get("orin") or {}
    lines.extend(
        [
            f"- **策略：** `{dep.get('strategy')}`",
            f"- **当前阶段：** `{dep.get('current_phase')}`",
            f"- **文档：** `{dep.get('doc')}`",
            f"- **Mac 自测：** `{mac.get('selftest_script')}` — {mac.get('role')}",
            f"- **Orin 现在执行：** `{orin.get('execute_now')}` — {orin.get('why_defer')}",
            "",
        ]
    )
    return "\n".join(lines)


def main() -> int:
    ap = argparse.ArgumentParser()
    ap.add_argument("--write", action="store_true")
    ap.add_argument("--json", action="store_true")
    args = ap.parse_args()
    doc = load()
    # Sanity: DROP must stay deferred
    assert doc["trip_chain_drop"]["execute_drop_now"] is False
    assert doc["face_datasets"]["primary"]["id"] == "digiface1m"
    assert "native_ctypes" in doc["vendor_sdk"]["default_backend"]
    assert doc.get("self_hosted_l5", {}).get("execute_now") is False
    md = render_md(doc)
    if args.write:
        OUT_MD.parent.mkdir(parents=True, exist_ok=True)
        OUT_MD.write_text(md, encoding="utf-8")
    if args.json:
        print(json.dumps(doc, ensure_ascii=False, indent=2))
    else:
        print(md)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
