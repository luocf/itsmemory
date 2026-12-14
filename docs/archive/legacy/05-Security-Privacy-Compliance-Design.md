# 安全与隐私合规设计文档

**文档编号：** NM-AI-ULT-DD-Security-20260216  
**所属系统：** NeuroMem-AI Ultimate 座舱具身记忆操作系统  
**所属模块：** 安全总线（Security Bus）  
**密级：** 内部公开  
**发布日期：** 2026年2月16日  
**版本：** v1.0  

---

## 1. 安全设计总览

### 1.1 安全架构

```
┌─────────────────────────────────────────────────────────────┐
│                      安全总线（Security Bus）                 │
│                                                             │
│  ┌─────────────┐  ┌─────────────┐  ┌─────────────────────┐ │
│  │ 隐私控制器   │  │ 行程固化器   │  │ 可审计存储管理器     │ │
│  │             │  │             │  │                     │ │
│  │ • 数据脱敏   │  │ • 熄火固化   │  │ • AES-256-GCM 加密  │ │
│  │ • 字段过滤   │  │ • 静默写入   │  │ • HMAC 签名        │ │
│  │ • 合规检查   │  │ • 超时熔断   │  │ • 索引元数据        │ │
│  └─────────────┘  └─────────────┘  │ • 审计日志          │ │
│                                    └─────────────────────┘ │
│  ┌─────────────────────────────────────────────────────┐   │
│  │                  合规 API 层                         │   │
│  │                                                     │   │
│  │  clear_memories_before()    → GDPR 被遗忘权          │   │
│  │  clear_memories_by_scene()  → 按场景清除              │   │
│  │  clear_memories_by_user()   → 按用户清除              │   │
│  │  export_memory_snapshot()   → 数据可携带权            │   │
│  │  get_memory_summary()      → 透明度                  │   │
│  └─────────────────────────────────────────────────────┘   │
└─────────────────────────────────────────────────────────────┘
```

### 1.2 安全设计原则

| 原则 | 说明 | 实现方式 |
|------|------|---------|
| **零原始数据** | 系统不接收、不存储任何原始音视频/传感器信号 | 仅接收结构化 UCO |
| **端侧优先** | 所有记忆数据本地加密存储，不默认上传云端 | AES-256-GCM + HSM |
| **最小必要** | 仅存储影响决策的关键字段 | UCO → ContextSnapshot 精简 |
| **用户可控** | 用户可查看、导出、清除所有记忆 | 合规 API + 车机设置页 |
| **可审计** | 所有记忆操作留有审计痕迹 | 审计日志 + DTC |
| **降级安全** | 安全模块失败时系统降级而非崩溃 | 分级降级策略 |

---

## 2. 数据安全设计

### 2.1 存储加密

#### 2.1.1 加密方案

| 组件 | 加密算法 | 密钥管理 | 说明 |
|------|---------|---------|------|
| EMU 文件 | AES-256-GCM | HSM 托管 | 每日一个加密文件 |
| SMK 文件 | AES-256-GCM | HSM 托管 | 每个场景一个文件 |
| 技能原型 | AES-256-GCM | HSM 托管 | 永久保留 |
| 用户画像 | AES-256-GCM | HSM 托管 | 每用户一个文件 |
| 索引文件 | 不加密 | — | 索引不含敏感内容 |
| 审计日志 | AES-256-GCM | HSM 托管 | 仅记录 ID 和时间 |

#### 2.1.2 加密实现

```cpp
class SecureStorage {
public:
    // 加密写入
    bool encryptAndWrite(const std::string& file_path,
                         const std::string& plaintext) {
        // 1. 从 HSM 获取密钥
        auto key = hsm_->getKey(KEY_ID_MEMORY_STORAGE);
        if (!key) {
            logDTC("NM_S001", "Failed to get encryption key from HSM");
            return false;
        }

        // 2. 生成随机 IV（12字节）
        uint8_t iv[12];
        if (!generateSecureRandom(iv, 12)) {
            logDTC("NM_S002", "Failed to generate IV");
            return false;
        }

        // 3. AES-256-GCM 加密
        std::string ciphertext;
        uint8_t tag[16];
        if (!aes256GcmEncrypt(key->data(), key->size(),
                              iv, 12,
                              reinterpret_cast<const uint8_t*>(plaintext.data()),
                              plaintext.size(),
                              nullptr, 0,  // 无 AAD
                              ciphertext, tag)) {
            logDTC("NM_S003", "Encryption failed");
            return false;
        }

        // 4. 写入文件：[IV(12)] [TAG(16)] [CIPHERTEXT]
        std::ofstream file(file_path, std::ios::binary);
        file.write(reinterpret_cast<const char*>(iv), 12);
        file.write(reinterpret_cast<const char*>(tag), 16);
        file.write(ciphertext.data(), ciphertext.size());
        file.close();

        return true;
    }

    // 解密读取
    bool readAndDecrypt(const std::string& file_path,
                        std::string& plaintext) {
        // 1. 读取文件
        std::ifstream file(file_path, std::ios::binary);
        if (!file.is_open()) return false;

        uint8_t iv[12], tag[16];
        file.read(reinterpret_cast<char*>(iv), 12);
        file.read(reinterpret_cast<char*>(tag), 16);

        std::string ciphertext(
            (std::istreambuf_iterator<char>(file)),
            std::istreambuf_iterator<char>());
        // 减去已读取的 IV 和 TAG
        file.close();

        // 2. 从 HSM 获取密钥
        auto key = hsm_->getKey(KEY_ID_MEMORY_STORAGE);
        if (!key) return false;

        // 3. AES-256-GCM 解密
        if (!aes256GcmDecrypt(key->data(), key->size(),
                              iv, 12,
                              reinterpret_cast<const uint8_t*>(ciphertext.data()),
                              ciphertext.size(),
                              nullptr, 0,
                              tag,
                              plaintext)) {
            logDTC("NM_S004", "Decryption failed - possible tampering");
            return false;
        }

        return true;
    }

private:
    std::unique_ptr<HSMInterface> hsm_;
    static constexpr const char* KEY_ID_MEMORY_STORAGE = "neuromem_storage_v1";
};
```

### 2.2 数据完整性（HMAC）

#### 2.2.1 签名方案

每条 EMU/SMK 存储时附加 HMAC-SHA256 签名，防止数据被篡改。

```cpp
class IntegrityManager {
public:
    // 生成 HMAC 签名
    std::string sign(const std::string& data) {
        auto key = hsm_->getKey(KEY_ID_HMAC);
        uint8_t hmac[32];
        hmacSha256(key->data(), key->size(),
                   reinterpret_cast<const uint8_t*>(data.data()),
                   data.size(), hmac);
        return base64Encode(hmac, 32);
    }

    // 验证 HMAC 签名
    bool verify(const std::string& data, const std::string& signature) {
        std::string expected = sign(data);
        // 常量时间比较，防止时序攻击
        return constantTimeCompare(expected, signature);
    }

    // 批量验证（启动时）
    struct VerifyResult {
        int total_checked;
        int passed;
        int failed;
        std::vector<std::string> failed_ids;
    };

    VerifyResult verifyAll() {
        VerifyResult result = {0, 0, 0, {}};

        // 遍历所有加密文件
        for (const auto& file : listEncryptedFiles()) {
            result.total_checked++;
            std::string data;
            if (!storage_->readAndDecrypt(file, data)) {
                result.failed++;
                result.failed_ids.push_back(file);
                continue;
            }

            // 解析并验证 HMAC
            auto memory = parseMemory(data);
            if (!verify(memory.content, memory.hmac_signature)) {
                result.failed++;
                result.failed_ids.push_back(memory.id);
                // 标记为不可信
                markUntrusted(memory.id);
            } else {
                result.passed++;
            }
        }

        return result;
    }

private:
    std::unique_ptr<HSMInterface> hsm_;
    std::unique_ptr<SecureStorage> storage_;
    static constexpr const char* KEY_ID_HMAC = "neuromem_hmac_v1";
};
```

### 2.3 HSM 密钥生命周期

| 阶段 | 操作 | 说明 |
|------|------|------|
| **生成** | 车辆首次激活时由 HSM 生成 | AES-256 密钥 + HMAC 密钥 |
| **存储** | 密钥永不离开 HSM | 仅通过 HSM API 使用 |
| **轮换** | 每12个月自动轮换 | 旧密钥保留用于解密历史数据 |
| **销毁** | 用户清除所有数据时 | 密钥销毁后数据不可恢复 |
| **备份** | 不备份 | 符合"端侧优先"原则 |

---

## 3. 隐私保护设计

### 3.1 数据最小化

#### 3.1.1 UCO → ContextSnapshot 精简规则

| UCO 字段 | 是否存入 EMU | 精简方式 |
|---------|------------|---------|
| `user.user_id` | 是（哈希后） | SHA-256 哈希 |
| `user.passengers` | 仅存数量 | `passenger_count = len(passengers)` |
| `intent.raw_text` | 否 | 仅存 `parsed_action` |
| `environment.location.geo_cluster` | 是 | 已是聚类 ID，非原始 GPS |
| `environment.location.poi_nearby` | 否 | 不存储 |
| `environment.cabin.temperature_c` | 是 | 原值存储 |
| `vehicle_state.speed_kmh` | 否 | 不存储（隐私敏感） |
| `vehicle_state.current_app` | 是 | 原值存储 |
| `affective_state.driver_mood` | 是 | 枚举值存储 |
| `affective_state.stress_level` | 否 | 仅用于初始化强度，不持久化 |
| `recent_interactions` | 仅最新1条 | 仅存 action + value + accepted |

#### 3.1.2 云同步脱敏规则（可选功能）

| 字段 | 脱敏方式 | 说明 |
|------|---------|------|
| 时间戳 | 模糊至 ±6小时 | 无法精确定位用户行程时间 |
| 位置 | 聚类至城市级 | "home_route" → "city_hangzhou" |
| 用户 ID | 二次哈希 | 云端无法关联到具体用户 |
| 动作值 | 范围化 | "22°C" → "20-25°C" |
| 情绪 | 保留 | 已是分类结果 |

### 3.2 用户控制

#### 3.2.1 车机设置页功能

```
车机设置 → 隐私与记忆
├── 记忆概览
│   ├── 活跃场景数量：12
│   ├── 活跃技能数量：5
│   ├── 最早记忆：2026-01-15
│   └── 存储占用：45MB
├── 场景管理
│   ├── 通勤场景（回家）    [查看详情] [清除]
│   ├── 通勤场景（上班）    [查看详情] [清除]
│   ├── 家庭出游           [查看详情] [清除]
│   └── ...
├── 数据操作
│   ├── [导出记忆摘要]     → JSON 文件
│   ├── [清除所有记忆]     → 二次确认
│   └── [清除指定时间前记忆] → 日期选择器
└── 云同步设置（可选）
    ├── 同步开关：[关闭]
    └── 同步范围：仅场景摘要
```

#### 3.2.2 合规 API 实现

```cpp
class ComplianceAPI {
public:
    // GDPR Art.17 — 被遗忘权
    ClearResult clearMemoriesBefore(
        const std::string& user_id_hash,
        const google::protobuf::Timestamp& before) {

        ClearResult result = {true, 0, 0, ""};

        // 1. 清除 EMU
        auto emus = episodic_db_->queryBefore(user_id_hash, before);
        for (const auto& emu : emus) {
            lifecycle_engine_->transition(
                emu.emu_id(), getState(emu.emu_id()),
                TriggerEvent::USER_CLEAR_REQUEST, {});
            result.memories_cleared++;
        }

        // 2. 清除关联 SMK
        auto smks = scene_db_->queryByEmuIds(
            extractIds(emus));
        for (const auto& smk : smks) {
            // 仅清除所有关联 EMU 都被清除的 SMK
            if (allEmusCleared(smk.emu_ids())) {
                scene_db_->deleteSMK(smk.smk_id());
                result.memories_cleared++;
            }
        }

        // 3. 清除关联技能原型
        auto skills = skill_library_->queryBySmkIds(
            extractSmkIds(smks));
        for (const auto& skill : skills) {
            skill_library_->deleteSkill(skill.skill_id());
            result.skills_cleared++;
        }

        // 4. 更新索引
        rebuildIndexes();

        // 5. 记录审计日志
        result.audit_entry_id = audit_log_->logClearOperation(
            user_id_hash, "clear_before", before, result);

        return result;
    }

    // GDPR Art.17 — 按场景清除
    ClearResult clearMemoriesByScene(
        const std::string& user_id_hash,
        SceneType scene_type) {

        ClearResult result = {true, 0, 0, ""};

        auto smks = scene_db_->queryByType(user_id_hash, scene_type);
        for (const auto& smk : smks) {
            // 清除关联 EMU
            for (const auto& emu_id : smk.emu_ids()) {
                lifecycle_engine_->transition(
                    emu_id, getState(emu_id),
                    TriggerEvent::USER_CLEAR_REQUEST, {});
                result.memories_cleared++;
            }

            // 清除 SMK
            scene_db_->deleteSMK(smk.smk_id());
            result.memories_cleared++;

            // 清除关联技能
            auto skills = skill_library_->queryBySmkId(smk.smk_id());
            for (const auto& skill : skills) {
                skill_library_->deleteSkill(skill.skill_id());
                result.skills_cleared++;
            }
        }

        rebuildIndexes();
        result.audit_entry_id = audit_log_->logClearOperation(
            user_id_hash, "clear_scene", scene_type, result);

        return result;
    }

    // GDPR Art.20 — 数据可携带权
    ExportResult exportSnapshot(
        const std::string& user_id_hash,
        bool anonymize_timestamps,
        bool anonymize_locations) {

        ExportResult result;

        // 1. 收集所有记忆
        auto emus = episodic_db_->queryByUser(user_id_hash);
        auto smks = scene_db_->queryByUser(user_id_hash);
        auto skills = skill_library_->queryByUser(user_id_hash);
        auto profile = profile_mgr_->getProfile(user_id_hash);

        // 2. 构建导出 JSON
        nlohmann::json export_json;
        export_json["export_version"] = "1.0";
        export_json["export_time"] = getCurrentTimeISO();
        export_json["user_id_hash"] = user_id_hash;

        // 3. 脱敏处理
        for (const auto& emu : emus) {
            nlohmann::json emu_json = emuToJson(emu);
            if (anonymize_timestamps) {
                emu_json["timestamp"] = fuzzyTimestamp(
                    emu.timestamp(), 6);  // ±6小时
            }
            if (anonymize_locations) {
                emu_json["context_snapshot"]["location_cluster"] =
                    cityLevelCluster(
                        emu.context_snapshot().location_cluster());
            }
            export_json["memories"]["emus"].push_back(emu_json);
        }

        for (const auto& smk : smks) {
            nlohmann::json smk_json = smkToJson(smk);
            if (anonymize_locations) {
                smk_json["pattern"]["location_cluster"] =
                    cityLevelCluster(smk.pattern().location_cluster());
            }
            export_json["memories"]["scenes"].push_back(smk_json);
        }

        for (const auto& skill : skills) {
            export_json["memories"]["skills"].push_back(
                skillToJson(skill));
        }

        export_json["profile"] = profileToJson(profile);

        // 4. 序列化并加密
        std::string json_str = export_json.dump(2);
        std::string encrypted = encryptForExport(json_str);

        result.success = true;
        result.snapshot_data = encrypted;
        result.checksum = sha256(json_str);
        result.total_records = emus.size() + smks.size() + skills.size();

        // 5. 审计日志
        audit_log_->logExportOperation(user_id_hash, result.total_records);

        return result;
    }

private:
    std::string fuzzyTimestamp(
        const google::protobuf::Timestamp& ts, int hours_range) {
        // 将时间戳模糊至 ±hours_range 小时
        int64_t seconds = ts.seconds();
        int64_t fuzzy_seconds = (seconds / (hours_range * 3600))
                              * (hours_range * 3600);
        return formatTimestamp(fuzzy_seconds);
    }

    std::string cityLevelCluster(const std::string& geo_cluster) {
        // 将位置聚类模糊至城市级
        // "home_route" → "city_hangzhou"
        // "school_route" → "city_hangzhou"
        return location_service_->getCityCluster(geo_cluster);
    }
};
```

---

## 4. 功能安全设计

### 4.1 ASIL-B 合规要求

| 要求 | NeuroMem 实现 | 验证方式 |
|------|-------------|---------|
| **故障检测** | 所有模块失败路径有 DTC 覆盖 | DTC 覆盖率 100% |
| **故障反应** | 失败时降级而非崩溃 | 分级降级策略 |
| **故障容忍** | 单点故障不影响驾驶安全 | 记忆系统非安全关键 |
| **诊断覆盖** | 启动时自检 + 运行时监控 | 自检报告 + 实时指标 |

### 4.2 分级降级策略

```
Level 0 (正常):
  全功能运行
  → 三路检索 + 技能原型 + 元记忆评估

Level 1 (索引降级):
  触发条件: FTS5 或 FAISS 索引损坏
  → 仅指纹匹配，关闭向量/关键词检索
  → 自动后台重建索引
  → DTC: NM_D001

Level 2 (检索降级):
  触发条件: 所有索引不可用
  → 仅技能原型直接匹配，关闭 CAR
  → 高频场景仍可服务
  → DTC: NM_D002

Level 3 (安全模式):
  触发条件: 存储加密失败 / HSM 不可用
  → 关闭记忆系统，所有请求返回空结果
  → 不影响座舱其他功能
  → DTC: NM_D003
```

```cpp
class DegradationManager {
public:
    DegradationLevel getCurrentLevel() const { return current_level_; }

    void checkAndUpdateLevel() {
        // 检查 HSM
        if (!hsm_->isAvailable()) {
            setLevel(DEGRADATION_SAFE_MODE, "HSM unavailable");
            return;
        }

        // 检查存储
        if (!storage_->isHealthy()) {
            setLevel(DEGRADATION_SAFE_MODE, "Storage unhealthy");
            return;
        }

        // 检查索引
        bool fp_ok = fingerprint_index_->isHealthy();
        bool fts_ok = fts5_index_->isHealthy();
        bool faiss_ok = faiss_index_->isHealthy();

        if (!fp_ok && !fts_ok && !faiss_ok) {
            setLevel(DEGRADATION_RETRIEVAL, "All indexes unavailable");
        } else if (!fts_ok || !faiss_ok) {
            setLevel(DEGRADATION_INDEX,
                     "Partial index failure: FTS5=" + std::to_string(fts_ok)
                     + " FAISS=" + std::to_string(faiss_ok));
        } else {
            setLevel(DEGRADATION_NONE, "All systems healthy");
        }
    }

private:
    void setLevel(DegradationLevel level, const std::string& reason) {
        if (level != current_level_) {
            logDTC(getDTCCode(level), reason);
            audit_log_->logDegradation(current_level_, level, reason);
            current_level_ = level;
        }
    }

    DegradationLevel current_level_ = DEGRADATION_NONE;
};
```

### 4.3 DTC 故障码定义

| DTC 代码 | 严重级别 | 描述 | 触发条件 |
|---------|---------|------|---------|
| **NM_E001** | ERROR | EMU 写入失败 | SQLite 写入错误 |
| **NM_E002** | ERROR | 聚类失败 | DBSCAN 返回全噪声 |
| **NM_E003** | ERROR | 聚类超时 | 耗时超过阈值 |
| **NM_E004** | ERROR | HMAC 校验失败 | 数据可能被篡改 |
| **NM_E005** | ERROR | 存储空间不足 | 剩余 < 10MB |
| **NM_E006** | ERROR | 索引损坏 | 启动时校验失败 |
| **NM_W001** | WARNING | 强度溢出 | 强度超出 [0,1] 范围 |
| **NM_W002** | WARNING | 无效状态转换 | 状态机查找失败 |
| **NM_W003** | WARNING | 状态停留过久 | 状态停留 > 7天 |
| **NM_W004** | WARNING | 固化超时 | 写入 > 200ms |
| **NM_R001** | WARNING | 指纹索引查询失败 | 索引异常 |
| **NM_R002** | WARNING | FTS5 查询失败 | 索引异常 |
| **NM_R003** | WARNING | FAISS 查询失败 | 索引异常 |
| **NM_R004** | ERROR | 全部检索通道失败 | 所有索引不可用 |
| **NM_R005** | WARNING | 检索超时 | 延迟 > 100ms |
| **NM_R006** | WARNING | 索引降级运行 | 部分索引不可用 |
| **NM_S001** | CRITICAL | HSM 密钥获取失败 | HSM 不可用 |
| **NM_S002** | ERROR | IV 生成失败 | 随机数生成器异常 |
| **NM_S003** | ERROR | 加密失败 | AES-GCM 错误 |
| **NM_S004** | ERROR | 解密失败 | 数据可能被篡改 |
| **NM_D001** | INFO | 索引降级 | 部分索引不可用 |
| **NM_D002** | WARNING | 检索降级 | 所有索引不可用 |
| **NM_D003** | ERROR | 安全模式 | HSM/存储不可用 |

---

## 5. 行程固化机制

### 5.1 触发条件

```
AND 条件（全部满足）：
  1. 车辆熄火信号（gear_position = P 且 engine_off）
  2. 行程时长 > 15分钟
  3. 速度 < 3km/h 持续 60秒
```

### 5.2 固化流程

```cpp
TripEndResponse onTripEnd(const TripEndRequest& request) {
    TripEndResponse response;
    response.set_success(true);

    auto start = std::chrono::steady_clock::now();

    // 1. 检查触发条件
    if (request.trip_duration_min() < 15.0f) {
        response.set_memories_flushed(0);
        return response;
    }

    // 2. 扫描本次行程工作记忆中的高价值 EMU
    auto trip_emus = episodic_db_->queryByTripChain(
        request.trip_chain_id());

    int flushed = 0;
    int skills_updated = 0;

    for (const auto& emu : trip_emus) {
        // 仅固化高价值记忆（强度 > 0.7）
        if (emu.engram_strength() < 0.7f) continue;

        // 检查是否检测到关键偏好模式
        if (isCriticalPreference(emu, trip_emus)) {
            // 静默写入 LTM
            bool written = ltm_->persistEMU(emu);
            if (written) {
                flushed++;
            } else {
                // 固化失败仅记录 DTC，不中断下电
                logDTC("NM_W004", "Flush failed for " + emu.emu_id());
            }
        }

        // 超时检查（200ms 硬限制）
        auto elapsed = std::chrono::steady_clock::now() - start;
        if (std::chrono::duration_cast<std::chrono::milliseconds>(elapsed).count()
            > 200) {
            logDTC("NM_W004", "Flush timeout, partial flush completed");
            break;
        }
    }

    // 3. 触发语义巩固（异步，不阻塞下电）
    if (flushed > 0) {
        std::thread([this, trip_chain_id = request.trip_chain_id()]() {
            lifecycle_engine_->triggerConsolidation(trip_chain_id);
        }).detach();
    }

    response.set_memories_flushed(flushed);
    response.set_skills_updated(skills_updated);
    response.set_flush_audit_entry(
        audit_log_->logFlushOperation(
            request.trip_chain_id(), flushed));

    return response;
}

bool isCriticalPreference(const EventMemoryUnit& emu,
                          const std::vector<EventMemoryUnit>& trip_emus) {
    // 关键偏好检测：同类型操作在本次行程中出现 >= 2次
    int same_type_count = 0;
    for (const auto& other : trip_emus) {
        if (other.event_type() == emu.event_type()
            && other.action().user_accepted()) {
            same_type_count++;
        }
    }
    return same_type_count >= 2;
}
```

---

## 6. 可审计存储体系

### 6.1 存储目录结构

```
/neuromem_secure/
├── episodic/                    # 情景记忆（AES-256-GCM 加密）
│   ├── 20260216.enc             # 当日 EMU 集合
│   ├── 20260215.enc
│   └── ...
├── scenes/                      # 场景记忆
│   ├── commute_home_v5.enc
│   ├── family_outing_v2.enc
│   └── ...
├── skills/                      # 技能原型（永久保留）
│   ├── climate_home.enc
│   └── ...
├── semantic/                    # 语义记忆（车辆知识库）
│   └── manual_facts.enc
├── profile/                     # 用户画像
│   └── driver_01.enc
├── indexes/                     # 派生索引 + 元数据
│   ├── fingerprint.idx          # 指纹哈希索引
│   ├── fts5.db                  # FTS5 数据库
│   ├── faiss.idx                # FAISS 向量索引
│   └── index.meta               # 索引元数据
└── audit/                       # 审计日志（加密）
    ├── lifecycle_202602.enc     # 月度生命周期日志
    └── compliance_202602.enc   # 月度合规操作日志
```

### 6.2 索引元数据格式

```json
{
  "version": "1.0",
  "created_at": "2026-02-16T02:00:00+08:00",
  "last_rebuilt": "2026-02-16T02:00:00+08:00",
  "indexes": {
    "fingerprint": {
      "type": "hash_map",
      "entry_count": 234,
      "healthy": true
    },
    "fts5": {
      "type": "sqlite_fts5",
      "tokenizer": "simple",
      "document_count": 234,
      "healthy": true
    },
    "faiss": {
      "type": "ivf_pq",
      "dimension": 64,
      "nlist": 16,
      "m": 8,
      "nbits": 8,
      "vector_count": 234,
      "model_sha256": "a1b2c3d4e5f6...",
      "healthy": true
    }
  },
  "rebuild_in_progress": false,
  "rebuild_progress_pct": 0
}
```

### 6.3 索引自愈机制

```cpp
class IndexHealthChecker {
public:
    void onSystemStartup() {
        // 1. 读取 index.meta
        auto meta = loadIndexMeta();

        // 2. 校验各索引健康状态
        bool fp_healthy = fingerprint_index_->selfCheck();
        bool fts_healthy = fts5_index_->selfCheck();
        bool faiss_healthy = faiss_index_->selfCheck();

        // 3. 校验 FAISS 模型版本
        bool model_match = (meta.faiss.model_sha256 == getCurrentModelHash());

        // 4. 决定是否重建
        if (!fp_healthy || !fts_healthy || !faiss_healthy || !model_match) {
            logDTC("NM_E006", "Index corruption detected, rebuilding");

            // 后台重建
            std::thread([this, fp_healthy, fts_healthy, faiss_healthy]() {
                if (!fp_healthy) rebuildFingerprintIndex();
                if (!fts_healthy) rebuildFTS5Index();
                if (!faiss_healthy) rebuildFAISSIndex();
                updateIndexMeta();
            }).detach();

            // 重建期间使用降级模式
            degradation_mgr_->setLevel(DEGRADATION_INDEX,
                                       "Index rebuilding in progress");
        }
    }

private:
    void rebuildFingerprintIndex() {
        auto all_emus = episodic_db_->queryAll();
        auto all_smks = scene_db_->queryAll();
        auto all_skills = skill_library_->queryAll();

        fingerprint_index_->clear();
        for (const auto& emu : all_emus) {
            fingerprint_index_->addEntry(
                emu.context_fingerprint(), emu.emu_id(), MemoryType::EMU);
        }
        for (const auto& smk : all_smks) {
            fingerprint_index_->addEntry(
                generateFingerprint(smk.pattern()), smk.smk_id(),
                MemoryType::SMK);
        }
        for (const auto& skill : all_skills) {
            fingerprint_index_->addEntry(
                extractFingerprint(skill.trigger_condition()),
                skill.skill_id(), MemoryType::SKILL);
        }
    }

    void rebuildFTS5Index() {
        fts5_index_->clear();
        auto all_emus = episodic_db_->queryAll();
        auto all_smks = scene_db_->queryAll();

        for (const auto& emu : all_emus) {
            fts5_index_->addDocument(
                emu.emu_id(), "EMU",
                emu.context_snapshot().location_cluster(),
                ParsedAction_Name(emu.event_type()),
                emu.action().type(),
                formatValue(emu.action().value()),
                "");
        }
        for (const auto& smk : all_smks) {
            fts5_index_->addDocument(
                smk.smk_id(), "SMK",
                smk.pattern().location_cluster(),
                SceneType_Name(smk.scene_type()),
                smk.action_sequence_size() > 0
                    ? smk.action_sequence(0).type() : "",
                "",
                smk.summary());
        }
    }

    void rebuildFAISSIndex() {
        auto all_emus = episodic_db_->queryAll();

        // 收集训练数据
        std::vector<std::vector<float>> training_data;
        for (const auto& emu : all_emus) {
            training_data.push_back(encoder_.encode(emu));
        }

        // 重新训练并添加向量
        faiss_index_->train(training_data);
        for (size_t i = 0; i < all_emus.size(); i++) {
            faiss_index_->addVector(all_emus[i].emu_id(), training_data[i]);
        }

        faiss_index_->save(FAISS_INDEX_PATH);
    }
};
```

---

## 7. 合规认证矩阵

| 法规/标准 | 要求 | NeuroMem 实现 | 验证方式 |
|---------|------|-------------|---------|
| **GDPR Art.5** | 数据最小化 | UCO→ContextSnapshot 精简，仅存关键字段 | 代码审计 |
| **GDPR Art.17** | 被遗忘权 | `clearMemoriesBefore()` + `clearMemoriesByScene()` | 功能测试 |
| **GDPR Art.20** | 数据可携带权 | `exportSnapshot()` 输出脱敏 JSON | 功能测试 |
| **GDPR Art.25** | 隐私设计 | 端侧加密 + 零原始数据 + 用户控制 | 架构审计 |
| **CCPA** | 用户数据导出 | 同 GDPR Art.20 | 功能测试 |
| **中国个保法 Art.14** | 知情同意 | 车机设置页展示记忆摘要 | UI 审计 |
| **中国个保法 Art.47** | 删除权 | 同 GDPR Art.17 | 功能测试 |
| **等保2.0三级** | 加密存储 | AES-256-GCM + HSM | 安全测试 |
| **ISO 26262** | 功能安全 | ASIL-B 降级策略 + DTC 覆盖 | 安全分析 |
| **ISO 21434** | 网络安全 | HMAC 签名 + HSM 密钥管理 | 渗透测试 |
| **UN R155** | 车辆网络安全 | TLS 1.3（云同步） + 加密存储 | 认证测试 |

---

## 8. 审计日志格式

### 8.1 生命周期日志

```json
{
  "timestamp": "2026-02-16T16:30:01+08:00",
  "event_type": "STATE_TRANSITION",
  "memory_id": "emu_20260216_163000_climate",
  "from_state": "EMU_CREATED",
  "to_state": "CONSOLIDATING",
  "trigger": "HIGH_FREQUENCY_DETECTED",
  "strength_before": 0.8,
  "strength_after": 0.8,
  "operator": "lifecycle_engine"
}
```

### 8.2 合规操作日志

```json
{
  "timestamp": "2026-02-16T17:00:00+08:00",
  "event_type": "CLEAR_MEMORIES",
  "user_id_hash": "sha256_driver01",
  "scope": "clear_before",
  "parameter": "2026-02-10T00:00:00+08:00",
  "result": {
    "memories_cleared": 45,
    "skills_cleared": 2,
    "success": true
  },
  "operator": "user_request"
}
```

### 8.3 日志保留策略

| 日志类型 | 保留期限 | 存储方式 |
|---------|---------|---------|
| 生命周期日志 | 90天 | 加密文件，按月归档 |
| 合规操作日志 | 3年 | 加密文件，按月归档（法规要求） |
| DTC 日志 | 车辆生命周期 | 写入车辆诊断系统 |

---

## 9. 测试用例

### 9.1 加密存储测试

| 用例 ID | 输入 | 预期输出 | 验证点 |
|--------|------|---------|-------|
| TC-S-001 | 正常 EMU 数据 | 加密文件写入成功，解密后数据一致 | 加解密正确性 |
| TC-S-002 | HSM 不可用 | 写入失败，DTC NM_S001，进入安全模式 | HSM 故障处理 |
| TC-S-003 | 加密文件被篡改 | 解密失败，DTC NM_S004，标记不可信 | 完整性校验 |
| TC-S-004 | IV 生成失败 | 写入失败，DTC NM_S002 | 随机数异常处理 |
| TC-S-005 | 存储空间不足 | DTC NM_E005，触发遗忘清理 | 空间管理 |

### 9.2 HMAC 完整性测试

| 用例 ID | 输入 | 预期输出 | 验证点 |
|--------|------|---------|-------|
| TC-S-010 | 正常 EMU + 正确签名 | 校验通过 | 签名验证正确 |
| TC-S-011 | 正常 EMU + 错误签名 | 校验失败，标记不可信 | 篡改检测 |
| TC-S-012 | 启动时批量校验 100 条 | 全部通过，耗时 < 500ms | 批量校验性能 |
| TC-S-013 | 批量校验中 2 条失败 | 失败条目被隔离，其余正常 | 部分失败处理 |

### 9.3 合规 API 测试

| 用例 ID | 操作 | 预期结果 | 验证点 |
|--------|------|---------|-------|
| TC-S-020 | clearMemoriesBefore(7天前) | 7天前的 EMU/SMK/Skill 全部清除 | 被遗忘权 |
| TC-S-021 | clearMemoriesByScene(COMMUTE) | 通勤场景相关记忆全部清除 | 按场景清除 |
| TC-S-022 | clearMemoriesByUser(user_hash) | 该用户所有记忆清除 | 按用户清除 |
| TC-S-023 | exportSnapshot(anonymize=true) | 导出 JSON，时间模糊±6h，位置模糊至城市 | 数据可携带+脱敏 |
| TC-S-024 | exportSnapshot(anonymize=false) | 导出 JSON，保留原始精度 | 数据可携带 |
| TC-S-025 | clearMemories 后再检索 | 检索结果不包含已清除记忆 | 清除彻底性 |
| TC-S-026 | clearMemories 审计日志 | 审计日志记录操作详情 | 可审计性 |

### 9.4 降级策略测试

| 用例 ID | 触发条件 | 预期降级级别 | 验证点 |
|--------|---------|------------|-------|
| TC-S-030 | FTS5 索引损坏 | Level 1（索引降级） | 部分索引故障 |
| TC-S-031 | FAISS 索引损坏 | Level 1（索引降级） | 部分索引故障 |
| TC-S-032 | 所有索引不可用 | Level 2（检索降级） | 全索引故障 |
| TC-S-033 | HSM 不可用 | Level 3（安全模式） | HSM 故障 |
| TC-S-034 | 存储不健康 | Level 3（安全模式） | 存储故障 |
| TC-S-035 | 索引重建完成后 | Level 0（正常） | 自动恢复 |

### 9.5 行程固化测试

| 用例 ID | 行程条件 | 预期行为 | 验证点 |
|--------|---------|---------|-------|
| TC-S-040 | 行程 30min，5条高价值 EMU | 固化成功，审计日志记录 | 正常固化 |
| TC-S-041 | 行程 10min | 不触发固化（< 15min） | 短行程跳过 |
| TC-S-042 | 固化耗时 > 200ms | 部分固化，DTC NM_W004 | 超时熔断 |
| TC-S-043 | 固化写入失败 | DTC NM_W004，不中断下电 | 写入失败处理 |

---

**文档结束**