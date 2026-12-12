# NeuroMem Memory OS 融合架构（gbrain 思想 × 座舱具身记忆）

**文档编号：** NM-AI-ULT-FUSION-20260519  
**所属系统：** NeuroMem-AI Ultimate 座舱具身记忆操作系统  
**密级：** 内部公开  
**发布日期：** 2026年5月19日  
**版本：** v1.0（架构先行；代码按 P0→P3 分期实现）  
**关联文档：** [01-架构设计方案](./01-NeuroMem-AI-Ultimate-Architecture-Design.md)、[10-架构设计蓝图](./10-Architecture-Blueprint.md)、[04-CAR引擎](./04-Context-Aware-Retrieval-Engine-Detail-Design.md)、[06-用户画像](./06-User-Profile-Engine-Detail-Design.md)、[ARCHITECTURE_SOURCE_OF_TRUTH.md](./ARCHITECTURE_SOURCE_OF_TRUTH.md)

---

## 第一章 文档目的

### 1.1 为什么写这份文档

业界近期 Memory OS（以 [gbrain](https://github.com/garrytan/gbrain) 为代表）强调：**混合检索、自生长知识图、时间线事实、巩固与矛盾检测、可复现评测**。  
NeuroMem 已具备**车规向**的 EMU/SMK/CAR/画像/合规闭环，但缺少一份**统一图示**说明：

1. 我们**已经**比「纯 RAG / 通用 Agent 大脑」强在哪里；  
2. 我们**计划**吸收哪些外部思想、落在哪一层；  
3. 实现顺序是什么（**先文档、后代码**）。

### 1.2 状态图例

| 标记 | 含义 |
|------|------|
| ✅ | 已在 `src/` 实现并可评测 |
| 🔶 | 部分实现（能力存在但未达到本架构目标形态） |
| 📋 | 本架构 v1.0 规划，待 P0–P3 开发 |

---

## 第二章 架构优势总览

### 2.1 三类方案定位

```mermaid
quadrantChart
    title 记忆系统定位（示意）
    x-axis 通用 Agent 场景 --> 座舱/车规场景
    y-axis 静态 RAG --> 演化式 Memory OS
    quadrant-1 NeuroMem 目标区
    quadrant-2 gbrain 主战场
    quadrant-3 传统座舱 RAG
    quadrant-4 实验性车载助手
    NeuroMem Ultimate: [0.85, 0.88]
    gbrain: [0.25, 0.82]
    纯向量 RAG: [0.5, 0.2]
    会话级 Context: [0.6, 0.1]
```

### 2.2 能力对照（NeuroMem vs gbrain vs 纯 RAG）

| 维度 | 纯向量 RAG | gbrain（通用 Agent） | NeuroMem Ultimate（座舱） | NeuroMem 优势摘要 |
|------|------------|----------------------|---------------------------|-------------------|
| **检索** | 单向量 Top-K | Vector + BM25 + RRF + Rerank | ✅ 指纹 + FTS5/BM25 + FAISS + **GraphBoost 第四路** + 融合排序；📋 RRF + 二阶段 Rerank | **情境指纹**匹配座舱重复场景；**四路并行** &lt;50ms 预算 |
| **知识组织** | 无结构 | Markdown + 自生长 typed graph | ✅ EMU 情景 + SMK 场景 + 🔶 Profile 关系 + **✅ Entity Graph (P0)** | **印迹生命周期**（强度/遗忘/技能晋升）非静态文档 |
| **时间/版本** | 无 | `since_date` / `valid_until` / trajectory | 🔶 偏好演化检测；📋 Slot 时间线 API | **行程链 + 下电固化**贴合用车周期 |
| **巩固** | 无 | nightly consolidate / dream | ✅ SMK 巩固 + DBSCAN 重组 + Trip Flusher | **车规批处理**与合规清除同编排 |
| **隐私** | 常上云 | 自建 Postgres / 可选云 | ✅ 端侧加密 SQLite、Privacy Controller、审计 | **零原始数据出车**、GDPR/PIPL 接口 |
| **执行闭环** | 仅检索 | Agent skills + cron | ✅ Skill 快路径 + UCO 行动反馈 | **感知-行动-反馈**更新强度与技能 |
| **评测** | 手工 | eval / replay | ✅ 四套 benchmark + dashboard + scaled | **座舱场景**门禁可 CI 化 |
| **部署** | 云 API | Bun + PG / PGLite | ✅ 单进程 gRPC C++、&lt;95MB RAM 目标 | **嵌入式/车机**可交付形态 |

**结论：** 不照搬 gbrain 的「Markdown Git 为 SoR」；在**保留 EMU 车规主库**前提下，吸收其**图谱增强检索、RRF/二阶段排序、时间线事实、巩固矛盾闭环**。

---

## 第三章 目标架构（融合后）

### 3.1 C4 — 系统上下文

```mermaid
flowchart TB
    subgraph External["外部系统"]
        ASR["ASR/NLU"]
        CAN["CAN / 座舱状态"]
        GNSS["GNSS / 地图"]
        Trip["行程管理"]
        Agent["座舱 Agent / HMI"]
    end

    subgraph NeuroMem["NeuroMem-AI Ultimate 进程"]
        GRPC["gRPC :50051"]
        Core["Core Engine"]
        Sec["Security Bus"]
        Store["Storage: SQLite + FTS5 + FAISS + 加密"]
    end

    ASR & CAN & GNSS & Trip -->|UCO v3.1 JSON| GRPC
    GRPC --> Core
    Core --> Sec
    Core --> Store
    GRPC -->|SuggestedAction + MemoryContext| Agent
    Agent -->|ProvideFeedback| GRPC
```

### 3.2 容器视图 — 三层四引擎 + 融合层

```mermaid
flowchart TB
    subgraph Input["输入边界"]
        UCO["UCO v3.1"]
    end

    subgraph Perception["感知层 ✅"]
        PC["Perceptual Cache\n校验 / 门控 / 快照"]
    end

    subgraph Working["工作层 ✅"]
        WM["Working Memory\n多尺度摘要 + 中央执行"]
    end

    subgraph LTM["长时记忆层 ✅"]
        EMU["Episodic: EMU Store"]
        SMK["Scene: SMK Store"]
        Skill["Procedural: Skill Store"]
        Profile["User Profile Engine"]
        Sem["Semantic 手册/POI"]
    end

    subgraph Fusion["融合扩展层 📋 P0–P2"]
        EGL["Entity Graph Layer\n实体节点 + 类型边 + 多跳"]
        Timeline["Preference Timeline\nvalid_until / supersede"]
    end

    subgraph Engines["四引擎 ✅"]
        Life["Engram Lifecycle"]
        CAR["CAR 检索"]
        Forget["Forgetting / Compliance"]
        Meta["Meta-Memory"]
    end

    subgraph Out["输出"]
        Act["SuggestedAction"]
        Ctx["Compressed Context &lt;200 tokens"]
    end

    UCO --> PC --> WM
    WM --> Life
    Life --> EMU
    Life --> EGL
    Life --> Profile
    EMU --> SMK
    SMK --> Profile
    Profile --> Timeline
    EMU --> CAR
    EGL --> CAR
    Profile --> CAR
    Skill --> WM
    WM -->|需检索| CAR
    CAR --> Meta --> Ctx
    WM -->|技能命中| Act
    CAR --> Act
    Forget --> EMU
    Sec["Security Bus ✅"] -.-> Life & CAR & Store
```

### 3.3 与 gbrain 的映射（吸收而非替换）

```mermaid
flowchart LR
    subgraph gbrain["gbrain 模式"]
        MD["Markdown Pages"]
        PG["Postgres + pgvector"]
        GL["Graph auto-link"]
        HS["Hybrid Search + Rerank"]
        TR["Timeline / valid_until"]
    end

    subgraph NeuroMem["NeuroMem 映射"]
        EMU2["EMU 结构化事件 ✅"]
        SQL["SQLite + FTS5 + FAISS ✅"]
        EGL2["Entity Graph Layer 📋"]
        CAR2["CAR 四路融合 📋"]
        TL2["Profile Slot Timeline 📋"]
    end

    MD -.->|不照搬| EMU2
    PG -.-> SQL
    GL --> EGL2
    HS --> CAR2
    TR --> TL2
```

---

## 第四章 核心流程图

### 4.1 中央执行决策（工作层）

```mermaid
flowchart TD
    Start([ProcessContext 入站]) --> Val{UCO 校验通过?}
    Val -->|否| Reject[返回校验错误]
    Val -->|是| Cache[更新 Perceptual Cache]
    Cache --> Gen[EMU Generator 写入/更新]
    Gen --> GraphHook{📋 Entity Graph\n增量抽边?}
    GraphHook -->|P0| GraphW[写入实体/关系边]
    GraphHook -->|当前| SkipG[仅 Profile 关系推断 🔶]
    GraphW --> Exec
    SkipG --> Exec

    Exec{中央执行路由}
    Exec -->|Skill 置信度 ≥ 0.9| Fast[技能快路径 → SuggestedAction]
    Exec -->|知识类 FAQ| Offload[认知卸载 → 语义库]
    Exec -->|需长时记忆| CAR[触发 CAR 检索]
    Exec -->|预测误差大| CAR

    CAR --> Fuse[融合排序 + 元记忆]
    Fuse --> Compress[上下文压缩 Top-3]
    Compress --> Out([SuggestedAction + MemoryContext])
    Fast --> Out
    Offload --> Out
```

### 4.2 CAR 检索管线（现状 + 目标）

```mermaid
flowchart LR
    Q[查询: UCO + TaskType] --> Par

    subgraph Par["并行检索 ✅"]
        F[Fingerprint &lt;1ms]
        K[Keyword FTS5/BM25 &lt;5ms]
        V[Vector FAISS &lt;30ms]
        G[📋 GraphBoost 1-2 hop]
    end

    Par --> Fuse

    subgraph Fuse["融合 ✅ → 📋 增强"]
        W1["加权融合 α·V+β·K+γ·F"]
        W2["📋 RRF 融合"]
        W3["📋 可选二阶段 Rerank"]
    end

    Fuse --> Filter[状态过滤 ACTIVE/REINFORCED/SKILL]
    Filter --> Boost[Profile 偏好注入 🔶]
    Boost --> Meta[Evidence / Trust / Confidence ✅]
    Meta --> Top[Top-K 片段]
    Top --> Comp[压缩 &lt;200 tokens ✅]
```

### 4.3 记忆印迹生命周期（座舱独有优势）

```mermaid
stateDiagram-v2
    [*] --> TRACE: UCO 编码
    TRACE --> ACTIVE: 初始强度赋值
    ACTIVE --> REINFORCED: ProvideFeedback ACCEPTED
    ACTIVE --> DECAYING: 时间衰减 / 低价值
    REINFORCED --> SKILL_PROMOTED: 高频成功模式
    ACTIVE --> CONSOLIDATING: 触发 SMK 巩固
    CONSOLIDATING --> ARCHIVED: 聚合入 SMK
    DECAYING --> FORGOTTEN: 遗忘引擎
    FORGOTTEN --> PURGED: 合规清除
    SKILL_PROMOTED --> ACTIVE: 持续强化
```

### 4.4 偏好时间线（规划 P2 — 对标 gbrain trajectory）

```mermaid
flowchart TD
    Write[新偏好写入 EMU/Profile] --> Slot{同一 PreferenceSlot?}
    Slot -->|是| Old[旧值: valid_until = now]
    Old --> New[新值: since = now, source_emu_ids]
    Slot -->|否| New
    New --> Retrieve[CAR 检索该 slot]
    Retrieve --> Rank[排序: 仅 ACTIVE 且未过期]
    Rank --> Agent[Agent 看到最新值]
    Reject[Feedback REJECTED] --> Demote[降权 / 标记冲突 🔶]
```

### 4.5 巩固批处理（「睡眠循环」）

```mermaid
flowchart TD
    Cron[行程结束 / 定时触发 ✅] --> Trip[Trip Flusher 关键记忆固化 ✅]
    Cron --> Cons[SMK Builder 巩固 ✅]
    Cons --> DBSCAN[DBSCAN 场景重组 ✅]
    DBSCAN --> Prof[Profile 增量更新 ✅]
    Prof --> GraphCons[📋 Graph 边去重/矛盾扫描]
    GraphCons --> Audit[Audit Logger ✅]
```

---

## 第五章 时序图

### 5.1 写入路径：ProcessContext

```mermaid
sequenceDiagram
    autonumber
    participant Agent as 座舱 Agent
    participant GRPC as gRPC Server
    participant PC as Perceptual Cache
    participant WM as Working Memory
    participant EMU as EMU Generator / Store
    participant EGL as Entity Graph 📋
    participant Prof as Profile Engine
    participant Audit as Audit Logger

    Agent->>GRPC: ProcessContext(UCO)
    GRPC->>PC: validate + snapshot
    PC->>WM: 更新工作记忆摘要
    WM->>EMU: 生成/更新 EMU
  Note over EMU,EGL: P0 起：从 extracted_entities 写图谱边
    EMU-->>EGL: upsert nodes/edges 📋
    EMU->>Prof: 触发偏好/关系/习惯增量 🔶
    WM->>WM: 中央执行路由
    alt 技能快路径
        WM-->>GRPC: SuggestedAction (skill)
    else 需要检索
        WM->>GRPC: 内部调用 CAR
        Note right of GRPC: 见 5.2 时序
    end
    GRPC->>Audit: 记录决策轨迹
    GRPC-->>Agent: SuggestedAction + MemoryContext
```

### 5.2 读取路径：RetrieveMemory / CAR

```mermaid
sequenceDiagram
    autonumber
    participant WM as Working Memory / CAR Orchestrator
    participant FP as Fingerprint Matcher
    participant KW as Keyword Searcher
    participant VS as Vector Searcher
    participant GL as Graph Traversal 📋
    participant FR as Fusion Ranker
    participant PI as Profile Injector
    participant MM as Meta-Memory
    participant CC as Context Compressor

    WM->>FP: 并行 search
    WM->>KW: 并行 search
    WM->>VS: 并行 search
    WM->>GL: expand(query entities) 📋
    FP-->>FR: candidates
    KW-->>FR: candidates
    VS-->>FR: candidates
    GL-->>FR: graph boost scores 📋
    FR->>FR: fuse / 📋 RRF
    FR->>PI: 偏好 boost
    PI->>MM: evidence + trust + confidence
    MM->>CC: Top-K + 矛盾降权
    CC-->>WM: &lt;200 tokens 片段
```

### 5.3 反馈闭环：ProvideFeedback

```mermaid
sequenceDiagram
    autonumber
    participant Agent as 座舱 Agent
    participant GRPC as gRPC Server
    participant Life as Engram Lifecycle
    participant CAR as Fusion Ranker
    participant Prof as Profile / Timeline 📋

    Agent->>GRPC: ProvideFeedback(emu_id, ACCEPTED/REJECTED)
    GRPC->>Life: 更新强度 / 状态机
    Life->>CAR: 自适应通道权重学习 ✅
    alt ACCEPTED
        Life->>Prof: 强化偏好 / 习惯 🔶
        Note over Prof: P2: supersede 旧 slot
    else REJECTED
        Life->>Prof: 冲突标记 / 降权 🔶
    end
    GRPC-->>Agent: OK
```

### 5.4 行程结束：OnTripEnd

```mermaid
sequenceDiagram
    autonumber
    participant Trip as Trip Manager
    participant GRPC as gRPC Server
    participant Flush as Trip Flusher
    participant Cons as SMK Builder
    participant Prof as Profile Engine

    Trip->>GRPC: OnTripEnd(trip_id)
    GRPC->>Flush: 固化关键 EMU ✅
    Flush->>Cons: 触发巩固 ✅
    Cons->>Prof: SMK 级画像更新 ✅
    Note over Cons: P3: 批处理 graph dedup / 矛盾扫描 📋
    GRPC-->>Trip: summary
```

---

## 第六章 Entity Graph Layer（规划详述 P0）

### 6.1 数据模型

```mermaid
erDiagram
    ENTITY ||--o{ EDGE : source
    ENTITY ||--o{ EDGE : target
    EMU ||--o{ MENTIONS : entity
    PREFERENCE_SLOT ||--o{ PREFERS : entity

    ENTITY {
        string entity_id PK
        string type "Person|Place|Slot|Org"
        string display_name
        timestamp created_at
    }
    EDGE {
        string edge_id PK
        string src_id FK
        string dst_id FK
        string rel_type "spouse_of|prefers_value|commute_to|..."
        float weight
        string source_emu_id
    }
    PREFERENCE_SLOT {
        string slot_id PK
        string key "ac_temp|music_genre|..."
    }
```

### 6.2 写入来源（零云端 LLM）

| 来源 | 示例 | 状态 |
|------|------|------|
| UCO `extracted_entities` | 人名、POI、偏好槽 | 📋 P0 |
| Profile `inferRelationships` | 配偶/子女/同事 | 🔶 已有推断，未入统一边表 |
| FaceID 绑定 | 「老婆」→ 实体 ID | 📋 P1 |
| `supersedes` / 反馈 | 咖啡偏好链、REJECTED | 🔶 benchmark adapter；📋 服务端统一 |

### 6.3 检索：GraphBoost（第四路）

- 从 query 中识别实体（规则 + 画像别名表）。  
- 1–2 hop 扩展，边权 × 印迹强度 × 时间衰减。  
- 与 EMU id 集合合并后进入 Fusion Ranker（📋 RRF 合并四路分数）。

---

## 第七章 实现分期（代码阶段 gates）

| 阶段 | 范围 | 文档章节 | 验收 |
|------|------|----------|------|
| **P0** | Entity Graph 表 + 写入钩子 + GraphBoost + graph 小集 | §6、§4.2、§5.1–5.2 | LongMemEval multi-hop / LoCoMo 关系子集提升 — **已实现**（`src/engine/entity_graph/`） |
| **P1** | CAR RRF + `retrieval_mode` 配置 | §4.2 | P99 延迟仍 &lt;50ms — **已实现**（`use_rrf_fusion` + `retrieval_mode`：`hybrid`/`fingerprint_fast`/`vector_primary`/`graph_heavy`） |
| **P2** | Profile 时间线 + gRPC 字段 + dashboard | §4.4、§5.3 | PersonaMem 演化类 case 稳定 — **时间线/supersede 已实现**（`onEmuPreferenceRecorded` + graph `SUPERSEDES`） |
| **P3** | 巩固批处理编排 + 矛盾进 dashboard | §4.5 | 审计可追溯 — **已实现**（`runConsolidation` + `GRAPH_CONTRADICTION` 审计 + dashboard `/api/graph_audit`） |

**当前代码基线（2026-12-12）：** **P0 ✅** / **P1 ✅（score-weighted RRF）** / **P2 ✅（时间线+supersede）** / **P3 ✅（图谱巩固+矛盾审计）**。

对照跑分：
- L0：`benchmarks/run_ablation_compare.py` → `benchmark_results/ablation/ablation_comparison.json`（小集触顶，三档分数持平）
- L1：`--data-dir data/benchmarks/scaled --out-dir benchmarks/benchmark_results/ablation_scaled`（修复前纯 RRF 使 LoCoMo 从 ~0.78 掉到 ~0.45；score-weighted RRF 后回升至 ~0.76）

---

## 第八章 评测与架构的绑定

```mermaid
flowchart LR
    subgraph Data["数据集分层"]
        L0["L0 小集\ndata/benchmarks"]
        L1["L1 scaled\ndata/benchmarks/scaled"]
        L2["L2 学术/路采 📋"]
    end

    subgraph Run["运行"]
        SVC["neuromem_server"]
        RUN["run_benchmarks.py\n--disable-fallback"]
        DASH["dashboard_server"]
    end

    subgraph Gate["门禁"]
        SUM["benchmark_summary.json\nall_targets_met"]
    end

    L0 --> RUN
    L1 --> RUN
    RUN --> SVC
    RUN --> DASH
    RUN --> SUM
```

详见 [E2E_TEST_PLAN.md](./E2E_TEST_PLAN.md)。

---

## 第九章 架构决策记录（ADR）

### ADR-F01：不采用 Markdown Git 为记忆 SoR

- **背景：** gbrain 以 Markdown 为权威、DB 为检索副本。  
- **决策：** 车端以 **加密 SQLite EMU** 为 SoR；可选只读导出 JSON/Markdown 供离线分析。  
- **理由：** 车规 RAM/断电/合规删除要求；避免双写一致性风险。

### ADR-F02：图谱为增强层，不替代 EMU

- **决策：** Entity Graph 存实体与关系；情景内容仍在 EMU。  
- **理由：** 印迹生命周期、强度、行程链是座舱核心语义，图谱只做索引与多跳。

### ADR-F03：检索预算优先于召回极致

- **决策：** P99 &lt;50ms；Rerank 为可配置可选阶段。  
- **理由：** 驾驶场景延迟敏感；与 gbrain 桌面/服务器默认不同。

### ADR-F04：先架构文档、后 P0 代码

- **决策：** 本文件为 P0 开发的 SoT；实现 PR 须更新 §1.2 状态图例。  
- **理由：** 避免与现有 CAR/Profile 模块重复或冲突。

---

## 第十章 相关文档修订记录

| 文档 | 修订 |
|------|------|
| [ARCHITECTURE_SOURCE_OF_TRUTH.md](./ARCHITECTURE_SOURCE_OF_TRUTH.md) | 新建索引 |
| [10-Architecture-Blueprint.md](./10-Architecture-Blueprint.md) | 增加融合层引用 |
| [01-NeuroMem-AI-Ultimate-Architecture-Design.md](./01-NeuroMem-AI-Ultimate-Architecture-Design.md) | 增加演进章节引用 |
| [04-CAR](./04-Context-Aware-Retrieval-Engine-Detail-Design.md) | 增加 CAR v2 / 第四路规划 |
| [E2E_TEST_PLAN.md](./E2E_TEST_PLAN.md) | 链接至架构 SoT |

---

*下一步（代码）：按 §7 启动 P0 — `EntityGraph` 模块设计与 `fusion_ranker` 扩展；PR 前须将本章 §1.2 中对应条目标为 ✅。*
