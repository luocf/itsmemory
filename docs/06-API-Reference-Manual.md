# NeuroMem-AI Ultimate — API 使用手册

**文档编号：** NM-AI-ULT-API-20260216  
**所属系统：** NeuroMem-AI Ultimate 座舱具身记忆操作系统  
**密级：** 内部公开  
**发布日期：** 2026年2月16日  
**版本：** v1.0  

---

## 1. 概述

### 1.1 服务简介

NeuroMem-AI Ultimate 通过 gRPC 协议对外提供记忆服务。所有接口定义在 `neuromem_service.proto` 中，数据类型定义在 `neuromem_types.proto` 中。

### 1.2 连接信息

| 参数 | 值 | 说明 |
|------|-----|------|
| 协议 | gRPC (HTTP/2) | 端侧 Unix Domain Socket |
| 端口 | `/var/run/neuromem.sock` | 车机本地通信 |
| 备用端口 | `localhost:50051` | 开发调试模式 |
| TLS | 可选（端侧默认关闭） | 云同步时强制 TLS 1.3 |
| 超时 | 默认 200ms | 可按接口配置 |
| 重试 | 最多 2 次 | 指数退避（100ms, 200ms） |

### 1.3 认证

端侧通信无需认证（进程间通信）。云同步场景使用 mTLS 双向认证。

### 1.4 错误码约定

| gRPC Status | 含义 | 常见场景 |
|-------------|------|---------|
| `OK (0)` | 成功 | — |
| `INVALID_ARGUMENT (3)` | 参数校验失败 | UCO 缺少必填字段 |
| `NOT_FOUND (5)` | 资源不存在 | response_id 无效 |
| `RESOURCE_EXHAUSTED (8)` | 资源耗尽 | 存储空间不足 |
| `INTERNAL (13)` | 内部错误 | 加密/索引异常 |
| `UNAVAILABLE (14)` | 服务不可用 | 安全模式（Level 3 降级） |
| `DEADLINE_EXCEEDED (4)` | 超时 | 检索超过 100ms 熔断 |

---

## 2. 核心记忆操作

### 2.1 ProcessContext — 处理上下文

**功能：** 接收新的 UCO，自动生成 EMU、检索相关记忆、返回动作建议。这是系统的主入口接口。

**原型：**
```protobuf
rpc ProcessContext(ProcessContextRequest) returns (ProcessContextResponse);
```

**请求参数：**

| 字段 | 类型 | 必填 | 说明 |
|------|------|------|------|
| `context` | `UCO` | ✅ | 当前上下文对象（必须符合 UCO v3.0 Schema） |
| `force_retrieval` | `bool` | ❌ | 强制触发 CAR 检索，跳过技能原型快速通道。默认 `false` |

**响应参数：**

| 字段 | 类型 | 说明 |
|------|------|------|
| `response_id` | `string` | 响应唯一标识，用于后续反馈关联 |
| `suggested_actions` | `repeated SuggestedAction` | 建议动作列表（按 priority 升序） |
| `explanation` | `Explanation` | 解释信息（面向用户 + 面向开发者） |
| `assessment` | `MetaMemoryAssessment` | 元记忆评估（置信度、证据链、冲突） |
| `metadata` | `ResponseMetadata` | 处理元数据（耗时、记忆状态快照） |

**SuggestedAction 字段：**

| 字段 | 类型 | 说明 |
|------|------|------|
| `action_type` | `string` | 动作类型，如 `"set_ac_temp"`, `"play_media"`, `"navigate_to"` |
| `value` | `google.protobuf.Value` | 动作参数值，如 `22.0`（温度）、`"财经新闻"`（媒体） |
| `priority` | `int32` | 优先级，1 = 最高 |
| `confidence` | `float` | 置信度 [0.0, 1.0] |
| `source` | `string` | 来源标识，格式：`"{type}:{id}"`，如 `"skill:climate_home"` |

**调用示例（C++）：**

```cpp
#include "neuromem_service.grpc.pb.h"

using namespace neuromem::v1;

// 1. 创建 channel 和 stub
auto channel = grpc::CreateChannel(
    "unix:///var/run/neuromem.sock",
    grpc::InsecureChannelCredentials());
auto stub = NeuroMemService::NewStub(channel);

// 2. 构建请求
ProcessContextRequest request;
auto* uco = request.mutable_context();
uco->set_schema_version("3.0");
uco->set_context_id("ctx_20260216_163000");
uco->set_trip_chain_id("trip_20260216_1600");

// 设置用户信息
auto* user = uco->mutable_user();
user->set_user_id("driver_01_hash");

// 设置意图
auto* intent = uco->mutable_intent();
intent->set_raw_text("有点热");
intent->set_parsed_action(CLIMATE_ADJUST);
intent->set_confidence(0.92);

// 设置环境
auto* env = uco->mutable_environment();
env->set_time_of_day(EVENING);
env->set_day_of_week(WEEKDAY);
env->mutable_location()->set_geo_cluster("home_route");
env->mutable_cabin()->set_temperature_c(28.5);

// 3. 调用
grpc::ClientContext ctx;
ctx.set_deadline(std::chrono::system_clock::now()
                 + std::chrono::milliseconds(200));

ProcessContextResponse response;
grpc::Status status = stub->ProcessContext(&ctx, request, &response);

// 4. 处理响应
if (status.ok()) {
    for (const auto& action : response.suggested_actions()) {
        std::cout << "建议动作: " << action.action_type()
                  << " 值: " << action.value().number_value()
                  << " 置信度: " << action.confidence()
                  << " 来源: " << action.source() << std::endl;
    }

    std::cout << "解释: "
              << response.explanation().user_facing() << std::endl;
    std::cout << "置信度: "
              << response.assessment().confidence() << std::endl;
    std::cout << "处理耗时: "
              << response.metadata().processing_time_ms() << "ms" << std::endl;
}
```

**调用示例（Python）：**

```python
import grpc
from neuromem.v1 import neuromem_service_pb2_grpc as service_grpc
from neuromem.v1 import neuromem_service_pb2 as service_pb2
from neuromem.v1 import neuromem_types_pb2 as types_pb2

# 1. 创建 channel
channel = grpc.insecure_channel("unix:///var/run/neuromem.sock")
stub = service_grpc.NeuroMemServiceStub(channel)

# 2. 构建请求
request = service_pb2.ProcessContextRequest()
uco = request.context
uco.schema_version = "3.0"
uco.context_id = "ctx_20260216_163000"
uco.trip_chain_id = "trip_20260216_1600"
uco.user.user_id = "driver_01_hash"
uco.intent.raw_text = "有点热"
uco.intent.parsed_action = types_pb2.CLIMATE_ADJUST
uco.intent.confidence = 0.92
uco.environment.time_of_day = types_pb2.EVENING
uco.environment.day_of_week = types_pb2.WEEKDAY
uco.environment.location.geo_cluster = "home_route"
uco.environment.cabin.temperature_c = 28.5

# 3. 调用（200ms 超时）
response = stub.ProcessContext(request, timeout=0.2)

# 4. 处理响应
for action in response.suggested_actions:
    print(f"建议: {action.action_type} = {action.value} "
          f"(置信度: {action.confidence:.2f}, 来源: {action.source})")

print(f"解释: {response.explanation.user_facing}")
print(f"置信度: {response.assessment.confidence:.2f}")
```

**典型响应示例：**

```json
{
  "response_id": "resp_20260216_163000_001",
  "suggested_actions": [
    {
      "action_type": "set_ac_temp",
      "value": 22.0,
      "priority": 1,
      "confidence": 0.92,
      "source": "skill:climate_home_evening"
    }
  ],
  "explanation": {
    "user_facing": "根据您的习惯，傍晚回家路上通常喜欢22°C",
    "user_facing_detailed": "过去30天中，您在工作日傍晚回家路线上有15次将空调设为22°C，成功率95%",
    "developer": {
      "retrieval_method": "fingerprint_primary",
      "retrieval_latency_ms": 1.2,
      "context_tokens_used": 45,
      "decision_path": "skill_hit → climate_home_evening → confidence=0.92"
    }
  },
  "assessment": {
    "confidence": 0.92,
    "evidence_chain": [
      {
        "source": "skill:climate_home_evening",
        "support_count": 15,
        "trust_score": 0.95
      }
    ]
  },
  "metadata": {
    "processing_time_ms": 8.5,
    "memory_state": {
      "active_smk_count": 12,
      "active_skill_count": 5,
      "total_emu_count": 234,
      "memory_usage_mb": 45.2,
      "index_usage_mb": 11.3
    }
  }
}
```

**注意事项：**
- UCO 必须包含 `schema_version`、`context_id`、`timestamp` 三个必填字段
- `trip_chain_id` 在行程内保持一致，用于关联同一行程的 EMU
- 若 `force_retrieval=true`，即使技能原型命中也会执行完整 CAR 检索
- 响应中的 `response_id` 需保存，用于后续 `ProvideFeedback` 调用

---

### 2.2 RetrieveMemory — 主动检索记忆

**功能：** 由外部系统主动触发记忆检索，不生成 EMU。适用于中央执行模拟器需要额外上下文的场景。

**原型：**
```protobuf
rpc RetrieveMemory(RetrievalRequest) returns (RetrievalResponse);
```

**请求参数：**

| 字段 | 类型 | 必填 | 说明 |
|------|------|------|------|
| `current_context` | `UCO` | ✅ | 当前上下文 |
| `task_type` | `TaskType` | ✅ | 任务类型（决定检索策略） |
| `top_k` | `int32` | ❌ | 返回结果数量，默认 3 |
| `max_tokens` | `int32` | ❌ | 上下文最大 token 数，默认 200 |

**TaskType 枚举：**

| 值 | 说明 | 检索策略 |
|-----|------|---------|
| `PARTICIPATORY_DIALOGUE` | 参与式会话 | 向量+关键词为主 |
| `VISUAL_RECALL` | 视觉回忆 | 关键词为主 |
| `DOMAIN_ARBITRATION` | 落域仲裁 | 指纹为主 |
| `PROACTIVE_SERVICE` | 主动服务 | 技能原型直接匹配 |
| `CROSS_SESSION` | 跨会话延续 | 关键词+向量 |
| `ANOMALY_RECOVERY` | 异常恢复 | 关键词为主 |

**响应参数：**

| 字段 | 类型 | 说明 |
|------|------|------|
| `items` | `repeated MemoryItem` | 检索到的记忆条目 |
| `compressed_context` | `string` | 压缩后的上下文片段（<200 tokens） |
| `total_confidence` | `float` | 综合置信度 |
| `metadata` | `RetrievalMetadata` | 检索元数据 |

**调用示例（C++）：**

```cpp
RetrievalRequest request;
*request.mutable_current_context() = current_uco;
request.set_task_type(VISUAL_RECALL);
request.set_top_k(3);
request.set_max_tokens(200);

RetrievalResponse response;
grpc::ClientContext ctx;
ctx.set_deadline(std::chrono::system_clock::now()
                 + std::chrono::milliseconds(100));

auto status = stub->RetrieveMemory(&ctx, request, &response);

if (status.ok()) {
    // 使用压缩上下文喂给 LLM
    std::string llm_context = response.compressed_context();
    float confidence = response.total_confidence();

    for (const auto& item : response.items()) {
        std::cout << "记忆: " << item.source_description()
                  << " 相关度: " << item.relevance_score() << std::endl;
    }
}
```

---

### 2.3 ProvideFeedback — 提供用户反馈

**功能：** 将用户对建议动作的反馈传回系统，用于更新记忆强度和状态。

**原型：**
```protobuf
rpc ProvideFeedback(FeedbackRequest) returns (FeedbackResponse);
```

**请求参数：**

| 字段 | 类型 | 必填 | 说明 |
|------|------|------|------|
| `response_id` | `string` | ✅ | 对应 ProcessContext 返回的 response_id |
| `action_type` | `string` | ✅ | 反馈的动作类型 |
| `feedback_type` | `FeedbackType` | ✅ | 反馈类型 |
| `user_comment` | `string` | ❌ | 用户评论 |

**FeedbackType 枚举与强度影响：**

| 值 | 说明 | 强度变化 |
|-----|------|---------|
| `ACCEPTED` | 用户采纳 | +0.1 |
| `REJECTED` | 用户拒绝 | -0.05 |
| `MODIFIED` | 用户修改后采纳 | +0.05 |
| `EXPLICIT_REMEMBER` | 用户说"记住这个" | +0.2 |
| `EXPLICIT_FORGET` | 用户说"忘掉这个" | 立即清除 |

**调用示例（C++）：**

```cpp
FeedbackRequest request;
request.set_response_id("resp_20260216_163000_001");
request.set_action_type("set_ac_temp");
request.set_feedback_type(ACCEPTED);

FeedbackResponse response;
grpc::ClientContext ctx;
auto status = stub->ProvideFeedback(&ctx, request, &response);

if (status.ok()) {
    std::cout << "更新后强度: " << response.updated_strength()
              << " 受影响记忆: " << response.affected_memory_id()
              << std::endl;
}
```

---

## 3. 记忆管理

### 3.1 GetMemorySummary — 获取记忆摘要

**功能：** 获取用户记忆的概览信息，用于车机设置页展示。

**原型：**
```protobuf
rpc GetMemorySummary(MemorySummaryRequest) returns (MemorySummaryResponse);
```

**请求参数：**

| 字段 | 类型 | 必填 | 说明 |
|------|------|------|------|
| `user_id_hash` | `string` | ✅ | 用户标识哈希 |
| `include_scenes` | `bool` | ❌ | 是否包含场景列表 |
| `include_skills` | `bool` | ❌ | 是否包含技能列表 |
| `include_profile` | `bool` | ❌ | 是否包含用户画像 |

**响应参数：**

| 字段 | 类型 | 说明 |
|------|------|------|
| `total_memories` | `int32` | 记忆总数 |
| `active_scenes` | `int32` | 活跃场景数 |
| `active_skills` | `int32` | 活跃技能数 |
| `scene_summaries` | `repeated SceneSummary` | 场景摘要列表 |
| `skill_summaries` | `repeated SkillSummary` | 技能摘要列表 |
| `profile` | `UserProfile` | 用户画像 |
| `oldest_memory` | `Timestamp` | 最早记忆时间 |
| `newest_memory` | `Timestamp` | 最新记忆时间 |

**调用示例（Python）：**

```python
request = service_pb2.MemorySummaryRequest(
    user_id_hash="sha256_driver01",
    include_scenes=True,
    include_skills=True,
    include_profile=False
)

response = stub.GetMemorySummary(request)

print(f"总记忆数: {response.total_memories}")
print(f"活跃场景: {response.active_scenes}")
print(f"活跃技能: {response.active_skills}")

for scene in response.scene_summaries:
    print(f"  场景: {scene.summary} "
          f"(强度: {scene.strength:.2f}, 触发: {scene.trigger_count}次)")

for skill in response.skill_summaries:
    print(f"  技能: {skill.trigger_condition} → {skill.action} "
          f"(置信度: {skill.confidence:.2f})")
```

---

### 3.2 ClearMemories — 清除记忆

**功能：** 清除指定范围的记忆数据，支持 GDPR 被遗忘权。

**原型：**
```protobuf
rpc ClearMemories(ClearMemoriesRequest) returns (ClearMemoriesResponse);
```

**请求参数：**

| 字段 | 类型 | 必填 | 说明 |
|------|------|------|------|
| `user_id_hash` | `string` | ✅ | 用户标识哈希 |
| `clear_before` | `Timestamp` | ❌ (oneof) | 清除指定时间之前的记忆 |
| `clear_scene_type` | `SceneType` | ❌ (oneof) | 清除指定场景类型 |
| `clear_memory_id` | `string` | ❌ (oneof) | 清除指定记忆 ID |
| `clear_all` | `bool` | ❌ (oneof) | 清除所有记忆 |
| `include_skills` | `bool` | ❌ | 是否同时清除关联技能原型 |
| `include_profile` | `bool` | ❌ | 是否同时清除用户画像 |

**注意：** `clear_before`、`clear_scene_type`、`clear_memory_id`、`clear_all` 为 `oneof` 字段，每次调用只能选择一种清除范围。

**调用示例（Python）：**

```python
# 清除7天前的记忆
from google.protobuf.timestamp_pb2 import Timestamp
import time

seven_days_ago = Timestamp()
seven_days_ago.seconds = int(time.time()) - 7 * 24 * 3600

request = service_pb2.ClearMemoriesRequest(
    user_id_hash="sha256_driver01",
    clear_before=seven_days_ago,
    include_skills=True
)

response = stub.ClearMemories(request)
print(f"清除记忆: {response.memories_cleared}条, "
      f"清除技能: {response.skills_cleared}个, "
      f"审计ID: {response.audit_log_entry}")
```

---

### 3.3 ExportSnapshot — 导出记忆快照

**功能：** 导出用户记忆数据，支持 GDPR 数据可携带权。

**原型：**
```protobuf
rpc ExportSnapshot(ExportSnapshotRequest) returns (ExportSnapshotResponse);
```

**请求参数：**

| 字段 | 类型 | 必填 | 说明 |
|------|------|------|------|
| `user_id_hash` | `string` | ✅ | 用户标识哈希 |
| `format` | `ExportFormat` | ❌ | 导出格式：`JSON`（默认）或 `PROTOBUF` |
| `anonymize_timestamps` | `bool` | ❌ | 是否模糊时间戳（±6小时） |
| `anonymize_locations` | `bool` | ❌ | 是否模糊位置（城市级） |

**调用示例（C++）：**

```cpp
ExportSnapshotRequest request;
request.set_user_id_hash("sha256_driver01");
request.set_format(JSON);
request.set_anonymize_timestamps(true);
request.set_anonymize_locations(true);

ExportSnapshotResponse response;
grpc::ClientContext ctx;
auto status = stub->ExportSnapshot(&ctx, request, &response);

if (status.ok()) {
    // 保存导出数据
    std::ofstream file("memory_export.json.enc", std::ios::binary);
    file.write(response.snapshot_data().data(),
               response.snapshot_data().size());
    std::cout << "导出 " << response.total_records() << " 条记录"
              << " 校验和: " << response.checksum() << std::endl;
}
```

---

## 4. 系统管理

### 4.1 GetSystemStatus — 获取系统状态

**功能：** 获取 NeuroMem 系统的运行状态、降级级别和资源使用情况。

**原型：**
```protobuf
rpc GetSystemStatus(google.protobuf.Empty) returns (SystemStatusResponse);
```

**响应参数：**

| 字段 | 类型 | 说明 |
|------|------|------|
| `health` | `SystemHealth` | 系统健康状态：`HEALTHY` / `DEGRADED` / `ERROR` |
| `memory_state` | `MemoryStateSnapshot` | 记忆状态快照 |
| `index_status` | `IndexStatus` | 索引状态 |
| `uptime_since` | `Timestamp` | 系统启动时间 |
| `degradation_level` | `DegradationLevel` | 降级级别（0-3） |

**DegradationLevel 说明：**

| 级别 | 名称 | 说明 | 可用功能 |
|------|------|------|---------|
| 0 | `DEGRADATION_NONE` | 全功能运行 | 全部 |
| 1 | `DEGRADATION_INDEX` | 索引降级 | 仅指纹匹配 |
| 2 | `DEGRADATION_RETRIEVAL` | 检索降级 | 仅技能原型直接匹配 |
| 3 | `DEGRADATION_SAFE_MODE` | 安全模式 | 所有请求返回空结果 |

**调用示例（Python）：**

```python
from google.protobuf.empty_pb2 import Empty

response = stub.GetSystemStatus(Empty())

print(f"健康状态: {response.health}")
print(f"降级级别: {response.degradation_level}")
print(f"活跃场景: {response.memory_state.active_smk_count}")
print(f"活跃技能: {response.memory_state.active_skill_count}")
print(f"内存占用: {response.memory_state.memory_usage_mb:.1f}MB")
```

---

### 4.2 GetDiagnostics — 获取诊断信息

**功能：** 获取系统诊断信息，兼容车辆 DTC 诊断体系。

**原型：**
```protobuf
rpc GetDiagnostics(DiagnosticsRequest) returns (DiagnosticsResponse);
```

**请求参数：**

| 字段 | 类型 | 必填 | 说明 |
|------|------|------|------|
| `include_dtc_history` | `bool` | ❌ | 是否包含 DTC 历史 |
| `include_performance_metrics` | `bool` | ❌ | 是否包含性能指标 |
| `since` | `Timestamp` | ❌ | 起始时间（默认最近24h） |

---

### 4.3 RebuildIndexes — 重建索引

**功能：** 触发后台索引重建（指纹索引 + FTS5 + FAISS）。

**原型：**
```protobuf
rpc RebuildIndexes(RebuildIndexesRequest) returns (RebuildIndexesResponse);
```

**请求参数：**

| 字段 | 类型 | 必填 | 说明 |
|------|------|------|------|
| `rebuild_fingerprint` | `bool` | ❌ | 是否重建指纹索引 |
| `rebuild_fts5` | `bool` | ❌ | 是否重建 FTS5 索引 |
| `rebuild_faiss` | `bool` | ❌ | 是否重建 FAISS 索引 |
| `force` | `bool` | ❌ | 强制重建（即使索引健康） |

**注意：** 重建期间系统自动进入 Level 1 降级模式，重建完成后自动恢复。

---

## 5. 行程生命周期

### 5.1 OnTripStart — 通知行程开始

**功能：** 通知系统新行程开始，初始化工作记忆。

**原型：**
```protobuf
rpc OnTripStart(TripStartRequest) returns (TripStartResponse);
```

**请求参数：**

| 字段 | 类型 | 必填 | 说明 |
|------|------|------|------|
| `trip_chain_id` | `string` | ✅ | 行程链 ID |
| `user_id_hash` | `string` | ✅ | 用户标识哈希 |
| `start_time` | `Timestamp` | ✅ | 行程开始时间 |

**调用示例（C++）：**

```cpp
TripStartRequest request;
request.set_trip_chain_id("trip_20260216_1600");
request.set_user_id_hash("sha256_driver01");
*request.mutable_start_time() = getCurrentTimestamp();

TripStartResponse response;
grpc::ClientContext ctx;
auto status = stub->OnTripStart(&ctx, request, &response);

if (status.ok() && response.success()) {
    std::cout << "行程开始，预加载 "
              << response.preloaded_skills() << " 个技能" << std::endl;
}
```

---

### 5.2 OnTripEnd — 通知行程结束

**功能：** 通知系统行程结束，触发行程固化（将高价值 EMU 写入长时记忆）。

**原型：**
```protobuf
rpc OnTripEnd(TripEndRequest) returns (TripEndResponse);
```

**请求参数：**

| 字段 | 类型 | 必填 | 说明 |
|------|------|------|------|
| `trip_chain_id` | `string` | ✅ | 行程链 ID |
| `end_time` | `Timestamp` | ✅ | 行程结束时间 |
| `trip_duration_min` | `float` | ✅ | 行程总时长（分钟） |

**响应参数：**

| 字段 | 类型 | 说明 |
|------|------|------|
| `success` | `bool` | 是否成功 |
| `memories_flushed` | `int32` | 固化的记忆数量 |
| `skills_updated` | `int32` | 更新的技能数量 |
| `flush_audit_entry` | `string` | 固化审计日志 ID |

**注意：**
- 行程时长 < 15 分钟时不触发固化
- 固化操作有 200ms 硬超时，超时后部分固化并记录 DTC
- 固化不阻塞车辆下电流程

---

## 6. 最佳实践

### 6.1 调用流程

```
行程开始
  │
  ├── OnTripStart(trip_id, user_hash)
  │
  ├── 循环：每次用户交互
  │   ├── ProcessContext(UCO)
  │   │   └── 获取 suggested_actions + response_id
  │   ├── 执行动作
  │   └── ProvideFeedback(response_id, feedback_type)
  │
  ├── 按需：主动检索
  │   └── RetrieveMemory(UCO, task_type)
  │
  └── OnTripEnd(trip_id, duration)

定期维护
  ├── GetSystemStatus() → 检查健康状态
  ├── GetDiagnostics() → 检查 DTC
  └── RebuildIndexes() → 索引维护

用户操作（车机设置页）
  ├── GetMemorySummary() → 展示记忆概览
  ├── ClearMemories() → 清除记忆
  └── ExportSnapshot() → 导出数据
```

### 6.2 超时配置建议

| 接口 | 建议超时 | 说明 |
|------|---------|------|
| `ProcessContext` | 200ms | 包含检索+决策 |
| `RetrieveMemory` | 100ms | 纯检索 |
| `ProvideFeedback` | 50ms | 轻量更新 |
| `GetMemorySummary` | 500ms | 可能涉及大量数据 |
| `ClearMemories` | 2000ms | 涉及安全擦除 |
| `ExportSnapshot` | 5000ms | 涉及加密导出 |
| `GetSystemStatus` | 50ms | 轻量查询 |
| `OnTripStart` | 100ms | 预加载技能 |
| `OnTripEnd` | 200ms | 固化有硬超时 |

### 6.3 错误处理建议

```cpp
grpc::Status status = stub->ProcessContext(&ctx, request, &response);

if (status.ok()) {
    // 正常处理
} else if (status.error_code() == grpc::StatusCode::DEADLINE_EXCEEDED) {
    // 超时：使用默认行为，不阻塞用户交互
    fallbackToDefault();
} else if (status.error_code() == grpc::StatusCode::UNAVAILABLE) {
    // 安全模式：记忆系统不可用，使用无记忆模式
    runWithoutMemory();
} else if (status.error_code() == grpc::StatusCode::INVALID_ARGUMENT) {
    // 参数错误：检查 UCO 字段完整性
    logError("UCO validation failed: " + status.error_message());
} else {
    // 其他错误：记录并降级
    logError("NeuroMem error: " + status.error_message());
    fallbackToDefault();
}
```

---

## 7. 数据类型速查

### 7.1 核心枚举

| 枚举 | 值 | 说明 |
|------|-----|------|
| **ParsedAction** | `CLIMATE_ADJUST`, `MEDIA_CONTROL`, `NAVIGATION`, `SEAT_ADJUST`, `LIGHTING_ADJUST`, `WINDOW_CONTROL`, `BLUETOOTH_EVENT`, `CHILD_CARE`, `VOICE_COMMAND`, `SYSTEM_ALERT`, `ITEM_PLACEMENT`, `TRIP_PLANNING` | 12类事件类型 |
| **TimeBin** | `DAWN`, `MORNING`, `AFTERNOON`, `EVENING`, `NIGHT` | 5个时间分桶 |
| **DayType** | `WEEKDAY`, `WEEKEND`, `HOLIDAY` | 3种日期类型 |
| **MemoryState** | `EMU_CREATED`, `CONSOLIDATING`, `SMK_FORMED`, `ACTIVE`, `REINFORCED`, `SKILL_PROMOTED`, `DECAYING`, `FORGOTTEN` | 8种记忆状态 |
| **SceneType** | `COMMUTE`, `FAMILY_OUTING`, `CHILD_PICKUP`, `NIGHT_DRIVE`, `LONG_TRIP`, `WEATHER_ADAPT` | 6种场景类型 |
| **FeedbackType** | `ACCEPTED`, `REJECTED`, `MODIFIED`, `EXPLICIT_REMEMBER`, `EXPLICIT_FORGET` | 5种反馈类型 |
| **DegradationLevel** | `NONE`, `INDEX`, `RETRIEVAL`, `SAFE_MODE` | 4级降级 |

### 7.2 UCO 必填字段清单

| 字段路径 | 类型 | 校验规则 |
|---------|------|---------|
| `schema_version` | `string` | 必须为 `"3.0"` |
| `context_id` | `string` | 格式：`ctx_YYYYMMDD_HHmmss` |
| `timestamp` | `Timestamp` | 不能为空 |
| `user.user_id` | `string` | 不能为空 |
| `intent.parsed_action` | `ParsedAction` | 不能为 `UNSPECIFIED` |
| `environment.time_of_day` | `TimeBin` | 不能为 `UNSPECIFIED` |

---

**文档结束**
