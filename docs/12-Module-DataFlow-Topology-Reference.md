# NeuroMem-AI Ultimate：模块数据流拓扑参考手册

**文档编号：** NM-AI-ULT-MDFT-20260217  
**所属系统：** NeuroMem-AI Ultimate 座舱具身记忆操作系统  
**密级：** 内部公开  
**发布日期：** 2026年2月17日  
**版本：** v1.0  
**关联文档：** 01-架构设计方案、04-CAR引擎详设、10-架构设计蓝图、**16-Memory-OS-Fusion-Architecture（融合拓扑规划）**

---

## 第一章 文档概述

> **融合层（✅ P0）：** 运行时已具备 `entity_graph`（Entity Graph Layer），边：`emu_generator → entity_graph`、`entity_graph → fusion_ranker`（GraphBoost）。详见 [16-Memory-OS-Fusion-Architecture.md](./16-Memory-OS-Fusion-Architecture.md) §3.2、§6、§1.3。下文历史「20 模块 / 23 边」拓扑仍描述核心主干；图谱为增强召回通道，不替代 EMU SoR。

### 1.1 目的

本文档对 NeuroMem-AI Ultimate Runtime Dashboard 中展示的**模块数据流拓扑图**进行详细说明。拓扑图包含 **8 个功能层**、**20 个核心模块**、**23 条数据流边**，完整描绘了一次 `ProcessContext` 请求从输入到输出的全链路数据流动路径。

### 1.2 拓扑总览

```
┌─────────────────────────────────────────────────────────────────────────────────────┐
│                                                                                     │
│   感知层 Perception                                                                  │
│   ┌──────────────┐  ┌──────────────┐  ┌──────────────┐  ┌──────────────┐            │
│   │ UCO Validator │→│ Noise Pruner │→│ Attention    │→│ Snapshot     │            │
│   │              │  │              │  │ Gate         │  │ Manager      │            │
│   └──────────────┘  └──────────────┘  └──────────────┘  └──────┬───────┘            │
│                                                                 │                    │
│   工作层 Working Memory                                          │                    │
│                                                    ┌────────────┘                    │
│                  ┌──────────────────┐  ┌────────────┴───────┐                        │
│                  │ Multi-Scale      │→│ Central            │                        │
│                  │ Summarizer       │  │ Executive          │                        │
│                  └──────────────────┘  └──┬─────────────┬───┘                        │
│                                          │             │                             │
│   生命周期引擎 Lifecycle    ┌─────────────┘             │    CAR检索引擎 Retrieval     │
│   ┌──────────────┐        │                            │    ┌──────────────┐         │
│   │ EMU          │←───────┘                            ├──→│ Fingerprint  │         │
│   │ Generator    │                                     │    │ Matcher      │         │
│   └──────┬───────┘                                     │    └──────┬───────┘         │
│          │                                             │    ┌──────┴───────┐         │
│   用户画像 Profile                                      ├──→│ Keyword      │         │
│   ┌──────┴───────┐  ┌──────────────┐                   │    │ Searcher     │         │
│   │ Preference   │  │ Habit        │                   │    └──────┬───────┘         │
│   │ Manager      │  │ Profiler     │                   │    ┌──────┴───────┐         │
│   └──────┬───────┘  └──────┬───────┘                   └──→│ Vector       │         │
│   ┌──────┴───────┐  ┌──────┴───────┐                        │ Searcher     │         │
│   │ Preference   │  │ Relationship │                        └──────┬───────┘         │
│   │ Injector     │  │ Graph        │                               │                 │
│   └──────┬───────┘  └──────────────┘                   ┌───────────┘                 │
│          │                                             │                             │
│          │    融合排序 Fusion                            │                             │
│          │    ┌──────────────┐                          │                             │
│          └──→│ Fusion       │←─────────────────────────┘                             │
│              │ Ranker       │                                                        │
│              └──────┬───────┘                                                        │
│              ┌──────┴───────┐                                                        │
│              │ Context      │                                                        │
│              │ Compressor   │                                                        │
│              └──────┬───────┘                                                        │
│                     │                                                                │
│   元记忆引擎 Meta-Memory                                                              │
│   ┌──────────────┐  ┌──────────────┐  ┌──────────────┐                               │
│   │ Evidence     │→│ Trust        │→│ Confidence   │                               │
│   │ Checker      │  │ Weighter     │  │ Estimator    │                               │
│   └──────────────┘  └──────────────┘  └──────┬───────┘                               │
│                                              │                                       │
│   安全总线 Security Bus                        │                                       │
│   ┌──────────────┐                           │                                       │
│   │ Audit        │←──────────────────────────┘                                       │
│   │ Logger       │                                                                   │
│   └──────────────┘                                                                   │
│                                                                                     │
└─────────────────────────────────────────────────────────────────────────────────────┘
```

### 1.3 层次与颜色编码

| 层次 | 英文标识 | 颜色 | 模块数量 | 职责概述 |
|------|---------|------|---------|---------|
| 感知层 | `perception` | 🔵 `#3B82F6` | 4 | UCO 输入校验、噪声过滤、注意力门控、快照管理 |
| 工作层 | `working` | 🟢 `#10B981` | 2 | 多尺度摘要、中央执行决策路由 |
| 生命周期引擎 | `ltm_lifecycle` | 🟡 `#F59E0B` | 1 | EMU 生成与记忆印迹生命周期管理 |
| CAR 检索引擎 | `ltm_retrieval` | 🟣 `#8B5CF6` | 5 | 三路并行检索 + 融合排序 + 上下文压缩 |
| 用户画像引擎 | `ltm_profile` | 🟠 `#F97316` | 4 | 偏好管理、习惯画像、关系图谱、偏好注入 |
| 元记忆引擎 | `meta_memory` | 🔴 `#EF4444` | 3 | 证据校验、信任加权、置信度评估 |
| 安全总线 | `security` | 🔷 `#1E40AF` | 1 | 审计日志记录 |

---

## 第二章 感知层（Perception Layer）

感知层是系统的"感觉皮层"，负责接收、校验、过滤和缓存外部输入的 UCO（统一上下文对象），确保只有高质量、任务相关的信息进入后续处理流程。

### 2.1 UCO Validator（UCO 校验器）

| 属性 | 值 |
|------|-----|
| **模块标识** | `uco_validator` |
| **所属层** | 感知层（Perception） |
| **上游输入** | 外部系统提交的 UCO v3.0 JSON |
| **下游输出** | → Noise Pruner |
| **数据流类型** | 顺序（sequential） |

**功能描述：**

UCO Validator 是系统的第一道防线，负责对输入的 UCO JSON 进行严格的结构化校验。它确保每一条进入系统的上下文数据都符合 UCO v3.0 Schema 规范，防止格式错误或恶意数据污染记忆系统。

**核心能力：**

- **Schema 校验**：验证 JSON 结构是否符合 UCO v3.0 规范，包括必填字段检查、类型校验、枚举值范围验证
- **字段完整性检查**：确保 `timestamp`、`user_id`、`parsed_action` 等关键字段存在且非空
- **版本兼容**：支持 UCO v2.x → v3.0 的向前兼容解析，自动填充缺失的新增字段默认值
- **安全过滤**：检测并拒绝超长字段（防止缓冲区溢出）、非法字符注入

**性能指标：**

| 指标 | 目标值 |
|------|-------|
| 校验延迟 | < 0.5ms |
| 内存占用 | < 64KB |
| 错误拒绝率 | 100%（格式错误 UCO） |

**关键实现：** `src/perception/uco_validator.cpp`

---

### 2.2 Noise Pruner（噪声修剪器）

| 属性 | 值 |
|------|-----|
| **模块标识** | `noise_pruner` |
| **所属层** | 感知层（Perception） |
| **上游输入** | ← UCO Validator |
| **下游输出** | → Attention Gate |
| **数据流类型** | 顺序（sequential） |

**功能描述：**

Noise Pruner 模拟人类感觉系统的"习惯化"机制——对重复、微小的刺激自动降低敏感度。它抑制传感器瞬时抖动和环境噪声，避免无意义的微小变化触发不必要的记忆编码。

**核心能力：**

- **温度抖动抑制**：当座舱温度变化 < 0.5°C 时，视为传感器噪声，不触发新的记忆编码
- **光照突变过滤**：过滤进出隧道等瞬时光照变化（持续 < 3 秒的变化被忽略）
- **情绪噪声平滑**：对情绪状态应用指数移动平均（EMA），避免瞬时情绪波动影响记忆强度
- **速度抖动过滤**：低速行驶时（< 5km/h）的速度微小波动不触发状态变更
- **重复意图去重**：连续相同的 `parsed_action` 在 30 秒内仅保留首次

**性能指标：**

| 指标 | 目标值 |
|------|-------|
| 处理延迟 | < 0.3ms |
| 噪声过滤率 | 约 15-30%（典型驾驶场景） |
| 误过滤率 | < 1%（真实意图不被过滤） |

**关键实现：** `src/perception/noise_pruner.cpp`

---

### 2.3 Attention Gate（注意力门控）

| 属性 | 值 |
|------|-----|
| **模块标识** | `attention_gate` |
| **所属层** | 感知层（Perception） |
| **上游输入** | ← Noise Pruner |
| **下游输出** | → Snapshot Manager |
| **数据流类型** | 顺序（sequential） |

**功能描述：**

Attention Gate 模拟人类注意力系统的"选择性注意"机制。根据当前任务类型（`parsed_action`），动态选择与任务相关的 UCO 字段，裁剪无关信息，降低后续处理的数据量和计算开销。

**核心能力：**

- **任务相关过滤**：根据 12 种 `ParsedAction` 类型，定义每种任务的相关字段集合。例如：
  - `CLIMATE_ADJUST` → 关注 `cabin.temperature_c`、`cabin.humidity_pct`、`passengers`
  - `NAVIGATION` → 关注 `location.geo_cluster`、`location.poi_nearby`、`vehicle_state.speed_kmh`
  - `MEDIA_CONTROL` → 关注 `bluetooth_connected`、`current_app`
- **字段裁剪**：移除与当前任务无关的 UCO 字段，减少下游处理的数据量
- **优先级排序**：对保留的字段按任务相关性排序，确保最重要的信息优先处理

**性能指标：**

| 指标 | 目标值 |
|------|-------|
| 处理延迟 | < 0.2ms |
| 字段裁剪率 | 约 40-60%（取决于任务类型） |

**关键实现：** `src/perception/attention_gate.cpp`

---

### 2.4 Snapshot Manager（快照管理器）

| 属性 | 值 |
|------|-----|
| **模块标识** | `snapshot_manager` |
| **所属层** | 感知层（Perception） |
| **上游输入** | ← Attention Gate |
| **下游输出** | → Multi-Scale Summarizer |
| **数据流类型** | 顺序（sequential） |

**功能描述：**

Snapshot Manager 是感知层的"感觉记忆缓冲区"，维护多层级的 UCO 快照，为工作记忆层提供不同时间粒度的上下文视图。它实现了 Atkinson-Shiffrin 模型中"感觉记忆"到"短时记忆"的转换。

**核心能力：**

- **三级快照缓存**：
  - **L1（即时）**：保留最近 1 条完整 UCO（当前会话上下文）
  - **L2（短期）**：保留最近 3 条 UCO 的摘要（约 10 分钟窗口）
  - **L3（中期）**：保留最近 1 小时的主题摘要（关键事件序列）
- **自动淘汰**：当新 UCO 到达时，自动将旧的 L1 降级为 L2 摘要，L2 超出窗口后降级为 L3 主题
- **多尺度上下文输出**：为 Multi-Scale Summarizer 提供不同粒度的上下文数据

**性能指标：**

| 指标 | 目标值 |
|------|-------|
| 快照更新延迟 | < 0.1ms |
| 内存占用 | < 256KB（三级缓存总计） |

**关键实现：** `src/perception/snapshot_manager.cpp`

---

## 第三章 工作层（Working Memory Layer）

工作层模拟人类前额叶皮层的"工作记忆"功能，负责整合多尺度上下文信息并做出决策路由——决定当前请求应走"技能快速通道"、"CAR 检索通道"还是"认知卸载通道"。

### 3.1 Multi-Scale Summarizer（多尺度摘要器）

| 属性 | 值 |
|------|-----|
| **模块标识** | `multi_scale_summarizer` |
| **所属层** | 工作层（Working Memory） |
| **上游输入** | ← Snapshot Manager |
| **下游输出** | → Central Executive |
| **数据流类型** | 顺序（sequential） |

**功能描述：**

Multi-Scale Summarizer 将 Snapshot Manager 提供的多级快照整合为统一的工作记忆上下文。它实现了 Baddeley 工作记忆模型中的"语音环路"和"视空间画板"功能——将不同时间尺度的信息压缩为紧凑的决策上下文。

**核心能力：**

- **三尺度整合**：
  - **1 轮完整**：当前 UCO 的完整信息（用于精确匹配）
  - **5 轮关键事件**：最近 5 次交互的关键动作序列（用于模式识别）
  - **1 小时主题**：当前行程的主题摘要（用于场景理解）
- **情绪标签附加**：在摘要中嵌入当前情绪状态标签，影响后续记忆编码强度
- **Token 预算控制**：确保输出的工作记忆上下文 < 200 tokens，降低 LLM 推理成本

**性能指标：**

| 指标 | 目标值 |
|------|-------|
| 摘要生成延迟 | < 0.5ms |
| 输出 Token 数 | < 200 tokens |

**关键实现：** `src/working_memory/multi_scale_summarizer.cpp`

---

### 3.2 Central Executive（中央执行模拟器）

| 属性 | 值 |
|------|-----|
| **模块标识** | `central_executive` |
| **所属层** | 工作层（Working Memory） |
| **上游输入** | ← Multi-Scale Summarizer |
| **下游输出** | → EMU Generator（顺序）、→ Fingerprint Matcher / Keyword Searcher / Vector Searcher（并行） |
| **数据流类型** | 顺序 + 并行分发 |

**功能描述：**

Central Executive 是系统的"决策中枢"，模拟人类前额叶的中央执行功能。它根据当前上下文和历史记忆，决定请求的处理路径，是整个数据流的关键分叉点。

**核心能力：**

- **四路决策路由**：
  - **技能快速通道（Skill Fast Path）**：当情境指纹精确匹配已有技能原型且置信度 > 0.9 时，跳过检索直接执行，P99 < 10ms
  - **预测误差通道（Prediction Error）**：当用户行为与预期不符时，触发 CAR 检索以获取更多上下文
  - **正常检索通道（Normal Retrieval）**：标准的三路并行检索流程
  - **认知卸载通道（Cognitive Offloading）**：知识类问题直接查询车辆手册/FAQ
- **情境指纹生成**：基于 `parsed_action`、`time_bin`、`geo_cluster`、`passenger_count` 生成 FNV-1a 哈希指纹，用于快速匹配
- **任务类型识别**：将请求分类为 6 种任务类型（对话式回忆、视觉回忆、领域仲裁、主动服务、跨会话延续、异常恢复）

**性能指标：**

| 指标 | 目标值 |
|------|-------|
| 决策延迟 | < 0.3ms |
| 技能快速通道 P99 | < 10ms（端到端） |

**关键实现：** `src/working_memory/central_executive.cpp`

---

## 第四章 生命周期引擎（Engram Lifecycle Engine）

### 4.1 EMU Generator（事件记忆单元生成器）

| 属性 | 值 |
|------|-----|
| **模块标识** | `emu_generator` |
| **所属层** | 生命周期引擎（LTM Lifecycle） |
| **上游输入** | ← Central Executive |
| **下游输出** | → Preference Manager（顺序）、→ Habit Profiler / Relationship Graph（并行） |
| **数据流类型** | 顺序 + 并行分发 |

**功能描述：**

EMU Generator 是记忆印迹的"海马体编码器"，负责将经过感知层和工作层处理的 UCO 转化为结构化的事件记忆单元（EMU）。每个 EMU 是系统中最小的记忆原子，包含完整的情境锚点和可执行动作。

**核心能力：**

- **UCO → EMU 转换**：从过滤后的 UCO 中提取关键信息，生成包含以下要素的 EMU：
  - **事件类型**：12 种 `ParsedAction` 分类
  - **情境快照**：位置聚类、时间分桶、座舱温度、乘客数量、驾驶员情绪、压力水平
  - **动作记录**：具体执行的动作类型和参数值
  - **情境指纹**：用于快速匹配的 FNV-1a 哈希值
  - **语义嵌入**：64 维向量表示，用于语义相似度检索
- **强度初始化**：根据事件重要性和情绪状态设置初始记忆强度
  - 基础强度：0.5
  - 情绪增强：`frustrated`/`angry` 时 +0.1（模拟杏仁核情绪增强编码）
  - 用户主动操作：+0.05
- **行程链绑定**：将 EMU 关联到当前 `trip_chain_id`，支撑后续的行程级聚类

**性能指标：**

| 指标 | 目标值 |
|------|-------|
| EMU 生成延迟 | < 0.5ms |
| 单个 EMU 内存占用 | < 2KB |

**关键实现：** `src/engram_lifecycle/emu_generator.cpp`

**关联的生命周期组件（非拓扑图模块，但与 EMU Generator 紧密协作）：**

- **State Machine（8 态状态机）**：管理 EMU 的生命周期状态转换（EMU_CREATED → CONSOLIDATING → SMK_FORMED → ACTIVE → REINFORCED → SKILL_PROMOTED → DECAYING → FORGOTTEN）
- **Strength Updater（强度更新器）**：根据用户反馈和时间衰减更新记忆强度
- **DBSCAN Reorganizer（重组器）**：对同一行程链的 EMU 进行 4 维特征聚类（eps=0.3, minPts=3）
- **SMK Builder（场景记忆构建器）**：将聚类结果转化为场景记忆库（SMK）

---

## 第五章 用户画像引擎（User Profile Engine）

用户画像引擎从 EMU 和 SMK 中提取用户偏好、习惯和社交关系，构建持续演进的用户画像，并将画像信息注入 CAR 检索流程以提升个性化检索质量。

### 5.1 Preference Manager（偏好管理器）

| 属性 | 值 |
|------|-----|
| **模块标识** | `preference_manager` |
| **所属层** | 用户画像引擎（LTM Profile） |
| **上游输入** | ← EMU Generator |
| **下游输出** | → Preference Injector |
| **数据流类型** | 顺序（sequential） |

**功能描述：**

Preference Manager 负责从 EMU 中提取和管理用户偏好。它使用指数移动平均（EMA）算法增量更新偏好值，支持偏好的时间演化和冲突检测。

**核心能力：**

- **偏好提取**：从每个 EMU 的动作记录中提取偏好信号（如"空调温度偏好 22°C"）
- **EMA 增量更新**：使用 α=0.3 的指数移动平均平滑偏好值，避免单次异常操作覆盖长期偏好
- **偏好冲突检测**：当新偏好与已有 SMK 中的偏好冲突时（如"夏天喜欢 22°C" vs "冬天喜欢 26°C"），触发冲突解决机制
- **偏好演化追踪**：记录偏好的时间序列变化，支持 LongMemEval 基准中的偏好演化测试

**关键实现：** `src/user_profile/user_profile_engine.cpp`

---

### 5.2 Habit Profiler（习惯画像器）

| 属性 | 值 |
|------|-----|
| **模块标识** | `habit_profiler` |
| **所属层** | 用户画像引擎（LTM Profile） |
| **上游输入** | ← EMU Generator |
| **下游输出** | → Preference Injector |
| **数据流类型** | 并行（parallel，与 Preference Manager 并行执行） |

**功能描述：**

Habit Profiler 从 EMU 序列中识别用户的行为习惯模式。它分析"时段 × 场景"的二维矩阵，发现用户在特定时间和地点的重复行为模式。

**核心能力：**

- **时段 × 场景矩阵**：构建 4 个时段（凌晨/上午/下午/晚上）× N 个场景（通勤/出游/接送等）的行为频率矩阵
- **习惯识别**：当某个"时段 × 场景 × 动作"组合的出现频率超过阈值时，识别为稳定习惯
- **习惯强度评估**：基于出现频率和最近执行时间计算习惯强度
- **主要驾驶模式识别**：识别用户的主要驾驶模式（如"工作日通勤型"、"周末出游型"）

**关键实现：** `src/user_profile/user_profile_engine.cpp`

---

### 5.3 Relationship Graph（关系图谱）

| 属性 | 值 |
|------|-----|
| **模块标识** | `relationship_graph` |
| **所属层** | 用户画像引擎（LTM Profile） |
| **上游输入** | ← EMU Generator |
| **下游输出** | （内部数据，供 Preference Injector 使用） |
| **数据流类型** | 并行（parallel，与 Preference Manager 并行执行） |

**功能描述：**

Relationship Graph 从 UCO 中的乘客信息构建用户的社交关系图谱。它识别常见的乘客组合和角色关系，为个性化服务提供社交上下文。

**核心能力：**

- **乘客角色识别**：从 UCO 的 `passengers` 字段中识别乘客角色（配偶、子女、同事等）
- **同乘频率统计**：统计不同乘客组合的同乘频率，识别常见出行模式
- **关系强度计算**：基于同乘频率和交互历史计算关系强度
- **场景关联**：将乘客组合与特定场景关联（如"接送孩子"场景总是有 `child` 角色）

**关键实现：** `src/user_profile/user_profile_engine.cpp`

---

### 5.4 Preference Injector（偏好注入器）

| 属性 | 值 |
|------|-----|
| **模块标识** | `preference_injector` |
| **所属层** | 用户画像引擎（LTM Profile） |
| **上游输入** | ← Preference Manager、← Habit Profiler |
| **下游输出** | → Fusion Ranker |
| **数据流类型** | 合并（merge）→ 顺序（sequential） |

**功能描述：**

Preference Injector 是用户画像引擎与 CAR 检索引擎的桥梁。它将用户偏好、习惯和关系信息注入到检索融合排序过程中，通过偏好加权提升个性化检索质量。

**核心能力：**

- **偏好上下文构建**：整合 Preference Manager、Habit Profiler、Relationship Graph 的输出，构建统一的偏好上下文
- **CAR 偏好注入**：将偏好上下文传递给 Fusion Ranker，通过 `preference_boost = 1.2` 的加权因子提升与用户偏好匹配的检索结果排名
- **场景适配**：根据当前场景（通勤/出游/接送等）动态调整偏好权重

**关键实现：** `src/user_profile/user_profile_engine.cpp`

---

## 第六章 CAR 检索引擎（Context-Aware Retrieval Engine）

CAR 检索引擎是系统的"回忆中枢"，通过三路并行检索从长时记忆中精准检索相关记忆，并经过融合排序和上下文压缩后输出紧凑的决策上下文。

### 6.1 Fingerprint Matcher（指纹匹配器）

| 属性 | 值 |
|------|-----|
| **模块标识** | `fingerprint_matcher` |
| **所属层** | CAR 检索引擎（LTM Retrieval） |
| **上游输入** | ← Central Executive（并行通道 1） |
| **下游输出** | → Fusion Ranker（合并） |
| **数据流类型** | 并行（parallel） |

**功能描述：**

Fingerprint Matcher 是三路检索中最快的通道，通过哈希精确匹配实现 O(1) 的情境指纹查找。它优先匹配技能原型和场景记忆，是"技能快速通道"的核心组件。

**核心能力：**

- **哈希精确匹配**：使用 `unordered_map` 实现 O(1) 的指纹查找
- **三级优先级**：
  1. **技能原型**（最高优先级）：精确匹配返回 score=1.0
  2. **场景记忆（SMK）**：精确匹配返回 score=1.0
  3. **事件记忆（EMU）**：精确匹配返回 score=0.9，仅返回最近 3 条
- **强度过滤**：仅返回 `engramStrength >= 0.7` 的记忆（技能快速通道门槛）
- **增量更新**：支持实时添加/删除/更新指纹条目

**性能指标：**

| 指标 | 目标值 |
|------|-------|
| 匹配延迟 | < 1ms |
| 内存占用 | < 1MB（10,000 条记忆） |

**关键实现：** `src/car_retrieval/fingerprint_matcher.cpp`

---

### 6.2 Keyword Searcher（关键词检索器）

| 属性 | 值 |
|------|-----|
| **模块标识** | `keyword_searcher` |
| **所属层** | CAR 检索引擎（LTM Retrieval） |
| **上游输入** | ← Central Executive（并行通道 2） |
| **下游输出** | → Fusion Ranker（合并） |
| **数据流类型** | 并行（parallel） |

**功能描述：**

Keyword Searcher 基于 SQLite FTS5 全文检索引擎，提供精确的关键词锚点匹配能力。它擅长处理包含具体地名、动作类型、场景描述等精确文本的检索请求。

**核心能力：**

- **FTS5 全文索引**：对 EMU 的 `raw_text`、`event_type`、`geo_cluster`、`action_type` 等字段建立全文索引
- **BM25 排序**：使用 BM25 算法对检索结果进行相关性排序，并归一化至 [0, 1]
- **线程安全**：使用 `thread_local` SQLite 连接，避免多线程并发时的 WAL 锁竞争
- **增量索引**：支持实时添加/删除/更新索引条目
- **强度加权**：检索结果的最终得分 = BM25 得分 × 记忆强度

**性能指标：**

| 指标 | 目标值 |
|------|-------|
| 检索延迟 | < 5ms |
| 索引内存占用 | < 5MB（10,000 条记忆） |

**关键实现：** `src/car_retrieval/keyword_searcher.cpp`

---

### 6.3 Vector Searcher（向量检索器）

| 属性 | 值 |
|------|-----|
| **模块标识** | `vector_searcher` |
| **所属层** | CAR 检索引擎（LTM Retrieval） |
| **上游输入** | ← Central Executive（并行通道 3） |
| **下游输出** | → Fusion Ranker（合并） |
| **数据流类型** | 并行（parallel） |

**功能描述：**

Vector Searcher 基于 FAISS 向量索引引擎，提供语义相似度检索能力。它将 EMU 的语义嵌入（64 维向量）存储在 FAISS 索引中，支持基于语义相似度的模糊匹配。

**核心能力：**

- **64 维语义嵌入**：每个 EMU 生成 64 维的 FNV-1a 哈希嵌入向量
- **FAISS 索引**：使用 FAISS 的 Flat（小规模）或 IVF-PQ（大规模）索引结构
- **余弦相似度**：使用内积（归一化后等价于余弦相似度）计算语义相似度
- **自适应跳过**：当 Fingerprint Matcher 或 Keyword Searcher 已返回足够结果时，跳过向量检索以节省计算资源（PT-PERF-002 优化）
- **强度加权**：检索结果的最终得分 = 向量相似度 × 记忆强度

**性能指标：**

| 指标 | 目标值 |
|------|-------|
| 检索延迟 | < 30ms |
| 索引内存占用 | < 8MB（10,000 条记忆） |

**关键实现：** `src/car_retrieval/vector_searcher.cpp`

---

### 6.4 Fusion Ranker（融合排序器）

| 属性 | 值 |
|------|-----|
| **模块标识** | `fusion_ranker` |
| **所属层** | CAR 检索引擎（LTM Retrieval） |
| **上游输入** | ← Fingerprint Matcher / Keyword Searcher / Vector Searcher（合并）、← Preference Injector |
| **下游输出** | → Context Compressor |
| **数据流类型** | 合并（merge）→ 顺序（sequential） |

**功能描述：**

Fusion Ranker 是三路检索结果的"汇聚点"，负责将来自不同通道的检索结果进行动态权重融合排序，输出统一的排序结果列表。

**核心能力：**

- **动态权重融合**：`score = α·VectorScore + β·KeywordScore + γ·FingerprintScore`
  - 权重根据任务类型动态调整：
    - 对话式回忆：α=0.4, β=0.3, γ=0.3
    - 主动服务：α=0.3, β=0.2, γ=0.5（偏重指纹精确匹配）
    - 跨会话延续：α=0.5, β=0.3, γ=0.2（偏重语义相似度）
- **强度加权**：融合得分 × 记忆强度，确保高强度记忆优先返回
- **状态过滤**：仅返回 `ACTIVE`、`REINFORCED`、`SKILL_PROMOTED` 状态的记忆
- **偏好加权**：接收 Preference Injector 的偏好上下文，对匹配用户偏好的结果施加 1.2x boost
- **情境感知融合**：根据当前情境快照（位置、时间、乘客等）调整融合权重，实现 PersonaMem 多场景差异化

**性能指标：**

| 指标 | 目标值 |
|------|-------|
| 融合排序延迟 | < 2ms |
| 输出结果数 | Top-K（默认 K=3） |

**关键实现：** `src/car_retrieval/fusion_ranker.cpp`

---

### 6.5 Context Compressor（上下文压缩器）

| 属性 | 值 |
|------|-----|
| **模块标识** | `context_compressor` |
| **所属层** | CAR 检索引擎（LTM Retrieval） |
| **上游输入** | ← Fusion Ranker |
| **下游输出** | → Evidence Checker |
| **数据流类型** | 顺序（sequential） |

**功能描述：**

Context Compressor 将融合排序后的 Top-K 检索结果压缩为紧凑的上下文片段，降低 LLM 推理的 Token 消耗。每条结果附带溯源标识，支持元记忆引擎的证据校验。

**核心能力：**

- **Top-3 片段提取**：从排序结果中提取最相关的 3 条记忆片段
- **Token 预算控制**：确保压缩后的上下文总量 < 200 tokens
- **溯源标识**：每条片段附带 `source_reference`（EMU ID / SMK ID / Skill ID），支持证据链追溯
- **证据链构建**：为每条检索结果构建证据链条目（来源类型、支持计数、信任得分）

**性能指标：**

| 指标 | 目标值 |
|------|-------|
| 压缩延迟 | < 1ms |
| 输出 Token 数 | < 200 tokens |

**关键实现：** `src/car_retrieval/context_compressor.cpp`

---

## 第七章 元记忆引擎（Meta-Memory Engine）

元记忆引擎模拟人类的"元认知"能力——对自身记忆的可靠性进行评估。它通过证据校验、信任加权和置信度评估，确保系统输出的建议具有可解释性和可信度。

### 7.1 Evidence Checker（证据校验器）

| 属性 | 值 |
|------|-----|
| **模块标识** | `evidence_checker` |
| **所属层** | 元记忆引擎（Meta-Memory） |
| **上游输入** | ← Context Compressor |
| **下游输出** | → Trust Weighter |
| **数据流类型** | 顺序（sequential） |

**功能描述：**

Evidence Checker 对检索结果进行证据一致性校验，检测不同记忆来源之间的冲突和矛盾。它是 HaluMem 反幻觉防御管线的第一道关卡。

**核心能力：**

- **时序一致性检查**：验证检索结果的时间顺序是否合理，检测"时间穿越"类幻觉
- **偏好演化检测**：识别用户偏好随时间的变化（如"去年喜欢 24°C，今年改为 22°C"），优先采用最新偏好
- **冲突类型分类**：
  - **时序覆盖（Temporal Override）**：新偏好覆盖旧偏好，仅惩罚旧来源
  - **情境依赖（Context Dependent）**：不同情境下的不同偏好（如夏天 vs 冬天），不视为冲突
  - **真实冲突（True Conflict）**：同一情境下的矛盾记忆，触发信任惩罚
- **冲突源标记**：标记冲突的记忆来源 ID，传递给 Trust Weighter 进行惩罚

**关键实现：** `src/meta_memory/evidence_checker.cpp`

---

### 7.2 Trust Weighter（信任加权器）

| 属性 | 值 |
|------|-----|
| **模块标识** | `trust_weighter` |
| **所属层** | 元记忆引擎（Meta-Memory） |
| **上游输入** | ← Evidence Checker |
| **下游输出** | → Confidence Estimator |
| **数据流类型** | 顺序（sequential） |

**功能描述：**

Trust Weighter 根据记忆来源类型和证据校验结果，对检索结果施加差异化的信任权重。不同来源的记忆具有不同的可信度基线。

**核心能力：**

- **来源信任基线**：
  - **Skill 原型**：信任度 1.0（经过多次验证的稳定记忆）
  - **SMK 场景记忆**：信任度 0.85（经过聚类巩固的记忆）
  - **EMU 事件记忆**：信任度 0.7（单次事件记忆）
  - **语义记忆**：信任度 0.6（外部知识来源）
- **冲突惩罚**：对 Evidence Checker 标记的冲突来源施加信任惩罚（降低 30-50%）
- **HMAC 完整性验证**：验证记忆数据的 HMAC 签名，检测篡改
- **强度衰减因子**：低强度记忆的信任度进一步降低

**关键实现：** `src/meta_memory/trust_weighter.cpp`

---

### 7.3 Confidence Estimator（置信度评估器）

| 属性 | 值 |
|------|-----|
| **模块标识** | `confidence_estimator` |
| **所属层** | 元记忆引擎（Meta-Memory） |
| **上游输入** | ← Trust Weighter |
| **下游输出** | → Audit Logger |
| **数据流类型** | 顺序（sequential） |

**功能描述：**

Confidence Estimator 是元记忆引擎的最终输出模块，综合信任加权结果和一致性校验结果，计算最终的置信度得分，并生成可解释的建议动作。它是 HaluMem 反幻觉防御管线的最后一道关卡。

**核心能力：**

- **置信度计算**：综合以下因素计算最终置信度 [0.0, 1.0]：
  - 信任加权后的检索结果得分
  - 证据一致性得分
  - 来源多样性得分（多个独立来源支持同一结论时置信度更高）
- **反幻觉防御**：
  - **幻觉检测**：当置信度 < 0.5 或证据链为空时，标记为潜在幻觉
  - **拒绝机制**：当 `shouldReject = true` 时，系统拒绝输出建议，返回"信息不足"
  - **降级输出**：当置信度处于灰色区间（0.5-0.7）时，输出带有警告的建议
- **建议动作构建**：生成 `SuggestedAction`，包含：
  - `actionType`：建议执行的动作类型
  - `confidence`：置信度得分
  - `explanation`：可解释的推理说明
  - `evidenceChain`：证据链（来源 ID、来源类型、支持计数、信任得分）
  - `retrievalLatency`：检索延迟
  - `contextTokensUsed`：使用的上下文 Token 数

**性能指标：**

| 指标 | 目标值 |
|------|-------|
| 评估延迟 | < 1ms |
| HaluMem 召回率 | ≥ 90.04% |

**关键实现：** `src/meta_memory/confidence_estimator.cpp`

---

## 第八章 安全总线（Security Bus）

### 8.1 Audit Logger（审计日志器）

| 属性 | 值 |
|------|-----|
| **模块标识** | `audit_logger` |
| **所属层** | 安全总线（Security） |
| **上游输入** | ← Confidence Estimator |
| **下游输出** | 持久化审计日志文件 |
| **数据流类型** | 顺序（sequential） |

**功能描述：**

Audit Logger 是安全总线的核心组件，负责记录系统中所有关键操作的审计日志。它确保每一次记忆的创建、修改、删除、检索和决策都有完整的审计轨迹，满足 ISO 26262 功能安全和 GDPR/个保法合规要求。

**核心能力：**

- **生命周期审计**：记录 EMU 状态转换（如 `EMU_CREATED → CONSOLIDATING → SMK_FORMED`）
- **访问审计**：记录每次记忆检索和数据导出操作
- **反馈审计**：记录用户反馈（接受/拒绝/修改）及其对记忆强度的影响
- **安全事件审计**：记录 HMAC 验证失败、加密异常等安全事件
- **合规清除审计**：记录 GDPR 数据删除请求的执行情况
- **结构化日志格式**：每条日志包含时间戳、操作类型、用户 ID、详细信息
- **异步写入**：使用缓冲写入机制，避免日志 I/O 阻塞主处理流程

**安全总线的其他组件（非拓扑图模块，但与 Audit Logger 协作）：**

- **Privacy Controller（隐私控制器）**：用户 ID 匿名化、数据脱敏
- **Trip Flusher（行程固化器）**：行程结束时将内存中的 EMU 持久化到加密存储
- **HMAC Verifier（完整性校验器）**：基于 HMAC-SHA256 的数据完整性验证
- **Encrypted Storage（加密存储）**：AES-256-GCM 加密的文件存储

**关键实现：** `src/security/audit_logger.cpp`

---

## 第九章 数据流边定义

### 9.1 完整边列表

拓扑图中共定义 **23 条数据流边**，分为三种类型：

| 边类型 | 含义 | 视觉样式 |
|-------|------|---------|
| **sequential** | 顺序执行，上游完成后触发下游 | 实线箭头 |
| **parallel** | 并行执行，上游同时触发多个下游 | 虚线箭头 |
| **merge** | 合并执行，多个上游结果汇聚到下游 | 实线箭头（多入一出） |

### 9.2 边详细定义

| # | 起始模块 | 目标模块 | 类型 | 说明 |
|---|---------|---------|------|------|
| 1 | UCO Validator | Noise Pruner | sequential | 校验通过后进入噪声过滤 |
| 2 | Noise Pruner | Attention Gate | sequential | 过滤后进入注意力门控 |
| 3 | Attention Gate | Snapshot Manager | sequential | 裁剪后更新快照缓存 |
| 4 | Snapshot Manager | Multi-Scale Summarizer | sequential | 快照输入多尺度摘要 |
| 5 | Multi-Scale Summarizer | Central Executive | sequential | 摘要输入决策路由 |
| 6 | Central Executive | EMU Generator | sequential | 决策后触发 EMU 生成 |
| 7 | Central Executive | Fingerprint Matcher | parallel | 并行触发指纹检索 |
| 8 | Central Executive | Keyword Searcher | parallel | 并行触发关键词检索 |
| 9 | Central Executive | Vector Searcher | parallel | 并行触发向量检索 |
| 10 | Fingerprint Matcher | Fusion Ranker | merge | 指纹结果汇入融合排序 |
| 11 | Keyword Searcher | Fusion Ranker | merge | 关键词结果汇入融合排序 |
| 12 | Vector Searcher | Fusion Ranker | merge | 向量结果汇入融合排序 |
| 13 | Fusion Ranker | Context Compressor | sequential | 排序后进入上下文压缩 |
| 14 | Context Compressor | Evidence Checker | sequential | 压缩后进入证据校验 |
| 15 | Evidence Checker | Trust Weighter | sequential | 校验后进入信任加权 |
| 16 | Trust Weighter | Confidence Estimator | sequential | 加权后进入置信度评估 |
| 17 | Confidence Estimator | Audit Logger | sequential | 评估后记录审计日志 |
| 18 | EMU Generator | Preference Manager | sequential | EMU 生成后更新偏好 |
| 19 | EMU Generator | Habit Profiler | parallel | EMU 生成后并行更新习惯 |
| 20 | EMU Generator | Relationship Graph | parallel | EMU 生成后并行更新关系 |
| 21 | Preference Manager | Preference Injector | sequential | 偏好传递给注入器 |
| 22 | Habit Profiler | Preference Injector | merge | 习惯结果合并到注入器 |
| 23 | Preference Injector | Fusion Ranker | sequential | 偏好注入融合排序 |

### 9.3 关键数据流路径

#### 路径 A：完整 ProcessContext 主路径

```
UCO Validator → Noise Pruner → Attention Gate → Snapshot Manager
→ Multi-Scale Summarizer → Central Executive → EMU Generator
→ [Preference Manager → Preference Injector] → Fusion Ranker
→ Context Compressor → Evidence Checker → Trust Weighter
→ Confidence Estimator → Audit Logger
```

**并行分支：**
- Central Executive →→→ Fingerprint Matcher / Keyword Searcher / Vector Searcher →→→ Fusion Ranker
- EMU Generator →→→ Habit Profiler / Relationship Graph →→→ Preference Injector

#### 路径 B：技能快速通道（Skill Fast Path）

```
UCO Validator → Noise Pruner → Attention Gate → Snapshot Manager
→ Multi-Scale Summarizer → Central Executive → [直接返回，跳过后续所有模块]
```

**触发条件：** 情境指纹精确匹配已有技能原型且置信度 > 0.9  
**端到端延迟：** P99 < 10ms

#### 路径 C：RetrieveMemory 检索路径

```
[Fingerprint Matcher ∥ Keyword Searcher ∥ Vector Searcher] → Fusion Ranker
→ Context Compressor → Evidence Checker → Trust Weighter
→ Confidence Estimator → Audit Logger
```

---

## 第十章 Dashboard 拓扑可视化说明

### 10.1 Canvas 布局参数

| 参数 | 值 | 说明 |
|------|-----|------|
| Canvas 宽度 | 1200px | HTML `<canvas>` 元素宽度 |
| Canvas 高度 | 720px | HTML `<canvas>` 元素高度 |
| 节点宽度 | 120px | `NODE_WIDTH` 常量 |
| 节点高度 | 36px | `NODE_HEIGHT` 常量 |
| 粒子大小 | 5px | `PARTICLE_SIZE` 常量 |
| 粒子拖尾长度 | 12 帧 | `PARTICLE_TRAIL_LENGTH` 常量 |

### 10.2 节点坐标映射

| 模块 | X 坐标 | Y 坐标 | 所属层 |
|------|--------|--------|-------|
| UCO Validator | 60 | 55 | 感知层 |
| Noise Pruner | 240 | 55 | 感知层 |
| Attention Gate | 420 | 55 | 感知层 |
| Snapshot Manager | 600 | 55 | 感知层 |
| Multi-Scale Summarizer | 200 | 155 | 工作层 |
| Central Executive | 480 | 155 | 工作层 |
| EMU Generator | 60 | 275 | 生命周期引擎 |
| Preference Manager | 60 | 375 | 用户画像 |
| Habit Profiler | 200 | 375 | 用户画像 |
| Relationship Graph | 200 | 455 | 用户画像 |
| Preference Injector | 60 | 455 | 用户画像 |
| Fingerprint Matcher | 420 | 275 | CAR 检索 |
| Keyword Searcher | 600 | 275 | CAR 检索 |
| Vector Searcher | 780 | 275 | CAR 检索 |
| Fusion Ranker | 600 | 375 | CAR 检索 |
| Context Compressor | 600 | 455 | CAR 检索 |
| Evidence Checker | 420 | 545 | 元记忆 |
| Trust Weighter | 600 | 545 | 元记忆 |
| Confidence Estimator | 780 | 545 | 元记忆 |
| Audit Logger | 600 | 635 | 安全总线 |

### 10.3 粒子动画引擎

Dashboard 使用基于 Canvas 2D 的粒子流动画引擎，实时可视化数据在模块间的流动：

- **粒子生成**：每条数据流边对应一个粒子，颜色取自起始模块所属层的颜色
- **缓动函数**：使用 ease-in-out cubic 缓动，模拟自然的加速-减速运动
- **拖尾效果**：每个粒子保留最近 12 帧的位置历史，绘制渐隐拖尾
- **辉光效果**：粒子头部绘制径向渐变辉光，增强视觉冲击力
- **节点激活脉冲**：粒子到达目标节点时，节点产生扩散脉冲环动画
- **边发光**：粒子经过的边会临时发光，持续 500ms 后恢复
- **动画时长**：根据实际延迟动态缩放，总时长 3-6 秒

### 10.4 实时数据更新

- **SSE 推送**：通过 Server-Sent Events 实时推送 `trace_completed` 和 `status_update` 事件
- **自动刷新**：每 10 秒自动刷新系统总览和记忆状态，每 5 秒刷新请求列表
- **Simulate 按钮**：Dashboard 提供 ⚡ Simulate 和 🔍 Retrieve 按钮，可手动触发模拟请求并观察完整的粒子动画

---

## 附录 A：模块常量定义

```cpp
// 模块名称常量（ModuleName）
namespace ModuleName {
    constexpr const char* UCO_VALIDATOR          = "uco_validator";
    constexpr const char* NOISE_PRUNER           = "noise_pruner";
    constexpr const char* ATTENTION_GATE         = "attention_gate";
    constexpr const char* SNAPSHOT_MANAGER       = "snapshot_manager";
    constexpr const char* MULTI_SCALE_SUMMARIZER = "multi_scale_summarizer";
    constexpr const char* CENTRAL_EXECUTIVE      = "central_executive";
    constexpr const char* EMU_GENERATOR          = "emu_generator";
    constexpr const char* FINGERPRINT_MATCHER    = "fingerprint_matcher";
    constexpr const char* KEYWORD_SEARCHER       = "keyword_searcher";
    constexpr const char* VECTOR_SEARCHER        = "vector_searcher";
    constexpr const char* FUSION_RANKER          = "fusion_ranker";
    constexpr const char* CONTEXT_COMPRESSOR     = "context_compressor";
    constexpr const char* EVIDENCE_CHECKER       = "evidence_checker";
    constexpr const char* TRUST_WEIGHTER         = "trust_weighter";
    constexpr const char* CONFIDENCE_ESTIMATOR   = "confidence_estimator";
    constexpr const char* AUDIT_LOGGER           = "audit_logger";
    constexpr const char* PREFERENCE_MANAGER     = "preference_manager";
    constexpr const char* RELATIONSHIP_GRAPH     = "relationship_graph";
    constexpr const char* HABIT_PROFILER         = "habit_profiler";
    constexpr const char* PREFERENCE_INJECTOR    = "preference_injector";
}

// 层名称常量（LayerName）
namespace LayerName {
    constexpr const char* PERCEPTION    = "perception";
    constexpr const char* WORKING       = "working";
    constexpr const char* LTM_LIFECYCLE = "ltm_lifecycle";
    constexpr const char* LTM_RETRIEVAL = "ltm_retrieval";
    constexpr const char* LTM_PROFILE   = "ltm_profile";
    constexpr const char* META_MEMORY   = "meta_memory";
    constexpr const char* SECURITY      = "security";
}
```

---

## 附录 B：性能预算汇总

| 模块 | 延迟预算 | 内存预算 | 备注 |
|------|---------|---------|------|
| UCO Validator | < 0.5ms | < 64KB | |
| Noise Pruner | < 0.3ms | < 32KB | |
| Attention Gate | < 0.2ms | < 16KB | |
| Snapshot Manager | < 0.1ms | < 256KB | 三级缓存 |
| Multi-Scale Summarizer | < 0.5ms | < 128KB | |
| Central Executive | < 0.3ms | < 64KB | |
| EMU Generator | < 0.5ms | < 2KB/EMU | |
| Fingerprint Matcher | < 1ms | < 1MB | O(1) 哈希查找 |
| Keyword Searcher | < 5ms | < 5MB | SQLite FTS5 |
| Vector Searcher | < 30ms | < 8MB | FAISS |
| Fusion Ranker | < 2ms | < 64KB | |
| Context Compressor | < 1ms | < 32KB | |
| Evidence Checker | < 1ms | < 32KB | |
| Trust Weighter | < 0.5ms | < 16KB | |
| Confidence Estimator | < 1ms | < 32KB | |
| Audit Logger | < 0.3ms | < 64KB | 异步写入 |
| Preference Manager | < 0.5ms | < 128KB | |
| Habit Profiler | < 0.5ms | < 128KB | |
| Relationship Graph | < 0.3ms | < 64KB | |
| Preference Injector | < 0.2ms | < 32KB | |
| **端到端总计** | **< 50ms (P99)** | **< 95MB** | 三路并行检索 |
