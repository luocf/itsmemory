#!/usr/bin/env bash
# In-process CPU/RAM resource probe for robot MemStone (Mac self-test).
set -euo pipefail
ROOT="$(cd "$(dirname "$0")/.." && pwd)"
cd "$ROOT"

OUT_DIR="${ROOT}/benchmarks/benchmark_results/robot/resource_probe/LATEST"
mkdir -p "${OUT_DIR}"
export NEUROMEM_RESOURCE_PROBE_OUT="${OUT_DIR}/RESOURCE_PROBE.json"

cmake --build build --target test_robot_resource_probe -j8
BIN=./build/test/test_robot_resource_probe
[[ -x "$BIN" ]] || BIN=./build/test_robot_resource_probe

"$BIN" | tee "${OUT_DIR}/resource_probe.log"

python3 - <<'PY'
import json, os
from pathlib import Path
from datetime import datetime, timezone
p = Path(os.environ["NEUROMEM_RESOURCE_PROBE_OUT"])
d = json.loads(p.read_text(encoding="utf-8"))
md = Path(p.parent) / "RESOURCE_PROBE.md"
lines = [
    f"# RESOURCE_PROBE ({datetime.now(timezone.utc).strftime('%Y%m%dT%H%M%SZ')})",
    "",
    f"- **RAM after init:** `{d['ram_mb_after_init']:.1f} MB`",
    f"- **RAM after load (80 write + 40 read):** `{d['ram_mb_after_load']:.1f} MB`",
    f"- **Config max_ram_mb:** `{d['max_ram_mb_config']}`",
    f"- **Headroom vs config:** `{d['ram_headroom_pct_vs_config']:.1f}%`",
    f"- **CPU% after init / load:** `{d['cpu_pct_after_init']:.1f}` / `{d['cpu_pct_after_load']:.1f}` (watchdog instantaneous; prefer avg latency under load)",
    f"- **ProcessContext avg:** `{d['write_avg_ms']:.2f} ms`",
    f"- **RetrieveMemory avg:** `{d['read_avg_ms']:.2f} ms`",
    "",
    "对比：架构目标座舱内核 ≤95MB；当前 robot 配置 max_ram_mb=256（开发/家用余量）。",
    "Orin 迁移时按设备再压水位。",
]
md.write_text("\n".join(lines) + "\n", encoding="utf-8")
print(md.read_text(encoding="utf-8"))
PY
echo "[resource-probe] → ${OUT_DIR}"
