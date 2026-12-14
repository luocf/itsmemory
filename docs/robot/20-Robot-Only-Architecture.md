# Robot-Only 架构（本分支）

**文档编号：** NM-ROBOT-ONLY-20261212  
**分支定位：** 本分支**只服务机器人 / 机器狗 / 具身场景**；座舱（cockpit / trip / cabin_*）不再作为一等产品语义。  
**关联：** [形态指南 56](./56-Form-Factors-Service-Quadruped-Embodied.md) · [33-Robot-Memory-PRD](./33-Robot-Memory-PRD.md) · [17-Robot-MemStone-Plan](./17-Robot-MemStone-Plan.md) · [18-OpenSource-Memory-Fusion](./18-OpenSource-Memory-Fusion.md)

### 形态覆盖（同一架构，不同 profile）

| 形态 | 记忆重点 | 配置 / 评测 |
|------|----------|-------------|
| 家用/服务机器人 | 物体、偏好、技能、任务 | 核心 13 fixture + 千级家居包 |
| 机器狗（四足） | 巡逻点、跟随、坞站、禁区 | `PATROL/FOLLOW/DOCK/ZONE_AVOID` + `quadruped_*` |
| 具身共性 | Session、embodiment 状态、ROS/HIL | [24](./24-Sim-HIL-Integration.md) · [29](./29-ROS2-NeuroMem-Bridge.md) |

细节见 [56-Form-Factors-Service-Quadruped-Embodied](./56-Form-Factors-Service-Quadruped-Embodied.md)。

---

## 1. 需求（What）

| ID | 需求 | 验收 |
|----|------|------|
| REQ-1 | 对外上下文契约为 **RCO / Robot-UCO `robot-0.1`** | `ProcessContext` 可直接吃 RCO JSON，无需 cabin/vehicle shim |
| REQ-2 | 生命周期为 **Session / Mission** | gRPC `OnSessionStart` / `OnSessionEnd`；评测用 session API |
| REQ-3 | 动作为机器人本体（`NAVIGATE_TO` 等） | `robot_actions.json` 由 C++ 加载并映射到内部任务型 |
| REQ-4 | 注意力字段为家居/机器人语义 | `place_id` / `battery_pct` / `human_count` 等，不再依赖 `cabin_*` / `speed` / `geo_cluster` 作为配置主键 |
| REQ-5 | 记忆不驱动 motion | 保持 ADR-R01；建议经 planner 门控 |
| REQ-6 | 多租户 home / robot / role | 已有 tenant key；Session 结束走巩固与 guest TTL |

**非目标（本阶段不做）：** 稠密 3D 场景图、真机传感器驱动、座舱 LoCoMo 门禁作为本分支主门禁。

---

## 2. 架构（How）

```mermaid
flowchart TB
  subgraph External["机器人侧"]
    APP[Robot App / Planner]
    RCO[RCO robot-0.1]
  end

  subgraph API["gRPC"]
    PC[ProcessContext]
    RM[RetrieveMemory]
    SS[OnSessionStart]
    SE[OnSessionEnd]
  end

  subgraph Core["NeuroMem 内核（复用）"]
    VAL[UcoValidator<br/>RCO→内部 UCO]
    ATT[AttentionGate<br/>robot field map]
    EMU[EMU / CAR / Graph]
    CONS[Consolidation + Audit]
  end

  APP --> RCO --> PC --> VAL --> ATT --> EMU
  APP --> SS
  APP --> SE --> CONS
  APP --> RM --> EMU
```

### 2.1 语义映射（内部兼容层）

内核存储字段暂不大规模改名（避免 DB/索引迁移），但**边界层完成机器人语义**：

| 对外（Robot） | 内部（存储/指纹） |
|---------------|-------------------|
| `session_id` | `trip_chain_id` |
| `spatial.place_id` | `geoCluster` |
| `user.humans_present` | `passengers` |
| `robot_state.battery_pct` | `batterySocPercent` |
| `NAVIGATE_TO` 等 | `ParsedAction`（经 `maps_to`） |
| `visual_perception.scene_objects` | `visualPerception.cabinObjects`（结构复用） |

### 2.2 配置

- 默认：`config/neuromem_robot.conf` + `--adapter robot`
- `domain.name = robot`
- `attention_map_path` / `actions_profile_path` 必填
- 可选：`NEUROMEM_ROBOT_STATE_FILE`（见 `config/profiles/robot_state.example.json`）→ 启动加载 + **mtime 热加载**；`ProcessContext` 对缺失字段做填补（不覆盖客户端已给值）

### 2.3 ADR 修订（相对 17）

| ID | 新决策 |
|----|--------|
| ADR-R02′ | **本分支固定 `domain=robot`**；不再维护 cockpit 双域产品路径 |
| ADR-R03′ | Session 为对外 API；`trip_chain_id` **软废弃**（Round23：RCO 不要求/不发射该根字段；存储列可暂留） |
| ADR-R06 | RCO 为一等输入；座舱 UCO v3 仅作遗留解析兼容，不作为机器人推荐契约 |

---

## 3. 实现分期（本轮）

| 步 | 内容 | 状态 |
|----|------|------|
| A | 本文档 + 17/SoT 索引更新 | ✅ |
| B | `robot_task_field_map` 去座舱化；AttentionGate 别名 | ✅ |
| C | UcoValidator 直通 `robot-0.1` + 加载 `robot_actions.json` | ✅ |
| D | proto `OnSession*` + gRPC/client/robot_adapter | ✅ |
| E | RCO builder 去掉 cabin shim；automock 合约更新 | ✅ |
| F | `OWNED_BY` 边 + Session 审计 + nightly 脚本/CI | ✅ |
| G | 合规审计 MEMORY_ERASURE / GUEST_TTL_PURGE / DATA_PORTABILITY | ✅ |
| H | RobotAdapter 状态注入（JSON/API）+ SCENE_ACTIVITY 别名 | ✅ |
| I | `SessionId` 别名 + ProcessContext 用 Adapter 补全缺失 RCO 字段 | ✅ |
| J | gRPC `UpdateEmbodimentState` / `GetEmbodimentState`（中间件桥） | ✅ |
| K | 量产配置 + ready 探针 + release gate | ✅ |
| L | 证据与验收对照（有据可查） | ✅ |

**后续（非本轮阻塞）：** 最终 DROP `trip_chain_id` 列（存储迁移专项）。  
软件实验室：[32-Software-Lab-Ready](./32-Software-Lab-Ready.md)；量产入口：[21-Production-Readiness](./21-Production-Readiness.md)；证据：[22-Evidence-and-Acceptance](./22-Evidence-and-Acceptance.md)。

---

## 4. 关键文件

- `schemas/robot_uco_v0.json`
- `config/profiles/robot_actions.json`
- `config/profiles/robot_task_field_map.json`
- `src/core/perceptual_cache/uco_validator.*`
- `src/core/perceptual_cache/attention_gate.*`
- `proto/neuromem.proto`
- `benchmarks/robot/rco_builder.py`
