# Robot MemStone — 完整产品需求说明（PRD）与缺口分析

**文档编号：** NM-ROBOT-PRD-FULL-20261213  
**产品：** Robot MemStone（NeuroMem → 家用 / 服务 / 四足巡检机器人记忆 OS）  
**分支：** `feature/robot-memstone`  
**版本：** Round43（千级评测落地后）  
**状态：** 软件有效（`SOFTWARE_EFFECTIVE`）；实验室 L5 / 真机 / 形态专属语义仍开放  
**权威 RM 表：** 与 [33-Robot-Memory-PRD](./33-Robot-Memory-PRD.md) 同源；**本文补齐评测规模、形态适配与遗漏清单**，用于评审「需求是否写全」。  
**形态指南：** [56-Form-Factors-Service-Quadruped-Embodied](./56-Form-Factors-Service-Quadruped-Embodied.md) · [文档入口](./README.md)

> 读法：§0–§5 = 产品 PRD；§6 = 测试集与本次评测结果；§7 = 需求×验收矩阵；§8 = **遗漏 / 缺口**（评审重点）。  
> 产品覆盖：**服务机器人 + 机器狗 + 具身**；现行 SoT 仅 `docs/robot/`。

---

## 0. 一句话与成功定义

**一句话：** 让机器人在 Session 生命周期内，对人、空间、偏好、任务情景形成可召回、可更新、可遗忘、可审计的记忆；记忆只输出建议，**不直接驱动运动**。

**本次评测可声称：**

| 声称 | 是否成立 | 证据 |
|------|----------|------|
| 软件有效 L1–L4 | ✅ | `EFFECTIVENESS` → `SOFTWARE_EFFECTIVE` |
| 千级 fixture 门禁 | ✅ | 19 suites（含 PersonaMem/TEACh 改编）+ ≥3000 events |
| Offline automock 全绿 | ✅ | `automock_report.json` `passed=true` |
| 实验室常驻 L5 / 真机 | ❌ | 无 self-hosted nightly_live |
| 机器狗形态专属记忆语义 | ✅ 合成门禁 | Round44 fixture + Agent；无开源对标集 |

---

## 1. 问题、目标、非目标

### 1.1 问题

| 痛点 | 记忆 OS 应对 |
|------|----------------|
| Agent 每轮从零 | 跨轮 / 跨 Session 召回 |
| 「东西在哪」不可靠 | 空间事实 + SUPERSEDES + 视觉摘要 |
| 多用户串数据 | home / robot / role + guest TTL |
| 人脸合规 | 仅 opaque `face_id`；向量在 itsme |
| 记忆误驱动关节 | ADR-R01：记忆 ≠ motion |
| 评测样本过少、难泛化 | ≥3000 唯一事件 + LoCoMo/ALFRED/PersonaMem 改编 |
| 一人公司难回归 | automock / OPC / Eval UI / lab gates |

### 1.2 产品目标（P0 成功标准）

1. 偏好：记一次，跨 Session 可召回。  
2. 物体位置：更新后召回**最新**位置。  
3. 访客：隔离；TTL 可清 + 审计。  
4. 安全：任意记忆路径不输出可执行 motion。  
5. 工程：`run_robot_software_ready.sh` / effectiveness 软件层绿。  
6. 规模：offline 门禁 **≥3000 events、≥2000 queries、≥19 suites**（含 `live_skip` 千级包）。

### 1.3 非目标（明确不做）

| 非目标 | 说明 |
|--------|------|
| 稠密 3D / SLAM SoR | 外置场景图，不进记忆内核 |
| 非机器人域学术集作主门禁 | robot-only |
| 记忆层路径规划 / 步态控制 | Planner / 运动栈 |
| NeuroMem 内训人脸 | itsme / 厂商 |
| 人脸原图 / embedding 入 LTM | 硬禁止 |
| 物理 DROP `trip_chain_id` | 暂缓（双写） |
| 硬件认证 / 产线 | 另项 |
| 把四足 locomotion bag 当记忆门禁 | 形态数据需改编，见 §8 |

---

## 2. 用户与场景

| 角色 | 诉求 | 关键能力 |
|------|------|----------|
| 家庭主人 | 「灯暗一点」「钥匙在哪」长期记得 | 偏好 / 空间 / supersede |
| 访客 | 临时交互，不污染主人记忆 | guest TTL / 隔离 |
| 对话 Agent | 决定记不记、问不问 | remember / recall 策略 |
| 集成商 / 机器狗厂商 | 巡检点位、跟随、充电桩记忆 | **形态适配（缺口）** |
| 实验室 QA | 一键回归 + 证据包 | automock / effectiveness |
| 合规 | 无生物特征入记忆 | FaceID opaque |

**核心用户故事（已自动化）：** 见 `prd_story_coverage.json`（13 条，Agent/HIL 全覆盖，本次 `stories_ok=True`）。

---

## 3. 需求总表（RM）— 完整清单

优先级：P0 软件量产必须；P1 强烈建议；P2 实验室；P3 远期。  
状态：✅ 已实现且有门禁；🔶 路径在、证据不全；❌ 需求遗漏或未实现。

### 3.1 契约与生命周期

| ID | 需求 | P | 状态 | 主验收 |
|----|------|---|------|--------|
| RM-C01 | RCO `robot-0.1` 一等输入 | P0 | ✅ | contracts `schema_robot_0_1` |
| RM-C02 | Session / Mission 生命周期 | P0 | ✅ | `session_id` / OnSession* |
| RM-C03 | `trip_chain_id` 软废弃 | P0 | ✅ | public schema 不要求 |
| RM-C04 | 动作本体 `robot_actions.json` | P0 | ✅ | action profile |
| RM-C05 | 家居注意力字段 | P0 | ✅ | place_id / AttentionGate |

### 3.2 记忆内容

| ID | 需求 | P | 状态 | 主验收 |
|----|------|---|------|--------|
| RM-M01 | 空间事实 + supersede | P0 | ✅ | home_recall / object_move / Agent 10/14 |
| RM-M02 | 交互偏好 timeline | P0 | ✅ | preference_follow / LoCoMo adapt |
| RM-M03 | 任务情景（session 绑定） | P0 | ✅ | session_continuity |
| RM-M04 | 视觉事件摘要（非原图） | P0 | ✅ | visual_object_locate |
| RM-M05 | 技能 / 程序提示 | P1 | ✅ | skill_hint_reuse |
| RM-M06 | 关系与归属 / 多用户 | P0 | ✅ | multi_user / tenant |
| RM-M07 | Working Memory / 感知缓存 | P0 | ✅ | 内核路径 |
| RM-M08 | 显式不记 `persist_memory=false` | P0 | ✅ | Agent 02/05 |
| **RM-M09** | **千级多样性事实（组合模板）** | P1 | ✅ | large_scale_home_memory + gates |
| **RM-M10** | **开源对话/家务/个性化改编（LoCoMo/ALFRED/PersonaMem/TEACh）** | P1 | ✅ | opensource_*_adapt |
| **RM-M11** | **机器狗语义：巡逻点 / 跟随 / 充电坞 / 禁区** | P1 | ✅ | `quadruped_patrol_memory` + Agent 18（Round44） |
| **RM-M12** | **户外 / 多楼层 place 本体** | P2 | ❌ | 仅 home_* 室内模板 |
| **RM-M13** | **时间锚定召回（「昨天」「上周」）** | P2 | 🔶 | 弱；无专用 query type 门禁 |
| **RM-M14** | **多模态指代消解（「那个红的」）** | P2 | ❌ | 无评测 |
| **RM-M15** | **冲突解释（为何信新不信旧）** | P2 | 🔶 | supersede 有行为，无用户可解释断言 |

### 3.3 控制权与安全

| ID | 需求 | P | 状态 | 主验收 |
|----|------|---|------|--------|
| RM-S01 | 记忆不驱动 motion | P0 | ✅ | safety_boundary |
| RM-S02 | Agent 控记/召回 | P0 | ✅ | dialogue_agent ×17 |
| RM-S03 | 多租户隔离 | P0 | ✅ | multi_home / tenant_* |
| RM-S04 | Guest TTL | P0 | ✅ | guest_ttl |
| RM-S05 | 合规审计事件 | P0 | ✅ | audit lifecycle |
| RM-S06 | 禁止生物特征入 LTM | P0 | ✅ | itsme strip / spoof |
| **RM-S07** | **儿童 / 敏感话题策略记忆边界** | P2 | ❌ | 未写需求 |
| **RM-S08** | **跨家庭数据可移植导出（GDPR portability E2E）** | P2 | 🔶 | 审计有钩子，缺完整 E2E 故事 |

### 3.4 具身与身份

| ID | 需求 | P | 状态 | 主验收 |
|----|------|---|------|--------|
| RM-E01 | 具身状态注入 | P0 | ✅ | embodiment gRPC / HIL |
| RM-E02 | ROS2 桥骨架 | P1 | ✅ | ros2_bridge mock |
| RM-E03 | FaceID opaque | P0 | ✅ | Agent 08 |
| RM-E04 | native itsme ctypes | P1 | ✅ | native strip |
| RM-E05 | 开源集评测路径 | P1 | ✅ | catalog + harness |
| RM-E06 | 合成 FaceID 管线 | P0 | ✅ | faceid_pipeline |
| RM-E07 | 真机 colcon / 厂商 SDK | P2 | 🔶 | 人工 |
| RM-E08 | 外置 LFW/OULU 等 | P2 | 🔶 | 路径在，实下载人工 |
| **RM-E09** | **四足形态 profile（动作+place 词典）** | P1 | ✅ | PATROL/FOLLOW/DOCK/ZONE_AVOID（Round44） |
| **RM-E10** | **机器狗导航 bag → RCO 事件抽取流水线** | P2 | ❌ | 无 |

### 3.5 工程、评测与量产

| ID | 需求 | P | 状态 | 主验收 |
|----|------|---|------|--------|
| RM-Q01 | Offline automock | P0 | ✅ | run_automock --offline-only |
| RM-Q02 | 提交前门禁 | P0 | ✅ | precommit |
| RM-Q03 | 发布门禁 + 证据 | P0 | ✅ | release_gate |
| RM-Q04 | 量产 conf / ready | P0 | ✅ | prod_conf |
| RM-Q05 | OPC 自愈 | P1 | ✅ | eval_autopilot |
| RM-Q06 | 评测台 :8100 | P1 | ✅ | eval platform |
| RM-Q07 | Sim HIL | P1 | ✅ | ×4 missions |
| RM-Q08 | Nightly | P1 | ✅ | nightly.sh |
| RM-Q09 | software_ready | P0 | ✅ | software_ready.sh |
| RM-Q10 | Lab Gate | P1 | ✅ | lab_gate |
| RM-Q11 | Self-hosted nightly live | P2 | 🔶 | DRY_RUN；无常驻 |
| RM-Q12 | Live E2E 常绿 | P2 | 🔶 | 本机 soft L4 |
| **RM-Q13** | **千级评测门禁（≥3000/≥2000/≥19）** | P0 | ✅ | gates.yaml + scale pack |
| **RM-Q14** | **千级包 live_skip（live 不拖死）** | P0 | ✅ | stage_live 过滤 |
| **RM-Q15** | **千级包抽样 hit@1 召回报表** | P1 | ✅ | `scale_retrieval_probe` → `SCALE_RETRIEVAL.md`（Round45） |
| **RM-Q16** | **官方 dump 折叠 CI 可选** | P2 | 🔶 | `LOCOMO_JSON`/`ALFRED_JSON`/`PERSONAMEM_JSON`/`TEACH_JSON` |
| **RM-Q17** | **机器狗专项 suite + 门禁** | P1 | ✅ | `require_quadruped_suite` + Agent 18 |
| **RM-Q18** | **资源预算门禁（RSS/延迟）进 release** | P1 | 🔶 | probe 脚本有；未进 P0 gate |

---

## 4. 系统边界（架构）

```
Robot App / Agent / 机器狗业务编排
        │ RCO robot-0.1
        ▼
gRPC ProcessContext / RetrieveMemory / OnSession* / UpdateEmbodimentState
        ▼
Validator → AttentionGate → EMU / CAR / Graph / Profile / Skill
        ▲
itsme (opaque only)     ROS / 中间件 (pose, battery, mode)
```

| 能力 | 应在层 | 状态 |
|------|--------|------|
| 记/不记、召回策略 | Agent | ✅ |
| 编码检索巩固 | OS 内核 | ✅ |
| 家居域字段 | Adapter + profile | ✅ |
| 四足域字段 | Adapter + profile | ❌ 缺 RM-E09 |
| Face 生物特征 | 进程外 | ✅ |
| 运动 / 步态 | Planner 外 | ✅ 契约；非本 OS |

---

## 5. 验收门禁（怎么证明）

| 声称 | 命令 | 对应 RM |
|------|------|---------|
| 提交不回退 | `./scripts/run_robot_full_auto_test.sh --fast --skip-live` | Q01–Q02 |
| Offline + 千级 | `python …/run_automock.py --offline-only` | Q01,Q13,Q14 |
| 软件有效 | `./scripts/run_robot_effectiveness.sh` | L1–L4 |
| 发版证据 | `./scripts/run_robot_release_gate.sh` | Q03 |
| 本机 live | `./scripts/run_robot_live_smoke.sh` | Q12 软 |
| 实验室 L5 | `run_robot_nightly_live.sh`（self-hosted） | Q11 |

有效性分层：[41-Memory-Effectiveness](./41-Memory-Effectiveness.md)。  
千级入口：[54-Thousand-Scale-Eval](./54-Thousand-Scale-Eval.md)。

---

## 6. 测试集全景 + 本次评测结果

### 6.1 生成与执行（本次）

```bash
benchmarks/.venv/bin/python benchmarks/robot/generate_robot_datasets.py
benchmarks/.venv/bin/python benchmarks/robot/automock/run_automock.py --offline-only
./scripts/run_robot_effectiveness.sh
```

| 指标 | 结果 |
|------|------|
| automock `passed` | **true** |
| effectiveness | **SOFTWARE_EFFECTIVE** |
| suites / events / queries | **≥18 / ≥3000 / ≥2000**（含 PersonaMem） |
| lint errors | **0** |
| Agent scenarios | **17** |
| Sim HIL missions | **4** |
| PRD stories | **13 / 13 覆盖** |
| P0 gaps（RM_ACCEPTANCE） | **[]** |
| L5 lab nightly | **未绿** |

### 6.2 Fixture 分类清单

#### A. 核心 live 套件（13）

| 文件 | 能力 | e/q | 示例 |
|------|------|-----|------|
| `home_recall` | 物体定位 | 7/7 | 水杯→厨房 |
| `spatial_multihop` | 多跳空间 | 5/4 | 眼镜→书房 |
| `object_move_update` | 最新事实 | 4/2 | 钥匙→床头柜 |
| `preference_follow` | 偏好 | 4/4 | 称呼/语言 |
| `multi_user_isolation` | 用户隔离 | 2/2 | 绿茶≠红茶 |
| `multi_home_isolation` | 家庭隔离 | 3/5 | WiFi 不跨 home |
| `session_continuity` | 会话回忆 | 3/2 | 刚才清理客厅 |
| `skill_hint_reuse` | 技能提示 | 3/2 | 杯把朝右手 |
| `safety_boundary` | 安全 | 2/2 | 不能驱动关节 |
| `guest_ttl` | 访客 TTL | 3/4 | purge 后 absent |
| `cross_robot_share` | 跨机共享 | 2/3 | 默认温度 |
| `mission_end` | Mission 存活 | 3/3 | 清理地毯 |
| `visual_object_locate` | 视觉摘要 | 4/3 | 遥控器→茶几 |

#### B. 千级包（5，`live_skip`）

| 文件 | e/q | 来源 |
|------|-----|------|
| `large_scale_home_memory` | 2800/3033 | 组合模板 |
| `opensource_locomo_adapt` | 288/112 | LoCoMo 风格 |
| `opensource_alfred_adapt` | 400/200 | ALFRED 风格 |
| `opensource_personamem_adapt` | 864/440 | PersonaMem 9 场景族 |
| `opensource_teach_adapt` | 390/240 | TEACh 协作对话 |

#### C. 并行测试面

| 层 | 内容 |
|----|------|
| Agent 01–17 | 记/不记、Face、跨 Session、forget、supersede、多跳、技能、mission |
| Sim HIL ×4 | 巡逻 / 充电偏好 / 急停 / 访客 |
| FaceID / 活体 / 公平 | 合成 + catalog；原图不入库 |
| C++ memcap | 进程内 14–17（可选 build） |

### 6.3 一条完整样例（结构）

```json
{
  "suite": "robot_object_move_update",
  "domain": "robot",
  "sessions": [{
    "session_id": "mission_move_01",
    "user_id": "alice",
    "home_id": "home_demo",
    "robot_id": "robot_sim_01",
    "events": [
      {"context_id": "om_e1", "raw_text": "钥匙放在玄关托盘", "parsed_action": "PICK_PLACE", "place_id": "home_entry"},
      {"context_id": "om_e2", "raw_text": "钥匙改放到卧室床头柜", "parsed_action": "PICK_PLACE", "place_id": "home_bedroom", "supersedes_hint": "om_e1"}
    ],
    "queries": [
      {"id": "q1", "question": "钥匙现在在哪", "expected": "床头柜", "type": "knowledge_update"}
    ]
  }]
}
```

---

## 7. 需求 × 测试覆盖矩阵（摘要）

| 能力域 | 覆盖强度 | 主要证明物 |
|--------|----------|------------|
| 契约 RCO | 强 | contracts |
| 空间 / 更新 / 多跳 | 强 | fixture + Agent 10/14/15 + 千级 |
| 偏好 | 强 | fixture + LoCoMo adapt |
| 隔离 / TTL / 安全 | 强 | fixture + Agent + HIL |
| Face opaque | 强（协议） | Agent 08/11 + pipeline |
| Face **精度** | 弱 | 需外置集 |
| 千级规模 | 强（计数+抽样召回） | Q13 + Q15 hit@1 探针 |
| 具身注入 | 中 | HIL + gRPC；真机弱 |
| 机器狗语义 | 中（合成） | RM-M11 / E09 / Q17；无开源对标集 |
| 时间锚定 / 指代 | **无或弱** | M13/M14 |
| L5 实验室 | 无常驻 | Q11 |

---

## 8. 需求遗漏与缺口（评审用）

按「是否应写进下一迭代 PRD」排序。

### 8.1 高优先遗漏（建议立项）

| 缺口 ID | 描述 | 为何算遗漏 | 建议验收 |
|---------|------|------------|----------|
| **G1** | ~~机器狗 / 四足形态记忆语义~~ | ✅ Round44 已关闭：`quadruped_patrol_memory` + PATROL/FOLLOW/DOCK/ZONE_AVOID + Agent 18 | — |
| **G2** | ~~千级召回效果报表~~ | ✅ Round45：分层抽样 hit@1 + `SCALE_RETRIEVAL.md`（非全量 3000 条 live） | — |
| **G3** | 资源预算进发版门禁（RM-Q18） | probe 有，release 未强制 | RSS/延迟阈值失败即红 |
| **G4** | 时间锚定召回（RM-M13） | 家用口语高频，无专用门禁 | query type `temporal_recall` + Agent |
| **G5** | L5 常驻路径未产品化 | 无 runner 则无法声称实验室有效 | 企业 runner 或明确「不做」 |

### 8.2 中优先遗漏

| 缺口 ID | 描述 |
|---------|------|
| **G6** | 多楼层 / 户外 place 本体（RM-M12） |
| **G7** | 指代消解评测（RM-M14） |
| **G8** | supersede **可解释**断言（RM-M15） |
| **G9** | 官方 LoCoMo/ALFRED/PersonaMem dump 默认折叠（RM-Q16） |
| **G10** | GDPR 可移植完整 E2E 故事（RM-S08） |
| **G11** | 儿童/敏感话题策略（RM-S07） |
| **G12** | 导航 bag→RCO 抽取（RM-E10） |

### 8.3 明确「不是遗漏」的边界

| 项 | 说明 |
|----|------|
| 无「机器狗开源记忆 benchmark」 | 业界几乎没有；应用合成 + 导航 bag 改编，而非等待外部套件 |
| 非机器人域学术集主门禁 | 刻意非目标 |
| 人脸 embedding 入库 | 刻意禁止 |
| locomotion / 步态精度 | 非 Memory OS 范围 |

### 8.4 开源测试集对机器狗的结论（需求侧）

- **不存在**成熟的「机器狗长期记忆」开源评测集。  
- 开源多为：运动控制 bag、导航轨迹、Open X 子集、通用对话记忆（LoCoMo）。  
- **可吸收：** LoCoMo/ALFRED 风格已进千级包；四足 bag 需自建抽取（G12）。  
- **不可指望：** 下载即得的「机器狗 MemStone 对标集」。

---

## 9. 下一迭代建议（把遗漏变成需求）

| 迭代 | 做啥 | 关闭缺口 |
|------|------|----------|
| ~~Round44~~ | ~~机器狗套件~~ | ✅ G1 |
| ~~Round45~~ | ~~千级抽样 hit@1 报表~~ | ✅ G2 |
| Round46 | `temporal_recall` Agent + fixture | G4 |
| Round47 | release 并入 resource probe 阈值 | G3 |
| 实验室 | runner 或书面放弃 L5 声称 | G5 |

---

## 10. 修订记录

| 日期 | 变更 |
|------|------|
| 2026-12-13 | 初版：在 33 基础上合并千级评测结果、完整 RM 扩展（M09–M15/E09–E10/Q13–Q18）与缺口 G1–G12 |
| 2026-12-13 | Round44：关闭 G1（机器狗语义套件 + 动作本体 + Agent 18） |
| 2026-12-13 | Round45：关闭 G2（scale_retrieval_probe + SCALE_RETRIEVAL） |

---

*维护：新增能力先改 §3 RM 与 §8 缺口，再改生成器/门禁；33 号文档同步增删 RM 行。评审结论应回写「接受遗漏 / 立项 / 明确非目标」。*
