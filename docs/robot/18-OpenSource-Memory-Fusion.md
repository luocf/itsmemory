# 开源机器人 / Agent 记忆系统调研与融合（Robot MemStone）

**文档编号：** NM-ROBOT-FUSION-20261212  
**分支：** `feature/robot-memstone`  
**关联：** [17-Robot-MemStone-Plan](./17-Robot-MemStone-Plan.md)、[20 架构](./20-Robot-Only-Architecture.md)、[22-Evidence](./22-Evidence-and-Acceptance.md)、[56 形态](./56-Form-Factors-Service-Quadruped-Embodied.md)

> 说明：下列对照基于公开项目的成熟能力面（Mem0、Zep/Graphiti、Letta/MemGPT、gbrain、KnowRob/CRAM、Hydra/ConceptGraphs、Voyager 技能库等）与本仓库代码现状交叉分析。**吸收思想子集，不复制外部 SoR/部署形态**；与 16 号 ADR-F01 一致。
---

## 1. 调研对象与定位

| 系统 | 类型 | 所长 | 短板（对机器人） |
|------|------|------|------------------|
| **Mem0** | Agent 分层记忆 SaaS/开源 | user/session/agent 作用域清晰；向量+可选图；易接入对话 Agent | 弱具身/空间；非本仓库端侧实时约束重点 |
| **Zep / Graphiti** | 时序知识图谱记忆 | 事实时间线、`valid_at`/`invalid_at`、实体边演化 | 重服务端；缺操作技能与安全门控 |
| **Letta (MemGPT)** | OS 式分层记忆 | core / recall / archival 分层；自编辑记忆；工具调用 | 偏 LLM Agent；无 SLAM/物体持久化 |
| **gbrain** | Memory OS 思想 | 混合检索、自生长图、consolidate/dream、矛盾 | Markdown/Git SoR 不适合嵌入式 |
| **LangGraph Store / LangMem** | 编排内长期存储 | 命名空间、跨线程记忆 | 非机器人本体；依赖应用层约定 |
| **KnowRob / CRAM** | 机器人知识与行动 | 本体论、动作菜谱、任务知识 | 工程偏重；现代 LLM 检索弱 |
| **Hydra / ConceptGraphs / HOV-SG** | 空间场景图 | 房间-物体拓扑、开放词汇 3D 图 | 非对话记忆 OS；缺偏好/遗忘合规 |
| **Voyager 类技能库** | 经验技能增长 | 可复用技能代码/配方随成功累积 | 领域绑定强；需安全沙箱 |
| **Cognee / LlamaIndex Memory** | 知识管道 / RAG 记忆 | ECL→图、多种 memory buffer | 通用 RAG，非具身闭环 |

---

## 2. 融合原则（对标 NeuroMem 内核）

1. **不换 SoR**：端侧加密 EMU/SQLite 仍是权威；吸收外部「思想子集」而非复制其存储形态（延续 ADR-F01）。  
2. **分层对齐 Letta**：Working ≈ core；EMU ≈ recall；SMK/Skill ≈ archival + procedural。  
3. **时间线对齐 Graphiti**：偏好 `supersede` / `valid_until` 已有；扩展到物体位置事实与「上次所见」。  
4. **作用域对齐 Mem0**：引入 `home_id` / `robot_id` / `user_id` / `session_id` 四层隔离。  
5. **空间对齐场景图**：Entity Graph 增加 `LOCATED_IN` / `NEAR` / `OWNED_BY`（✅ 已落地）；place_id 替代 geo_cluster（✅ 边界层）。  
6. **技能对齐 Voyager + KnowRob**：Skill 晋升保留；动作菜谱用可配置 action 表，记忆层不输出 motion。  
7. **巩固对齐 gbrain**：`runConsolidation` + 矛盾审计继续做 nightly/mission-end。

---

## 3. 能力映射 → Robot MemStone

| 外部能力 | 落到本仓库 | 阶段 |
|----------|------------|------|
| Mem0 作用域 | RCO 字段 `home_id`/`robot_id`；检索强制过滤；host `r:*` 跨机共享 | Round4–5 |
| Graphiti 时序事实 | Profile timeline + 物体位置 EMU 的 supersede 边；**Round39 CAR 降权 stale EMU** | R1–R2 / R39 |
| Letta 分层 | 保持三层四引擎；文档化 core/recall/archival 对照 | R0（文档） |
| gbrain RRF/巩固 | 已有 RRF + `runConsolidation`；mission-end `onTripEnd` 评测 | Round5 |
| 场景图 | Entity Graph 空间边 + visual_perception→VMU + LOCATED_IN | Round2/6 |
| KnowRob 动作本体 | `config/profiles/robot_actions.json` + AttentionGate 外置 | R1 |
| Voyager 技能库 | SkillStore + 成功反馈强化；机器人场景 benchmark | R1–R3 |
| 隐私/遗忘 | compliance_cleaner + `GUEST_EXPIRED` / guest_ttl_hours | Round4 |

```mermaid
flowchart TB
  subgraph External["开源所长"]
    M0[Mem0 scopes]
    ZG[Graphiti timeline]
    LT[Letta tiers]
    SG[Scene graphs]
    SK[Voyager skills]
    KR[KnowRob recipes]
  end

  subgraph Core["NeuroMem / MemStone 内核"]
    WM[Working Memory]
    EMU[EMU LTM]
    SMK[SMK + Skill]
    CAR[CAR + RRF + Graph]
    EG[Entity Graph]
    FORG[Forgetting + Audit]
  end

  M0 --> EMU
  ZG --> EG
  LT --> WM
  LT --> EMU
  LT --> SMK
  SG --> EG
  SK --> SMK
  KR --> SMK
  CAR --> EG
  EMU --> FORG
```

---

## 4. 评测策略（吸收各家「可复现」做法）

| 来源启发 | MemStone 自动化做法 |
|----------|---------------------|
| Mem0 / Letta 集成测试 | 契约测试：RCO schema + UCO bridge |
| Graphiti 时序 case | `preference_follow` + `object_move_update`（位置被 supersede） |
| 场景图基准 | `home_recall` / `spatial_multihop` |
| Voyager 技能增长 | `skill_reuse`（同任务二次更快/更高置信 — R1 指标） |
| E2E 门禁 | `automock`：offline → dataset_lint → optional live gRPC → JUnit/JSON 报告 |

---

## 5. 明确不吸收的部分

- Markdown/Git 双写 SoR（gbrain）  
- 默认上云向量库（多数 SaaS Agent Memory）  
- 记忆层直接生成关节轨迹 / 绕过规划安全层  
- 为对齐学术场景图而引入完整稠密 3D 重建进端侧（仅存摘要实体）

---

## 6. 落地清单（与代码/测试同步）

- [x] 本融合文档  
- [x] 自动化测试平台 `benchmarks/robot/automock/`  
- [x] 扩展数据集生成器（含空间更新、多用户、多跳）  
- [x] R1：`robot_actions.json` + AttentionGate 外置  
- [x] R2：`LOCATED_IN` 边写入 Entity Graph（Round2）  
- [x] Round6：UCO `visual_perception` 解析 + robot VMU 视觉定位套件  
- [x] Round37：跨 Session / 遗忘 / supersede 链（Agent 12–14）  
- [x] Round38：空间多跳 / 技能复用 / Mission 结束后存活（Agent 15–17）+ `fusion_adoption.json`  
- [x] 采纳矩阵文档 [49](./49-OpenSource-Fusion-Adoption.md)  
- [x] Round39：CAR `applySupersedeDemotion` + `listSupersededEmuIds`（[50](./50-Latest-Fact-Ranking.md)）  
- [x] Round40：进程内 Agent 14–17 门禁（[51](./51-InProcess-Memory-Capability-Gate.md)）  
- [x] Round41：Live 全量 Agent 加压入口（[52](./52-Live-Agent-Full-Pressure.md)）
- [x] Round43：千级评测 + LoCoMo/ALFRED 合成改编（[54](./54-Thousand-Scale-Eval.md)）
- [x] Round46：PersonaMem 个性化改编 → `opensource_personamem_adapt`

*维护：联网复核后在本节表格补官方 URL；合并主线前更新 17 号文档状态列。*
