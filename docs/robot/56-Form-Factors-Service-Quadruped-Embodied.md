# 形态指南：服务机器人 · 机器狗 · 具身机器人

**文档编号：** NM-ROBOT-FORM-20261214  
**分支：** `feature/robot-memstone`  
**关联：** [README](./README.md) · [33 PRD](./33-Robot-Memory-PRD.md) · [20 架构](./20-Robot-Only-Architecture.md) · [55 缺口](./55-Complete-PRD-and-Gap-Analysis.md) · [57 测试集合](./57-Robot-Test-Suites-and-Methods.md)

> 本分支产品是 **具身场景下的记忆 OS**，面向具身机器人记忆。  
> 三种形态共享同一套 RCO `robot-0.1` / Session / 租户 / 安全边界；差异在 **动作本体、place 词典、评测套件**。

---

## 0. 一张表看清差异

| 维度 | A. 家用/服务机器人 | B. 机器狗（四足） | C. 具身共性（Embodied） |
|------|-------------------|-------------------|-------------------------|
| 典型本体 | 轮式/操作臂家务机 | Unitree 等四足 | 任意带状态的机器人 |
| 主要记忆 | 物体位置、偏好、技能、任务 | 巡逻点、跟随、坞站、禁区 | Session、具身状态、身份 |
| 关键动作 | PICK_PLACE / HANDOVER / CLEANING | PATROL / FOLLOW / DOCK / ZONE_AVOID | NAVIGATE_TO / CHARGE / SOCIAL |
| place 示例 | `home_kitchen` / 台面 | `yard_gate_1` / `garage_dock_c` | 由形态 profile 扩展 |
| 主 fixture | `home_recall` 等 13 套 + 5 千级 | `quadruped_patrol_memory` | Sim HIL + embodiment gRPC |
| 测试入口 | [57](./57-Robot-Test-Suites-and-Methods.md) · `run_robot_test_suites.sh` | 同左 + Agent 18 | HIL missions |
| 记忆输出 | **建议**，不驱动关节/步态 | 同左 | 同左；运动在 Planner |

**共享硬边界（三形态都成立）：**

1. 记忆 ≠ motion（ADR-R01）  
2. Face 仅 opaque `face_id`，无 embedding 入 LTM  
3. 多租户：`home_id` / `robot_id` / role + Guest TTL  
4. 对外生命周期：`session_id` / Mission（非 trip）

---

## A. 家用 / 服务机器人

### A.1 记什么

| 能力 | 例子 | 验收 |
|------|------|------|
| 空间事实 | 「水杯在厨房台面」 | `home_recall` / `object_move_update` |
| 空间多跳 | 「爸爸眼镜在哪个房间」 | `spatial_multihop` |
| 偏好 | 灯光、称呼、语言 | `preference_follow` |
| 技能提示 | 「递水杯杯把朝右手」 | `skill_hint_reuse` |
| 视觉摘要 | scene_objects → 定位（非原图） | `visual_object_locate` |
| 任务情景 | 「刚才清理客厅」 | `session_continuity` / `mission_end` |

### A.2 开源与规模

- 千级组合模板 + LoCoMo/ALFRED/PersonaMem **家居改编**：见 [54](./54-Thousand-Scale-Eval.md)  
- 调研目录：见 [31](./31-Open-Datasets-Survey.md) §家居记忆  

### A.3 不记什么

- 稠密 3D 网格 / SLAM 地图本体  
- 机械臂关节轨迹本身（可记「成功诀窍」文本，不记原始轨迹 blob）

---

## B. 机器狗 / 四足

### B.1 记什么（相对服务机器人的增量）

| 能力 | 例子 | 验收 |
|------|------|------|
| 巡逻点 | 「巡逻点 A 在一号门岗」 | `quadruped_patrol_memory` q1/q2 |
| 充电坞更新 | 坞从 B 区改到 C 区 → 召回最新 | q3 + SUPERSEDES |
| 跟随距离 | 「跟随保持两米」 | q4 / Agent 18 |
| 禁入区 | 「儿童房禁入」 | q5 / `ZONE_AVOID` |
| 巡检会话 | 「花园小路已巡过」 | q6 session_recall |

### B.2 动作本体

见 `config/profiles/robot_actions.json`：

| id | maps_to | 用途 |
|----|---------|------|
| `PATROL` | NAVIGATION | 巡逻 waypoint |
| `FOLLOW` | NAVIGATION | 跟随主人/目标 |
| `DOCK` | SYSTEM_ALERT | 回坞充电 |
| `ZONE_AVOID` | VOICE_COMMAND | 禁入/keep-out |

### B.3 开源现实

业界**几乎没有**「机器狗长期记忆」开源 benchmark；开源多为运动 bag / 导航轨迹。  
本仓库用 **合成 RCO 套件** 做记忆门禁；导航 bag→RCO 抽取仍为缺口（PRD G12）。

### B.4 明确不在记忆层

- 步态 / 平衡 / MPC 控制  
- 地形 elevation map 稠密存储  

---

## C. 具身机器人（Embodied）

「具身」在此指：**记忆与机器人身体状态、中间件、真机联调路径打通**，三种形态都依赖本节。

### C.1 具身状态（记上下文，不记运动指令）

| 字段（示例） | 来源 | 用途 |
|--------------|------|------|
| `place_id` | 中间件 / ROS / 文件热加载 | 注意力与召回加权 |
| `battery_pct` | 同上 | 充电/回坞相关记忆 |
| `mode` | patrol / follow / dock / idle… | 任务情景 |
| `home_id` / `robot_id` | 配置 / RCO | 租户 |

注入路径：

- 文件：`NEUROMEM_ROBOT_STATE_FILE` + `robot_state_publisher`  
- gRPC：`UpdateEmbodimentState` / `GetEmbodimentState`  
- ROS2：见 [29](./29-ROS2-NeuroMem-Bridge.md)

### C.2 联调与证明层级

| 层 | 含义 | 文档 |
|----|------|------|
| Sim HIL | 无 ROS 的具身×Session×Agent 时间线 | [24](./24-Sim-HIL-Integration.md) |
| 本机 live | gRPC E2E | [37](./37-Local-Live-Smoke.md) |
| Mac→Orin | 部署迁移 | [53](./53-Mac-to-Orin-Migration.md) |
| 实验室 L5 | self-hosted nightly | [30](./30-Lab-Self-Hosted-Runner.md) |

### C.3 身份（跨形态）

主人/访客识别 → itsme → opaque `face_id` → 偏好绑定；**向量不进 NeuroMem**。[28](./28-Itsme-FaceID-Adapter.md)

---

## D. 统一数据契约（三形态）

```text
Robot App / Agent
    │  RCO robot-0.1  (parsed_action + place_id + session_id + home_id + robot_id)
    ▼
gRPC ProcessContext / RetrieveMemory / OnSession* / UpdateEmbodimentState
    ▼
NeuroMem OS（编码 · 检索 · 巩固 · 遗忘 · 审计）
    ▲
建议文本/结构化结果 → Planner（是否运动由安全层决定）
```

形态差异落在：

1. `robot_actions.json` 动作集合  
2. place / zone 命名空间  
3. `benchmarks/robot` fixture 与 Agent 剧本  

内核 EMU/CAR/Graph **不按「狗 vs 臂」分叉**。

---

## E. 文档与代码锚点

| 形态 | 文档 | 代码 / 数据 |
|------|------|-------------|
| 服务机器人 | 33 / 23 / 54 | `generate_robot_datasets.py` 核心套件 |
| 机器狗 | 本文 §B · RM-M11/E09/Q17 | `quadruped_patrol_memory.json` · Agent 18 |
| 具身 | 本文 §C · 24 / 29 / 53 | `robot_state*.json` · ROS bridge · Sim HIL |

修订时：先改 [33 PRD](./33-Robot-Memory-PRD.md) RM 表，再改动作 profile 与 fixture，最后改本文对照表。
