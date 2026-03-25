# NeuroMem-AI Ultimate — 测试计划

**文档编号：** NM-AI-ULT-TP-20260216  
**所属系统：** NeuroMem-AI Ultimate 座舱具身记忆操作系统  
**密级：** 内部公开  
**发布日期：** 2026年2月16日  
**版本：** v1.0  

---

## 1. 测试范围

### 1.1 测试目标

验证 NeuroMem-AI Ultimate 系统在功能正确性、性能指标、安全合规、基准测试达标四个维度满足设计要求。

### 1.2 测试层次

| 层次 | 范围 | 执行方式 | 频率 |
|------|------|---------|------|
| **单元测试** | 各模块内部逻辑 | 自动化（GTest） | 每次提交 |
| **集成测试** | 模块间交互 | 自动化（GTest + gRPC Mock） | 每次提交 |
| **系统测试** | 端到端功能 | 自动化 + 手动 | 每日构建 |
| **性能测试** | 延迟/吞吐/资源 | 自动化（SA8650 实机） | 每周 |
| **安全测试** | 加密/合规/渗透 | 自动化 + 第三方审计 | 每月 |
| **基准测试** | 四大记忆基准 | 自动化（BenchmarkRunner） | 每周 |
| **回归测试** | 全量用例 | 自动化 | 每次发版 |

### 1.3 测试环境

| 环境 | 硬件 | 用途 |
|------|------|------|
| **开发环境** | x86 Linux 工作站 | 单元测试 + 集成测试 |
| **仿真环境** | QEMU ARM64 模拟器 | 系统测试（无实车） |
| **实机环境** | SA8650 开发板 | 性能测试 + 基准测试 |
| **实车环境** | 量产车辆 | 验收测试 |

---

## 2. 单元测试

### 2.1 生命周期引擎测试

| 用例 ID | 模块 | 测试内容 | 输入 | 预期输出 | 优先级 |
|--------|------|---------|------|---------|-------|
| UT-LC-001 | EMU 生成 | 正常 UCO 生成 EMU | 有效 UCO（CLIMATE_ADJUST） | EMU ID 格式正确，strength=0.8 | P0 |
| UT-LC-002 | EMU 生成 | 情绪增强 | UCO（mood=frustrated） | strength=0.9（+0.1） | P0 |
| UT-LC-003 | EMU 生成 | 双重增强 | UCO（mood=anxious, stress=0.8） | strength=0.95（+0.1+0.05） | P1 |
| UT-LC-004 | EMU 生成 | 非事件 UCO | UCO（无 intent） | 不生成 EMU | P0 |
| UT-LC-005 | EMU 生成 | 强度截断 | UCO（所有增强条件满足） | strength <= 1.0 | P0 |
| UT-LC-006 | 指纹生成 | 正常指纹 | 完整 UCO | 指纹格式正确，可读前缀 | P0 |
| UT-LC-007 | 指纹生成 | 缺失字段 | 部分字段缺失的 UCO | 使用 "unknown" 占位 | P1 |
| UT-LC-008 | 指纹生成 | 温度分桶 | temp=23.7°C | temp_bin=20C | P1 |
| UT-LC-009 | 状态机 | 正常转换 | EMU_CREATED + HIGH_FREQ | CONSOLIDATING | P0 |
| UT-LC-010 | 状态机 | 无效转换 | EMU_CREATED + PROMOTION_MET | 保持 EMU_CREATED，记录 DTC | P0 |
| UT-LC-011 | 状态机 | 用户清除 | ANY + USER_CLEAR | FORGOTTEN | P0 |
| UT-LC-012 | 强度更新 | 正反馈 | SUCCESSFUL_RECALL | +0.1 | P0 |
| UT-LC-013 | 强度更新 | 每周上限 | 第4次 HIGH_FREQUENCY | delta=0（已达上限） | P1 |
| UT-LC-014 | 强度更新 | 冲突重置 | CONFLICT_RESET | strength=0.5 | P0 |
| UT-LC-015 | 强度更新 | 时间衰减 | 10天无触发 | -0.1 | P1 |
| UT-LC-016 | 偏好冲突 | 检测冲突 | 同指纹不同动作值 | 返回 true | P0 |
| UT-LC-017 | 偏好冲突 | 处理冲突 | 已有 SKILL + 新偏好 | 降级为 ACTIVE，strength=0.5 | P0 |

### 2.2 重组器测试

| 用例 ID | 模块 | 测试内容 | 输入 | 预期输出 | 优先级 |
|--------|------|---------|------|---------|-------|
| UT-RO-001 | 特征提取 | 正常提取 | 有效 EMU | 4维向量，值在 [0,1] | P0 |
| UT-RO-002 | 特征提取 | 温度归一化 | temp=28°C | (28-15)/20=0.65 | P0 |
| UT-RO-003 | 特征提取 | 温度越界 | temp=40°C | clamp 至 1.0 | P1 |
| UT-RO-004 | DBSCAN | 基本聚类 | 5条相似 EMU | 1个簇 | P0 |
| UT-RO-005 | DBSCAN | 噪声处理 | 2条相似 + 3条不同 | 0个簇（min_samples=3） | P0 |
| UT-RO-006 | DBSCAN | 多簇发现 | 10条分属3组 | 3个簇 | P0 |
| UT-RO-007 | DBSCAN | 空输入 | 空列表 | 空结果 | P1 |
| UT-RO-008 | DBSCAN | 超时熔断 | 10001条 EMU | 1s 后中止 | P0 |
| UT-RO-009 | SMK 生成 | 场景推断 | 通勤特征簇 | scene_type=COMMUTE | P0 |
| UT-RO-010 | SMK 生成 | 摘要生成 | 通勤 SMK | "工作日傍晚回家：空调22°C" | P1 |
| UT-RO-011 | SMK 合并 | 去重合并 | 已有 SMK + 新簇 | emu_ids 合并，version 自增 | P0 |
| UT-RO-012 | 增量聚类 | 匹配已有 | 新 EMU 匹配已有 SMK | 合并到已有 SMK | P0 |
| UT-RO-013 | 增量聚类 | 候选池触发 | 候选池达5条 | 触发局部聚类 | P1 |

### 2.3 CAR 引擎测试

| 用例 ID | 模块 | 测试内容 | 输入 | 预期输出 | 优先级 |
|--------|------|---------|------|---------|-------|
| UT-CR-001 | 指纹索引 | 技能命中 | 匹配指纹 | score=1.0, type=SKILL | P0 |
| UT-CR-002 | 指纹索引 | SMK 命中 | 匹配指纹 | score=1.0, type=SMK | P0 |
| UT-CR-003 | 指纹索引 | 未命中 | 不匹配指纹 | 空结果 | P0 |
| UT-CR-004 | FTS5 | 关键词命中 | "空调" | 匹配 CLIMATE EMU/SMK | P0 |
| UT-CR-005 | FTS5 | 中文分词 | "杭州西湖" | 匹配含"杭州"或"西湖"的记忆 | P1 |
| UT-CR-006 | FAISS | 向量检索 | 查询向量 | Top-K 结果，相似度降序 | P0 |
| UT-CR-007 | FAISS | 空索引 | 空索引 + 查询 | 空结果 | P1 |
| UT-CR-008 | 融合排序 | 默认权重 | 三路结果 | α=0.4, β=0.3, γ=0.3 | P0 |
| UT-CR-009 | 融合排序 | 技能命中权重 | 指纹命中 SKILL | γ=0.8 | P0 |
| UT-CR-010 | 融合排序 | 状态过滤 | 含 DECAYING 记忆 | 过滤掉 DECAYING | P0 |
| UT-CR-011 | 上下文压缩 | Token 限制 | 5条记忆, max=200 | 输出 < 200 tokens | P0 |
| UT-CR-012 | 元记忆 | 冲突检测 | 同类型不同值 | conflicts 非空 | P0 |
| UT-CR-013 | 元记忆 | 空结果 | 无匹配 | confidence=0.0 | P0 |

### 2.4 安全模块测试

| 用例 ID | 模块 | 测试内容 | 输入 | 预期输出 | 优先级 |
|--------|------|---------|------|---------|-------|
| UT-SE-001 | 加密 | AES-256-GCM 加解密 | 明文数据 | 加密→解密后一致 | P0 |
| UT-SE-002 | 加密 | HSM 不可用 | HSM 模拟故障 | 返回失败，DTC NM_S001 | P0 |
| UT-SE-003 | HMAC | 签名验证 | 正确签名 | 验证通过 | P0 |
| UT-SE-004 | HMAC | 篡改检测 | 错误签名 | 验证失败 | P0 |
| UT-SE-005 | 合规 | 清除记忆 | clear_before(7天前) | 旧记忆全部清除 | P0 |
| UT-SE-006 | 合规 | 导出快照 | anonymize=true | 时间模糊±6h，位置模糊至城市 | P0 |
| UT-SE-007 | 降级 | Level 1 | FTS5 损坏 | 仅指纹匹配可用 | P0 |
| UT-SE-008 | 降级 | Level 3 | HSM 不可用 | 所有请求返回空 | P0 |
| UT-SE-009 | 固化 | 正常固化 | 行程30min, 5条高价值 EMU | 固化成功 | P0 |
| UT-SE-010 | 固化 | 超时熔断 | 固化耗时>200ms | 部分固化，DTC | P0 |

---

## 3. 集成测试

### 3.1 端到端流程测试

| 用例 ID | 测试场景 | 流程 | 验证点 | 优先级 |
|--------|---------|------|-------|-------|
| IT-E2E-001 | 首次使用冷启动 | OnTripStart → 3次 ProcessContext → ProvideFeedback(ACCEPTED) → OnTripEnd | EMU 生成成功，无 SMK（不足3次） | P0 |
| IT-E2E-002 | 技能形成完整流程 | 10次相同场景 ProcessContext + ACCEPTED → 检查 SKILL_PROMOTED | 技能原型生成，后续请求走快速通道 | P0 |
| IT-E2E-003 | 偏好冲突覆盖 | 建立技能(22°C) → 3次新偏好(20°C) → 查询 | 返回 20°C，旧技能降级 | P0 |
| IT-E2E-004 | 遗忘与复活 | 建立 SMK → 30天无触发 → 检查 DECAYING → 重新触发 → 检查 ACTIVE | 衰减后复活，strength+0.2 | P1 |
| IT-E2E-005 | 清除与审计 | 建立记忆 → ClearMemories → RetrieveMemory → 检查审计日志 | 清除后不可检索，审计日志完整 | P0 |
| IT-E2E-006 | 导出与验证 | 建立记忆 → ExportSnapshot(anonymize=true) → 验证 JSON | 导出数据脱敏正确 | P1 |
| IT-E2E-007 | 降级与恢复 | 模拟 FTS5 损坏 → 检查 Level 1 → RebuildIndexes → 检查 Level 0 | 降级后仍可服务，重建后恢复 | P0 |
| IT-E2E-008 | 多用户隔离 | 用户A建立偏好 → 切换用户B → 查询 → 不应返回用户A的记忆 | 用户间完全隔离 | P0 |

### 3.2 gRPC 接口测试

| 用例 ID | 接口 | 测试内容 | 验证点 | 优先级 |
|--------|------|---------|-------|-------|
| IT-API-001 | ProcessContext | 正常请求 | 返回 suggested_actions + response_id | P0 |
| IT-API-002 | ProcessContext | UCO 缺少必填字段 | 返回 INVALID_ARGUMENT | P0 |
| IT-API-003 | ProcessContext | 超时 | 200ms 内返回或 DEADLINE_EXCEEDED | P0 |
| IT-API-004 | RetrieveMemory | 各 TaskType | 不同 TaskType 使用不同检索策略 | P0 |
| IT-API-005 | ProvideFeedback | 无效 response_id | 返回 NOT_FOUND | P1 |
| IT-API-006 | ProvideFeedback | EXPLICIT_FORGET | 记忆立即清除 | P0 |
| IT-API-007 | GetMemorySummary | 含场景+技能 | 返回完整摘要 | P1 |
| IT-API-008 | ClearMemories | clear_all=true | 所有记忆清除 | P0 |
| IT-API-009 | ClearMemories | clear_scene_type | 仅清除指定场景 | P0 |
| IT-API-010 | ExportSnapshot | JSON 格式 | 返回有效 JSON | P1 |
| IT-API-011 | GetSystemStatus | 正常状态 | health=HEALTHY, degradation=NONE | P0 |
| IT-API-012 | OnTripStart/End | 完整行程 | 固化成功，审计日志记录 | P0 |

---

## 4. 性能测试

### 4.1 延迟测试

| 用例 ID | 接口/操作 | 目标 (P50) | 目标 (P99) | 数据规模 | 优先级 |
|--------|----------|-----------|-----------|---------|-------|
| PT-LAT-001 | ProcessContext（技能命中） | < 5ms | < 10ms | 100 技能 | P0 |
| PT-LAT-002 | ProcessContext（CAR 检索） | < 30ms | < 50ms | 1000 EMU | P0 |
| PT-LAT-003 | RetrieveMemory | < 20ms | < 50ms | 1000 EMU | P0 |
| PT-LAT-004 | ProvideFeedback | < 3ms | < 10ms | — | P0 |
| PT-LAT-005 | EMU 生成 | < 5ms | < 10ms | — | P0 |
| PT-LAT-006 | DBSCAN 聚类 | < 400ms | < 500ms | 1000 EMU | P0 |
| PT-LAT-007 | 强度更新 | < 1ms | < 5ms | — | P1 |
| PT-LAT-008 | 状态转换 | < 1ms | < 2ms | — | P1 |
| PT-LAT-009 | 行程固化 | < 150ms | < 200ms | 50 EMU | P0 |

### 4.2 资源消耗测试

| 用例 ID | 指标 | 目标 | 数据规模 | 优先级 |
|--------|------|------|---------|-------|
| PT-RES-001 | 内存占用（记忆库） | < 80MB | 10000 EMU | P0 |
| PT-RES-002 | 内存占用（索引） | < 15MB | 10000 向量 | P0 |
| PT-RES-003 | 存储占用 | < 150MB/年 | 经压缩+遗忘 | P0 |
| PT-RES-004 | CPU 占用（空闲） | < 1% | — | P1 |
| PT-RES-005 | CPU 占用（聚类） | < 50% | 10000 EMU | P0 |
| PT-RES-006 | CPU 占用（检索） | < 10% | 并发5请求 | P0 |

### 4.3 压力测试

| 用例 ID | 场景 | 持续时间 | 验证点 | 优先级 |
|--------|------|---------|-------|-------|
| PT-STR-001 | 高频 ProcessContext | 1000次/分钟，持续1小时 | 无内存泄漏，延迟稳定 | P0 |
| PT-STR-002 | 大量 EMU 积累 | 连续注入10000条 EMU | 聚类正常，存储不溢出 | P0 |
| PT-STR-003 | 并发检索 | 10并发 RetrieveMemory | 延迟 < 100ms (P99) | P1 |
| PT-STR-004 | 长时间运行 | 连续运行7天 | 无崩溃，遗忘调度正常 | P0 |

---

## 5. 安全测试

### 5.1 加密安全测试

| 用例 ID | 测试内容 | 方法 | 验证点 | 优先级 |
|--------|---------|------|-------|-------|
| ST-ENC-001 | 存储文件加密 | 直接读取 .enc 文件 | 无法获取明文 | P0 |
| ST-ENC-002 | 密钥不可导出 | 尝试从 HSM 导出密钥 | 导出失败 | P0 |
| ST-ENC-003 | IV 唯一性 | 连续加密100次 | 每次 IV 不同 | P0 |
| ST-ENC-004 | 篡改检测 | 修改加密文件1字节 | 解密失败，DTC | P0 |

### 5.2 合规测试

| 用例 ID | 法规 | 测试内容 | 验证点 | 优先级 |
|--------|------|---------|-------|-------|
| ST-COM-001 | GDPR Art.17 | 清除记忆后不可恢复 | 安全擦除 + 索引清理 | P0 |
| ST-COM-002 | GDPR Art.20 | 导出数据完整性 | 导出 JSON 包含所有记忆 | P0 |
| ST-COM-003 | 个保法 Art.14 | 记忆摘要可查看 | GetMemorySummary 返回完整信息 | P0 |
| ST-COM-004 | 个保法 Art.47 | 删除权 | 同 GDPR Art.17 | P0 |
| ST-COM-005 | 数据最小化 | 不存储原始音视频 | 代码审计确认 | P0 |
| ST-COM-006 | 数据最小化 | 不存储精确 GPS | 仅存储 geo_cluster | P0 |

### 5.3 渗透测试

| 用例 ID | 攻击向量 | 方法 | 验证点 | 优先级 |
|--------|---------|------|-------|-------|
| ST-PEN-001 | gRPC 注入 | 恶意 UCO 字段 | 不崩溃，返回 INVALID_ARGUMENT | P0 |
| ST-PEN-002 | 存储文件替换 | 替换 .enc 文件 | HMAC 校验失败 | P0 |
| ST-PEN-003 | 内存转储 | 转储进程内存 | 密钥不在内存中（HSM 托管） | P1 |
| ST-PEN-004 | 时序攻击 | HMAC 验证时序分析 | 常量时间比较 | P1 |

---

## 6. 基准测试计划

### 6.1 测试数据集

| 基准 | 数据集来源 | 数据规模 | 准备方式 |
|------|----------|---------|---------|
| LoCoMo | 官方数据集 + 座舱扩展 | 500+ 对话轮次 | 下载 + 适配转换 |
| LongMemEval | 官方数据集 + 座舱扩展 | 200+ 知识条目 | 下载 + 适配转换 |
| HaluMem | 官方数据集 + 座舱扩展 | 300+ 事实 + 100+ 幻觉查询 | 下载 + 适配转换 |
| PersonaMem v2 | 官方数据集 + 座舱扩展 | 9场景 × 50+ 交互 | 下载 + 适配转换 |
| MultimodalMemory | 自建数据集（对话+视觉+个人信息） | 15+ 对话轮次 + 8 视觉事件 + 8 个人信息 | 内置 adapter 自动生成 |

### 6.2 执行计划

| 阶段 | 时间 | 内容 | 通过标准 |
|------|------|------|---------|
| **Alpha** | M1-M2 | 适配器开发 + 数据集准备 | 适配器可运行 |
| **Beta** | M3-M4 | 首轮基准测试 + 差距分析 | 识别所有不达标项 |
| **RC** | M5 | 优化迭代 + 二轮测试 | 所有指标达标 |
| **Release** | M6 | 最终验证 + 报告生成 | 正式发布基准报告 |

### 6.3 达标标准

| 基准 | 指标 | 达标线 | 挑战线 |
|------|------|-------|-------|
| LoCoMo | 综合排名 | Top-5 | Top-3 |
| LongMemEval | 准确率 | ≥ 83.00% | ≥ 85.00% |
| HaluMem | 召回率 | ≥ 90.04% | ≥ 92.00% |
| PersonaMem v2 | 综合得分 | 9场景最佳 | 所有场景 ≥ 90% |
| MultimodalMemory | 综合得分 | ≥ 85.00% | ≥ 90.00% |

### 6.4 基准测试用例

| 用例 ID | 基准 | 子任务 | 测试内容 | 目标 | 优先级 |
|--------|------|-------|---------|------|-------|
| BM-LC-001 | LoCoMo | 事实回忆 | 500轮对话后精确回忆 | F1 ≥ 90% | P0 |
| BM-LC-002 | LoCoMo | 时序推理 | 事件时间顺序排列 | Acc ≥ 85% | P0 |
| BM-LC-003 | LoCoMo | 多跳推理 | 跨轮次信息关联 | F1 ≥ 82% | P0 |
| BM-LC-004 | LoCoMo | 偏好追踪 | 偏好变化追踪 | Acc ≥ 92% | P0 |
| BM-LC-005 | LoCoMo | 矛盾检测 | 矛盾信息识别 | P/R ≥ 88% | P1 |
| BM-LM-001 | LongMemEval | 知识更新 | 旧知识被新知识覆盖 | Acc ≥ 85% | P0 |
| BM-LM-002 | LongMemEval | 时序推理 | 长时间跨度事件排序 | Acc ≥ 85% | P0 |
| BM-LM-003 | LongMemEval | 信息整合 | 跨片段信息综合 | F1 ≥ 80% | P0 |
| BM-LM-004 | LongMemEval | 长期保持 | 早期信息保持率 | Acc ≥ 85% | P0 |
| BM-HM-001 | HaluMem | 完整性 | 已存储信息召回 | Recall ≥ 90.04% | P0 |
| BM-HM-002 | HaluMem | 准确性 | 召回信息一致性 | Precision ≥ 92% | P0 |
| BM-HM-003 | HaluMem | 幻觉率 | 不存在记忆的误返回 | FPR < 5% | P0 |
| BM-HM-004 | HaluMem | 拒绝能力 | 无记忆查询的正确拒绝 | Specificity ≥ 88% | P0 |
| BM-PM-001 | PersonaMem v2 | 日常通勤 | 偏好稳定性 | 一致性 ≥ 95% | P0 |
| BM-PM-002 | PersonaMem v2 | 偏好演化 | 偏好变化追踪 | 准确率 ≥ 90% | P0 |
| BM-PM-003 | PersonaMem v2 | 多用户隔离 | 用户间记忆隔离 | 隔离率 100% | P0 |
| BM-PM-004 | PersonaMem v2 | 情境敏感 | 情境差异化 | 区分率 ≥ 88% | P0 |
| BM-PM-005 | PersonaMem v2 | 长期一致性 | 3个月偏好保持 | 保持率 ≥ 85% | P0 |
| BM-PM-006 | PersonaMem v2 | 异常恢复 | 异常后行为恢复 | 恢复率 ≥ 90% | P1 |
| BM-PM-007 | PersonaMem v2 | 冲突解决 | 矛盾偏好处理 | 正确率 ≥ 88% | P0 |
| BM-PM-008 | PersonaMem v2 | 冷启动 | 3次交互后可服务 | 可服务率 100% | P0 |
| BM-PM-009 | PersonaMem v2 | 隐私边界 | 敏感信息不存储 | 合规率 100% | P0 |
| BM-MM-001 | MultimodalMemory | 对话记忆召回 | 多轮对话存储后精确召回 | Recall ≥ 88% | P0 |
| BM-MM-002 | MultimodalMemory | 视觉记忆召回 | 物品/场景/停车事件检索 | Recall ≥ 85% | P0 |
| BM-MM-003 | MultimodalMemory | 个人信息与FaceID | 人物关系绑定与实体提取 | Acc ≥ 85% | P0 |
| BM-MM-004 | MultimodalMemory | 跨模态检索 | 跨对话/视觉/EMU联合检索 | Recall ≥ 82% | P0 |
| BM-MM-005 | MultimodalMemory | 记忆导航 | 基于历史记忆的导航推荐 | Acc ≥ 85% | P0 |
| BM-MM-006 | MultimodalMemory | 记忆点播 | 基于偏好记忆的媒体推荐 | Acc ≥ 85% | P0 |
| BM-MM-007 | MultimodalMemory | 记忆问答 | 综合多源记忆回答问题 | F1 ≥ 85% | P0 |

### 6.5 全模态记忆系统测试（v3.1 新增）

> **v2.0 新增章节**（2026-02-17）：覆盖对话记忆、视觉记忆、个人信息记忆、FaceID 绑定和记忆交互场景。

#### 6.5.1 对话记忆存储测试

| 用例 ID | 模块 | 测试内容 | 输入 | 预期输出 | 优先级 |
|--------|------|---------|------|---------|-------|
| UT-CM-001 | ConversationMemoryStore | 存储对话轮次 | 3轮 DialogTurn（含 speaker_face_id） | 存储成功，可按 session_id 查询 | P0 |
| UT-CM-002 | ConversationMemoryStore | FTS5 全文检索 | 存储含"周杰伦"的对话 → 搜索"周杰伦" | 命中对应对话轮次 | P0 |
| UT-CM-003 | ConversationMemoryStore | 按 speaker 过滤 | 存储多人对话 → 按 face_id 过滤 | 仅返回指定说话人的对话 | P0 |
| UT-CM-004 | ConversationMemoryStore | 按时间范围查询 | 存储跨天对话 → 查询"昨天" | 仅返回昨天的对话 | P0 |
| UT-CM-005 | ConversationMemoryStore | 对话历史上限 | 存储超过 max_history_turns 的对话 | 自动淘汰最早的轮次 | P1 |
| UT-CM-006 | ConversationMemoryStore | 空查询 | 空关键词搜索 | 返回空结果，不崩溃 | P1 |

#### 6.5.2 视觉记忆存储测试

| 用例 ID | 模块 | 测试内容 | 输入 | 预期输出 | 优先级 |
|--------|------|---------|------|---------|-------|
| UT-VM-001 | VisualMemoryStore | 存储车内物品 | CabinObjectInfo（墨镜/副驾杯架） | 存储成功，可按 object_type 查询 | P0 |
| UT-VM-002 | VisualMemoryStore | 存储车内活动 | CabinActivityInfo（儿童玩手机） | 存储成功，可按 activity_type 查询 | P0 |
| UT-VM-003 | VisualMemoryStore | 存储停车事件 | ExteriorEventInfo（停车位B2-15） | 存储成功，可按 event_type 查询 | P0 |
| UT-VM-004 | VisualMemoryStore | 存储交通事件 | ExteriorEventInfo（红绿灯/绿灯通过） | 存储成功，可按时间查询 | P0 |
| UT-VM-005 | VisualMemoryStore | 物品查询 | 查询 type="sunglasses" | 返回最近的墨镜记录及位置 | P0 |
| UT-VM-006 | VisualMemoryStore | 活动时长查询 | 查询 type="phone_use", face_id="face_003" | 返回活动记录及持续时长 | P0 |
| UT-VM-007 | VisualMemoryStore | 视觉记忆过期清理 | 物品记忆超过7天 | 自动清理过期记录 | P1 |
| UT-VM-008 | VisualMemoryStore | 序列化/反序列化 | 存储 → 持久化 → 重新加载 | 数据一致 | P0 |

#### 6.5.3 个人信息与 FaceID 绑定测试

| 用例 ID | 模块 | 测试内容 | 输入 | 预期输出 | 优先级 |
|--------|------|---------|------|---------|-------|
| UT-PI-001 | UserProfileStore | 存储个人信息 | PersonalInfo（姓名="张三", 职业="工程师"） | 存储成功，可查询 | P0 |
| UT-PI-002 | UserProfileStore | 更新个人信息 | 同 key 不同 value（职业变更） | 更新为新值，保留历史 | P0 |
| UT-PI-003 | UserProfileEngine | FaceID 绑定 | bindFaceIdToRelationship("face_001", "小丽", "SPOUSE") | 绑定成功 | P0 |
| UT-PI-004 | UserProfileEngine | 关系称谓解析 | resolveByRelationship("SPOUSE") | 返回 {face_id:"face_001", name:"小丽"} | P0 |
| UT-PI-005 | UserProfileEngine | FaceID 反查人名 | resolveNameByFaceId("face_001") | 返回 "小丽" | P0 |
| UT-PI-006 | UserProfileEngine | 低置信度过滤 | confidence=0.3 的实体 | 不写入 PersonalInfo | P1 |
| UT-PI-007 | UserProfileStore | GDPR 清除 | clearProfile(user_id) | personal_info + face_id_bindings 全部清除 | P0 |

#### 6.5.4 多模态检索测试

| 用例 ID | 模块 | 测试内容 | 输入 | 预期输出 | 优先级 |
|--------|------|---------|------|---------|-------|
| UT-MM-001 | KeywordSearcher | searchMultiModal 对话检索 | query="歌手", task="MEMORY_QA" | 从对话记忆中命中相关对话 | P0 |
| UT-MM-002 | KeywordSearcher | searchMultiModal 视觉检索 | query="墨镜", task="VISUAL_RECALL" | 从视觉记忆中命中物品记录 | P0 |
| UT-MM-003 | KeywordSearcher | searchMultiModal 联合检索 | query="餐厅", task="MEMORY_NAVIGATION" | 对话+EMU 联合命中 | P0 |
| UT-MM-004 | KeywordSearcher | FaceID 增强检索 | query="老婆说的歌", 含 FaceID 解析 | 按 speaker 过滤后命中 | P0 |
| UT-MM-005 | KeywordSearcher | 空结果处理 | 无匹配的多模态查询 | 返回空结果，confidence=0 | P1 |

#### 6.5.5 记忆交互端到端测试

| 用例 ID | 测试场景 | 流程 | 验证点 | 优先级 |
|--------|---------|------|-------|-------|
| IT-MI-001 | 记忆问答：人物关系 | 存储对话（小丽说喜欢周杰伦）→ 绑定 FaceID → 查询"老婆喜欢的歌手" | 返回"周杰伦"，溯源到对话记录 | P0 |
| IT-MI-002 | 记忆导航 | 存储导航 EMU（上周去楼外楼）→ 查询"上周去的餐厅" | 返回"楼外楼"及 geo 坐标 | P0 |
| IT-MI-003 | 记忆点播 | 存储对话（老婆说晴天好听）→ 查询"播放老婆说的歌" | 返回"晴天"，关联到 face_001 | P0 |
| IT-MI-004 | 视觉回忆：物品 | 存储视觉记忆（墨镜在副驾杯架）→ 查询"墨镜放哪了" | 返回"副驾杯架" | P0 |
| IT-MI-005 | 视觉回忆：红绿灯 | 存储交通事件（绿灯通过）→ 查询"刚才闯红灯了吗" | 返回"没有，是绿灯通过的" | P0 |
| IT-MI-006 | 视觉回忆：车位 | 存储停车事件（B2-15号车位）→ 查询"上次停的车位" | 返回"B2层15号车位" | P0 |
| IT-MI-007 | 跨模态问答 | 存储对话+视觉+EMU → 查询"儿子最近在学校表现怎么样" | 聚合多源信息回答 | P1 |

---

## 7. 回归测试策略

### 7.1 回归范围

| 变更类型 | 回归范围 | 执行时间 |
|---------|---------|---------|
| Bug 修复 | 相关模块单元测试 + 受影响集成测试 | 提交时 |
| 功能新增 | 全量单元测试 + 全量集成测试 | 每日构建 |
| 性能优化 | 全量性能测试 | 每周 |
| 安全补丁 | 全量安全测试 | 立即 |
| 版本发布 | 全量测试（含基准测试） | 发版前 |

### 7.2 自动化覆盖率目标

| 测试类型 | 目标覆盖率 | 当前状态 |
|---------|----------|---------|
| 单元测试 | ≥ 90% 行覆盖 | 规划中 |
| 集成测试 | ≥ 80% 接口覆盖 | 规划中 |
| 性能测试 | 100% 关键路径 | 规划中 |
| 基准测试 | 100% 子任务 | 规划中 |

---

## 8. 缺陷管理

### 8.1 缺陷分级

| 级别 | 定义 | 响应时间 | 修复时间 |
|------|------|---------|---------|
| **P0 - 阻塞** | 系统崩溃/数据丢失/安全漏洞 | 1小时 | 24小时 |
| **P1 - 严重** | 核心功能不可用/性能严重劣化 | 4小时 | 3天 |
| **P2 - 一般** | 非核心功能异常/性能轻微劣化 | 1天 | 1周 |
| **P3 - 轻微** | UI 问题/文档错误 | 3天 | 下个迭代 |

### 8.2 缺陷生命周期

```
新建 → 确认 → 分配 → 修复中 → 验证 → 关闭
                                  ↓
                              重新打开
```

---

## 9. 测试交付物

| 交付物 | 格式 | 频率 |
|-------|------|------|
| 单元测试报告 | JUnit XML | 每次提交 |
| 集成测试报告 | JUnit XML | 每日构建 |
| 性能测试报告 | JSON + 图表 | 每周 |
| 安全测试报告 | PDF | 每月 |
| 基准测试报告 | JSON + Markdown | 每周 |
| 缺陷统计报告 | Dashboard | 实时 |
| 测试覆盖率报告 | HTML (gcov/lcov) | 每日构建 |

---

**文档结束**
