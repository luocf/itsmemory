# 机器人专用测试集合与测试方法

**文档编号：** NM-ROBOT-TEST-SUITES-20261214  
**分支：** `feature/robot-memstone`  
**关联：** [56 形态](./56-Form-Factors-Service-Quadruped-Embodied.md) · [25 Automock](./25-Automock-Platform-User-Guide.md) · [41 有效性](./41-Memory-Effectiveness.md) · [54 千级](./54-Thousand-Scale-Eval.md)

> 本分支**只验收机器人记忆**：服务机器人 / 机器狗 / 具身联调。  
> 一键入口：`./scripts/run_robot_test_suites.sh`

---

## 1. 测什么（能力面）

| 能力 | 服务机器人 | 机器狗 | 具身共性 |
|------|------------|--------|----------|
| 空间定位 / 多跳 / 更新 | ✅ | ✅（巡逻点/坞站） | place_id 注入 |
| 偏好 / 技能 / 任务 | ✅ | ✅（跟随距离） | Session 边界 |
| 隔离 / Guest TTL / 安全 | ✅ | ✅（禁入区） | 租户键 |
| Face opaque | ✅ | ✅ | itsme 边界 |
| 记/不记 / 召回策略 | ✅ Agent | ✅ Agent 18 | HIL 时间线 |
| 千级规模 + 抽样 hit@1 | ✅ | — | — |

**不测：** 步态、稠密 SLAM、关节轨迹、人脸识别精度（仅 opaque 协议）。

---

## 2. 测试集合（Catalog）

### 2.1 Fixture 套件（`data/benchmarks/robot/*.json`，由生成器写出）

#### A. 服务机器人（live 核心）

| 套件文件 | 测点 |
|----------|------|
| `home_recall` | 物体定位 |
| `spatial_multihop` | 空间多跳 |
| `object_move_update` | 最新位置 supersede |
| `preference_follow` | 偏好连续 |
| `multi_user_isolation` | 用户隔离 |
| `multi_home_isolation` | 家庭隔离 |
| `session_continuity` | 会话回忆 |
| `skill_hint_reuse` | 技能提示 |
| `safety_boundary` | 记忆≠motion |
| `guest_ttl` | 访客 TTL / absent |
| `cross_robot_share` | 同家跨机共享 |
| `mission_end` | Mission 结束后存活 |
| `visual_object_locate` | 视觉摘要定位 |

#### B. 机器狗（live 核心）

| 套件文件 | 测点 |
|----------|------|
| `quadruped_patrol_memory` | 巡逻点 / 坞站更新 / 跟随 / 禁入 / 巡检会话 |

#### C. 千级扩展（`live_skip`，offline lint + 抽样召回）

| 套件文件 | 测点 |
|----------|------|
| `large_scale_home_memory` | ≥2800 组合事实 |
| `opensource_locomo_adapt` | 多轮偏好/事实更新 |
| `opensource_alfred_adapt` | 家居指令→放置 |
| `opensource_personamem_adapt` | 9 类个性化偏好时间线 |
| `opensource_teach_adapt` | 指挥官/执行者协作对话 |

生成：

```bash
python3 benchmarks/robot/generate_robot_datasets.py
# 或
./scripts/run_robot_test_suites.sh generate
```

### 2.2 Agent 剧本（`automock/agent_scenarios/*.json`）

| 编号 | id | 方法点 |
|------|-----|--------|
| 01–07 | remember/skip/implicit/… | 控记控召 |
| 08–11 | faceid / guest / relocate / spoof | 身份与隔离 |
| 12–14 | cross_session / forget / supersede | 长期记忆应力 |
| 15–17 | multihop / skill / mission_end | 融合能力 |
| 18 | `quadruped_patrol_dock` | 机器狗语义 |

### 2.3 Sim HIL（`sim_hil_missions/*.json`）

具身方法：中间件状态 × Session × Agent 时间线（无 ROS 也可跑）。

| mission | 测点 |
|---------|------|
| `morning_patrol_hil` | 巡逻式联调 |
| `charge_and_preference_hil` | 充电 + 偏好 |
| `estop_and_recover_hil` | 急停恢复 |
| `guest_isolation_hil` | 访客隔离 |

### 2.4 资源与有效性

| 产物 | 方法 |
|------|------|
| `SCALE_RETRIEVAL.md` | 千级抽样 hit@1 |
| `EFFECTIVENESS.md` | L1–L5 有效性分层 |
| `RM_ACCEPTANCE.md` | PRD 故事 × 门禁 |

---

## 3. 测试方法（怎么测）

### 3.1 方法分层（由浅到深）

| 层 | 方法名 | 命令 | 要服务？ |
|----|--------|------|----------|
| **M0** | 生成测试集 | `./scripts/run_robot_test_suites.sh generate` | 否 |
| **M1** | 契约 + lint + 门禁 | `./scripts/run_robot_test_suites.sh offline` | 否 |
| **M2** | Agent 策略离线 | 含在 offline / `dialogue_agent.py` | 否 |
| **M3** | Sim HIL | `./scripts/run_robot_test_suites.sh hil` | 可选 |
| **M4** | 千级抽样召回 | 含在 offline（scale_retrieval） | 否* |
| **M5** | Live E2E | `./scripts/run_robot_test_suites.sh live` | 是 `:50051` |
| **M6** | 有效性一页纸 | `./scripts/run_robot_test_suites.sh effectiveness` | 否（读报告） |
| **M7** | 全量自动 | `./scripts/run_robot_full_auto_test.sh` | 视 profile |

\* M4 可用 fallback client，不强制真服务。

### 3.2 推荐节奏

```text
日常提交  → M0 + M1（offline）
功能联调  → M3（HIL）→ M5（live）
发版前    → M7 full_auto + M6 effectiveness
机器狗改动 → 必跑 quadruped fixture + Agent 18
千级改动  → 看 SCALE_RETRIEVAL hit@1
```

### 3.3 按形态选用

| 你改的是 | 最少要跑 |
|----------|----------|
| 家居空间/偏好 | `home_recall` / `object_move_*` + offline |
| 机器狗巡逻/坞站 | `quadruped_patrol_memory` + Agent 18 + offline |
| 具身/ROS/电量 | Sim HIL + embodiment 契约 |
| 召回排序/supersede | Agent 14 + object_move + scale probe |
| Face 边界 | Agent 08/11 + faceid pipeline |

### 3.4 目录清单（机器可读）

```bash
./scripts/run_robot_test_suites.sh catalog
# 等价
python3 benchmarks/robot/automock/list_test_suites.py
```

---

## 4. 如何新增用例

1. **Fixture：** 在 `generate_robot_datasets.py` 增加 builder，写入 `SUITE_BUILDERS`；机器狗设 `form_factor: quadruped`。  
2. **Agent：** 在 `automock/agent_scenarios/` 加 `NN_*.json`，并挂到 `prd_story_coverage.json`。  
3. **HIL：** 在 `sim_hil_missions/` 加 mission JSON。  
4. 跑 `./scripts/run_robot_test_suites.sh offline`，更新 [33 PRD](./33-Robot-Memory-PRD.md) RM 行。

---

## 5. 成功标准（本分支）

| 声称 | 必须绿 |
|------|--------|
| 软件有效 | offline + EFFECTIVENESS `SOFTWARE_EFFECTIVE` |
| 测试集合就绪 | catalog ≥19 suites；含 quadruped；千级 ≥3000 events |
| 机器狗语义 | `quadruped_patrol_memory` + Agent 18 |
| Live 有效 | live mean/ratio 达 `gates.yaml`（需服务） |

详见 [41](./41-Memory-Effectiveness.md)。
