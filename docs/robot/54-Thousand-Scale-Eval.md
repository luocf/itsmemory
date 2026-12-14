# 千级记忆评测扩展（Round43）

**文档编号：** NM-ROBOT-SCALE-EVAL-20261213  
**分支：** `feature/robot-memstone`  
**关联：** [25 Automock 指南](./25-Automock-Platform-User-Guide.md)、[31 开源集调研](./31-Open-Datasets-Survey.md)、[18 开源融合](./18-OpenSource-Memory-Fusion.md)

---

## 1. 目标

把门禁从「几十条合成事件」抬到 **≥3000 唯一事件 + ≥2000 queries**，覆盖：

| 套件 | 文件 | 内容 | Live |
|------|------|------|------|
| 家居组合模板 | `large_scale_home_memory.json` | 地点×物体×偏好演化 | `live_skip` |
| LoCoMo 改编 | `opensource_locomo_adapt.json` | 多轮事实/偏好更新 | `live_skip` |
| ALFRED 改编 | `opensource_alfred_adapt.json` | 家居指令→放置事实 | `live_skip` |
| PersonaMem 改编 | `opensource_personamem_adapt.json` | 9 类个性化偏好时间线 | `live_skip` |
| TEACh 改编 | `opensource_teach_adapt.json` | 指挥官/执行者协作对话 | `live_skip` |

核心 13 套仍走 live；千级包只参与 **generate + lint + offline 计数门禁**，避免把 live E2E 拖成小时级。

---

## 2. 一键生成

```bash
# 默认：13 核心 + 千级包
python3 benchmarks/robot/generate_robot_datasets.py

# 仅核心（跳过千级）
python3 benchmarks/robot/generate_robot_datasets.py --no-scale-pack

# 单独跑千级包 / 调大事件数
python3 benchmarks/robot/generate_robot_scale_pack.py --large-events 2800

# automock offline（含门禁 ≥3000 events / ≥2000 queries / ≥19 suites）
python3 benchmarks/robot/automock/run_automock.py --offline-only
```

可选官方 dump 折叠（无则纯合成改编）：

```bash
export LOCOMO_JSON=/path/to/locomo.json
export ALFRED_JSON=/path/to/alfred_tasks.json
export PERSONAMEM_JSON=/path/to/personamem.json
export TEACH_JSON=/path/to/teach_dialogues.json
python3 benchmarks/robot/generate_robot_scale_pack.py
```

---

## 3. 门禁

`benchmarks/robot/automock/gates.yaml` → `offline`：

- `min_fixture_suites: 19`
- `min_total_events: 3000`
- `min_total_queries: 2000`
- `require_scale_pack: true`
- `require_live_skip_on_scale_pack: true`

Live 阶段自动跳过 `live_skip: true` 的套件。

### 3.1 抽样召回探针（Round45 / G2）

千级包不全量 live；offline 对每套最多 12 session 抽样跑 `robot_adapter`，产出：

```bash
benchmarks/.venv/bin/python benchmarks/robot/automock/scale_retrieval_probe.py
cat benchmarks/benchmark_results/robot/SCALE_RETRIEVAL.md
```

门禁：`gates.yaml` → `scale_retrieval.min_hit_rate`（默认 0.55）。

---

## 4. 与量产差距（仍开放）

千级评测抬的是 **软件记忆召回/更新覆盖面**；不替代：

- Orin / 真机 HIL
- 人脸链路（其向量不入 NeuroMem/git）
- SOFTWARE_EFFECTIVE L5（out_of_scope）

Mac 绿后再按 [53](./53-Mac-to-Orin-Migration.md) 迁移。
