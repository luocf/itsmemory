# 用户画像引擎（User Profile Engine）— 详细设计文档

**文档编号：** NM-AI-ULT-DD-Profile-20260217  
**所属系统：** NeuroMem-AI Ultimate 座舱具身记忆操作系统  
**所属模块：** 用户画像引擎（User Profile Engine）  
**密级：** 内部公开  
**发布日期：** 2026年2月17日  
**版本：** v2.0（2026-02-17 更新：新增 PersonalInfo 存储 + FaceID 绑定 + 对话实体提取）  

---

## 1. 模块概述

### 1.1 模块职责

用户画像引擎是 NeuroMem-AI Ultimate 长时记忆层（LTM）的核心组件之一，负责从记忆演化过程中**持续提取、聚合、更新**用户的个性化特征，构建多维度的用户画像，为座舱 Agent 提供"懂用户"的能力基座。

**核心能力：**

- **偏好管理**：跨行程追踪用户在空调、音乐、导航等 12 个动作维度的偏好演化
- **关系图谱**：识别和维护乘客角色关系（家人、同事、朋友等）
- **习惯画像**：建立"时段 × 场景 × 动作"的行为模式矩阵
- **个人信息记忆（v3.1 新增）**：从对话中提取和存储用户的基本身份与社会属性（姓名、年龄、职业、爱好等）
- **FaceID 绑定（v3.1 新增）**：将对话中提取的人物关系与视觉 FaceID 关联，实现"老婆""儿子"等称谓到具体人物的解析
- **对话实体提取（v3.1 新增）**：从 UCO v3.1 的 `extracted_entities` 中提取人物、偏好、事件等实体，自动更新画像
- **增量更新**：每次 SMK 巩固时自动提取偏好特征，无需全量重算
- **隐私合规**：支持 GDPR 清除、匿名化导出、加密存储

### 1.2 模块位置

```
┌─────────────────────────────────────────────────────────────────────┐
│                        Long-Term Memory (LTM)                       │
│                                                                     │
│  ┌──────────────┐  ┌──────────────────┐  ┌──────────────────────┐  │
│  │ Semantic     │  │ Episodic Memory  │  │ Procedural Memory    │  │
│  │ Memory       │  │ (EMU Graph)      │  │ (Skill Prototypes)   │  │
│  └──────────────┘  └────────┬─────────┘  └──────────────────────┘  │
│                              │                                      │
│                    ┌─────────┴──────────┐                           │
│                    ▼                    ▼                           │
│  ┌──────────────────────┐  ┌──────────────────────┐                │
│  │ Scene Memory Store   │  │ ★ User Profile       │                │
│  │ (SMK Repository)     │  │    Engine ★           │                │
│  │                      │  │                      │                │
│  │ • 场景模式匹配        │  │ • 偏好管理            │                │
│  │ • 动作序列管理        │  │ • 关系图谱            │                │
│  │ • 强度/成功率追踪     │  │ • 习惯画像            │                │
│  └──────────────────────┘  │ • 增量更新            │                │
│                             └──────────────────────┘                │
└─────────────────────────────────────────────────────────────────────┘
```

- **上游依赖：** 记忆印迹生命周期引擎（巩固阶段写入画像）、偏好冲突检测器（冲突时更新画像）
- **下游依赖：** 长时记忆存储（SQLite）、加密存储模块
- **被依赖模块：** CAR 检索引擎（检索时注入画像上下文）、中央执行模拟器（决策时参考画像）、gRPC 服务层（GetMemorySummary 接口）

### 1.3 设计约束

| 约束项 | 要求 | 说明 |
|-------|------|------|
| 画像更新延迟 | <5ms | 增量更新，不阻塞巩固主流程 |
| 画像查询延迟 | <2ms | 内存缓存 + SQLite 索引 |
| 内存占用 | <3MB（画像缓存） | 每用户约 50KB，支持 60 用户 |
| 存储占用 | <5MB/用户/年 | 含历史快照 |
| 偏好维度 | 12 个动作类型 | 与 ParsedAction 枚举对齐 |
| 关系图谱 | 最多 20 人/用户 | 家庭成员 + 常见同行者 |
| 习惯模式 | 最多 50 条/用户 | 时段×场景×动作 三维组合 |
| 隐私合规 | GDPR/个保法 | 支持清除、导出、匿名化 |

---

## 2. 数据模型

### 2.1 用户画像总体结构

```
UserProfile
├── profile_id: string          // "profile_{user_id_hash}"
├── user_id_hash: string        // 用户 ID 的 SHA-256 哈希
├── version: int32              // 画像版本号（每次更新 +1）
├── created_at: Timestamp
├── updated_at: Timestamp
│
├── preferences: PreferenceMap  // 偏好维度（12 个动作类型）
│   ├── CLIMATE_ADJUST → PreferenceEntry
│   │   ├── preferred_value: ActionValue    // 如 22（°C）
│   │   ├── confidence: float              // 偏好置信度 [0,1]
│   │   ├── observation_count: int32       // 观测次数
│   │   ├── last_updated: Timestamp
│   │   └── context_conditions: []         // 条件偏好
│   │       ├── {time_bin=MORNING, value=24}
│   │       └── {time_bin=EVENING, value=21}
│   ├── MEDIA_CONTROL → PreferenceEntry
│   ├── NAVIGATION → PreferenceEntry
│   └── ... (12 个维度)
│
├── relationships: RelationshipGraph  // 关系图谱
│   ├── passengers: []
│   │   ├── {passenger_id_hash, role, co_trip_count, first_seen, last_seen}
│   │   └── ...
│   └── primary_driver_pattern: string  // "solo" / "family" / "commute"
│
├── habits: HabitMatrix  // 习惯画像
│   ├── patterns: []
│   │   ├── {time_bin, scene_type, action_type, preferred_value,
│   │   │    frequency, success_rate, strength}
│   │   └── ...
│   └── dominant_scenes: []  // Top-3 高频场景
│
└── privacy: PrivacySettings
    ├── consent_given: bool
    ├── consent_timestamp: Timestamp
    ├── retention_days: int32       // 数据保留天数（-1=永久）
    └── anonymization_level: int32  // 0=无, 1=部分, 2=完全
```

### 2.2 偏好条目（PreferenceEntry）

每个动作类型对应一个偏好条目，支持**全局偏好**和**条件偏好**两层：

| 字段 | 类型 | 说明 | 示例 |
|------|------|------|------|
| `action_type` | ParsedAction | 动作类型 | CLIMATE_ADJUST |
| `preferred_value` | ActionValue | 全局偏好值 | 22 (°C) |
| `confidence` | float [0,1] | 偏好置信度 | 0.85 |
| `observation_count` | int32 | 累计观测次数 | 47 |
| `last_updated` | Timestamp | 最后更新时间 | 2026-02-17T16:30 |
| `context_conditions` | vector | 条件偏好列表 | 见下方 |

**条件偏好（ContextualPreference）：**

```
ContextualPreference
├── time_bin: TimeBin           // 时段条件
├── day_type: DayType           // 日期类型条件
├── scene_type: SceneType       // 场景条件
├── passenger_pattern: string   // 乘客模式条件（"solo"/"with_child"等）
├── preferred_value: ActionValue
├── observation_count: int32
└── confidence: float
```

**示例：** 用户"张三"的空调偏好画像

| 条件 | 偏好温度 | 置信度 | 观测次数 |
|------|---------|-------|---------|
| 全局默认 | 22°C | 0.85 | 47 |
| 早晨通勤 | 24°C | 0.92 | 23 |
| 傍晚回家 | 21°C | 0.88 | 18 |
| 带孩子 | 23°C | 0.78 | 6 |

### 2.3 关系图谱（RelationshipGraph）

| 字段 | 类型 | 说明 |
|------|------|------|
| `passenger_id_hash` | string | 乘客 ID 哈希 |
| `role` | PassengerRole | 角色：CHILD / SPOUSE / PARENT / COLLEAGUE / FRIEND / UNKNOWN |
| `co_trip_count` | int32 | 共同出行次数 |
| `first_seen` | Timestamp | 首次同行时间 |
| `last_seen` | Timestamp | 最近同行时间 |
| `preferred_actions` | map | 该乘客在场时的偏好调整 |

**角色推断规则：**

| 条件 | 推断角色 |
|------|---------|
| UCO.user.passengers 包含 "child_xx" 前缀 | CHILD |
| 工作日早晚通勤 + 固定同行者 | SPOUSE（配偶）或 COLLEAGUE |
| 周末出行 + 多人 | FAMILY |
| 仅出现 1-2 次 | UNKNOWN |

### 2.4 习惯矩阵（HabitMatrix）

习惯矩阵是"时段 × 场景 × 动作"的三维行为模式：

```
HabitPattern
├── time_bin: TimeBin
├── day_type: DayType
├── scene_type: SceneType
├── action_type: ParsedAction
├── preferred_value: ActionValue
├── frequency: int32           // 该模式出现次数
├── success_rate: float        // 用户接受率
├── strength: float            // 模式强度 [0,1]
└── last_triggered: Timestamp
```

**示例习惯矩阵：**

| 时段 | 场景 | 动作 | 偏好值 | 频率 | 成功率 | 强度 |
|------|------|------|-------|------|-------|------|
| MORNING | COMMUTE | CLIMATE_ADJUST | 24°C | 23 | 0.96 | 0.92 |
| MORNING | COMMUTE | MEDIA_CONTROL | "财经新闻" | 18 | 0.89 | 0.85 |
| EVENING | COMMUTE | CLIMATE_ADJUST | 21°C | 18 | 0.94 | 0.88 |
| EVENING | CHILD_PICKUP | CHILD_CARE | "儿童锁开启" | 12 | 1.00 | 0.90 |
| WEEKEND | FAMILY_OUTING | NAVIGATION | "西湖" | 5 | 0.80 | 0.65 |

---

## 3. 画像构建与更新流程

### 3.1 更新触发时机

| 触发源 | 触发条件 | 更新内容 | 优先级 |
|-------|---------|---------|-------|
| **SMK 巩固** | ConsolidationTrigger 完成聚类 | 从 SMK 提取偏好+习惯模式 | 高 |
| **用户反馈** | ProvideFeedback 接口调用 | 更新对应动作的偏好值和置信度 | 高 |
| **偏好冲突** | PreferenceConflictDetector 检测到冲突 | 降低旧偏好置信度，记录新偏好 | 高 |
| **行程结束** | OnTripEnd 信号 | 更新关系图谱（乘客共行计数） | 中 |
| **定时衰减** | 每日凌晨 02:00 | 长期未触发的习惯模式强度衰减 | 低 |

### 3.2 从 SMK 巩固提取画像（核心流程）

```
输入：新生成或更新的 SceneMemory (SMK)

步骤1：提取偏好特征
  ├── 遍历 SMK.action_sequence 中的每个动作
  ├── 对每个动作 (action_type, value, success_rate):
  │   ├── 查找 UserProfile.preferences[action_type]
  │   ├── 若不存在：创建新 PreferenceEntry
  │   │   ├── preferred_value = value
  │   │   ├── confidence = success_rate × 0.5（初始置信度较低）
  │   │   └── observation_count = SMK.trigger_count
  │   ├── 若已存在：增量更新
  │   │   ├── 若 value == existing.preferred_value:
  │   │   │   ├── confidence += 0.05 × success_rate（强化）
  │   │   │   └── observation_count += SMK.trigger_count
  │   │   ├── 若 value != existing.preferred_value:
  │   │   │   ├── 若 SMK.trigger_count > existing.observation_count × 0.3:
  │   │   │   │   ├── 视为偏好演化，更新 preferred_value = value
  │   │   │   │   ├── confidence = success_rate × 0.6（新偏好初始置信度）
  │   │   │   │   └── 记录旧偏好到 preference_history
  │   │   │   └── 否则：仅记录为条件偏好
  │   │   └── confidence = clamp(confidence, 0.0, 1.0)
  │   └── 更新 last_updated = now()

步骤2：提取习惯模式
  ├── 从 SMK.pattern 提取 (time_bins, day_types, location_cluster)
  ├── 从 SMK.scene_type 确定场景类型
  ├── 对 SMK.action_sequence 中的每个动作:
  │   ├── 构建 HabitPattern key = (time_bin, scene_type, action_type)
  │   ├── 查找 UserProfile.habits.patterns[key]
  │   ├── 若不存在：创建新 HabitPattern
  │   │   ├── preferred_value = action.value
  │   │   ├── frequency = SMK.trigger_count
  │   │   ├── success_rate = SMK.success_rate
  │   │   └── strength = SMK.engram_strength × 0.8
  │   └── 若已存在：增量更新
  │       ├── frequency += SMK.trigger_count
  │       ├── success_rate = EMA(old_rate, SMK.success_rate, α=0.3)
  │       ├── strength = EMA(old_strength, SMK.engram_strength, α=0.2)
  │       └── preferred_value = 取 success_rate 更高的值
  └── 更新 dominant_scenes（按 frequency 降序取 Top-3）

步骤3：更新关系图谱
  ├── 从 SMK 关联的 EMU 中提取 passenger 信息
  ├── 对每个 passenger_id:
  │   ├── 查找 UserProfile.relationships.passengers[passenger_id_hash]
  │   ├── 若不存在：创建新关系条目
  │   │   ├── role = inferRole(passenger_id, SMK.scene_type, SMK.pattern)
  │   │   ├── co_trip_count = 1
  │   │   └── first_seen = last_seen = now()
  │   └── 若已存在：
  │       ├── co_trip_count += 1
  │       ├── last_seen = now()
  │       └── role = refineRole(existing.role, SMK.scene_type)
  └── 清理：移除 last_seen > 180天 的关系条目

步骤4：版本化与持久化
  ├── profile.version += 1
  ├── profile.updated_at = now()
  ├── 写入 SQLite（UPDATE 或 INSERT）
  └── 更新内存缓存
```

### 3.3 偏好置信度更新公式

```
新置信度计算（指数移动平均 EMA）：

  confidence_new = α × evidence_confidence + (1 - α) × confidence_old

其中：
  α = 0.3（学习率，平衡新旧证据）
  evidence_confidence = success_rate × frequency_weight

  frequency_weight:
    observation_count < 5  → 0.5（证据不足，权重低）
    observation_count < 20 → 0.8（中等证据）
    observation_count >= 20 → 1.0（充分证据）
```

### 3.4 习惯强度衰减

```
每日衰减（与记忆衰减公式一致）：

  strength_new = strength_old - 0.005 × days_since_last_trigger

  当 strength < 0.2 时，标记为 WEAK（弱习惯）
  当 strength < 0.05 时，从习惯矩阵中移除
```

---

## 4. 画像查询接口

### 4.1 为 CAR 检索提供画像上下文

CAR 检索引擎在执行检索时，可以查询用户画像来增强个性化排序：

```cpp
// 获取当前上下文下的用户偏好
UserPreferenceContext getPreferenceContext(
    const UserIdHash& userIdHash,
    const ContextSnapshot& currentContext);
```

**返回结构：**

```
UserPreferenceContext
├── preferred_actions: map<ParsedAction, ActionValue>  // 当前上下文下的偏好动作
├── preference_confidence: map<ParsedAction, float>    // 各偏好的置信度
├── dominant_scene: SceneType                          // 当前最可能的场景
├── passenger_context: string                          // "solo" / "with_child" / "family"
└── habit_match_score: float                           // 当前上下文与习惯矩阵的匹配度
```

**CAR 检索加权：** 当检索结果的动作值与用户画像偏好一致时，得分加权 ×1.2

### 4.2 为 GetMemorySummary 提供画像摘要

```cpp
// 获取用户画像摘要（用于 gRPC GetMemorySummary 接口）
ProfileSummary getProfileSummary(const UserIdHash& userIdHash);
```

### 4.3 为偏好冲突检测提供历史偏好

```cpp
// 获取指定动作类型的偏好历史
std::vector<PreferenceSnapshot> getPreferenceHistory(
    const UserIdHash& userIdHash,
    ParsedAction actionType,
    int32_t maxEntries = 10);
```

---

## 5. 存储设计

### 5.1 SQLite 表结构

```sql
-- 用户画像主表
CREATE TABLE IF NOT EXISTS user_profiles (
    profile_id TEXT PRIMARY KEY,
    user_id_hash TEXT NOT NULL UNIQUE,
    version INTEGER NOT NULL DEFAULT 1,
    created_at TEXT NOT NULL,
    updated_at TEXT NOT NULL,
    primary_driver_pattern TEXT DEFAULT 'unknown',
    consent_given INTEGER DEFAULT 0,
    consent_timestamp TEXT,
    retention_days INTEGER DEFAULT -1,
    anonymization_level INTEGER DEFAULT 0
);

CREATE INDEX idx_profiles_user ON user_profiles(user_id_hash);

-- 偏好表（每用户每动作类型一行，条件偏好 JSON 存储）
CREATE TABLE IF NOT EXISTS user_preferences (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    user_id_hash TEXT NOT NULL,
    action_type INTEGER NOT NULL,
    preferred_value TEXT NOT NULL,
    confidence REAL NOT NULL DEFAULT 0.5,
    observation_count INTEGER NOT NULL DEFAULT 0,
    last_updated TEXT NOT NULL,
    context_conditions TEXT DEFAULT '[]',
    UNIQUE(user_id_hash, action_type)
);

CREATE INDEX idx_prefs_user ON user_preferences(user_id_hash);

-- 关系图谱表
CREATE TABLE IF NOT EXISTS user_relationships (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    user_id_hash TEXT NOT NULL,
    passenger_id_hash TEXT NOT NULL,
    role TEXT NOT NULL DEFAULT 'UNKNOWN',
    co_trip_count INTEGER NOT NULL DEFAULT 1,
    first_seen TEXT NOT NULL,
    last_seen TEXT NOT NULL,
    preferred_actions TEXT DEFAULT '{}',
    UNIQUE(user_id_hash, passenger_id_hash)
);

CREATE INDEX idx_rels_user ON user_relationships(user_id_hash);

-- 习惯矩阵表
CREATE TABLE IF NOT EXISTS user_habits (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    user_id_hash TEXT NOT NULL,
    time_bin INTEGER NOT NULL,
    day_type INTEGER NOT NULL,
    scene_type INTEGER NOT NULL,
    action_type INTEGER NOT NULL,
    preferred_value TEXT NOT NULL,
    frequency INTEGER NOT NULL DEFAULT 1,
    success_rate REAL NOT NULL DEFAULT 0.5,
    strength REAL NOT NULL DEFAULT 0.5,
    last_triggered TEXT NOT NULL,
    UNIQUE(user_id_hash, time_bin, day_type, scene_type, action_type)
);

CREATE INDEX idx_habits_user ON user_habits(user_id_hash);
CREATE INDEX idx_habits_lookup ON user_habits(user_id_hash, time_bin, scene_type);
```

### 5.2 加密存储

- 画像数据通过 `EncryptedStorage` 模块加密后写入 SQLite
- 偏好值（`preferred_value`）和条件偏好（`context_conditions`）字段 AES-256-GCM 加密
- 关系图谱中的 `passenger_id_hash` 使用 SHA-256 单向哈希，不可逆

---

## 6. 隐私合规

### 6.1 GDPR 清除

```cpp
// 清除指定用户的所有画像数据
ErrorCode clearProfile(const UserIdHash& userIdHash);
```

清除范围：
- `user_profiles` 表中该用户的记录
- `user_preferences` 表中该用户的所有偏好
- `user_relationships` 表中该用户的所有关系
- `user_habits` 表中该用户的所有习惯

### 6.2 匿名化导出

```cpp
// 导出匿名化画像（用于 GDPR 数据可携带权）
std::string exportAnonymized(const UserIdHash& userIdHash);
```

匿名化规则：
- `user_id_hash` 替换为随机 UUID
- `passenger_id_hash` 替换为 "passenger_N" 序号
- 位置信息（`location_cluster`）替换为 "location_N"
- 保留偏好值和统计数据（不含个人标识）

### 6.3 数据保留策略

| 数据类型 | 默认保留期 | 过期处理 |
|---------|----------|---------|
| 偏好数据 | 永久（用户可配置） | 用户主动清除 |
| 关系图谱 | 180天未同行自动清理 | 定时清理任务 |
| 习惯模式 | 强度 < 0.05 时移除 | 衰减后自动清理 |
| 画像快照 | 最近 10 个版本 | 超出版本数自动清理 |

---

## 7. 与其他模块的交互

### 7.1 交互关系图

```
┌──────────────────────┐
│ ConsolidationTrigger │──── SMK 巩固完成 ────→ ┌──────────────────────┐
└──────────────────────┘                        │                      │
                                                │  User Profile Engine │
┌──────────────────────┐                        │                      │
│ PreferenceConflict   │──── 冲突检测结果 ────→  │  • updateFromSmk()   │
│ Detector             │                        │  • onConflict()      │
└──────────────────────┘                        │  • onFeedback()      │
                                                │  • onTripEnd()       │
┌──────────────────────┐                        │  • getPreference()   │
│ NeuroMemService      │──── 用户反馈 ────────→  │  • getHabitMatch()   │
│ (ProvideFeedback)    │                        │  • exportProfile()   │
└──────────────────────┘                        └──────────┬───────────┘
                                                           │
┌──────────────────────┐                                   │
│ CAR Retrieval Engine │←──── 画像上下文 ──────────────────┘
└──────────────────────┘
```

### 7.2 接口契约

| 调用方 | 接口 | 触发时机 | 数据流向 |
|-------|------|---------|---------|
| ConsolidationTrigger | `updateFromSmk(smk)` | SMK 巩固完成 | SMK → Profile |
| PreferenceConflictDetector | `onPreferenceConflict(conflict)` | 检测到偏好冲突 | Conflict → Profile |
| NeuroMemService | `onUserFeedback(emuId, feedback)` | 用户反馈到达 | Feedback → Profile |
| NeuroMemService | `onTripEnd(tripId, userId, passengers)` | 行程结束 | Trip → Profile |
| CAR Engine | `getPreferenceContext(userId, context)` | 检索时 | Profile → CAR |
| gRPC Service | `getProfileSummary(userId)` | GetMemorySummary | Profile → gRPC |
| ComplianceCleaner | `clearProfile(userId)` | GDPR 清除 | Profile → 删除 |

---

## 8. 性能与资源预算

| 指标 | 目标 | 实现策略 |
|------|------|---------|
| 画像更新延迟 | <5ms | 增量 UPDATE，无全量重算 |
| 画像查询延迟 | <2ms | 内存 LRU 缓存（最近 10 用户） |
| 内存占用 | <3MB | 每用户 ~50KB（12偏好+20关系+50习惯） |
| SQLite 写入 | <3ms | WAL 模式，批量写入 |
| 启动加载 | <100ms | 仅加载当前用户画像到缓存 |

---

## 9. 异常处理与降级

| 异常场景 | 处理策略 | DTC 码 |
|---------|---------|--------|
| SQLite 写入失败 | 重试 3 次，仍失败则仅更新内存缓存，下次启动时同步 | 2001 |
| 画像数据损坏 | 从 EMU/SMK 重建画像（冷启动模式） | 2002 |
| 内存缓存溢出 | LRU 淘汰最久未访问的用户画像 | 2003 |
| 偏好冲突频繁 | 连续 5 次冲突则冻结该维度偏好 24h | 2004 |
| 关系图谱过大 | 超过 20 人时淘汰 co_trip_count 最低的 | — |
| FaceID 绑定失败 | 仅存储关系称谓，不关联 FaceID，后续补绑 | 2005 |
| PersonalInfo 实体提取置信度低 | confidence < 0.6 时不写入，仅记录候选 | 2006 |

---

## 10. 个人信息记忆与 FaceID 绑定（v3.1 新增）

> **v2.0 新增章节**（2026-02-17）：本章描述用户画像引擎为支持全模态记忆系统而新增的个人信息存储和 FaceID 绑定能力。

### 10.1 PersonalInfo 数据模型

从对话中提取的用户基本身份与社会属性，存储在 `UserProfileStore` 中：

```
PersonalInfo
├── user_id: string              // 用户标识
├── name: string                 // 姓名（如"张三"）
├── age: string                  // 年龄（如"35"）
├── gender: string               // 性别
├── occupation: string           // 职业（如"软件工程师"）
├── hobbies: vector<string>      // 爱好（如["钓鱼", "摄影"]）
├── food_preferences: vector<string>  // 饮食偏好（如["川菜", "咖啡"]）
├── music_preferences: vector<string> // 音乐偏好（如["周杰伦", "古典音乐"]）
├── updated_at: Timestamp
└── source_confidence: float     // 信息来源的综合置信度
```

### 10.2 FaceID 绑定机制

将对话中提取的人物关系与视觉系统的 FaceID 关联，实现称谓到具体人物的解析：

```
FaceID 绑定流程：

1. 对话实体提取：
   UCO.extracted_entities 中 entity_type=PERSON
   → 提取 entity_value（如"小丽"）和 entity_context（如"老婆说有点热"）
   → 推断关系类型（如 SPOUSE）

2. FaceID 关联：
   UCO.passenger_details 或 UCO.extracted_entities.related_person_face_id
   → 获取 face_id（如"face_001"）

3. 绑定存储：
   UserProfileStore.bindFaceIdToRelationship(
       user_id, face_id, person_name, relationship_type)

4. 后续使用：
   用户说"老婆" → resolveNameByFaceId("老婆")
   → 查找 relationship_type=SPOUSE 的绑定
   → 返回 {face_id: "face_001", name: "小丽"}
```

**绑定关系表（SQLite）：**

```sql
-- v3.1 新增：FaceID 绑定表
CREATE TABLE IF NOT EXISTS face_id_bindings (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    user_id TEXT NOT NULL,
    face_id TEXT NOT NULL,
    person_name TEXT NOT NULL,
    relationship_type TEXT NOT NULL,  -- SPOUSE/CHILD/PARENT/COLLEAGUE/FRIEND
    confidence REAL NOT NULL DEFAULT 0.5,
    first_bound TEXT NOT NULL,
    last_updated TEXT NOT NULL,
    UNIQUE(user_id, face_id)
);

CREATE INDEX idx_face_bindings_user ON face_id_bindings(user_id);
CREATE INDEX idx_face_bindings_rel ON face_id_bindings(user_id, relationship_type);

-- v3.1 新增：个人信息表
CREATE TABLE IF NOT EXISTS personal_info (
    id INTEGER PRIMARY KEY AUTOINCREMENT,
    user_id TEXT NOT NULL,
    info_key TEXT NOT NULL,       -- "name"/"age"/"occupation"/"hobby"/...
    info_value TEXT NOT NULL,
    confidence REAL NOT NULL DEFAULT 0.5,
    source TEXT NOT NULL,         -- "dialog_extraction"/"user_explicit"
    updated_at TEXT NOT NULL,
    UNIQUE(user_id, info_key, info_value)
);

CREATE INDEX idx_personal_info_user ON personal_info(user_id);
```

### 10.3 对话实体提取更新流程

当 `processContext` 的 Step 7c 处理 UCO v3.1 的 `extracted_entities` 时，触发画像更新：

```
输入：UCO.extracted_entities[]

对每个 entity:
  ├── entity_type == PERSON:
  │   ├── 提取 entity_value（人名）和 entity_context（上下文）
  │   ├── 推断 relationship_type（从上下文关键词：老婆/丈夫/儿子/女儿/...）
  │   ├── 若 related_person_face_id 非空：
  │   │   └── bindFaceIdToRelationship(user_id, face_id, name, rel_type)
  │   └── 更新 RelationshipGraph
  │
  ├── entity_type == HOBBY:
  │   └── updatePersonalInfo(user_id, "hobby", entity_value, confidence)
  │
  ├── entity_type == FOOD:
  │   └── updatePersonalInfo(user_id, "food_preference", entity_value, confidence)
  │
  ├── entity_type == MUSIC:
  │   └── updatePersonalInfo(user_id, "music_preference", entity_value, confidence)
  │
  └── entity_type == OCCUPATION:
      └── updatePersonalInfo(user_id, "occupation", entity_value, confidence)
```

### 10.4 新增接口

```cpp
class UserProfileEngine {
public:
    // === v3.1 新增接口 ===

    // 更新个人信息（从对话实体提取）
    void updatePersonalInfo(const std::string& user_id,
                            const std::string& info_key,
                            const std::string& info_value,
                            float confidence);

    // 绑定 FaceID 到人物关系
    void bindFaceIdToRelationship(const std::string& user_id,
                                  const std::string& face_id,
                                  const std::string& person_name,
                                  const std::string& relationship_type);

    // 通过关系称谓解析 FaceID 和人名
    std::optional<FaceBinding> resolveByRelationship(
        const std::string& user_id,
        const std::string& relationship_type);

    // 通过 FaceID 解析人名
    std::optional<std::string> resolveNameByFaceId(
        const std::string& user_id,
        const std::string& face_id);

    // 获取用户的所有个人信息
    PersonalInfo getPersonalInfo(const std::string& user_id);
};
```

### 10.5 隐私约束

| 约束项 | 要求 | 实现方式 |
|-------|------|---------|
| FaceID 存储 | 仅存储 FaceID 哈希，不存储人脸特征向量 | SHA-256 单向哈希 |
| 人名存储 | AES-256-GCM 加密存储 | 与画像数据同级加密 |
| PersonalInfo 清除 | 支持 GDPR 被遗忘权 | `clearProfile()` 同时清除 personal_info 和 face_id_bindings |
| 关系推断 | 仅从用户主动对话中提取，不主动询问 | 被动提取模式 |
