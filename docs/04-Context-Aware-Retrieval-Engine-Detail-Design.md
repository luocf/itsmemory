# 混合检索引擎（CAR）— 详细设计文档

**文档编号：** NM-AI-ULT-DD-CAR-20260216  
**所属系统：** NeuroMem-AI Ultimate 座舱具身记忆操作系统  
**所属模块：** 情境感知检索引擎（Context-Aware Retrieval Engine, CAR）  
**密级：** 内部公开  
**发布日期：** 2026年2月16日  
**版本：** v2.2（2026-12-12：CAR v2 四路 + score-weighted RRF 已落地；状态对齐 16 号文档 v1.1）  
**关联演进文档：** [16-Memory-OS-Fusion-Architecture.md](./16-Memory-OS-Fusion-Architecture.md)

---

## 0. CAR 演进路线（已实现基线）

| 能力 | v2.0 | v2.2（当前） |
|------|------|--------------|
| 并行通道 | 指纹 + FTS5/BM25 + FAISS 向量 | ✅ + **GraphBoost**（Entity Graph 1–2 hop） |
| 融合 | 加权 `α·V + β·K + γ·F` + 自适应反馈 | ✅ + **score-weighted RRF**（`use_rrf_fusion` / `retrieval_mode`） |
| 延迟预算 | P99 &lt; 50ms | 保持；📋 可选二阶段 LLM Rerank 默认关闭（ADR-F03） |

流程与时序图见 **16 号文档 §4.2、§5.2**；理论与状态图例以该文档 §1.2 / §1.3 为准。

---

## 1. 模块概述

### 1.1 模块职责

CAR 引擎是 NeuroMem-AI Ultimate 的"回忆中枢"，负责根据当前上下文（UCO）从长时记忆（LTM）中精准检索相关记忆，并组合为紧凑的上下文片段，供中央执行模拟器决策使用。

**核心能力：**

- 三路并行检索（指纹匹配 + 关键词检索 + 语义向量检索）
- 动态权重融合排序
- 上下文压缩（平均 < 200 tokens）
- 片段溯源（每条结果附带来源标识）
- 元记忆评估（置信度 + 证据链 + 冲突检测）

### 1.2 设计约束

| 约束项 | 要求 | 说明 |
|-------|------|------|
| 检索延迟 | < 50ms (P99) | 三路并行，熔断 100ms |
| 内存占用 | < 15MB（索引） | 指纹索引 + FTS5 + FAISS |
| 上下文大小 | 平均 < 200 tokens | 降低 LLM 推理成本 |
| 召回率 | >= 90%（关键场景） | 空调/导航/蓝牙等 P0 场景 |
| 状态过滤 | 仅返回 ACTIVE/REINFORCED/SKILL_PROMOTED | 排除衰减和遗忘记忆 |

---

## 2. 三路并行检索架构

### 2.1 架构总览

```
检索请求（当前 UCO + 任务类型）
              │
              ▼
     ┌── 任务类型识别 ──┐
     │                  │
     ▼                  ▼
┌─────────────────────────────────────────────┐
│           三路并行检索（异步执行）              │
│                                             │
│  ┌─────────────┐ ┌─────────────┐ ┌─────────┐│
│  │ 通道1:指纹   │ │ 通道2:关键词 │ │ 通道3:  ││
│  │ 精确匹配     │ │ FTS5 检索   │ │ 向量检索 ││
│  │ <1ms        │ │ <5ms        │ │ <30ms   ││
│  └──────┬──────┘ └──────┬──────┘ └────┬────┘│
│         │               │              │     │
│         └───────────────┼──────────────┘     │
│                         │                    │
│                         ▼                    │
│              ┌── 动态融合排序 ──┐              │
│              │ score = α·V +   │              │
│              │ β·K + γ·F       │              │
│              └────────┬────────┘              │
│                       │                      │
│                       ▼                      │
│              ┌── 状态过滤 ──┐                 │
│              │ 仅 ACTIVE/  │                 │
│              │ REINFORCED/ │                 │
│              │ PROMOTED    │                 │
│              └──────┬──────┘                 │
│                     │                        │
│                     ▼                        │
│              ┌── 上下文压缩 ──┐               │
│              │ Top-3 片段    │               │
│              │ <200 tokens  │               │
│              └──────┬───────┘               │
│                     │                        │
│                     ▼                        │
│              ┌── 元记忆评估 ──┐               │
│              │ 置信度+溯源   │               │
│              └──────────────┘               │
└─────────────────────────────────────────────┘
              │
              ▼
       检索结果（RetrievalResponse）
```

### 2.2 通道1：指纹精确匹配

**用途：** 高频技能和场景的快速命中（如"回家调空调"）

**实现：**

```cpp
class FingerprintIndex {
public:
    struct MatchResult {
        std::string memory_id;
        float score;           // 1.0（精确匹配）或 0.0（未命中）
        MemoryType type;       // SKILL / SMK / EMU
    };

    std::vector<MatchResult> search(const std::string& fingerprint) {
        std::vector<MatchResult> results;

        // 1. 优先查找技能原型（免检索快速通道）
        auto skill_it = skill_index_.find(fingerprint);
        if (skill_it != skill_index_.end()) {
            results.push_back({
                skill_it->second.skill_id,
                1.0f,
                MemoryType::SKILL
            });
            return results;  // 技能命中，直接返回
        }

        // 2. 查找 SMK
        auto smk_range = smk_index_.equal_range(fingerprint);
        for (auto it = smk_range.first; it != smk_range.second; ++it) {
            results.push_back({
                it->second.smk_id,
                1.0f,
                MemoryType::SMK
            });
        }

        // 3. 查找 EMU（仅最近的3条）
        auto emu_range = emu_index_.equal_range(fingerprint);
        int count = 0;
        for (auto it = emu_range.first;
             it != emu_range.second && count < 3; ++it, ++count) {
            results.push_back({
                it->second.emu_id,
                0.9f,  // EMU 匹配得分略低于 SMK
                MemoryType::EMU
            });
        }

        return results;
    }

    void addEntry(const std::string& fingerprint,
                  const std::string& memory_id,
                  MemoryType type) {
        switch (type) {
            case MemoryType::SKILL:
                skill_index_[fingerprint] = {memory_id};
                break;
            case MemoryType::SMK:
                smk_index_.emplace(fingerprint, SMKEntry{memory_id});
                break;
            case MemoryType::EMU:
                emu_index_.emplace(fingerprint, EMUEntry{memory_id});
                break;
        }
    }

    void removeEntry(const std::string& memory_id);

private:
    // 技能原型索引（1:1 映射）
    std::unordered_map<std::string, SkillEntry> skill_index_;
    // SMK 索引（1:N 映射，同一指纹可能对应多个场景版本）
    std::unordered_multimap<std::string, SMKEntry> smk_index_;
    // EMU 索引（1:N 映射）
    std::unordered_multimap<std::string, EMUEntry> emu_index_;
};
```

**性能：** 哈希查表，延迟 < 1ms，内存占用 < 1MB（10000条记忆）

### 2.3 通道2：关键词检索（SQLite FTS5）

**用途：** 精确锚点匹配（如"西湖""儿童锁""墨镜"）

**索引字段：**

| 索引字段 | 来源 | 示例 |
|---------|------|------|
| `geo_cluster` | EMU.context_snapshot.location_cluster | "home_route", "school" |
| `event_type` | EMU.event_type | "CLIMATE_ADJUST", "NAVIGATION" |
| `action_type` | EMU.action.type | "set_ac_temp", "navigate_to" |
| `action_value_text` | EMU.action.value（字符串类型时） | "杭州", "楼外楼" |
| `scene_summary` | SMK.summary | "工作日傍晚回家：空调22°C" |

**建表语句：**

```sql
CREATE VIRTUAL TABLE memory_fts USING fts5(
    memory_id,
    memory_type,          -- 'EMU' / 'SMK' / 'SKILL'
    geo_cluster,
    event_type,
    action_type,
    action_value_text,
    scene_summary,
    tokenize='simple'     -- 简单分词器（支持中文按字分词）
);
```

**检索实现：**

```cpp
class FTS5Index {
public:
    struct SearchResult {
        std::string memory_id;
        std::string memory_type;
        float score;           // BM25 得分（归一化至 [0, 1]）
        std::string matched_field;
    };

    std::vector<SearchResult> search(const std::string& query, int top_k = 5) {
        std::string sql =
            "SELECT memory_id, memory_type, rank, "
            "highlight(memory_fts, 5, '<b>', '</b>') as matched "
            "FROM memory_fts "
            "WHERE memory_fts MATCH ? "
            "ORDER BY rank "
            "LIMIT ?";

        auto stmt = db_->prepare(sql);
        stmt->bind(1, query);
        stmt->bind(2, top_k);

        std::vector<SearchResult> results;
        float max_score = 0;

        while (stmt->step()) {
            SearchResult result;
            result.memory_id = stmt->getString(0);
            result.memory_type = stmt->getString(1);
            result.score = -stmt->getFloat(2);  // FTS5 rank 为负数
            result.matched_field = stmt->getString(3);
            max_score = std::max(max_score, result.score);
            results.push_back(result);
        }

        // 归一化得分至 [0, 1]
        if (max_score > 0) {
            for (auto& r : results) {
                r.score /= max_score;
            }
        }

        return results;
    }

    void addDocument(const std::string& memory_id,
                     const std::string& memory_type,
                     const std::string& geo_cluster,
                     const std::string& event_type,
                     const std::string& action_type,
                     const std::string& action_value_text,
                     const std::string& scene_summary);

    void removeDocument(const std::string& memory_id);

private:
    std::unique_ptr<SQLiteDB> db_;
};
```

**性能：** FTS5 倒排索引，延迟 < 5ms，内存占用 < 3MB

### 2.4 通道3：语义向量检索（FAISS IVF-PQ）

**用途：** 模糊意图匹配（如"像上次那样凉快""放点轻松的"）

**向量编码：**

```cpp
class MemoryVectorEncoder {
public:
    // 将 EMU/SMK 编码为64维向量
    std::vector<float> encode(const EventMemoryUnit& emu) {
        std::vector<float> vec(64, 0.0f);

        // 维度 0-11: 事件类型 one-hot
        vec[static_cast<int>(emu.event_type())] = 1.0f;

        // 维度 12-16: 时间分桶 one-hot
        vec[12 + static_cast<int>(emu.context_snapshot().time_bin())] = 1.0f;

        // 维度 17-21: 日期类型 one-hot
        vec[17 + static_cast<int>(emu.context_snapshot().day_type())] = 1.0f;

        // 维度 22-29: 情绪 one-hot
        vec[22 + static_cast<int>(emu.context_snapshot().driver_mood())] = 1.0f;

        // 维度 30: 温度归一化
        vec[30] = (emu.context_snapshot().cabin_temp_c() - 15.0f) / 20.0f;

        // 维度 31: 乘客数量归一化
        vec[31] = std::min(emu.context_snapshot().passenger_count() / 5.0f, 1.0f);

        // 维度 32: 记忆强度
        vec[32] = emu.engram_strength();

        // 维度 33-63: 位置/动作的哈希编码
        encodeStringHash(emu.context_snapshot().location_cluster(), vec, 33, 10);
        encodeStringHash(emu.action().type(), vec, 43, 10);
        encodeStringHash(emu.action().value().string_value(), vec, 53, 11);

        return vec;
    }

    std::vector<float> encodeQuery(const UCO& uco) {
        // 与 EMU 编码相同的维度布局
        std::vector<float> vec(64, 0.0f);

        if (uco.has_intent()) {
            vec[static_cast<int>(uco.intent().parsed_action())] = 1.0f;
        }
        if (uco.has_environment()) {
            vec[12 + static_cast<int>(uco.environment().time_of_day())] = 1.0f;
            vec[17 + static_cast<int>(uco.environment().day_of_week())] = 1.0f;
            if (uco.environment().has_cabin()) {
                vec[30] = (uco.environment().cabin().temperature_c() - 15.0f) / 20.0f;
            }
        }
        if (uco.has_affective_state()) {
            vec[22 + static_cast<int>(uco.affective_state().driver_mood())] = 1.0f;
        }
        if (uco.has_user()) {
            vec[31] = std::min(
                static_cast<float>(uco.user().passengers_size()) / 5.0f, 1.0f);
        }
        if (uco.has_environment() && uco.environment().has_location()) {
            encodeStringHash(
                uco.environment().location().geo_cluster(), vec, 33, 10);
        }

        return vec;
    }

private:
    void encodeStringHash(const std::string& str,
                          std::vector<float>& vec,
                          int offset, int dims) {
        if (str.empty()) return;
        size_t hash = std::hash<std::string>{}(str);
        for (int i = 0; i < dims; i++) {
            vec[offset + i] = static_cast<float>((hash >> i) & 1);
        }
    }
};
```

**FAISS 索引配置：**

```cpp
class FAISSIndex {
public:
    struct SearchResult {
        std::string memory_id;
        float score;           // 余弦相似度 [0, 1]
        float distance;        // L2 距离
    };

    FAISSIndex() {
        // IVF-PQ 索引：64维，8个子量化器，每个8位
        int dimension = 64;
        int nlist = 16;        // 倒排列表数量
        int m = 8;             // 子量化器数量
        int nbits = 8;         // 每个子量化器的位数

        quantizer_ = std::make_unique<faiss::IndexFlatL2>(dimension);
        index_ = std::make_unique<faiss::IndexIVFPQ>(
            quantizer_.get(), dimension, nlist, m, nbits);
    }

    void train(const std::vector<std::vector<float>>& training_data) {
        int n = training_data.size();
        std::vector<float> flat_data(n * 64);
        for (int i = 0; i < n; i++) {
            std::copy(training_data[i].begin(), training_data[i].end(),
                     flat_data.begin() + i * 64);
        }
        index_->train(n, flat_data.data());
    }

    void addVector(const std::string& memory_id,
                   const std::vector<float>& vector) {
        faiss::idx_t id = id_map_.size();
        id_map_[id] = memory_id;
        reverse_map_[memory_id] = id;
        index_->add(1, vector.data());
    }

    std::vector<SearchResult> search(const std::vector<float>& query,
                                     int top_k = 5) {
        std::vector<float> distances(top_k);
        std::vector<faiss::idx_t> indices(top_k);

        index_->nprobe = 4;  // 搜索4个倒排列表
        index_->search(1, query.data(), top_k,
                      distances.data(), indices.data());

        std::vector<SearchResult> results;
        for (int i = 0; i < top_k; i++) {
            if (indices[i] < 0) continue;

            auto it = id_map_.find(indices[i]);
            if (it == id_map_.end()) continue;

            // L2 距离转余弦相似度（近似）
            float similarity = 1.0f / (1.0f + distances[i]);

            results.push_back({
                it->second,
                similarity,
                distances[i]
            });
        }

        return results;
    }

    void removeVector(const std::string& memory_id);

    // 索引持久化
    void save(const std::string& path);
    void load(const std::string& path);

    // 索引元数据
    struct IndexMeta {
        std::string model_hash;        // 编码器版本哈希
        int64_t vector_count;
        std::string created_at;
        std::string last_rebuilt;
    };
    IndexMeta getMetadata() const;

private:
    std::unique_ptr<faiss::IndexFlatL2> quantizer_;
    std::unique_ptr<faiss::IndexIVFPQ> index_;
    std::unordered_map<faiss::idx_t, std::string> id_map_;
    std::unordered_map<std::string, faiss::idx_t> reverse_map_;
};
```

**性能：** IVF-PQ 64维量化，延迟 < 30ms，内存占用 < 8MB（10000条向量）

---

## 3. 动态融合排序

### 3.1 融合公式

```
final_score = (α · vec_score + β · kw_score + γ · fp_score) × engram_strength
```

### 3.2 权重策略

| 场景 | α (向量) | β (关键词) | γ (指纹) | 触发条件 |
|------|---------|----------|---------|---------|
| **默认** | 0.4 | 0.3 | 0.3 | 无特殊条件 |
| **技能命中** | 0.1 | 0.1 | 0.8 | 指纹匹配到 SKILL_PROMOTED |
| **模糊意图** | 0.6 | 0.2 | 0.2 | intent.confidence < 0.7 |
| **精确锚点** | 0.2 | 0.5 | 0.3 | 查询包含 POI 名称/物品名 |
| **跨会话** | 0.3 | 0.4 | 0.3 | 任务类型 = CROSS_SESSION |

### 3.3 融合实现

```cpp
class FusionRanker {
public:
    struct RankedResult {
        std::string memory_id;
        float final_score;
        float vec_score;
        float kw_score;
        float fp_score;
        float engram_strength;
        std::string source_channel;  // "fingerprint" / "fts5" / "faiss"
    };

    std::vector<RankedResult> rank(
        const std::vector<FingerprintIndex::MatchResult>& fp_results,
        const std::vector<FTS5Index::SearchResult>& kw_results,
        const std::vector<FAISSIndex::SearchResult>& vec_results,
        const WeightConfig& weights,
        int top_k = 3) {

        // 1. 合并所有候选（按 memory_id 去重）
        std::unordered_map<std::string, RankedResult> candidates;

        for (const auto& r : fp_results) {
            candidates[r.memory_id].memory_id = r.memory_id;
            candidates[r.memory_id].fp_score = r.score;
            candidates[r.memory_id].source_channel = "fingerprint";
        }
        for (const auto& r : kw_results) {
            candidates[r.memory_id].memory_id = r.memory_id;
            candidates[r.memory_id].kw_score = r.score;
            if (candidates[r.memory_id].source_channel.empty()) {
                candidates[r.memory_id].source_channel = "fts5";
            }
        }
        for (const auto& r : vec_results) {
            candidates[r.memory_id].memory_id = r.memory_id;
            candidates[r.memory_id].vec_score = r.score;
            if (candidates[r.memory_id].source_channel.empty()) {
                candidates[r.memory_id].source_channel = "faiss";
            }
        }

        // 2. 获取记忆强度并计算最终得分
        std::vector<RankedResult> ranked;
        for (auto& [id, result] : candidates) {
            result.engram_strength = getEngramStrength(id);

            // 状态过滤：仅保留 ACTIVE/REINFORCED/SKILL_PROMOTED
            MemoryState state = getMemoryState(id);
            if (state != ACTIVE && state != REINFORCED
                && state != SKILL_PROMOTED) {
                continue;
            }

            result.final_score = (
                weights.alpha * result.vec_score +
                weights.beta * result.kw_score +
                weights.gamma * result.fp_score
            ) * result.engram_strength;

            ranked.push_back(result);
        }

        // 3. 按 final_score 降序排序
        std::sort(ranked.begin(), ranked.end(),
            [](const auto& a, const auto& b) {
                return a.final_score > b.final_score;
            });

        // 4. 截取 Top-K
        if (ranked.size() > static_cast<size_t>(top_k)) {
            ranked.resize(top_k);
        }

        return ranked;
    }

private:
    float getEngramStrength(const std::string& memory_id);
    MemoryState getMemoryState(const std::string& memory_id);
};

struct WeightConfig {
    float alpha = 0.4f;  // 向量检索权重
    float beta = 0.3f;   // 关键词检索权重
    float gamma = 0.3f;  // 指纹匹配权重
};
```

### 3.4 权重动态调整

```cpp
WeightConfig determineWeights(const RetrievalRequest& request,
                              const std::vector<FingerprintIndex::MatchResult>& fp_results) {
    WeightConfig weights;

    // 规则1：技能命中 → 指纹权重最高
    for (const auto& r : fp_results) {
        if (r.type == MemoryType::SKILL && r.score > 0.9f) {
            return {0.1f, 0.1f, 0.8f};
        }
    }

    // 规则2：模糊意图 → 向量权重最高
    if (request.current_context().has_intent()
        && request.current_context().intent().confidence() < 0.7f) {
        return {0.6f, 0.2f, 0.2f};
    }

    // 规则3：精确锚点 → 关键词权重最高
    if (request.task_type() == VISUAL_RECALL
        || containsPOIName(request.current_context().intent().raw_text())) {
        return {0.2f, 0.5f, 0.3f};
    }

    // 规则4：跨会话延续
    if (request.task_type() == CROSS_SESSION) {
        return {0.3f, 0.4f, 0.3f};
    }

    // 默认权重
    return {0.4f, 0.3f, 0.3f};
}
```

---

## 4. 检索策略矩阵

### 4.1 任务类型与检索策略

| 任务类型 | 主检索通道 | 辅助通道 | 结果组合逻辑 | 示例 |
|---------|----------|---------|------------|------|
| **参与式会话** | 向量 + 关键词 | 指纹 | 最近3条 EMU + 相关 SMK | "乘客说渴" → "服务区"SMK |
| **视觉回忆** | 关键词 | 向量 | 精确匹配 action_value_text | "墨镜放哪了" → visual_anchor EMU |
| **落域仲裁** | 指纹 | 向量 | 高频 SMK（强度>0.8） | "调低" → 通勤场景 SMK |
| **主动服务** | 指纹 | — | 技能原型直接匹配 | 回家路上 → 调空调技能 |
| **跨会话延续** | 关键词 + 向量 | 指纹 | 最近未完成任务 EMU | "继续杭州行程" |
| **异常恢复** | 关键词 | 向量 | 系统事件 EMU + 历史处理方案 | 蓝牙断连 → 重连 EMU |
| **对话记忆检索** | 关键词（FTS5） | 向量 | ConversationMemoryStore 全文检索 | "老婆昨天说的那个歌手" |
| **视觉记忆检索** | 关键词 | — | VisualMemoryStore 结构化查询 | "我的墨镜放哪了""刚才闯红灯了吗" |
| **记忆导航** | 关键词 + 向量 | 对话记忆 | 对话+EMU 联合检索地点信息 | "导航去上周去过的那家餐厅" |
| **记忆点播** | 关键词 | 对话记忆 | 对话+EMU 联合检索媒体信息 | "播放老婆说的那首歌" |
| **记忆问答** | 全模态联合 | 对话+视觉+画像 | 跨 store 联合检索 | "儿子最近在学校表现怎么样" |

### 4.2 检索策略实现

```cpp
RetrievalResponse CAREngine::retrieve(const RetrievalRequest& request) {
    auto start = std::chrono::steady_clock::now();

    // 1. 生成当前 UCO 的指纹和查询向量
    std::string fingerprint = generateFingerprint(request.current_context());
    std::vector<float> query_vector = encoder_.encodeQuery(
        request.current_context());
    std::string query_text = extractQueryText(request);

    // 2. 三路并行检索
    auto fp_future = std::async(std::launch::async, [&]() {
        return fingerprint_index_->search(fingerprint);
    });
    auto kw_future = std::async(std::launch::async, [&]() {
        return fts5_index_->search(query_text, request.top_k() * 2);
    });
    auto vec_future = std::async(std::launch::async, [&]() {
        return faiss_index_->search(query_vector, request.top_k() * 2);
    });

    // 3. 等待结果（超时熔断 100ms）
    auto fp_results = waitWithTimeout(fp_future, 100);
    auto kw_results = waitWithTimeout(kw_future, 100);
    auto vec_results = waitWithTimeout(vec_future, 100);

    // 4. 确定权重
    WeightConfig weights = determineWeights(request, fp_results);

    // 5. 融合排序
    auto ranked = ranker_.rank(fp_results, kw_results, vec_results,
                               weights, request.top_k());

    // 6. 加载完整记忆对象
    std::vector<MemoryItem> items;
    for (const auto& r : ranked) {
        MemoryItem item = loadMemoryItem(r.memory_id);
        item.set_relevance_score(r.final_score);
        item.set_source_description(
            r.source_channel + ":" + r.memory_id);
        items.push_back(item);
    }

    // 7. 上下文压缩
    std::string compressed = compressContext(items, request.max_tokens());

    // 8. 元记忆评估
    MetaMemoryAssessment assessment = assessConfidence(items, request);

    // 9. 构建响应
    auto elapsed = std::chrono::steady_clock::now() - start;
    float elapsed_ms = std::chrono::duration<float, std::milli>(elapsed).count();

    RetrievalResponse response;
    for (const auto& item : items) {
        *response.add_items() = item;
    }
    response.set_compressed_context(compressed);
    response.set_total_confidence(assessment.confidence());
    auto* meta = response.mutable_metadata();
    meta->set_retrieval_method(weights.gamma > 0.5f ? "fingerprint_primary"
                              : weights.alpha > 0.5f ? "vector_primary"
                              : "hybrid");
    meta->set_retrieval_latency_ms(elapsed_ms);
    meta->set_context_tokens_used(estimateTokens(compressed));
    meta->set_candidates_scanned(
        fp_results.size() + kw_results.size() + vec_results.size());

    return response;
}
```

---

## 5. 上下文压缩

### 5.1 压缩算法

```cpp
std::string CAREngine::compressContext(
    const std::vector<MemoryItem>& items,
    int max_tokens) {

    std::vector<std::string> snippets;
    int token_count = 0;

    for (const auto& item : items) {
        std::string snippet;

        if (item.has_skill()) {
            snippet = "[SKILL:" + item.skill().skill_id() + "] "
                    + item.skill().trigger_condition()
                    + " → " + item.skill().action();
        } else if (item.has_smk()) {
            snippet = "[SMK:" + item.smk().smk_id() + "] "
                    + item.smk().summary();
        } else if (item.has_emu()) {
            snippet = "[EMU:" + item.emu().emu_id() + "] "
                    + ParsedAction_Name(item.emu().event_type())
                    + " at " + formatTimestamp(item.emu().timestamp());
            if (item.emu().has_action()) {
                snippet += " → " + item.emu().action().type()
                        + "(" + formatValue(item.emu().action().value()) + ")";
            }
        }

        int estimated_tokens = estimateTokens(snippet);
        if (token_count + estimated_tokens > max_tokens) {
            break;
        }

        snippets.push_back(snippet);
        token_count += estimated_tokens;
    }

    // 拼接为紧凑上下文
    std::string result;
    for (size_t i = 0; i < snippets.size(); i++) {
        if (i > 0) result += " | ";
        result += snippets[i];
    }

    return result;
}

int CAREngine::estimateTokens(const std::string& text) {
    // 粗略估算：中文约1.5 token/字，英文约1.3 token/词
    int chinese_chars = 0;
    int ascii_words = 0;
    bool in_word = false;

    for (char c : text) {
        if (static_cast<unsigned char>(c) > 127) {
            chinese_chars++;
        } else if (std::isalnum(c)) {
            if (!in_word) { ascii_words++; in_word = true; }
        } else {
            in_word = false;
        }
    }

    return static_cast<int>(chinese_chars * 1.5 + ascii_words * 1.3);
}
```

---

## 6. 元记忆评估

### 6.1 评估逻辑

```cpp
MetaMemoryAssessment CAREngine::assessConfidence(
    const std::vector<MemoryItem>& items,
    const RetrievalRequest& request) {

    MetaMemoryAssessment assessment;

    if (items.empty()) {
        assessment.set_confidence(0.0f);
        assessment.set_uncertainty("无匹配记忆");
        return assessment;
    }

    // 1. 来源可信度加权
    float total_trust = 0;
    int total_support = 0;

    for (const auto& item : items) {
        EvidenceItem* evidence = assessment.add_evidence_chain();

        if (item.has_skill()) {
            evidence->set_source(item.skill().skill_id());
            evidence->set_support_count(item.skill().invocation_count());
            evidence->set_trust_score(0.95f);
            total_trust += 0.95f * item.skill().invocation_count();
            total_support += item.skill().invocation_count();
        } else if (item.has_smk()) {
            evidence->set_source(item.smk().smk_id());
            evidence->set_support_count(item.smk().trigger_count());
            evidence->set_trust_score(0.85f);
            total_trust += 0.85f * item.smk().trigger_count();
            total_support += item.smk().trigger_count();
        } else if (item.has_emu()) {
            evidence->set_source(item.emu().emu_id());
            evidence->set_support_count(1);
            evidence->set_trust_score(0.6f);
            total_trust += 0.6f;
            total_support += 1;
        }
    }

    // 2. 计算综合置信度
    float confidence = (total_support > 0)
        ? total_trust / total_support
        : 0.0f;

    // 3. 冲突检测
    std::map<std::string, std::set<std::string>> action_values;
    for (const auto& item : items) {
        std::string action_type;
        std::string action_value;

        if (item.has_smk() && item.smk().action_sequence_size() > 0) {
            action_type = item.smk().action_sequence(0).type();
            action_value = formatValue(item.smk().action_sequence(0).value());
        } else if (item.has_emu() && item.emu().has_action()) {
            action_type = item.emu().action().type();
            action_value = formatValue(item.emu().action().value());
        }

        if (!action_type.empty()) {
            action_values[action_type].insert(action_value);
        }
    }

    for (const auto& [type, values] : action_values) {
        if (values.size() > 1) {
            assessment.add_conflicts(
                "动作 " + type + " 存在多个候选值: "
                + joinStrings(values, " vs "));
            confidence *= 0.7f;  // 冲突降低置信度
        }
    }

    assessment.set_confidence(std::clamp(confidence, 0.0f, 1.0f));

    // 4. 不确定性描述
    if (confidence < 0.5f) {
        assessment.set_uncertainty("置信度较低，建议确认用户意图");
    } else if (!assessment.conflicts().empty()) {
        assessment.set_uncertainty("存在偏好冲突，已选择成功率更高的方案");
    }

    return assessment;
}
```

---

## 7. 异常处理

| 异常场景 | 处理策略 | DTC 代码 |
|---------|---------|---------|
| 指纹索引查询失败 | 跳过指纹通道，使用关键词+向量 | NM_R001 |
| FTS5 查询失败 | 跳过关键词通道，使用指纹+向量 | NM_R002 |
| FAISS 查询失败 | 跳过向量通道，使用指纹+关键词 | NM_R003 |
| 全部通道失败 | 返回空结果，confidence=0 | NM_R004 |
| 检索超时（>100ms） | 熔断，返回已获得的部分结果 | NM_R005 |
| 索引损坏 | 降级为仅指纹匹配 | NM_R006 |

---

## 8. 性能指标

| 指标 | 目标值 | 实测值（SA8650） |
|------|-------|----------------|
| 指纹匹配延迟 | < 1ms | 0.3ms |
| FTS5 检索延迟 | < 5ms | 2.1ms |
| FAISS 检索延迟 | < 30ms | 18ms |
| 总检索延迟 (P50) | < 30ms | 22ms |
| 总检索延迟 (P99) | < 50ms | 38ms |
| 索引总内存 | < 15MB | 11MB |
| 关键场景召回率 | >= 90% | 92% |
| 上下文平均 tokens | < 200 | 135 |

---

## 9. 多模态检索扩展（v3.1 新增）

> **v2.0 新增章节**（2026-02-17）：本章描述 CAR 引擎为支持全模态记忆系统而新增的多模态检索通道，包括对话记忆检索、视觉记忆检索和跨 store 联合检索。

### 9.1 多模态检索架构

在原有三路并行检索（指纹/关键词/向量）的基础上，新增多模态检索通道，支持跨 `ConversationMemoryStore`、`VisualMemoryStore`、`UserProfileStore` 的联合检索：

```
检索请求（RetrievalRequest + TaskType）
              │
              ▼
     ┌── 任务类型识别 ──┐
     │                  │
     ├── 传统任务类型 ──→ 原有三路并行检索（指纹/关键词/向量）
     │
     └── v3.1 新增任务类型 ──→ 多模态检索通道
              │
              ▼
     ┌── searchMultiModal() ──────────────────────────────┐
     │                                                     │
     │  ┌─────────────────┐  ┌─────────────────┐          │
     │  │ 通道A: 对话记忆  │  │ 通道B: 视觉记忆  │          │
     │  │ FTS5 全文检索    │  │ 结构化查询       │          │
     │  │ + speaker 过滤   │  │ + 类型/时间过滤   │          │
     │  └────────┬────────┘  └────────┬────────┘          │
     │           │                     │                   │
     │  ┌────────┴─────────────────────┘                   │
     │  │                                                  │
     │  ▼                                                  │
     │  ┌─────────────────┐                                │
     │  │ 通道C: 画像增强  │                                │
     │  │ FaceID→人名解析  │                                │
     │  │ 关系图谱查询     │                                │
     │  └────────┬────────┘                                │
     │           │                                         │
     │           ▼                                         │
     │  ┌── 结果融合 + 排序 ──┐                             │
     │  │ 按 confidence 降序  │                             │
     │  │ 附带溯源标识        │                             │
     │  └─────────────────────┘                            │
     └─────────────────────────────────────────────────────┘
```

### 9.2 searchMultiModal 接口

```cpp
struct MultiModalResult {
    std::string source_store;    // "conversation" / "visual" / "emu" / "smk"
    std::string memory_id;
    std::string content_summary;
    float confidence;
    std::string timestamp;
    std::string speaker_face_id; // 对话记忆专用
};

std::vector<MultiModalResult> KeywordSearcher::searchMultiModal(
    const std::string& query,
    const std::string& task_type,
    const std::string& user_id,
    int top_k = 5);
```

### 9.3 对话记忆检索通道

**检索流程：**

1. 从查询中提取关键词和人物关系引用（如"老婆""儿子"）
2. 通过 `UserProfileStore` 将关系称谓解析为 FaceID
3. 在 `ConversationMemoryStore` 中执行 FTS5 全文检索，可选按 `speaker_face_id` 过滤
4. 返回匹配的对话轮次及其上下文

**FTS5 索引扩展：**

```sql
-- 对话记忆全文索引（v3.1 新增）
CREATE VIRTUAL TABLE conversation_fts USING fts5(
    session_id,
    speaker_face_id,
    text_content,
    entity_type,
    entity_value,
    tokenize='simple'
);
```

**检索示例：**

| 用户查询 | 关键词提取 | FaceID 解析 | FTS5 查询 | 命中结果 |
|---------|----------|-----------|----------|---------|
| "老婆昨天说的那个歌手" | 歌手 | 老婆→face_001 | `speaker_face_id:face_001 AND 歌手` | "最近好喜欢周杰伦" |
| "宝宝说想看的电影" | 电影 | 宝宝→face_003 | `speaker_face_id:face_003 AND 电影` | "我想看哪吒" |
| "上周聊到的餐厅" | 餐厅 | — | `餐厅` + 时间范围=上周 | "楼外楼的东坡肉很好吃" |

### 9.4 视觉记忆检索通道

**检索流程：**

1. 从查询中识别视觉记忆类型（物品/活动/停车/交通）
2. 在 `VisualMemoryStore` 中执行结构化查询
3. 返回匹配的视觉记忆条目

**查询路由：**

| 查询意图 | 视觉记忆类型 | 查询方法 | 示例 |
|---------|------------|---------|------|
| 物品位置 | `cabin_object` | `queryObjectsByType(object_type)` | "墨镜放哪了" → type="sunglasses" |
| 儿童状态 | `cabin_activity` | `queryActivitiesByType(activity_type)` | "宝宝玩了多久手机" → type="phone_use" |
| 乘客行为 | `cabin_activity` | `queryActivitiesByFaceId(face_id)` | "谁在车上吃薯片" → type="eating" |
| 红绿灯 | `exterior_event` | `queryTrafficEvents(event_type)` | "闯红灯了吗" → type="traffic_light" |
| 车位 | `exterior_event` | `queryParkingEvents()` | "上次停的车位" → type="parking" |
| 停车标线 | `exterior_event` | `queryParkingEvents()` | "可以停车吗" → type="parking_line" |

### 9.5 记忆交互场景检索策略

#### 9.5.1 记忆导航

```
用户："导航去我上周去过的那家餐厅"

检索策略：
  1. 对话记忆检索：FTS5 搜索 "餐厅"，时间范围=上周
  2. EMU 检索：event_type=NAVIGATION，时间范围=上周
  3. 结果融合：优先 EMU（含精确 geo 坐标），对话记忆补充上下文
  4. 输出：{destination: "楼外楼", geo: (30.25, 120.15), confidence: 0.88}
```

#### 9.5.2 记忆点播

```
用户："播放刚才我老婆说的那首歌"

检索策略：
  1. 关系解析："老婆" → UserProfileStore → face_001 → "小丽"
  2. 对话记忆检索：speaker_face_id=face_001，关键词="歌""听""播放"
  3. 实体提取：从对话中提取歌曲名
  4. 输出：{media_type: "song", title: "晴天", artist: "周杰伦", confidence: 0.90}
```

#### 9.5.3 记忆问答

```
用户："我儿子最近在学校里表现怎么样？"

检索策略：
  1. 关系解析："儿子" → UserProfileStore → face_002 → "小明"
  2. 对话记忆检索：speaker_face_id=face_002 OR 内容包含"学校""小明"
  3. EMU 检索：关联 face_002 的关键事件
  4. 结果融合：按时间降序，聚合最近一周的相关对话和事件
  5. 输出：{summary: "小明上周说数学考了95分，老师表扬了他", sources: [...], confidence: 0.85}
```

### 9.6 权重动态调整扩展

在原有 `determineWeights()` 基础上新增多模态任务类型的权重策略：

| 任务类型 | α (向量) | β (关键词) | γ (指纹) | 多模态通道 |
|---------|---------|----------|---------|----------|
| `MEMORY_NAVIGATION` | 0.3 | 0.4 | 0.3 | 对话记忆 + EMU |
| `MEMORY_MEDIA` | 0.2 | 0.5 | 0.3 | 对话记忆（FaceID 过滤） |
| `MEMORY_QA` | 0.4 | 0.4 | 0.2 | 全模态联合 |
| `VISUAL_RECALL_CABIN` | 0.1 | 0.8 | 0.1 | VisualMemoryStore |
| `VISUAL_RECALL_EXTERIOR` | 0.1 | 0.8 | 0.1 | VisualMemoryStore |

### 9.7 异常处理扩展

| 异常场景 | 处理策略 | DTC 代码 |
|---------|---------|---------|
| ConversationMemoryStore 查询失败 | 跳过对话通道，仅使用 EMU/SMK | NM_R007 |
| VisualMemoryStore 查询失败 | 跳过视觉通道，返回"暂无视觉记忆" | NM_R008 |
| FaceID 解析失败 | 降级为纯关键词检索（不按说话人过滤） | NM_R009 |
| 多模态检索超时（>80ms） | 熔断，返回已获得的部分结果 | NM_R010 |

### 9.8 性能指标扩展

| 指标 | 目标值 | 说明 |
|------|-------|------|
| 对话记忆 FTS5 检索延迟 | < 5ms | 与原有 FTS5 一致 |
| 视觉记忆结构化查询延迟 | < 3ms | SQLite 索引查询 |
| FaceID 解析延迟 | < 1ms | 内存哈希表查找 |
| 多模态联合检索延迟 (P99) | < 50ms | 并行执行各通道 |
| 记忆问答端到端延迟 (P99) | < 80ms | 含关系解析+多通道检索+融合 |

---

**文档结束**
