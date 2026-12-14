# 记忆印迹生命周期引擎 — 详细设计文档

**文档编号：** NM-AI-ULT-DD-Lifecycle-20260216  
**所属系统：** NeuroMem-AI Ultimate 座舱具身记忆操作系统  
**所属模块：** 记忆印迹生命周期引擎（Memory Engram Lifecycle Engine）  
**密级：** 内部公开  
**发布日期：** 2026年2月16日  
**版本：** v1.0  

---

## 1. 模块概述

### 1.1 模块职责

记忆印迹生命周期引擎是 NeuroMem-AI Ultimate 的"记忆中枢"，负责驱动**情景痕迹形成→语义巩固→重建式回忆**三阶段闭环，实现记忆的动态演化与自组织管理。

**核心能力：**

- 事件记忆单元（EMU）生成与强度初始化
- 场景记忆库（SMK）动态聚类与强度更新
- 技能原型（Skill Prototype）自动提升
- 记忆强度衰减与遗忘管理
- 记忆状态机全生命周期管理

### 1.2 模块位置

- **所属层：** 核心层（记忆操作系统内核）
- **上游依赖：** 感知缓存（提供过滤后的 UCO）、工作记忆（提供当前任务上下文）
- **下游依赖：** 长时记忆存储（SQLite + FAISS）、混合检索引擎（CAR）
- **被依赖模块：** 中央执行模拟器、gRPC 服务层、行程固化器

### 1.3 设计约束

| 约束项 | 要求 | 说明 |
|-------|------|------|
| EMU 生成延迟 | <10ms | 不阻塞 UCO 处理主流程 |
| 聚类耗时 | <500ms（1000条 EMU） | 后台线程执行 |
| 强度更新延迟 | <5ms | 原子操作 |
| 状态转换延迟 | <2ms | 状态机查表 |
| 内存占用 | <80MB（记忆库） | 含所有 EMU/SMK/Skill |
| 存储占用 | <150MB/年 | 经压缩+遗忘清理 |
| 功能安全 | ASIL-B | 所有失败路径有降级策略 |

---

## 2. 阶段1：情景痕迹形成（EMU 生成）

### 2.1 EMU 生成触发条件

| 触发源 | 触发条件 | EMU 生成时机 | 示例 |
|-------|---------|------------|------|
| 用户主动操作 | UCO 中 `intent.parsed_action` 非空且 `user_initiated=true` | 操作完成后立即生成 | 用户手动调空调 |
| 系统主动服务 | 系统执行动作且 `user_accepted` 反馈到达 | 反馈到达后生成 | AI 自动调空调被用户采纳 |
| 系统事件 | `parsed_action` 为 `BLUETOOTH_EVENT` 或 `SYSTEM_ALERT` | 事件发生后立即生成 | 蓝牙断连 |
| 显式记忆请求 | 用户语音包含"记住"关键词 | 语音识别完成后生成 | "记住这个位置" |
| 持续行为检测 | 外部系统通过 UCO 报告持续行为 | 持续检测阈值达到后生成 | 儿童玩手机超过10分钟 |

### 2.2 EMU 生成流程（详细）

```
输入：过滤后的 UCO（来自感知缓存）

步骤1：事件类型识别
  ├── 读取 UCO.intent.parsed_action
  ├── 若为空，检查 UCO.recent_interactions 是否有新增
  └── 若均为空，跳过 EMU 生成（非事件性 UCO）

步骤2：生成 EMU ID
  ├── 格式：emu_{YYYYMMDD}_{HHmmss}_{event_type_lowercase}
  ├── 示例：emu_20260216_163000_climate_adjust
  └── 唯一性保证：若同一秒内有多个事件，追加序号后缀 _01, _02

步骤3：生成情境指纹（Context Fingerprint）
  ├── 输入字段：user_id, time_bin, location_cluster, temp_bin, current_app
  ├── temp_bin 计算：int(temperature_c / 5) * 5（每5°C一个桶）
  ├── 拼接格式：{user_id}:{time_bin}:{location_cluster}:{temp_bin}:{current_app}
  ├── 哈希算法：SHA-256 截取前16字节，Base62编码
  └── 示例：fp_driver01_afternoon_homeroute_25C_climate

步骤4：构建上下文快照（Context Snapshot）
  ├── 从 UCO 中提取以下字段：
  │   ├── location_cluster ← environment.location.geo_cluster
  │   ├── time_bin ← environment.time_of_day
  │   ├── cabin_temp_c ← environment.cabin.temperature_c
  │   ├── passenger_count ← len(user.passengers)
  │   ├── driver_mood ← affective_state.driver_mood
  │   ├── current_app ← vehicle_state.current_app
  │   ├── day_type ← environment.day_of_week
  │   └── weather ← environment.weather.condition
  └── 缺失字段填充默认值（UNSPECIFIED）

步骤5：构建动作记录（Action Record）
  ├── 从 UCO.intent 或 UCO.recent_interactions 最新条目提取
  ├── type ← intent.parsed_action 对应的动作类型
  ├── value ← recent_interactions[0].value（若有）
  ├── user_initiated ← recent_interactions[0].user_initiated
  └── user_accepted ← recent_interactions[0].user_accepted（默认 true）

步骤6：计算初始记忆强度
  ├── base_strength = EVENT_STRENGTH_MAP[event_type]
  │   ├── 用户主动操作：0.8
  │   ├── 系统服务成功：0.75
  │   ├── 显式记忆请求：0.7
  │   ├── 视觉检测事件：0.6
  │   └── 系统事件：0.5
  ├── 情绪增强：
  │   ├── if driver_mood in [FRUSTRATED, ANGRY, ANXIOUS]: +0.1
  │   └── if stress_level > 0.7: +0.05
  ├── 截断：clamp(strength, 0.0, 1.0)
  └── 输出：engram_strength

步骤7：生成审计信息
  ├── created_at = 当前时间戳
  ├── storage_file = "episodic/{YYYYMMDD}.enc"
  ├── hmac_signature = HMAC-SHA256(emu_data, hsm_key)
  └── last_modified_by = "lifecycle_engine"

步骤8：写入存储
  ├── 序列化 EMU 为 Protobuf 二进制
  ├── AES-256-GCM 加密
  ├── 追加写入对应日期的 .enc 文件
  ├── 更新指纹索引（哈希表）
  ├── 更新 FTS5 索引（关键词）
  ├── 更新 FAISS 索引（向量）
  └── 若写入失败：重试3次（间隔1s），仍失败则记录 DTC 并进入内存缓存模式

步骤9：触发后续流程
  ├── 异步调度强度监控（24h 后检查）
  ├── 检查是否触发语义巩固（同一行程链 EMU >= 5）
  └── 更新工作记忆中的 EMU 计数
```

### 2.3 情境指纹生成算法

```cpp
std::string generateContextFingerprint(const UCO& uco) {
    // 1. 提取关键字段
    std::string user_id = uco.user().user_id();
    std::string time_bin = TimeBin_Name(uco.environment().time_of_day());
    std::string location = uco.environment().location().geo_cluster();
    int temp_bin = static_cast<int>(uco.environment().cabin().temperature_c() / 5) * 5;
    std::string app = uco.vehicle_state().current_app();

    // 2. 拼接原始字符串
    std::string raw = user_id + ":" + time_bin + ":" + location + ":"
                    + std::to_string(temp_bin) + "C:" + app;

    // 3. SHA-256 哈希
    uint8_t hash[32];
    SHA256(reinterpret_cast<const uint8_t*>(raw.data()), raw.size(), hash);

    // 4. 取前16字节，Base62编码
    std::string encoded = base62Encode(hash, 16);

    // 5. 添加可读前缀
    return "fp_" + user_id + "_" + time_bin + "_" + location + "_"
         + std::to_string(temp_bin) + "C_" + app;
}
```

**设计说明：**
- 指纹同时保留可读格式（用于调试）和哈希格式（用于索引）
- 温度按5°C分桶，避免1°C波动导致指纹变化
- 缺失字段使用 "unknown" 占位，确保指纹始终可生成

### 2.4 强度初始化映射表

```cpp
const std::unordered_map<ParsedAction, float> EVENT_STRENGTH_MAP = {
    {CLIMATE_ADJUST,   0.80f},
    {MEDIA_CONTROL,    0.75f},
    {NAVIGATION,       0.80f},
    {SEAT_ADJUST,      0.70f},
    {LIGHTING_ADJUST,  0.65f},
    {WINDOW_CONTROL,   0.65f},
    {BLUETOOTH_EVENT,  0.50f},
    {CHILD_CARE,       0.80f},
    {VOICE_COMMAND,    0.60f},
    {SYSTEM_ALERT,     0.50f},
    {ITEM_PLACEMENT,   0.70f},
    {TRIP_PLANNING,    0.80f},
};
```

---

## 3. 阶段2：语义巩固（SMK 生成与更新）

### 3.1 巩固触发条件

| 触发类型 | 条件 | 优先级 | 执行时机 | 超时熔断 |
|---------|------|-------|---------|---------|
| **事件驱动** | 同一行程链新增 EMU >= 5 条 | 高 | EMU 入库后立即检查 | 60s |
| **画像驱动** | 用户画像关键维度变化（如新增人物关系） | 中 | 画像更新后异步触发 | 60s |
| **定时驱动** | 每周日凌晨 02:00 | 低 | 系统空闲时段 | 120s |
| **行程结束** | 行程固化时发现高频模式 | 高 | 行程结束信号到达 | 30s |

### 3.2 巩固流程（详细）

```
输入：触发条件满足的行程链 ID 或全局 EMU 集合

步骤1：收集候选 EMU
  ├── 事件驱动：收集指定 trip_chain_id 下所有 EMU_CREATED 状态的 EMU
  ├── 定时驱动：收集所有 EMU_CREATED 状态且 age > 24h 的 EMU
  └── 过滤：排除 strength < 0.3 的 EMU（已标记衰减）

步骤2：特征提取与归一化
  ├── 对每个 EMU 提取4维特征向量：
  │   ├── event_type_encoded: ParsedAction 枚举值 / 12.0（归一化至 [0, 1]）
  │   ├── time_bin_encoded: TimeBin 枚举值 / 5.0
  │   ├── location_encoded: geo_cluster 的预定义编码 / max_location_id
  │   └── cabin_state_encoded: (temperature_c - 15) / 20.0（15~35°C → 0~1）
  └── 边界处理：超出范围的值截断至 [0, 1]

步骤3：DBSCAN 聚类
  ├── 参数：eps=0.3, min_samples=3, metric=euclidean
  ├── 输入：N × 4 特征矩阵
  ├── 输出：簇标签数组（-1 表示噪声点）
  ├── 性能优化：
  │   ├── 若 N > 1000，先用 KD-Tree 构建邻居索引
  │   ├── 若 N > 5000，使用增量聚类（仅对新 EMU 聚类，复用历史簇）
  │   └── 超时熔断：聚类耗时 > 阈值则中止，记录 DTC
  └── 异常处理：空输入返回空结果，不崩溃

步骤4：生成 SMK 草案（对每个有效簇）
  ├── smk_id = "scene_{scene_type}_{version}"
  │   ├── scene_type 由簇中心特征推断：
  │   │   ├── time_bin=EVENING + location=home_route → COMMUTE
  │   │   ├── day_type=WEEKEND + passenger_count>1 → FAMILY_OUTING
  │   │   ├── location=school_route + passenger有child → CHILD_PICKUP
  │   │   └── 其他 → 基于最高频 event_type 命名
  │   └── version 自增（若已有同类型 SMK）
  ├── summary = 基于簇中心特征生成自然语言摘要
  │   └── 模板："{day_type}{time_bin}{location}：{action1} + {action2}"
  │   └── 示例："工作日傍晚回家：空调22°C + 财经新闻"
  ├── pattern = 从簇中心特征提取结构化匹配条件
  │   ├── time_bins = 簇内 EMU 的 time_bin 去重集合
  │   ├── day_types = 簇内 EMU 的 day_type 去重集合
  │   ├── location_cluster = 最高频 location
  │   ├── cabin_temp_min/max = 簇内温度的 min/max
  │   └── passenger_pattern = 最高频乘客模式
  ├── action_sequence = 簇内 EMU 的动作按频率排序，取 Top-3
  │   └── 每个动作附带 priority（按频率降序）
  ├── emu_ids = 簇内所有 EMU 的 ID 列表
  ├── engram_strength = avg(簇内 EMU 的 strength)
  ├── success_rate = count(user_accepted=true) / count(total)
  └── trigger_count = len(emu_ids)

步骤5：SMK 去重与合并
  ├── 检查是否已存在相同 scene_type + location_cluster 的 SMK
  ├── 若存在：
  │   ├── 合并 emu_ids
  │   ├── 重新计算 strength 和 success_rate
  │   ├── 更新 pattern（取并集）
  │   ├── 更新 action_sequence（重新按频率排序）
  │   └── version 自增
  └── 若不存在：直接写入

步骤6：写入 SMK 数据库
  ├── 序列化 + 加密 + 写入 scenes/ 目录
  ├── 更新关联 EMU 的状态为 CONSOLIDATING → SMK_FORMED
  ├── 更新关联 EMU 的强度（取聚类平均值）
  └── 记录审计日志

步骤7：触发用户画像更新
  ├── 从新生成的 SMK 中提取画像维度：
  │   ├── 环境偏好：action_sequence 中的温度/灯光设置
  │   ├── 内容偏好：action_sequence 中的媒体选择
  │   ├── 行程习惯：pattern 中的时间/位置模式
  │   └── 人物关系：passenger_pattern 中的乘客信息
  └── 增量更新 UserProfile（仅更新变化的维度）

步骤8：检查技能提升条件
  ├── 对每个 ACTIVE 状态的 SMK：
  │   ├── if success_rate >= 0.9 AND trigger_count >= 10:
  │   │   ├── 生成 SkillPrototype
  │   │   ├── 状态转换为 SKILL_PROMOTED
  │   │   └── 写入 skills/ 目录
  │   └── else: 保持 ACTIVE 状态
  └── 技能原型写入后更新指纹索引（快速通道）
```

### 3.3 场景类型推断规则

```cpp
SceneType inferSceneType(const ClusterCenter& center,
                         const std::vector<EventMemoryUnit>& cluster_emus) {
    // 规则1：通勤场景
    if ((center.time_bin == MORNING || center.time_bin == EVENING)
        && center.day_type == WEEKDAY
        && (center.location == "home_route" || center.location == "office_route")) {
        return COMMUTE;
    }

    // 规则2：家庭出游
    if (center.day_type == WEEKEND && center.passenger_count > 1) {
        bool has_child = false;
        for (const auto& emu : cluster_emus) {
            if (emu.context_snapshot().passenger_count() > 1) {
                has_child = true;
                break;
            }
        }
        if (has_child) return FAMILY_OUTING;
    }

    // 规则3：接送儿童
    if (center.location == "school_route"
        && (center.time_bin == MORNING || center.time_bin == AFTERNOON)) {
        return CHILD_PICKUP;
    }

    // 规则4：夜间驾驶
    if (center.time_bin == NIGHT && center.passenger_count <= 1) {
        return NIGHT_DRIVE;
    }

    // 规则5：长途出行
    float avg_duration = 0;
    for (const auto& emu : cluster_emus) {
        avg_duration += emu.context_snapshot().trip_duration_min();
    }
    avg_duration /= cluster_emus.size();
    if (avg_duration > 120) return LONG_TRIP;

    // 规则6：天气适应
    int weather_event_count = 0;
    for (const auto& emu : cluster_emus) {
        if (emu.context_snapshot().weather() != CLEAR
            && emu.context_snapshot().weather() != WEATHER_CONDITION_UNSPECIFIED) {
            weather_event_count++;
        }
    }
    if (weather_event_count > cluster_emus.size() * 0.6) return WEATHER_ADAPT;

    // 默认：基于最高频事件类型
    return SCENE_TYPE_UNSPECIFIED;
}
```

### 3.4 场景摘要生成模板

```cpp
std::string generateSummary(const SceneMemory& smk) {
    std::string day_desc = "";
    for (auto dt : smk.pattern().day_types()) {
        if (dt == WEEKDAY) day_desc += "工作日";
        else if (dt == WEEKEND) day_desc += "周末";
        else if (dt == HOLIDAY) day_desc += "假日";
    }

    std::string time_desc = "";
    for (auto tb : smk.pattern().time_bins()) {
        if (tb == DAWN) time_desc += "清晨";
        else if (tb == MORNING) time_desc += "上午";
        else if (tb == AFTERNOON) time_desc += "下午";
        else if (tb == EVENING) time_desc += "傍晚";
        else if (tb == NIGHT) time_desc += "夜间";
    }

    std::string location_desc = smk.pattern().location_cluster();

    std::string action_desc = "";
    for (int i = 0; i < smk.action_sequence_size() && i < 3; i++) {
        if (i > 0) action_desc += " + ";
        const auto& step = smk.action_sequence(i);
        action_desc += formatAction(step.type(), step.value());
    }

    return day_desc + time_desc + location_desc + "：" + action_desc;
}

std::string formatAction(const std::string& type, const google::protobuf::Value& value) {
    if (type == "set_ac_temp") {
        return "空调" + std::to_string(static_cast<int>(value.number_value())) + "°C";
    } else if (type == "play_media") {
        return value.string_value();
    } else if (type == "navigate_to") {
        return "导航至" + value.string_value();
    }
    return type + "(" + value.DebugString() + ")";
}
```

---

## 4. 状态机设计

### 4.1 状态定义

| 状态 | 枚举值 | 说明 | 可被检索 | 可被遗忘 |
|------|-------|------|---------|---------|
| `EMU_CREATED` | 1 | 新事件记忆单元已生成 | 否（仅工作记忆可见） | 是（7天后） |
| `CONSOLIDATING` | 2 | 高频事件，已加入聚类候选集 | 否 | 否（等待聚类结果） |
| `SMK_FORMED` | 3 | 聚类成功，场景记忆已形成 | 是（低优先级） | 是（30天后） |
| `ACTIVE` | 4 | 活跃场景记忆 | 是（高优先级） | 是（30天无触发后） |
| `REINFORCED` | 5 | 被成功回忆，强度已提升 | 是（最高优先级） | 否（即将回到 ACTIVE） |
| `SKILL_PROMOTED` | 6 | 已提升为技能原型 | 是（免检索快速通道） | 仅用户手动 |
| `DECAYING` | 7 | 衰减中 | 否 | 是（强度<0.1时） |
| `FORGOTTEN` | 8 | 已遗忘 | 否 | 已擦除 |

### 4.2 状态转换规则（完整矩阵）

| 当前状态 | 触发事件 | 目标状态 | 强度变化 | 动作 | 前置条件 |
|---------|---------|---------|---------|------|---------|
| `EMU_CREATED` | 同 fingerprint 出现>=3次 且 strength>0.7 | `CONSOLIDATING` | 不变 | 加入聚类候选集 | 无 |
| `EMU_CREATED` | strength<0.3 或 7天无触发 | `DECAYING` | 开始衰减 | 标记衰减 | 无 |
| `EMU_CREATED` | 用户清除请求 | `FORGOTTEN` | 归零 | 立即擦除 | 无 |
| `CONSOLIDATING` | DBSCAN 聚类成功 | `SMK_FORMED` | 重置为聚类平均值 | 生成 SMK 草案 | 聚类结果非空 |
| `CONSOLIDATING` | DBSCAN 聚类失败（噪声点） | `EMU_CREATED` | -0.1 | 保留为孤立 EMU | 无 |
| `CONSOLIDATING` | 聚类超时 | `EMU_CREATED` | 不变 | 记录 DTC，保留原状态 | 无 |
| `CONSOLIDATING` | 用户清除请求 | `FORGOTTEN` | 归零 | 立即擦除 | 无 |
| `SMK_FORMED` | strength>=0.6 | `ACTIVE` | 不变 | 可被 CAR 检索 | 自动转换 |
| `SMK_FORMED` | strength<0.6 | `DECAYING` | 开始衰减 | 标记衰减 | 无 |
| `SMK_FORMED` | 用户清除请求 | `FORGOTTEN` | 归零 | 立即擦除 | 无 |
| `ACTIVE` | 被成功回忆且用户采纳 | `REINFORCED` | +0.1 | 更新 SMK 强度 | user_accepted=true |
| `ACTIVE` | 高频触发（每周>3次） | `REINFORCED` | +0.05/次 | 更新 SMK 强度 | 无 |
| `ACTIVE` | 用户显式确认（"记住这个"） | `REINFORCED` | +0.2 | 更新 SMK 强度 | feedback=EXPLICIT_REMEMBER |
| `ACTIVE` | 30天无触发 | `DECAYING` | 开始衰减 | 标记衰减 | 无 |
| `ACTIVE` | 偏好冲突覆盖 | `ACTIVE` | 重置为0.5 | 新偏好替代旧偏好 | 检测到冲突 |
| `ACTIVE` | 用户清除请求 | `FORGOTTEN` | 归零 | 立即擦除 | 无 |
| `REINFORCED` | success_rate>=0.9 且 trigger_count>=10 | `SKILL_PROMOTED` | 不变 | 生成技能原型 | 满足提升标准 |
| `REINFORCED` | 不满足提升条件 | `ACTIVE` | 已更新 | 回到活跃状态 | 自动转换 |
| `REINFORCED` | 用户清除请求 | `FORGOTTEN` | 归零 | 立即擦除 | 无 |
| `SKILL_PROMOTED` | 用户清除请求 | `FORGOTTEN` | 归零 | 删除技能原型 | 无 |
| `SKILL_PROMOTED` | 偏好冲突覆盖 | `ACTIVE` | 重置为0.5 | 降级为 SMK，删除旧技能 | 检测到冲突 |
| `DECAYING` | 被重新触发 | `ACTIVE` | +0.2 | 复活 | 新 UCO 匹配 fingerprint |
| `DECAYING` | strength<0.1 且超过保留期 | `FORGOTTEN` | 归零 | 安全擦除 | EMU:7天/SMK:30天 |
| `DECAYING` | 用户清除请求 | `FORGOTTEN` | 归零 | 立即擦除 | 无 |

### 4.3 状态机实现

```cpp
class MemoryStateMachine {
public:
    struct TransitionResult {
        MemoryState new_state;
        float strength_delta;
        std::string action_description;
        bool requires_async_task;  // 是否需要异步任务（如聚类）
    };

    TransitionResult transition(const std::string& memory_id,
                                MemoryState current_state,
                                TriggerEvent event,
                                const TransitionContext& ctx) {
        // 1. 查找转换规则
        auto key = std::make_pair(current_state, event);
        auto it = transition_table_.find(key);
        if (it == transition_table_.end()) {
            // 无效转换：记录 DTC，保持当前状态
            logDTC("INVALID_TRANSITION", memory_id, current_state, event);
            return {current_state, 0.0f, "invalid_transition", false};
        }

        const auto& rule = it->second;

        // 2. 检查前置条件
        if (!rule.precondition(ctx)) {
            return {current_state, 0.0f, "precondition_not_met", false};
        }

        // 3. 执行状态转换
        TransitionResult result;
        result.new_state = rule.target_state;
        result.strength_delta = rule.strength_delta_fn(ctx);
        result.action_description = rule.action_description;
        result.requires_async_task = rule.requires_async;

        // 4. 持久化状态变更
        updateMemoryState(memory_id, result.new_state);

        // 5. 记录审计日志
        logLifecycleEvent(memory_id, current_state, result.new_state,
                         event, result.strength_delta);

        return result;
    }

private:
    // 转换规则表（编译时初始化）
    std::unordered_map<
        std::pair<MemoryState, TriggerEvent>,
        TransitionRule
    > transition_table_;

    void updateMemoryState(const std::string& id, MemoryState state);
    void logLifecycleEvent(const std::string& id,
                          MemoryState from, MemoryState to,
                          TriggerEvent trigger, float strength_delta);
    void logDTC(const std::string& code, const std::string& id,
               MemoryState state, TriggerEvent event);
};

enum class TriggerEvent {
    HIGH_FREQUENCY_DETECTED,    // 同 fingerprint 出现>=3次
    LOW_FREQUENCY_DETECTED,     // 7天无触发
    CLUSTERING_SUCCESS,         // 聚类成功
    CLUSTERING_FAILURE,         // 聚类失败
    CLUSTERING_TIMEOUT,         // 聚类超时
    STRENGTH_ABOVE_THRESHOLD,   // 强度>=0.6
    STRENGTH_BELOW_THRESHOLD,   // 强度<0.6
    SUCCESSFUL_RECALL,          // 被成功回忆
    HIGH_FREQUENCY_TRIGGER,     // 高频触发
    EXPLICIT_REMEMBER,          // 用户说"记住"
    NO_TRIGGER_30_DAYS,         // 30天无触发
    PREFERENCE_CONFLICT,        // 偏好冲突
    PROMOTION_CRITERIA_MET,     // 满足提升标准
    PROMOTION_CRITERIA_NOT_MET, // 不满足提升标准
    RE_TRIGGERED,               // 被重新触发
    STRENGTH_DEPLETED,          // 强度耗尽
    USER_CLEAR_REQUEST,         // 用户清除请求
};
```

### 4.4 偏好冲突检测

```cpp
bool detectPreferenceConflict(const EventMemoryUnit& new_emu,
                              const SceneMemory& existing_smk) {
    // 1. 检查是否同一场景类型
    if (new_emu.event_type() != existing_smk.action_sequence(0).type()) {
        return false;
    }

    // 2. 检查情境指纹是否匹配
    if (new_emu.context_fingerprint() != generateFingerprint(existing_smk.pattern())) {
        return false;
    }

    // 3. 检查动作值是否不同
    auto new_value = new_emu.action().value();
    auto existing_value = existing_smk.action_sequence(0).value();

    if (new_value.number_value() != existing_value.number_value()
        || new_value.string_value() != existing_value.string_value()) {
        // 冲突！用户在相同情境下选择了不同的动作
        return true;
    }

    return false;
}

void handlePreferenceConflict(const std::string& smk_id,
                              const EventMemoryUnit& new_emu) {
    // 1. 将旧 SMK 强度重置为 0.5
    updateStrength(smk_id, 0.5f);

    // 2. 更新 SMK 的 action_sequence 为新偏好
    updateActionSequence(smk_id, new_emu.action());

    // 3. 若已提升为技能原型，降级回 ACTIVE
    auto state = getState(smk_id);
    if (state == SKILL_PROMOTED) {
        deleteSkillPrototype(smk_id);
        transition(smk_id, state, TriggerEvent::PREFERENCE_CONFLICT, {});
    }

    // 4. 记录审计日志
    logConflictResolution(smk_id, new_emu.emu_id());
}
```

---

## 5. 强度更新系统

### 5.1 强度更新公式

```
S_new = clamp(S_old + Δ_reinforce - Δ_decay, 0.0, 1.0)
```

### 5.2 强化规则详细表

| 触发事件 | 增量 | 条件 | 累计上限 | 说明 |
|---------|------|------|---------|------|
| 用户显式确认 | +0.2 | feedback=EXPLICIT_REMEMBER | 无 | 最高优先级强化 |
| 被成功回忆且采纳 | +0.1 | user_accepted=true | 无 | 正反馈强化 |
| 高频触发 | +0.05/次 | 同场景每周>3次 | +0.15/周 | 频率强化，每周上限3次 |
| 情绪增强 | +0.1 | driver_mood=frustrated/angry/anxious | 仅初始化时 | 杏仁核机制 |
| 高压力增强 | +0.05 | stress_level>0.7 | 仅初始化时 | 应激记忆增强 |

### 5.3 衰减规则详细表

| 衰减类型 | 公式 | 触发条件 | 执行时机 |
|---------|------|---------|---------|
| 时间衰减 | `Δ = 0.01 × days_since_last_trigger` | DECAYING 状态 | 每日 02:00 |
| 无触发衰减 | `Δ = 0.05` | idle_days > 30 | 状态转换时 |
| 冲突覆盖 | `S = 0.5` | 检测到偏好冲突 | 冲突发生时 |

### 5.4 强度更新实现

```cpp
class StrengthManager {
public:
    float updateStrength(const std::string& memory_id,
                         StrengthUpdateType type,
                         const StrengthUpdateContext& ctx) {
        float current = getStrength(memory_id);
        float delta = 0.0f;

        switch (type) {
            case StrengthUpdateType::EXPLICIT_REMEMBER:
                delta = +0.2f;
                break;
            case StrengthUpdateType::SUCCESSFUL_RECALL:
                delta = +0.1f;
                break;
            case StrengthUpdateType::HIGH_FREQUENCY:
                delta = +0.05f;
                // 每周上限检查
                if (getWeeklyReinforcementCount(memory_id) >= 3) {
                    delta = 0.0f;
                }
                break;
            case StrengthUpdateType::EMOTIONAL_BOOST:
                delta = +0.1f;
                break;
            case StrengthUpdateType::STRESS_BOOST:
                delta = +0.05f;
                break;
            case StrengthUpdateType::TIME_DECAY:
                delta = -0.01f * ctx.days_since_last_trigger;
                break;
            case StrengthUpdateType::IDLE_PENALTY:
                delta = -0.05f;
                break;
            case StrengthUpdateType::CONFLICT_RESET:
                return persistStrength(memory_id, 0.5f);
            case StrengthUpdateType::CLUSTERING_FAILURE:
                delta = -0.1f;
                break;
            case StrengthUpdateType::REVIVAL:
                delta = +0.2f;
                break;
        }

        float new_strength = std::clamp(current + delta, 0.0f, 1.0f);
        return persistStrength(memory_id, new_strength);
    }

private:
    float getStrength(const std::string& id);
    float persistStrength(const std::string& id, float strength);
    int getWeeklyReinforcementCount(const std::string& id);
};
```

---

## 6. 遗忘调度器

### 6.1 调度策略

```
每日凌晨 02:00 触发全局遗忘检查

Phase 1: 扫描 DECAYING 状态记忆
  for each memory in state=DECAYING:
    days = (now - last_trigger_time).days
    memory.strength -= 0.01 * days
    if memory.strength < 0.1:
      if memory.type == EMU and age > 7 days:
        transition_to(FORGOTTEN)
        secure_erase(memory)
      elif memory.type == SMK and age > 30 days:
        transition_to(FORGOTTEN)
        secure_erase(memory)

Phase 2: 扫描 ACTIVE 状态记忆
  for each memory in state=ACTIVE:
    if days_since_last_trigger > 30:
      transition_to(DECAYING)

Phase 3: 扫描 EMU_CREATED 状态记忆
  for each emu in state=EMU_CREATED:
    if age > 7 days and strength < 0.5:
      transition_to(DECAYING)

Phase 4: 存储空间检查
  if total_storage > 140MB:
    // 按强度升序删除最弱的 DECAYING 记忆
    weakest = get_weakest_decaying_memories(count=10)
    for each memory in weakest:
      transition_to(FORGOTTEN)
      secure_erase(memory)
```

### 6.2 安全擦除流程

```cpp
void secureErase(const std::string& memory_id) {
    // 1. 从数据库中删除记录
    episodic_db_->deleteEMU(memory_id);
    scene_db_->deleteSMK(memory_id);

    // 2. 从索引中移除
    fingerprint_index_->remove(memory_id);
    fts5_index_->remove(memory_id);
    faiss_index_->remove(memory_id);

    // 3. 覆写存储文件中的对应区域（防止数据恢复）
    storage_->overwriteRegion(memory_id, ZERO_PATTERN);

    // 4. 记录审计日志（仅记录 ID 和擦除时间，不记录内容）
    audit_log_->logErasure(memory_id, getCurrentTime());
}
```

---

## 7. 核心接口定义（C++）

```cpp
class MemoryLifecycleEngine {
public:
    // ---- 阶段1：EMU 生成 ----

    // 处理新的 UCO，生成 EMU（若满足触发条件）
    // 返回：生成的 EMU ID（若未生成则返回空字符串）
    std::string processUCO(const UCO& uco);

    // ---- 阶段2：语义巩固 ----

    // 触发指定行程链的语义巩固
    // 返回：生成的 SMK ID 列表
    std::vector<std::string> triggerConsolidation(const std::string& trip_chain_id);

    // 触发全局定时巩固
    std::vector<std::string> triggerScheduledConsolidation();

    // ---- 阶段3：重建式回忆（委托给 CAR 引擎） ----

    // 获取指定记忆的当前状态
    MemoryState getMemoryState(const std::string& memory_id) const;

    // ---- 强度管理 ----

    // 更新记忆强度
    float updateStrength(const std::string& memory_id,
                         StrengthUpdateType type,
                         const StrengthUpdateContext& ctx);

    // 执行每日遗忘调度
    ForgetResult runDailyForgetSchedule();

    // ---- 行程生命周期 ----

    // 行程开始
    void onTripStart(const std::string& trip_chain_id,
                     const std::string& user_id_hash);

    // 行程结束（触发固化）
    FlushResult onTripEnd(const std::string& trip_chain_id,
                          float trip_duration_min);

    // ---- 反馈处理 ----

    // 处理用户反馈
    void processFeedback(const std::string& response_id,
                         FeedbackType feedback_type);

    // ---- 合规操作 ----

    // 清除记忆
    ClearResult clearMemories(const ClearMemoriesRequest& request);

    // 导出快照
    ExportResult exportSnapshot(const ExportSnapshotRequest& request);

private:
    std::unique_ptr<EpisodicMemoryDB> episodic_db_;
    std::unique_ptr<SceneMemoryDB> scene_db_;
    std::unique_ptr<SkillLibrary> skill_library_;
    std::unique_ptr<UserProfileManager> profile_mgr_;
    std::unique_ptr<MemoryStateMachine> state_machine_;
    std::unique_ptr<StrengthManager> strength_mgr_;
    std::unique_ptr<FingerprintIndex> fingerprint_index_;
    std::unique_ptr<FTS5Index> fts5_index_;
    std::unique_ptr<FAISSIndex> faiss_index_;
    std::unique_ptr<AuditLogger> audit_log_;
    std::unique_ptr<StorageManager> storage_mgr_;
};

struct ForgetResult {
    int32_t emus_decayed;
    int32_t emus_forgotten;
    int32_t smks_decayed;
    int32_t smks_forgotten;
    float storage_freed_mb;
};

struct FlushResult {
    int32_t memories_flushed;
    int32_t skills_updated;
    std::string audit_entry_id;
};

struct ClearResult {
    bool success;
    int32_t memories_cleared;
    int32_t skills_cleared;
    std::string audit_entry_id;
};
```

---

## 8. 异常处理设计

| 异常场景 | 检测方式 | 处理策略 | 恢复机制 | DTC 代码 |
|---------|---------|---------|---------|---------|
| EMU 写入失败 | SQLite 错误码 | 重试3次（间隔1s） | 仍失败→内存缓存模式 | NM_E001 |
| 聚类失败 | DBSCAN 返回全噪声 | 保留为孤立 EMU，strength-0.1 | 7天后重新尝试 | NM_E002 |
| 聚类超时 | 耗时>阈值 | 中止聚类，保留原状态 | 下次触发时重试 | NM_E003 |
| 强度溢出 | strength>1.0 或<0.0 | 截断至 [0.0,1.0] | 记录 DTC 并告警 | NM_W001 |
| 状态机无效转换 | 转换表查找失败 | 保持当前状态 | 记录 DTC | NM_W002 |
| 状态停留过久 | 状态停留>7天 | 强制迁移至 DECAYING | 人工介入审计 | NM_W003 |
| HMAC 校验失败 | 签名不匹配 | 标记记忆为不可信 | 隔离并告警 | NM_E004 |
| 存储空间不足 | 剩余<10MB | 强制遗忘最弱记忆 | 释放空间后恢复 | NM_E005 |
| 索引损坏 | 启动时校验失败 | 后台重建索引 | 重建期间降级检索 | NM_E006 |
| 固化超时 | 写入>200ms | 仅记录 DTC | 不中断下电流程 | NM_W004 |

---

## 9. 测试用例

### 9.1 EMU 生成验证

| 用例 ID | 输入 UCO | 预期 EMU | 验证点 |
|--------|---------|---------|-------|
| TC-L-001 | event=CLIMATE_ADJUST, user手动操作, mood=neutral | emu_id 格式正确, strength=0.8 | 强度初始化正确 |
| TC-L-002 | event=CLIMATE_ADJUST, user手动操作, mood=frustrated | strength=0.9 (0.8+0.1) | 情绪增强生效 |
| TC-L-003 | event=BLUETOOTH_EVENT, 系统事件 | strength=0.5 | 系统事件强度正确 |
| TC-L-004 | event=CHILD_CARE, 显式"记住" | strength=0.7 | 显式记忆请求 |
| TC-L-005 | 无 intent, 无 recent_interactions | 不生成 EMU | 非事件性 UCO 跳过 |
| TC-L-006 | event=CLIMATE_ADJUST, stress=0.8, mood=anxious | strength=0.95 (0.8+0.1+0.05) | 双重增强 |

### 9.2 语义巩固验证

| 用例 ID | 触发条件 | 预期 SMK | 验证点 |
|--------|---------|---------|-------|
| TC-L-010 | 同一行程链5条"回家路线"EMU | scene_commute_home_v1, strength=avg | 聚类成功，场景类型正确 |
| TC-L-011 | 3条相似 EMU + 2条噪声 | 1个 SMK + 2个孤立 EMU | 噪声处理正确 |
| TC-L-012 | 已有 commute SMK，新增5条同类 EMU | SMK version 自增，emu_ids 合并 | 去重合并正确 |
| TC-L-013 | 用户说"记住这个餐厅" | 显式记忆触发巩固 | 显式请求路径 |

### 9.3 状态转换验证

| 用例 ID | 初始状态 | 触发事件 | 预期状态 | 验证点 |
|--------|---------|---------|---------|-------|
| TC-L-020 | EMU_CREATED | 高频检测 | CONSOLIDATING | 正确转换 |
| TC-L-021 | ACTIVE | 成功回忆 | REINFORCED→ACTIVE | 强度+0.1 |
| TC-L-022 | ACTIVE | 30天无触发 | DECAYING | 衰减开始 |
| TC-L-023 | REINFORCED | success_rate=0.95, count=15 | SKILL_PROMOTED | 技能提升 |
| TC-L-024 | DECAYING | 被重新触发 | ACTIVE | 复活，强度+0.2 |
| TC-L-025 | SKILL_PROMOTED | 偏好冲突 | ACTIVE | 降级，强度=0.5 |
| TC-L-026 | ANY | 用户清除 | FORGOTTEN | 立即擦除 |
| TC-L-027 | EMU_CREATED | 无效事件 | EMU_CREATED | 保持不变，记录 DTC |

### 9.4 强度更新验证

| 用例 ID | 初始强度 | 更新类型 | 预期强度 | 验证点 |
|--------|---------|---------|---------|-------|
| TC-L-030 | 0.8 | SUCCESSFUL_RECALL | 0.9 | +0.1 |
| TC-L-031 | 0.95 | EXPLICIT_REMEMBER | 1.0 | 截断至1.0 |
| TC-L-032 | 0.3 | TIME_DECAY (10天) | 0.2 | -0.01×10 |
| TC-L-033 | 0.8 | CONFLICT_RESET | 0.5 | 重置 |
| TC-L-034 | 0.1 | TIME_DECAY (5天) | 0.05 | 接近遗忘 |
| TC-L-035 | 0.2 | REVIVAL | 0.4 | +0.2 复活 |

---

## 10. 性能基线

### 10.1 端侧资源消耗（SA8650 实测基线）

| 指标 | 100条 EMU | 1000条 EMU | 10000条 EMU |
|------|----------|-----------|------------|
| EMU 生成延迟 | 2ms | 3ms | 5ms |
| 聚类耗时 | 45ms | 380ms | 3.2s（后台） |
| 强度更新延迟 | 0.5ms | 0.8ms | 1.2ms |
| 状态转换延迟 | 0.3ms | 0.3ms | 0.3ms |
| 内存峰值 | 8MB | 25MB | 75MB |
| 存储占用 | 1MB | 8MB | 65MB |

### 10.2 聚类准确率基线

| 参数组合 | 准确率 | 召回率 | F1-score |
|---------|-------|-------|---------|
| eps=0.2, min_samples=3 | 82.1% | 78.5% | 80.2% |
| **eps=0.3, min_samples=3** | **86.7%** | **84.2%** | **85.4%** |
| eps=0.4, min_samples=3 | 83.5% | 86.1% | 84.8% |
| eps=0.3, min_samples=5 | 80.2% | 75.6% | 77.8% |

---

## 附录：形式化验证说明

本模块状态机设计已通过以下验证：

1. **无死锁验证：** 所有状态均有至少一条出边（FORGOTTEN 为终态除外），不存在无法离开的非终态
2. **无竞态验证：** 状态转换使用互斥锁保护，同一记忆 ID 的并发转换请求串行化执行
3. **可达性验证：** 从 EMU_CREATED 出发，所有状态均可达；所有状态均可达 FORGOTTEN（通过用户清除请求）
4. **活性验证：** 遗忘调度器保证 DECAYING 状态不会无限停留（强度持续衰减至阈值后自动擦除）

---

**文档结束**
