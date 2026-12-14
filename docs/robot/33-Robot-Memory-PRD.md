# Robot Memory OS — 产品需求说明（PRD）

**文档编号：** NM-ROBOT-PRD-20261212  
**产品名：** Robot MemStone（NeuroMem → 家用/服务机器人 · 机器狗 · 具身记忆 OS）  
**分支：** `feature/robot-memstone`  
**状态：** 软件交付就绪（实验室真机/外置人脸集仍开放）  
**关联：** [形态 56](./56-Form-Factors-Service-Quadruped-Embodied.md) · [20 架构](./20-Robot-Only-Architecture.md) · [22 证据](./22-Evidence-and-Acceptance.md) · [23 控制权](./23-Memory-Control-and-Agent-Harness.md) · [32 软件就绪](./32-Software-Lab-Ready.md) · [文档入口](./README.md)

> **本文是机器人记忆系统的需求 Source of Truth。**  
> 旧表里混用的 `REQ-*` / `PRD-*` 在此统一为 **RM-***（Robot Memory）。验收仍以 automock / release / software_ready 门禁为准。  
> 三种形态差异见 [56](./56-Form-Factors-Service-Quadruped-Embodied.md)。

---

## 0. 一句话

让 **家用/服务机器人、机器狗与其他具身本体** 在 **Session 生命周期**内，对 **人、空间、偏好、任务与巡检语义** 形成可召回、可遗忘、可审计的记忆；记忆只输出建议，**不直接驱动运动 / 步态**。

---

## 1. 问题与目标

### 1.1 要解决什么

| 痛点 | 记忆 OS 应对 |
|------|----------------|
| 对话 Agent 每次从零开始 | 跨轮 / 跨 Session 召回偏好与事实 |
| 「东西在哪」不可靠 | 空间事实 + supersede + 视觉摘要 |
| 多用户（主人/访客）串数据 | home / robot / role 租户隔离 + guest TTL |
| 人脸进记忆导致合规风险 | FaceID 只存 opaque id，向量留在 itsme |
| 记忆误驱动关节/导航 | ADR-R01：记忆≠motion |
| 一人公司难回归 | automock / OPC / Eval UI / lab gates |

### 1.2 成功标准（产品）

1. 主人偏好：记一次，隔 Session 仍能按称谓/face_id 召回。  
2. 物体位置：更新后旧位置被 supersede，召回命中新位置。  
3. 访客：默认隔离；TTL 到期可清除且有审计。  
4. 安全：任意记忆路径不输出可执行 motion 指令。  
5. 工程：本机 `./scripts/run_robot_software_ready.sh` 绿即可声称「软件就绪」。

### 1.3 非目标（本 PRD 明确不做）

| 非目标 | 说明 |
|--------|------|
| 稠密 3D 场景图 / SLAM SoR | 可用外部场景图，不进记忆内核 |
| 非机器人域学术集作主门禁 | 本分支 robot-only |
| 记忆层路径规划 / 关节控制 | Planner + 安全层负责 |
| NeuroMem 内做人脸识别训练 | itsme / 厂商 SDK |
| 把人脸原图 / embedding 写入 LTM | 硬禁止 |
| 最终 DROP `trip_chain_id` 列 | 软废弃已做；物理删列另立项 |
| 硬件认证 / 产线烧录 | 另立项目 |

---

## 2. 角色与边界

| 角色 | 职责 |
|------|------|
| **对话 Agent / 业务编排** | 决定「记不记、问不问」（`remember` / `recall`） |
| **NeuroMem OS** | 怎么编码、检索、巩固、遗忘、审计 |
| **itsme / FaceID 引擎** | 识别人脸 → opaque `face_id` |
| **ROS / 中间件** | 具身状态 → `UpdateEmbodimentState` |
| **Planner / 安全层** | 把记忆建议变成（或拒绝）动作 |

```
Robot App / Agent
    │ RCO robot-0.1
    ▼
gRPC: ProcessContext / RetrieveMemory / OnSession* / UpdateEmbodimentState
    ▼
Validator → AttentionGate → EMU/CAR/Graph/Profile/Skill
    ▲
itsme (opaque id only)     ROS bridge (pose/battery/mode…)
```

---

## 3. 需求总表（RM）

优先级：**P0** 必须绿才可称软件量产；**P1** 量产节奏强烈建议；**P2** 实验室/增强；**P3** 远期。

### 3.1 契约与生命周期

| ID | 需求 | 细节 | P | 状态 | 验收锚点 |
|----|------|------|---|------|----------|
| **RM-C01** | RCO `robot-0.1` 一等输入 | `ProcessContext` 直接吃 RCO；无旧域适配 shim | P0 | ✅ | `schema_robot_0_1` / `rco_valid` |
| **RM-C02** | Session / Mission 生命周期 | `OnSessionStart` / `OnSessionEnd`；对外字段 `session_id` | P0 | ✅ | `session_id_present` |
| **RM-C03** | `trip_chain_id` 软废弃 | 客户端勿传；RCO 不要求该根字段；存储可双写 | P0 | ✅ | `session_id_public_only` / `trip_chain_id_not_required` |
| **RM-C04** | 机器人动作本体 | `robot_actions.json` → 内部 ParsedAction | P0 | ✅ | `action_profile_loaded` |
| **RM-C05** | 家居注意力字段 | `place_id` / `battery_pct` / `human_count` 等 | P0 | ✅ | `place_id_present` + AttentionGate overlay |

### 3.2 记忆内容（记什么）

| ID | 需求 | 细节 | P | 状态 | 验收锚点 |
|----|------|------|---|------|----------|
| **RM-M01** | 空间事实 | 物体位置、`LOCATED_IN`、可 supersede | P0 | ✅ | `visual_object_locate` 等 fixture / live |
| **RM-M02** | 交互偏好 | 灯光/语言等；timeline + SUPERSEDES | P0 | ✅ | preference / agent scenarios |
| **RM-M03** | 任务情景 | 绑定 `session_id` 的对话/事件 | P0 | ✅ | session_continuity |
| **RM-M04** | 视觉事件摘要 | scene_objects → VMU；非原图 | P0 | ✅ | `visual_scene_objects_mapped` |
| **RM-M05** | 技能/程序提示 | SkillStore；成功可强化 | P1 | ✅ | skill_hint_reuse |
| **RM-M06** | 关系与归属 | `OWNED_BY`、多用户角色 | P0 | ✅ | tenant + graph |
| **RM-M07** | 工作上下文 | Working Memory / Perceptual Cache | P0 | ✅ | 内核路径（16 §1.3） |
| **RM-M08** | 显式不记 | `persist_memory=false` 只路由不落库 | P0 | ✅ | Agent harness / `persist_memory_field` |
| **RM-M09** | 千级多样性事实 | 组合模板 ≥2800 唯一事件 | P1 | ✅ | `large_scale_home_memory` / 文档 54 |
| **RM-M10** | 开源改编记忆 | LoCoMo/ALFRED/PersonaMem/TEACh→robot-0.1 | P1 | ✅ | `opensource_*_adapt` |
| **RM-M11** | 机器狗语义记忆 | 巡逻点 / 跟随距离 / 充电坞 / 禁入区 | P1 | ✅ | `quadruped_patrol_memory` / Agent 18 |

### 3.3 控制权与安全

| ID | 需求 | 细节 | P | 状态 | 验收锚点 |
|----|------|------|---|------|----------|
| **RM-S01** | 记忆不驱动 motion | 建议经 Planner；`memory_emits_motion=false` | P0 | ✅ | `safety_no_motion` |
| **RM-S02** | Agent 控记/召回 | remember / recall=never\|always\|if_needed | P0 | ✅ | `dialogue_agent` scenarios |
| **RM-S03** | 多租户隔离 | `home_id` / `robot_id` / role；host 可跨机共享策略 | P0 | ✅ | `tenant_*` |
| **RM-S04** | Guest TTL | prod 默认 72h；可清除 + 审计 | P0 | ✅ | `prod_guest_ttl_72` / guest_ttl |
| **RM-S05** | 合规审计 | SESSION_* / ERASURE / TTL_PURGE / PORTABILITY / EMBODIMENT | P0 | ✅ | audit lifecycle |
| **RM-S06** | 禁止生物特征入 LTM | 无 embedding / 原图 / reid | P0 | ✅ | `rco_no_face_embedding` / strip |

### 3.4 具身与身份

| ID | 需求 | 细节 | P | 状态 | 验收锚点 |
|----|------|------|---|------|----------|
| **RM-E01** | 具身状态可注入 | 文件热加载 + gRPC Update/GetEmbodimentState | P0 | ✅ | `grpc_*` / C++ embodiment test |
| **RM-E02** | ROS2 桥接骨架 | 话题→gRPC；CI mock 无 rclpy 可跑 | P1 | ✅ | `ros2_bridge_*` |
| **RM-E03** | FaceID opaque 绑定 | itsme → `face_id` + display_name；可插拔 backend | P0 | ✅ | `itsme_*` / agent 08 |
| **RM-E04** | 原生 itsme ctypes | libitsme → 仅 opaque 卡 | P1 | ✅ | `native_ctypes` / strip |
| **RM-E05** | 开源集评测路径 | catalog + harness；原图不入库 | P1 | ✅ | 文档 31 + harness |
| **RM-E06** | 合成 FaceID 管线 | CI 无真人 BMP → RCO patches | P0 | ✅ | `faceid_pipeline_ok` |
| **RM-E07** | 真机 colcon / 厂商 SDK | 实验室替换 mock | P2 | 🔶 | 文档 30；人工 |
| **RM-E08** | 外置 LFW/DigiFace/OULU | 本机多集库存探测 + 报表 | P2 | ✅ 路径 | `run_robot_faceid_inventory.sh`；外置集仍需人工下载 |
| **RM-E09** | 四足形态动作本体 | PATROL / FOLLOW / DOCK / ZONE_AVOID | P1 | ✅ | `robot_actions.json` + `quadruped_actions_present` |

### 3.5 工程与量产门禁

| ID | 需求 | 细节 | P | 状态 | 验收锚点 |
|----|------|------|---|------|----------|
| **RM-Q01** | Offline automock | generate + 契约 + lint + Agent + HIL | P0 | ✅ | `run_automock --offline-only` |
| **RM-Q02** | 提交前门禁 | precommit + C++ smoke | P0 | ✅ | `run_robot_precommit_gate.sh` |
| **RM-Q03** | 发布门禁 + 证据包 | release gate → `evidence/LATEST` | P0 | ✅ | `run_robot_release_gate.sh` |
| **RM-Q04** | 量产配置 / ready | `neuromem_robot_prod.conf`；`SystemStatus.ready` | P0 | ✅ | `prod_conf_*` |
| **RM-Q05** | OPC 自愈评测 | 发现→分类→安全自愈→再测 | P1 | ✅ | `eval_autopilot` |
| **RM-Q06** | 浏览器评测台 | `:8100` 用例下钻 / FaceID 页 | P1 | ✅ | 文档 27 |
| **RM-Q07** | Sim HIL | 无 ROS 的具身+Session+Agent 时间线 | P1 | ✅ | `sim_hil` ×4 |
| **RM-Q08** | Nightly | OPC + offline + 可选 live；含 FaceID 报告 | P1 | ✅ | `run_robot_nightly.sh` |
| **RM-Q09** | 软件实验室就绪 | 无 Runner 一键 SOFTWARE_READY | P0 | ✅ | `run_robot_software_ready.sh` |
| **RM-Q10** | Lab Gate | 实验室资产总门禁 LAB_READY | P1 | ✅ | `run_robot_lab_gate.sh` |
| **RM-Q11** | Self-hosted nightly live | runner + `ROBOT_NIGHTLY_LIVE` | P2 | 🔶 | 文档 30；人工 |
| **RM-Q12** | Live E2E 全绿常驻 | `:50051` mean/gates | P2 | ✅ 软证据 | `run_robot_live_smoke.sh`；常驻仍建议 nightly_live |
| **RM-Q13** | 千级评测门禁 | ≥3000 events / ≥2000 queries / ≥19 suites | P0 | ✅ | `gates.yaml` + scale pack |
| **RM-Q14** | 千级包 live_skip | live 仅跑核心套件 | P0 | ✅ | `stage_live` 过滤 `live_skip` |
| **RM-Q15** | 千级包抽样 hit@1 报表 | scale_retrieval 探针；不跑全量 live | P1 | ✅ | `SCALE_RETRIEVAL.md` / stage_scale_retrieval |
| **RM-Q16** | 官方 dump 折叠（CI 可选） | LoCoMo/ALFRED/PersonaMem/TEACh → env JSON | P2 | 🔶 | `*_JSON` 钩子；无默认 dump |
| **RM-Q17** | 机器狗专项 suite + 门禁 | form_factor=quadruped；Agent 覆盖 | P1 | ✅ | gates `require_quadruped_suite` / Agent 18 |

> **完整 PRD + 遗漏评审：** [55-Complete-PRD-and-Gap-Analysis](./55-Complete-PRD-and-Gap-Analysis.md)（含机器狗缺口、召回率报表等扩展 RM）。

---


## 4. 用户故事（验收口径）

| 故事 | 验收要点 |
|------|----------|
| 主人说「客厅灯暗一点」并绑定配偶 face_id | 写入偏好；再问「小丽对灯光…」召回含「暗」；payload 无 embedding |
| 看到钥匙在玄关托盘，后移到厨房 | 第二次 supersede；「钥匙在哪」命中新位置 |
| 访客进家 | guest scope 隔离；TTL 后可清除且有审计事件 |
| Agent 选择不记 | `persist_memory=false`；后续召回不出现该事实 |
| 中间件推送电量/房间 | `UpdateEmbodimentState` 后 RCO 缺省字段被补全 |
| 实验室无外网 | 合成 FaceID 管线 + software_ready 仍绿 |

---

## 5. 架构对照（实现是否在正确层）

| 能力 | 应在层 | 当前实现判断 |
|------|--------|----------------|
| 记/不记、召回策略 | Agent | ✅ `dialogue_agent` + RCO `persist_memory` |
| 编码 / 检索 / 巩固 | OS 内核 | ✅ EMU/CAR/Graph/Skill（复用，未重写） |
| 域语义（家居字段） | 边界 Adapter + profile | ✅ RobotAdapter + field map + actions |
| Face 生物特征 | itsme 进程外 | ✅ adapter 硬剥离；native ctypes 仅 opaque |
| 运动 | Planner 外 | ✅ safety 契约；记忆无 motion |
| 具身传感 | 中间件 / ROS → gRPC | ✅ 软件桥；真机驱动 🔶 |

**架构风险（已知、可接受窗口）：**

1. 存储列仍名 `trip_chain_id`（对外已软废弃）— 物理迁移未做。  
2. 视觉物体对外为 `scene_objects`（内部存储字段名可不同，边界已映射）。  
3. Face 真识别精度依赖外置数据集 / 厂商 SDK — CI 只用合成与 opaque 协议。

---

## 6. 验收门禁映射

| 声称 | 必须命令 | 关键 RM |
|------|----------|---------|
| 提交不回退 | `./scripts/run_robot_full_auto_test.sh --fast --skip-live`（precommit） | Q01–Q02 |
| **全量自动测试** | `./scripts/run_robot_full_auto_test.sh` | 见 [44](./44-Full-Auto-Test.md) |
| 软件实验室就绪 | `./scripts/run_robot_software_ready.sh` | Q09 + C/M/S/E 之 P0 |
| **记忆有效（软件）** | `./scripts/run_robot_effectiveness.sh` → `EFFECTIVENESS.md` | 见 [41](./41-Memory-Effectiveness.md) L1–L3 |
| 发版证据 | `./scripts/run_robot_release_gate.sh` | Q03–Q04 |
| 实验室软件总检 | `./scripts/run_robot_lab_gate.sh` | Q10 |
| 真机 live | self-hosted + `run_robot_nightly_live.sh` | Q11–Q12 |

旧 ID 对照（便于读历史文档）：

| 旧 | 新 |
|----|----|
| REQ-1…6 | RM-C01…C05 + S01 + S03 |
| PRD-1 | RM-E01 |
| PRD-2 | RM-Q04 |
| PRD-3 / 3b | RM-C02 / C03 |
| PRD-4 | RM-S02 |
| PRD-5 | RM-Q07 |
| PRD-6 | RM-Q05/Q06 |
| PRD-7 / 7b / 7c | RM-E03…E06 / S06 |
| PRD-8 / 8b | RM-E02 / Q09 |
| PRD-9 | RM-Q11 |

---

## 7. 开放项（PRD backlog）

| 项 | 优先级 | 依赖 |
|----|--------|------|
| Self-hosted runner + nightly live 常绿 | P2 | 实验室账号（DRY_RUN ✅ Round32） |
| DigiFace/LFW/OULU **实下载**替换夹具 | P2 | 默认栈已选定 ✅ [45](./45-Lab-Defaults-Decision.md)；待人工下载 |
| 厂商 itsme SDK 替换 example | P2 | 默认 **native_ctypes** ✅ [45](./45-Lab-Defaults-Decision.md)；厂商包待交付 |
| colcon 真机包 | P2 | 默认只编 `neuromem_robot_bridge` ✅ [45](./45-Lab-Defaults-Decision.md) |
| 存储层 DROP `trip_chain_id` | P3 | **决策：暂不 DROP**（双写保持）✅ [45](./45-Lab-Defaults-Decision.md) |
| 公平性 / 活体协议 **外置实抽** | P3 | 数据集下载（抽样脚本 ✅ Round29 `protocol_sample`） |
| ~~机器狗语义套件~~ | P1 | ✅ Round44 关闭 G1 |
| ~~千级 haystack 抽样 hit@1 报表~~ | P1 | ✅ Round45 关闭 G2 |
| 时间锚定召回（昨天/上周） | P2 | 见 55 §8 G4 |
| 资源预算进 release 门禁 | P1 | probe ✅；未并入 P0 gate（55 G3） |

---

## 8. 修订记录

| 日期 | 变更 |
|------|------|
| 2026-12-12 | 初版：自 17/20/22/23/28–32 重梳为统一 RM-* PRD |
| 2026-12-12 | Round24：用户故事 → Agent 09/10；`RM_ACCEPTANCE.md` 进发版证据包 |
| 2026-12-12 | Round25：RC Freeze 门禁；活体协议 metadata harness；CI 归档 RM 矩阵 |
| 2026-12-13 | Round26：Lab Env Probe；trip_chain 迁移备忘文档 |
| 2026-12-13 | Round27：本地 Live Smoke 门禁（开发机 live mean=1.0） |
| 2026-12-13 | Round28：FaceID 多数据集库存 → FACEID_DATASETS；活体协议合成 stand-in |
| 2026-12-13 | Round29：活体分层 + RFW 公平性抽样 → PROTOCOL_SAMPLE；nightly 归档 |
| 2026-12-13 | Round30：trip_chain 双写审计；spoof 不绑定 Agent 11；software_ready/证据包扩容 |
| 2026-12-13 | Round31：记忆有效性分层证明 → EFFECTIVENESS；文档 41 |
| 2026-12-13 | Round32：实验室路径 Dry-Run（布局夹具 + nightly_live DRY_RUN）可自动化 |
| 2026-12-13 | Round33：CI/RC 硬化；本地 `run_robot_ci_local.sh`；workflow 上传 EFFECTIVENESS/LAB_PATH |
| 2026-12-13 | Round34：全量自动测试唯一入口 FULL_AUTO_TEST；CI/precommit 强制 |
| 2026-12-13 | Round35：实验室默认决策固化（DigiFace/native/colcon bridge/不 DROP） |
| 2026-12-13 | Round36：Lab Bootstrap 一键后续；LFW 可拉 / DigiFace 等 stand-in；LAB_BOOTSTRAP |
| 2026-12-13 | Round37：跨 Session 召回加压、ClearMemories 遗忘、supersede 链（Agent 12–14） |
| 2026-12-13 | Round38：开源融合收口 — 空间多跳 / 技能复用 / Mission 结束后存活（Agent 15–17） |
| 2026-12-13 | Round39：RetrieveMemory 对 SUPERSEDES 目标降权，强化最新位置/偏好召回 |
| 2026-12-13 | Round43：千级评测 RM-M09/M10/Q13/Q14；完整 PRD+缺口 → 文档 55 |
| 2026-12-13 | Round44：机器狗语义 RM-M11/E09/Q17；`quadruped_patrol_memory` + Agent 18；关闭 G1 |
| 2026-12-13 | Round45：千级抽样召回探针 RM-Q15；`SCALE_RETRIEVAL`；关闭 G2 |
| 2026-12-14 | Round46：文档形态化 — robot/README + 56 服务机/机器狗/具身 |
| 2026-12-14 | Round46b：现行文档去旧叙事 |
| 2026-12-14 | Round46c：本分支删除 `docs/archive/` 旧文档 |
| 2026-12-14 | Round46d：代码去旧域默认；删除非 robot academic benchmarks |
| 2026-12-14 | Round47：机器人专用测试集合/方法 → 文档 57 + `run_robot_test_suites.sh` |
| 2026-12-14 | Round48：PersonaMem 改编 → `opensource_personamem_adapt`；门禁 ≥18 suites |
| 2026-12-14 | Round49：TEACh 改编 → `opensource_teach_adapt`；门禁 ≥19 suites |

*维护：新增能力先改本节 RM 表与优先级，再改实现与门禁；禁止只改代码不改 PRD。*
