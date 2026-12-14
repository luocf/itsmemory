# 运行时内省仪表盘 — 详细设计文档

**文档编号：** NM-AI-ULT-DD-Introspection-20260217  
**所属系统：** NeuroMem-AI Ultimate 座舱具身记忆操作系统  
**所属模块：** 运行时内省仪表盘（Runtime Introspection Dashboard）  
**密级：** 内部公开  
**发布日期：** 2026年2月17日  
**版本：** v1.0  
**关联文档：** 01-架构设计方案、04-CAR检索引擎详设、02-生命周期引擎详设、10-架构蓝图

---

## 第一章 模块概述

### 1.1 设计目标

为 NeuroMem-AI Ultimate 提供一套**零外部依赖、嵌入式、实时**的运行时可视化系统，让开发者和调试人员能够：

1. **实时观测数据流**：追踪每一次 UCO 输入从感知层 → 工作层 → 长时记忆层 → 输出的完整链路
2. **模块级数据透视**：查看数据到达每个模块时的输入/输出/耗时/状态变化
3. **性能热力图**：实时展示各模块的延迟分布、吞吐量、资源占用
4. **记忆状态全景**：可视化 EMU/SMK/Skill 的数量、状态分布、强度分布
5. **决策路径回放**：回放任意一次请求的完整决策链路，包含置信度计算过程

### 1.2 设计原则

| 原则 | 说明 |
|------|------|
| **零外部依赖** | 不引入 React/Vue 等前端框架，纯 HTML+CSS+JS 嵌入 C++ 二进制 |
| **编译期可剥离** | 通过 `NEUROMEM_ENABLE_INTROSPECTION` 编译开关控制，生产环境可完全移除 |
| **性能无感** | 追踪开销 <0.5ms/请求，内存增量 <2MB，不影响 95MB RAM 预算 |
| **安全隔离** | 仅监听 localhost，不暴露到外部网络，不记录敏感用户数据 |
| **自包含** | 单个 HTTP 端口提供 API + 静态页面，无需额外部署 |

### 1.3 模块位置

```
┌─────────────────────────────────────────────────────────────────────┐
│                    neuromem_service 进程                              │
│                                                                     │
│  ┌──────────────┐  ┌──────────────┐  ┌──────────────────────────┐  │
│  │ gRPC Server  │  │ NeuroMem     │  │ Introspection Module     │  │
│  │ :50051       │──│ Service      │──│ (本文档设计范围)           │  │
│  └──────────────┘  └──────────────┘  │                          │  │
│                                      │  ┌────────────────────┐  │  │
│                                      │  │ TraceCollector     │  │  │
│                                      │  │ • 数据流追踪        │  │  │
│                                      │  │ • 模块埋点          │  │  │
│                                      │  └────────────────────┘  │  │
│                                      │  ┌────────────────────┐  │  │
│                                      │  │ RuntimeIntrospector│  │  │
│                                      │  │ • 状态聚合          │  │  │
│                                      │  │ • 快照生成          │  │  │
│                                      │  └────────────────────┘  │  │
│                                      │  ┌────────────────────┐  │  │
│                                      │  │ HTTP Server :9090  │  │  │
│                                      │  │ • REST API          │  │  │
│                                      │  │ • 嵌入式 Dashboard  │  │  │
│                                      │  └────────────────────┘  │  │
│                                      └──────────────────────────┘  │
└─────────────────────────────────────────────────────────────────────┘
```

### 1.4 设计约束

| 约束项 | 要求 | 说明 |
|-------|------|------|
| 追踪开销 | <0.5ms/请求 | 不影响 P99<80ms SLA |
| 内存增量 | <2MB | 环形缓冲区固定大小 |
| 编译开关 | `NEUROMEM_ENABLE_INTROSPECTION` | OFF 时零开销 |
| 网络监听 | 仅 127.0.0.1:9090 | 安全隔离 |
| 前端体积 | <100KB | 嵌入二进制，gzip 后 <30KB |
| 追踪历史 | 最近 200 条请求 | 环形缓冲区自动淘汰 |

---

## 第二章 整体架构

### 2.1 系统架构图

```
                    ┌─────────────────────────────────────────────┐
                    │           浏览器 Dashboard                    │
                    │  ┌───────────────────────────────────────┐  │
                    │  │  ① 实时数据流面板                      │  │
                    │  │  ② 模块拓扑图                          │  │
                    │  │  ③ 性能监控面板                        │  │
                    │  │  ④ 记忆状态面板                        │  │
                    │  │  ⑤ 请求详情/回放面板                   │  │
                    │  └───────────────────────────────────────┘  │
                    └──────────────────┬──────────────────────────┘
                                       │ HTTP (localhost:9090)
                                       │
┌──────────────────────────────────────┴──────────────────────────────┐
│                     Introspection Module                             │
│                                                                     │
│  ┌─────────────────┐  ┌──────────────────┐  ┌───────────────────┐  │
│  │ TraceCollector   │  │ RuntimeIntrospector│  │ IntrospectionHttp│  │
│  │                 │  │                  │  │ Server            │  │
│  │ • TraceContext  │──│ • 状态快照聚合    │──│ • REST API        │  │
│  │ • TraceSpan     │  │ • 历史环形缓冲    │  │ • SSE 推送        │  │
│  │ • SpanRecorder  │  │ • 指标汇总        │  │ • 静态页面服务     │  │
│  └────────┬────────┘  └──────────────────┘  └───────────────────┘  │
│           │                                                         │
│  ┌────────┴────────────────────────────────────────────────────┐    │
│  │                    埋点层（Instrumentation Layer）            │    │
│  │                                                              │    │
│  │  感知层埋点          工作层埋点          长时记忆层埋点         │    │
│  │  • UcoValidator     • Summarizer       • EmuGenerator       │    │
│  │  • NoisePruner      • CentralExec      • FingerprintMatcher │    │
│  │  • AttentionGate                       • KeywordSearcher    │    │
│  │  • SnapshotMgr                         • VectorSearcher     │    │
│  │                                        • FusionRanker       │    │
│  │                                        • ConfidenceEstimator│    │
│  └──────────────────────────────────────────────────────────────┘    │
└─────────────────────────────────────────────────────────────────────┘
```

### 2.2 核心数据模型

#### 2.2.1 TraceContext — 请求级追踪上下文

每一次 `ProcessContext` 或 `RetrieveMemory` 调用创建一个 `TraceContext`，贯穿整个处理链路。

```cpp
// 追踪上下文 — 贯穿单次请求的完整生命周期
struct TraceContext {
    std::string traceId;           // 唯一追踪 ID (UUID-like)
    std::string requestType;       // "ProcessContext" / "RetrieveMemory" / ...
    Timestamp startTime;           // 请求开始时间
    Timestamp endTime;             // 请求结束时间
    float totalLatencyMs;          // 总耗时

    // 请求摘要（脱敏后）
    std::string inputSummary;      // 如 "CLIMATE_ADJUST, afternoon, home_route"
    std::string outputSummary;     // 如 "action=CLIMATE_ADJUST, confidence=0.85"
    std::string decisionPath;      // "SKILL_FAST_PATH" / "NORMAL_RETRIEVAL" / ...

    // 所有 Span 按时间排序
    std::vector<TraceSpan> spans;

    // 最终结果摘要
    float finalConfidence;
    bool actionSuggested;
    bool actionRejected;
    std::string rejectionReason;
};
```

#### 2.2.2 TraceSpan — 模块级执行片段

每个模块的一次执行产生一个 `TraceSpan`，记录输入/输出/耗时/状态。

```cpp
// 模块执行片段 — 记录数据流经单个模块的详情
struct TraceSpan {
    std::string spanId;            // 唯一 Span ID
    std::string moduleName;        // 模块名称（见下方枚举）
    std::string layerName;         // "perception" / "working" / "ltm" / "meta" / "security"

    Timestamp startTime;
    Timestamp endTime;
    float latencyMs;               // 本模块耗时

    // 输入/输出数据摘要（脱敏，用于展示）
    std::string inputSummary;      // 如 "UCO JSON (1.2KB, 15 fields)"
    std::string outputSummary;     // 如 "valid=true, noise_score=0.12"

    // 关键指标（模块特定）
    std::unordered_map<std::string, std::string> attributes;
    // 示例：
    //   FingerprintMatcher: {"fingerprint": "fp_driver01_...", "match_found": "true"}
    //   FusionRanker: {"candidates": "5", "top_score": "0.92", "weights": "α=0.5,β=0.3,γ=0.2"}
    //   ConfidenceEstimator: {"raw": "0.73", "final": "0.85", "rejected": "false"}

    // 状态变化（如有）
    std::string stateTransition;   // 如 "EMU_CREATED → CONSOLIDATING"

    // 子 Span（用于并行执行的模块，如 CAR 三路检索）
    std::vector<TraceSpan> children;

    // 错误信息（如有）
    bool hasError;
    std::string errorMessage;
};
```

#### 2.2.3 模块名称枚举

```cpp
// 所有可追踪的模块名称
namespace ModuleName {
    // === 感知层 (Perception Layer) ===
    constexpr const char* UCO_VALIDATOR      = "uco_validator";
    constexpr const char* NOISE_PRUNER       = "noise_pruner";
    constexpr const char* ATTENTION_GATE     = "attention_gate";
    constexpr const char* SNAPSHOT_MANAGER   = "snapshot_manager";

    // === 工作层 (Working Layer) ===
    constexpr const char* MULTI_SCALE_SUMMARIZER = "multi_scale_summarizer";
    constexpr const char* CENTRAL_EXECUTIVE      = "central_executive";

    // === 长时记忆层 — 记忆印迹生命周期引擎 ===
    constexpr const char* EMU_GENERATOR      = "emu_generator";
    constexpr const char* STATE_MACHINE      = "state_machine";
    constexpr const char* STRENGTH_UPDATER   = "strength_updater";
    constexpr const char* DBSCAN_REORGANIZER = "dbscan_reorganizer";
    constexpr const char* SMK_BUILDER        = "smk_builder";

    // === 长时记忆层 — CAR 混合检索引擎 ===
    constexpr const char* FINGERPRINT_MATCHER = "fingerprint_matcher";
    constexpr const char* KEYWORD_SEARCHER    = "keyword_searcher";
    constexpr const char* VECTOR_SEARCHER     = "vector_searcher";
    constexpr const char* FUSION_RANKER       = "fusion_ranker";
    constexpr const char* CONTEXT_COMPRESSOR  = "context_compressor";

    // === 长时记忆层 — 遗忘管理引擎 ===
    constexpr const char* DECAY_SCHEDULER     = "decay_scheduler";
    constexpr const char* VALUE_ASSESSOR      = "value_assessor";
    constexpr const char* COMPLIANCE_CLEANER  = "compliance_cleaner";

    // === 长时记忆层 — 元记忆引擎 ===
    constexpr const char* EVIDENCE_CHECKER    = "evidence_checker";
    constexpr const char* TRUST_WEIGHTER      = "trust_weighter";
    constexpr const char* CONFIDENCE_ESTIMATOR = "confidence_estimator";

    // === 安全总线 ===
    constexpr const char* PRIVACY_CONTROLLER  = "privacy_controller";
    constexpr const char* TRIP_FLUSHER        = "trip_flusher";
    constexpr const char* HMAC_VERIFIER       = "hmac_verifier";
    constexpr const char* AUDIT_LOGGER        = "audit_logger";

    // === 基础设施 ===
    constexpr const char* CIRCUIT_BREAKER     = "circuit_breaker";
    constexpr const char* INDEX_HEALER        = "index_healer";
    constexpr const char* LRU_CACHE           = "lru_cache";
}
```

### 2.3 层级名称与颜色映射

```cpp
// 层级定义 — 用于 Dashboard 分组和着色
namespace LayerName {
    constexpr const char* PERCEPTION = "perception";   // 蓝色 #3B82F6
    constexpr const char* WORKING    = "working";      // 绿色 #10B981
    constexpr const char* LTM_LIFECYCLE = "ltm_lifecycle"; // 橙色 #F59E0B
    constexpr const char* LTM_RETRIEVAL = "ltm_retrieval"; // 紫色 #8B5CF6
    constexpr const char* LTM_FORGETTING = "ltm_forgetting"; // 灰色 #6B7280
    constexpr const char* META_MEMORY = "meta_memory"; // 红色 #EF4444
    constexpr const char* SECURITY   = "security";     // 深蓝 #1E40AF
    constexpr const char* INFRA      = "infra";        // 灰色 #9CA3AF
}
```

---

## 第三章 核心组件设计

### 3.1 TraceCollector — 数据流追踪收集器

#### 3.1.1 职责

- 管理 `TraceContext` 的创建与完成
- 提供 RAII 风格的 `SpanRecorder`，自动记录模块的输入/输出/耗时
- 线程安全，支持并发追踪（如 CAR 三路并行检索）
- 环形缓冲区存储最近 200 条完整 Trace

#### 3.1.2 接口设计

```cpp
class TraceCollector {
public:
    static TraceCollector& instance();

    // 是否启用追踪（编译期 + 运行时双重开关）
    bool isEnabled() const;
    void setEnabled(bool enabled);

    // 创建新的追踪上下文（请求入口调用）
    std::shared_ptr<TraceContext> beginTrace(const std::string& requestType,
                                              const std::string& inputSummary);

    // 结束追踪（请求出口调用）
    void endTrace(std::shared_ptr<TraceContext> trace,
                  const std::string& outputSummary);

    // 获取最近 N 条 Trace（用于 Dashboard 展示）
    std::vector<std::shared_ptr<TraceContext>> getRecentTraces(int32_t count = 50) const;

    // 根据 traceId 获取详情
    std::shared_ptr<TraceContext> getTraceById(const std::string& traceId) const;

    // 获取实时统计摘要
    TraceStatsSummary getStatsSummary() const;

private:
    std::atomic<bool> enabled_{true};
    mutable std::mutex mutex_;

    // 环形缓冲区：固定 200 条，自动淘汰最旧的
    static constexpr int32_t kMaxTraceHistory = 200;
    std::deque<std::shared_ptr<TraceContext>> traceHistory_;

    // 当前活跃的 Trace（正在处理中的请求）
    std::unordered_map<std::string, std::shared_ptr<TraceContext>> activeTraces_;
};
```

#### 3.1.3 SpanRecorder — RAII 模块埋点

```cpp
// RAII 风格的 Span 记录器
// 构造时开始计时，析构时自动结束并写入 TraceContext
class SpanRecorder {
public:
    SpanRecorder(std::shared_ptr<TraceContext> trace,
                 const char* moduleName,
                 const char* layerName,
                 const std::string& inputSummary = "");

    ~SpanRecorder();

    // 设置输出摘要
    void setOutputSummary(const std::string& summary);

    // 添加自定义属性
    void setAttribute(const std::string& key, const std::string& value);

    // 记录状态转换
    void setStateTransition(const std::string& transition);

    // 标记错误
    void setError(const std::string& errorMessage);

    // 创建子 Span（用于并行执行）
    SpanRecorder createChildSpan(const char* moduleName,
                                  const char* layerName,
                                  const std::string& inputSummary = "");

private:
    std::shared_ptr<TraceContext> trace_;
    TraceSpan span_;
    TraceSpan* parentSpan_ = nullptr;  // 非空表示子 Span
    SteadyTimestamp startTime_;
};
```

#### 3.1.4 埋点宏（编译期可剥离）

```cpp
#ifdef NEUROMEM_ENABLE_INTROSPECTION

#define NM_TRACE_BEGIN(requestType, inputSummary) \
    auto _nmTrace = TraceCollector::instance().isEnabled() \
        ? TraceCollector::instance().beginTrace(requestType, inputSummary) \
        : nullptr

#define NM_TRACE_END(outputSummary) \
    if (_nmTrace) TraceCollector::instance().endTrace(_nmTrace, outputSummary)

#define NM_SPAN(moduleName, layerName, inputSummary) \
    SpanRecorder _nmSpan##__LINE__(_nmTrace, moduleName, layerName, inputSummary)

#define NM_SPAN_OUTPUT(summary) \
    _nmSpan##__LINE__.setOutputSummary(summary)

#define NM_SPAN_ATTR(key, value) \
    _nmSpan##__LINE__.setAttribute(key, value)

#define NM_SPAN_STATE(transition) \
    _nmSpan##__LINE__.setStateTransition(transition)

#define NM_SPAN_ERROR(msg) \
    _nmSpan##__LINE__.setError(msg)

#else

#define NM_TRACE_BEGIN(requestType, inputSummary) ((void)0)
#define NM_TRACE_END(outputSummary) ((void)0)
#define NM_SPAN(moduleName, layerName, inputSummary) ((void)0)
#define NM_SPAN_OUTPUT(summary) ((void)0)
#define NM_SPAN_ATTR(key, value) ((void)0)
#define NM_SPAN_STATE(transition) ((void)0)
#define NM_SPAN_ERROR(msg) ((void)0)

#endif
```

#### 3.1.5 TraceStatsSummary — 实时统计

```cpp
struct TraceStatsSummary {
    int64_t totalTraceCount;           // 历史总请求数
    int64_t activeTraceCount;          // 当前活跃请求数
    float avgLatencyMs;                // 平均延迟
    float p99LatencyMs;                // P99 延迟

    // 按模块的延迟分布
    struct ModuleLatency {
        std::string moduleName;
        std::string layerName;
        float avgLatencyMs;
        float maxLatencyMs;
        int64_t callCount;
        int64_t errorCount;
    };
    std::vector<ModuleLatency> moduleLatencies;

    // 按决策路径的分布
    std::unordered_map<std::string, int64_t> decisionPathDistribution;

    // 按请求类型的分布
    std::unordered_map<std::string, int64_t> requestTypeDistribution;
};
```

### 3.2 RuntimeIntrospector — 运行时内省引擎

#### 3.2.1 职责

- 聚合 `TraceCollector` 的追踪数据与 `Metrics` 的性能指标
- 从 `NeuroMemService` 获取记忆状态快照（EMU/SMK/Skill 统计）
- 生成 Dashboard 所需的 JSON 数据
- 管理实时推送（SSE）的订阅者

#### 3.2.2 接口设计

```cpp
class RuntimeIntrospector {
public:
    explicit RuntimeIntrospector(std::shared_ptr<NeuroMemService> service);

    // === Dashboard 数据接口 ===

    // 获取系统总览快照
    std::string getSystemOverviewJson() const;

    // 获取模块拓扑图数据（节点 + 边 + 实时状态）
    std::string getModuleTopologyJson() const;

    // 获取最近 N 条 Trace 列表
    std::string getRecentTracesJson(int32_t count = 50) const;

    // 获取单条 Trace 详情（含完整 Span 树）
    std::string getTraceDetailJson(const std::string& traceId) const;

    // 获取性能指标快照
    std::string getPerformanceMetricsJson() const;

    // 获取记忆状态快照
    std::string getMemoryStateJson() const;

    // 获取数据流动画数据（最近一次请求的流经路径）
    std::string getDataFlowAnimationJson() const;

    // === SSE 实时推送 ===

    // 注册 SSE 订阅者
    int32_t registerSubscriber();

    // 注销 SSE 订阅者
    void unregisterSubscriber(int32_t subscriberId);

    // 获取订阅者的待推送事件
    std::vector<std::string> pollEvents(int32_t subscriberId);

private:
    std::shared_ptr<NeuroMemService> service_;

    // SSE 订阅者管理
    struct Subscriber {
        int32_t id;
        std::queue<std::string> eventQueue;
        Timestamp lastPollTime;
    };
    mutable std::mutex subscriberMutex_;
    std::unordered_map<int32_t, Subscriber> subscribers_;
    std::atomic<int32_t> nextSubscriberId_{1};

    // 向所有订阅者广播事件
    void broadcastEvent(const std::string& eventType, const std::string& dataJson);
};
```

### 3.3 IntrospectionHttpServer — 轻量 HTTP 服务

#### 3.3.1 职责

- 提供 REST API 供 Dashboard 前端调用
- 提供 SSE（Server-Sent Events）端点实现实时推送
- 提供嵌入式静态文件服务（Dashboard HTML/CSS/JS）
- 仅监听 `127.0.0.1:9090`，安全隔离

#### 3.3.2 HTTP API 设计

```
┌──────────────────────────────────────────────────────────────────────┐
│                    REST API 路由表                                    │
├──────────────────────────────────────────────────────────────────────┤
│                                                                      │
│  GET  /                          → Dashboard 主页面 (HTML)           │
│  GET  /static/dashboard.css      → 样式表                            │
│  GET  /static/dashboard.js       → 前端逻辑                          │
│                                                                      │
│  GET  /api/v1/overview           → 系统总览快照                       │
│  GET  /api/v1/topology           → 模块拓扑图数据                     │
│  GET  /api/v1/traces             → 最近 Trace 列表                   │
│  GET  /api/v1/traces/:id         → 单条 Trace 详情                   │
│  GET  /api/v1/metrics            → 性能指标快照                       │
│  GET  /api/v1/memory             → 记忆状态快照                       │
│  GET  /api/v1/dataflow           → 数据流动画数据                     │
│                                                                      │
│  GET  /api/v1/events             → SSE 实时事件流                     │
│                                                                      │
│  POST /api/v1/config/tracing     → 开关追踪 {"enabled": true/false}  │
│                                                                      │
└──────────────────────────────────────────────────────────────────────┘
```

#### 3.3.3 接口设计

```cpp
class IntrospectionHttpServer {
public:
    IntrospectionHttpServer(int32_t port,
                             std::shared_ptr<RuntimeIntrospector> introspector);
    ~IntrospectionHttpServer();

    // 启动 HTTP 服务（后台线程）
    ErrorCode startAsync();

    // 停止服务
    void stop();

    // 是否运行中
    bool isRunning() const;

private:
    int32_t port_;
    std::shared_ptr<RuntimeIntrospector> introspector_;
    std::atomic<bool> running_{false};
    std::thread serverThread_;
    int serverSocket_ = -1;

    // 请求处理
    void acceptLoop();
    void handleConnection(int clientSocket);
    void handleRequest(int clientSocket,
                        const std::string& method,
                        const std::string& path,
                        const std::string& body);

    // 路由分发
    void handleStaticFile(int clientSocket, const std::string& path);
    void handleApiOverview(int clientSocket);
    void handleApiTopology(int clientSocket);
    void handleApiTraces(int clientSocket);
    void handleApiTraceDetail(int clientSocket, const std::string& traceId);
    void handleApiMetrics(int clientSocket);
    void handleApiMemory(int clientSocket);
    void handleApiDataFlow(int clientSocket);
    void handleApiEvents(int clientSocket);  // SSE 长连接
    void handleApiConfigTracing(int clientSocket, const std::string& body);

    // HTTP 响应工具
    void sendJsonResponse(int clientSocket, int statusCode, const std::string& json);
    void sendHtmlResponse(int clientSocket, int statusCode, const std::string& html);
    void sendNotFound(int clientSocket);

    // 嵌入式静态资源（编译期嵌入）
    static const char* getEmbeddedHtml();
    static const char* getEmbeddedCss();
    static const char* getEmbeddedJs();
};
```

#### 3.3.4 轻量 HTTP 解析器

不依赖任何第三方 HTTP 库，使用 POSIX socket + 简单的 HTTP/1.1 解析：

```cpp
// 极简 HTTP 请求解析（仅支持 GET/POST，足够 Dashboard 使用）
struct HttpRequest {
    std::string method;    // "GET" / "POST"
    std::string path;      // "/api/v1/traces"
    std::string query;     // "count=50"
    std::string body;      // POST body
    std::unordered_map<std::string, std::string> headers;
};

// 从 socket 读取并解析 HTTP 请求
// 超时 5s，最大 body 64KB
HttpRequest parseHttpRequest(int clientSocket);
```

---

## 第四章 数据流追踪详细设计

### 4.1 ProcessContext 完整追踪链路

以下展示一次 `ProcessContext` 请求的完整追踪埋点位置和数据采集：

```
ProcessContext 请求到达
│
├─ TraceContext 创建
│  traceId: "tr_20260217_163000_001"
│  requestType: "ProcessContext"
│  inputSummary: "CLIMATE_ADJUST, afternoon, home_route, 28°C"
│
├─ [Span] uco_validator (perception)
│  input: "UCO JSON (1.2KB)"
│  output: "valid=true, schema_version=3.0"
│  latency: 0.3ms
│
├─ [Span] noise_pruner (perception)
│  input: "validated UCO"
│  output: "noise_score=0.12, passed=true"
│  attrs: {"noise_score": "0.12", "threshold": "0.5"}
│  latency: 0.2ms
│
├─ [Span] attention_gate (perception)
│  input: "pruned UCO"
│  output: "priority=HIGH, action=CLIMATE_ADJUST"
│  attrs: {"priority": "HIGH", "gate_score": "0.85"}
│  latency: 0.1ms
│
├─ [Span] snapshot_manager (perception)
│  input: "gated UCO"
│  output: "snapshot cached, slot=1/4"
│  attrs: {"cache_slot": "1", "total_slots": "4"}
│  latency: 0.1ms
│
├─ [Span] multi_scale_summarizer (working)
│  input: "context snapshot"
│  output: "summary generated (45 tokens)"
│  attrs: {"token_count": "45", "scale": "trip"}
│  latency: 1.2ms
│
├─ [Span] central_executive (working)
│  input: "summary + task context"
│  output: "decision=RETRIEVE_AND_SUGGEST"
│  attrs: {"decision": "RETRIEVE_AND_SUGGEST", "skill_match": "false"}
│  latency: 0.5ms
│
├─ [Span] emu_generator (ltm_lifecycle)
│  input: "filtered UCO"
│  output: "emu_id=emu_20260217_163000_climate_adjust"
│  attrs: {"emu_id": "emu_20260217_...", "initial_strength": "0.80"}
│  state: "→ EMU_CREATED"
│  latency: 1.5ms
│
├─ [Span] fingerprint_matcher (ltm_retrieval)  ─┐
│  input: "fp_driver01_afternoon_homeroute_25C"  │
│  output: "match_found=true, score=0.0000"      │ 并行执行
│  attrs: {"fingerprint": "fp_...", "exact": "t"} │ (CAR 三路)
│  latency: 0.3ms                                │
│                                                │
├─ [Span] keyword_searcher (ltm_retrieval)       │
│  input: "CLIMATE_ADJUST home_route afternoon"   │
│  output: "hits=3, top_bm25=0.0012"             │
│  attrs: {"hit_count": "3", "fts5_score": "..."}│
│  latency: 2.1ms                                │
│                                                │
├─ [Span] vector_searcher (ltm_retrieval)        │
│  input: "64D embedding vector"                  │
│  output: "hits=5, top_distance=0.15"            │
│  attrs: {"hit_count": "5", "faiss_nprobe": "8"}│
│  latency: 8.5ms                                ─┘
│
├─ [Span] fusion_ranker (ltm_retrieval)
│  input: "fp=1, kw=3, vec=5 candidates"
│  output: "merged=5, top_score=0.92"
│  attrs: {"alpha": "0.5", "beta": "0.3", "gamma": "0.2",
│          "candidates_in": "9", "candidates_out": "5"}
│  latency: 0.8ms
│
├─ [Span] context_compressor (ltm_retrieval)
│  input: "5 ranked results"
│  output: "top-3 compressed (180 tokens)"
│  attrs: {"selected": "3", "tokens": "180", "max_tokens": "200"}
│  latency: 0.5ms
│
├─ [Span] evidence_checker (meta_memory)
│  input: "3 evidence sources"
│  output: "consistency=0.90, conflicts=0"
│  attrs: {"source_count": "3", "conflict_count": "0"}
│  latency: 0.3ms
│
├─ [Span] trust_weighter (meta_memory)
│  input: "3 sources with types"
│  output: "weighted_trust=0.78"
│  attrs: {"emu_weight": "0.6", "smk_weight": "0.85", "skill_weight": "0.95"}
│  latency: 0.1ms
│
├─ [Span] confidence_estimator (meta_memory)
│  input: "evidence + trust + strength"
│  output: "raw=0.73, final=0.85, rejected=false"
│  attrs: {"evidence_score": "0.80", "consistency_score": "0.90",
│          "trust_score": "0.78", "strength_score": "0.85",
│          "verification_score": "0.65", "raw_confidence": "0.73",
│          "final_confidence": "0.85", "hallu_filter_pass": "0.92"}
│  latency: 0.2ms
│
├─ [Span] audit_logger (security)
│  input: "action suggestion event"
│  output: "logged to audit/access.log"
│  latency: 0.1ms
│
└─ TraceContext 完成
   totalLatencyMs: 16.8ms
   decisionPath: "NORMAL_RETRIEVAL"
   finalConfidence: 0.85
   actionSuggested: true
```

### 4.2 RetrieveMemory 追踪链路

```
RetrieveMemory 请求到达
│
├─ TraceContext 创建
│  requestType: "RetrieveMemory"
│  inputSummary: "query='上次回家空调设几度', user=driver_01"
│
├─ [Span] fingerprint_matcher (ltm_retrieval)  ─┐
├─ [Span] keyword_searcher (ltm_retrieval)       │ 并行
├─ [Span] vector_searcher (ltm_retrieval)       ─┘
│
├─ [Span] fusion_ranker (ltm_retrieval)
├─ [Span] context_compressor (ltm_retrieval)
├─ [Span] evidence_checker (meta_memory)
├─ [Span] trust_weighter (meta_memory)
├─ [Span] confidence_estimator (meta_memory)
│
└─ TraceContext 完成
```

### 4.3 ProvideFeedback 追踪链路

```
ProvideFeedback 请求到达
│
├─ TraceContext 创建
│  requestType: "ProvideFeedback"
│  inputSummary: "emu=emu_20260217_..., feedback=ACCEPTED"
│
├─ [Span] strength_updater (ltm_lifecycle)
│  attrs: {"old_strength": "0.80", "new_strength": "0.88", "delta": "+0.08"}
│  state: "EMU_CREATED → REINFORCED"
│
├─ [Span] state_machine (ltm_lifecycle)
│  attrs: {"transition": "EMU_CREATED → REINFORCED", "trigger": "POSITIVE_FEEDBACK"}
│
├─ [Span] dbscan_reorganizer (ltm_lifecycle)  // 如果触发聚类
│  attrs: {"emu_count": "5", "clusters_found": "2", "noise_points": "1"}
│
├─ [Span] audit_logger (security)
│
└─ TraceContext 完成
```

---

## 第五章 Dashboard UI 设计

### 5.1 页面布局

```
┌─────────────────────────────────────────────────────────────────────────┐
│  NeuroMem-AI Runtime Dashboard                    [● Live] [Tracing: ON]│
├─────────────────────────────────────────────────────────────────────────┤
│                                                                         │
│  ┌─── 系统总览 ────────────────────────────────────────────────────┐   │
│  │  请求总数: 1,234    活跃请求: 2    平均延迟: 18.5ms    P99: 45ms │   │
│  │  EMU: 156    SMK: 12    Skill: 3    RAM: 67/95MB    CPU: 3.2%   │   │
│  └──────────────────────────────────────────────────────────────────┘   │
│                                                                         │
│  ┌─── 模块数据流拓扑 ──────────────────────────────────────────────┐   │
│  │                                                                  │   │
│  │   ┌──────────┐    ┌──────────┐    ┌──────────┐                  │   │
│  │   │ UCO      │───→│ Noise    │───→│ Attention│                  │   │
│  │   │ Validator│    │ Pruner   │    │ Gate     │                  │   │
│  │   │ 0.3ms    │    │ 0.2ms    │    │ 0.1ms    │                  │   │
│  │   └──────────┘    └──────────┘    └────┬─────┘                  │   │
│  │        感知层 (蓝色)                    │                         │   │
│  │   ─────────────────────────────────────┼─────────────────────   │   │
│  │        工作层 (绿色)                    │                         │   │
│  │                                   ┌────┴─────┐                  │   │
│  │                                   │ Central  │                  │   │
│  │                                   │ Executive│                  │   │
│  │                                   │ 0.5ms    │                  │   │
│  │                                   └────┬─────┘                  │   │
│  │   ─────────────────────────────────────┼─────────────────────   │   │
│  │        长时记忆层 (紫色/橙色)            │                         │   │
│  │                              ┌─────────┼─────────┐              │   │
│  │                         ┌────┴───┐ ┌───┴────┐ ┌──┴─────┐       │   │
│  │                         │ FP     │ │ KW     │ │ Vec    │       │   │
│  │                         │ Match  │ │ Search │ │ Search │       │   │
│  │                         │ 0.3ms  │ │ 2.1ms  │ │ 8.5ms  │       │   │
│  │                         └────┬───┘ └───┬────┘ └──┬─────┘       │   │
│  │                              └─────────┼─────────┘              │   │
│  │                                   ┌────┴─────┐                  │   │
│  │                                   │ Fusion   │                  │   │
│  │                                   │ Ranker   │                  │   │
│  │                                   │ 0.8ms    │                  │   │
│  │                                   └────┬─────┘                  │   │
│  │   ─────────────────────────────────────┼─────────────────────   │   │
│  │        元记忆层 (红色)                  │                         │   │
│  │                                   ┌────┴─────┐                  │   │
│  │                                   │Confidence│                  │   │
│  │                                   │Estimator │                  │   │
│  │                                   │ 0.2ms    │                  │   │
│  │                                   └──────────┘                  │   │
│  │                                                                  │   │
│  │  [数据流动画: ●●●●●→ 实时流经路径高亮]                            │   │
│  └──────────────────────────────────────────────────────────────────┘   │
│                                                                         │
│  ┌─── 最近请求列表 ────────────────────────────────────────────────┐   │
│  │  #  TraceID          Type             Latency  Confidence Path  │   │
│  │  1  tr_..._001       ProcessContext   16.8ms   0.85      NORMAL │   │
│  │  2  tr_..._002       RetrieveMemory   12.3ms   0.72      NORMAL │   │
│  │  3  tr_..._003       ProvideFeedback   3.1ms   -         -      │   │
│  │  4  tr_..._004       ProcessContext   42.5ms   0.45      SKILL  │   │
│  │  [点击任一行展开详情]                                             │   │
│  └──────────────────────────────────────────────────────────────────┘   │
│                                                                         │
│  ┌─── 请求详情（展开后）───────────────────────────────────────────┐   │
│  │                                                                  │   │
│  │  Trace: tr_20260217_163000_001                                   │   │
│  │  Type: ProcessContext | Total: 16.8ms | Confidence: 0.85         │   │
│  │  Decision Path: NORMAL_RETRIEVAL                                 │   │
│  │                                                                  │   │
│  │  ┌─ Waterfall 瀑布图 ──────────────────────────────────────┐    │   │
│  │  │                                                          │    │   │
│  │  │  uco_validator    ██ 0.3ms                               │    │   │
│  │  │  noise_pruner     █ 0.2ms                                │    │   │
│  │  │  attention_gate   █ 0.1ms                                │    │   │
│  │  │  snapshot_mgr     █ 0.1ms                                │    │   │
│  │  │  summarizer       ███ 1.2ms                              │    │   │
│  │  │  central_exec     ██ 0.5ms                               │    │   │
│  │  │  emu_generator    ████ 1.5ms                             │    │   │
│  │  │  fp_matcher       ██ 0.3ms        ─┐                    │    │   │
│  │  │  kw_searcher      █████ 2.1ms      │ 并行               │    │   │
│  │  │  vec_searcher     ████████████████ 8.5ms ─┘              │    │   │
│  │  │  fusion_ranker    ███ 0.8ms                              │    │   │
│  │  │  ctx_compressor   ██ 0.5ms                               │    │   │
│  │  │  evidence_chk     ██ 0.3ms                               │    │   │
│  │  │  trust_weighter   █ 0.1ms                                │    │   │
│  │  │  confidence_est   █ 0.2ms                                │    │   │
│  │  │  audit_logger     █ 0.1ms                                │    │   │
│  │  │                                                          │    │   │
│  │  │  Total: ████████████████████████████████ 16.8ms          │    │   │
│  │  └──────────────────────────────────────────────────────────┘    │   │
│  │                                                                  │   │
│  │  ┌─ Span 详情（点击任一 Span）──────────────────────────────┐   │   │
│  │  │  Module: confidence_estimator                             │   │   │
│  │  │  Layer: meta_memory                                       │   │   │
│  │  │  Latency: 0.2ms                                           │   │   │
│  │  │                                                           │   │   │
│  │  │  Input: evidence + trust + strength                       │   │   │
│  │  │  Output: raw=0.73, final=0.85, rejected=false             │   │   │
│  │  │                                                           │   │   │
│  │  │  Attributes:                                              │   │   │
│  │  │    evidence_score: 0.80                                   │   │   │
│  │  │    consistency_score: 0.90                                │   │   │
│  │  │    trust_score: 0.78                                      │   │   │
│  │  │    strength_score: 0.85                                   │   │   │
│  │  │    verification_score: 0.65                               │   │   │
│  │  │    raw_confidence: 0.73                                   │   │   │
│  │  │    final_confidence: 0.85                                 │   │   │
│  │  │    hallu_filter_pass: 0.92                                │   │   │
│  │  └──────────────────────────────────────────────────────────┘   │   │
│  └──────────────────────────────────────────────────────────────────┘   │
│                                                                         │
│  ┌─── 性能监控 ────────────────────────────────────────────────────┐   │
│  │                                                                  │   │
│  │  延迟趋势图 (最近 100 次请求)                                     │   │
│  │  ┌──────────────────────────────────────────────────────────┐    │   │
│  │  │ 50ms ┤                                                    │    │   │
│  │  │      │          ╱╲                                        │    │   │
│  │  │ 30ms ┤    ╱╲  ╱  ╲                                       │    │   │
│  │  │      │  ╱  ╲╱    ╲  ╱╲                                   │    │   │
│  │  │ 10ms ┤╱            ╲╱  ╲────                              │    │   │
│  │  │      └──────────────────────────────────────────────────  │    │   │
│  │  │       -100        -50          -25           now          │    │   │
│  │  └──────────────────────────────────────────────────────────┘    │   │
│  │                                                                  │   │
│  │  模块耗时占比 (饼图)                                              │   │
│  │  ┌──────────────────────────────────────────────────────────┐    │   │
│  │  │  vec_searcher: 50.6%  ████████████████████               │    │   │
│  │  │  kw_searcher:  12.5%  █████                              │    │   │
│  │  │  emu_generator: 8.9%  ████                               │    │   │
│  │  │  summarizer:    7.1%  ███                                │    │   │
│  │  │  fusion_ranker:  4.8%  ██                                │    │   │
│  │  │  others:        16.1%  ██████                            │    │   │
│  │  └──────────────────────────────────────────────────────────┘    │   │
│  └──────────────────────────────────────────────────────────────────┘   │
│                                                                         │
│  ┌─── 记忆状态 ────────────────────────────────────────────────────┐   │
│  │                                                                  │   │
│  │  EMU 状态分布                    SMK 场景分布                     │   │
│  │  ┌────────────────────┐         ┌────────────────────┐          │   │
│  │  │ EMU_CREATED:   45  │         │ COMMUTE:        4  │          │   │
│  │  │ CONSOLIDATING: 12  │         │ FAMILY_OUTING:  2  │          │   │
│  │  │ SMK_FORMED:    38  │         │ CHILD_PICKUP:   1  │          │   │
│  │  │ ACTIVE:        28  │         │ NIGHT_DRIVE:    2  │          │   │
│  │  │ REINFORCED:    15  │         │ WEATHER_ADAPT:  3  │          │   │
│  │  │ SKILL_PROMOTED: 3  │         └────────────────────┘          │   │
│  │  │ DECAYING:      10  │                                         │   │
│  │  │ FORGOTTEN:      5  │         Skill 原型列表                   │   │
│  │  └────────────────────┘         ┌────────────────────┐          │   │
│  │                                 │ climate_home  0.95 │          │   │
│  │  强度分布直方图                   │ media_commute 0.88 │          │   │
│  │  ┌────────────────────┐         │ nav_school    0.82 │          │   │
│  │  │ 0.0-0.2: ██ 5     │         └────────────────────┘          │   │
│  │  │ 0.2-0.4: ████ 10  │                                         │   │
│  │  │ 0.4-0.6: ████████ 28│                                       │   │
│  │  │ 0.6-0.8: ██████████████ 65│                                 │   │
│  │  │ 0.8-1.0: ██████████ 48│                                     │   │
│  │  └────────────────────┘                                         │   │
│  └──────────────────────────────────────────────────────────────────┘   │
│                                                                         │
└─────────────────────────────────────────────────────────────────────────┘
```

### 5.2 数据流动画设计

Dashboard 的核心亮点是**实时数据流动画**，让使用者直观看到数据如何流经各个模块：

#### 5.2.1 动画机制

```
1. 当新的 Trace 完成时，通过 SSE 推送到前端
2. 前端根据 Trace 的 Span 序列，在拓扑图上绘制动画：
   - 数据包（圆点）沿着模块间的连线移动
   - 圆点颜色 = 当前所在层的颜色
   - 圆点大小 = 数据量（UCO 大 → 压缩后小）
   - 移动速度 = 与实际耗时成正比
   - 到达模块时，模块节点闪烁高亮
   - 并行路径（CAR 三路）同时发出三个圆点
3. 动画完成后，模块节点上的延迟数字更新为最新值
4. 如果请求被拒绝（confidence 不足），最终节点显示红色 ✗
5. 如果请求成功，最终节点显示绿色 ✓
```

#### 5.2.2 SSE 事件格式

```json
// 新 Trace 完成事件
{
  "event": "trace_completed",
  "data": {
    "traceId": "tr_20260217_163000_001",
    "requestType": "ProcessContext",
    "totalLatencyMs": 16.8,
    "finalConfidence": 0.85,
    "decisionPath": "NORMAL_RETRIEVAL",
    "actionSuggested": true,
    "spanSequence": [
      {"module": "uco_validator", "layer": "perception", "latencyMs": 0.3, "startOffsetMs": 0.0},
      {"module": "noise_pruner", "layer": "perception", "latencyMs": 0.2, "startOffsetMs": 0.3},
      {"module": "attention_gate", "layer": "perception", "latencyMs": 0.1, "startOffsetMs": 0.5},
      {"module": "snapshot_manager", "layer": "perception", "latencyMs": 0.1, "startOffsetMs": 0.6},
      {"module": "multi_scale_summarizer", "layer": "working", "latencyMs": 1.2, "startOffsetMs": 0.7},
      {"module": "central_executive", "layer": "working", "latencyMs": 0.5, "startOffsetMs": 1.9},
      {"module": "emu_generator", "layer": "ltm_lifecycle", "latencyMs": 1.5, "startOffsetMs": 2.4},
      {"module": "fingerprint_matcher", "layer": "ltm_retrieval", "latencyMs": 0.3, "startOffsetMs": 3.9, "parallel": true},
      {"module": "keyword_searcher", "layer": "ltm_retrieval", "latencyMs": 2.1, "startOffsetMs": 3.9, "parallel": true},
      {"module": "vector_searcher", "layer": "ltm_retrieval", "latencyMs": 8.5, "startOffsetMs": 3.9, "parallel": true},
      {"module": "fusion_ranker", "layer": "ltm_retrieval", "latencyMs": 0.8, "startOffsetMs": 12.4},
      {"module": "context_compressor", "layer": "ltm_retrieval", "latencyMs": 0.5, "startOffsetMs": 13.2},
      {"module": "evidence_checker", "layer": "meta_memory", "latencyMs": 0.3, "startOffsetMs": 13.7},
      {"module": "trust_weighter", "layer": "meta_memory", "latencyMs": 0.1, "startOffsetMs": 14.0},
      {"module": "confidence_estimator", "layer": "meta_memory", "latencyMs": 0.2, "startOffsetMs": 14.1},
      {"module": "audit_logger", "layer": "security", "latencyMs": 0.1, "startOffsetMs": 14.3}
    ]
  }
}

// 系统状态更新事件（每 2 秒推送一次）
{
  "event": "status_update",
  "data": {
    "ramUsageMb": 67.3,
    "cpuPercent": 3.2,
    "emuCount": 156,
    "smkCount": 12,
    "skillCount": 3,
    "activeRequests": 0,
    "avgLatencyMs": 18.5,
    "p99LatencyMs": 45.2
  }
}
```

---

## 第六章 API 响应格式详细设计

### 6.1 GET /api/v1/overview

```json
{
  "system": {
    "version": "1.0.0",
    "uptime": "2h 15m 30s",
    "healthy": true
  },
  "requests": {
    "totalCount": 1234,
    "activeCount": 2,
    "avgLatencyMs": 18.5,
    "p50LatencyMs": 15.2,
    "p99LatencyMs": 45.0,
    "errorRate": 0.002
  },
  "memory": {
    "emuCount": 156,
    "smkCount": 12,
    "skillCount": 3,
    "ramUsageMb": 67.3,
    "ramLimitMb": 95.0,
    "ramUsagePercent": 70.8
  },
  "tracing": {
    "enabled": true,
    "historySize": 200,
    "currentHistoryCount": 156
  },
  "decisionPaths": {
    "NORMAL_RETRIEVAL": 890,
    "SKILL_FAST_PATH": 234,
    "PREDICTION_ERROR": 78,
    "NO_MATCH": 32
  }
}
```

### 6.2 GET /api/v1/topology

```json
{
  "nodes": [
    {"id": "uco_validator", "label": "UCO Validator", "layer": "perception", "color": "#3B82F6",
     "avgLatencyMs": 0.3, "callCount": 1234, "errorCount": 0},
    {"id": "noise_pruner", "label": "Noise Pruner", "layer": "perception", "color": "#3B82F6",
     "avgLatencyMs": 0.2, "callCount": 1234, "errorCount": 2},
    {"id": "attention_gate", "label": "Attention Gate", "layer": "perception", "color": "#3B82F6",
     "avgLatencyMs": 0.1, "callCount": 1230, "errorCount": 0},
    {"id": "snapshot_manager", "label": "Snapshot Manager", "layer": "perception", "color": "#3B82F6",
     "avgLatencyMs": 0.1, "callCount": 1230, "errorCount": 0},
    {"id": "multi_scale_summarizer", "label": "Summarizer", "layer": "working", "color": "#10B981",
     "avgLatencyMs": 1.2, "callCount": 1230, "errorCount": 0},
    {"id": "central_executive", "label": "Central Executive", "layer": "working", "color": "#10B981",
     "avgLatencyMs": 0.5, "callCount": 1230, "errorCount": 0},
    {"id": "emu_generator", "label": "EMU Generator", "layer": "ltm_lifecycle", "color": "#F59E0B",
     "avgLatencyMs": 1.5, "callCount": 1100, "errorCount": 0},
    {"id": "fingerprint_matcher", "label": "FP Matcher", "layer": "ltm_retrieval", "color": "#8B5CF6",
     "avgLatencyMs": 0.3, "callCount": 980, "errorCount": 0},
    {"id": "keyword_searcher", "label": "KW Searcher", "layer": "ltm_retrieval", "color": "#8B5CF6",
     "avgLatencyMs": 2.1, "callCount": 980, "errorCount": 0},
    {"id": "vector_searcher", "label": "Vec Searcher", "layer": "ltm_retrieval", "color": "#8B5CF6",
     "avgLatencyMs": 8.5, "callCount": 980, "errorCount": 0},
    {"id": "fusion_ranker", "label": "Fusion Ranker", "layer": "ltm_retrieval", "color": "#8B5CF6",
     "avgLatencyMs": 0.8, "callCount": 980, "errorCount": 0},
    {"id": "context_compressor", "label": "Ctx Compressor", "layer": "ltm_retrieval", "color": "#8B5CF6",
     "avgLatencyMs": 0.5, "callCount": 980, "errorCount": 0},
    {"id": "evidence_checker", "label": "Evidence Checker", "layer": "meta_memory", "color": "#EF4444",
     "avgLatencyMs": 0.3, "callCount": 980, "errorCount": 0},
    {"id": "trust_weighter", "label": "Trust Weighter", "layer": "meta_memory", "color": "#EF4444",
     "avgLatencyMs": 0.1, "callCount": 980, "errorCount": 0},
    {"id": "confidence_estimator", "label": "Confidence Est.", "layer": "meta_memory", "color": "#EF4444",
     "avgLatencyMs": 0.2, "callCount": 980, "errorCount": 0}
  ],
  "edges": [
    {"from": "uco_validator", "to": "noise_pruner", "type": "sequential"},
    {"from": "noise_pruner", "to": "attention_gate", "type": "sequential"},
    {"from": "attention_gate", "to": "snapshot_manager", "type": "sequential"},
    {"from": "snapshot_manager", "to": "multi_scale_summarizer", "type": "sequential"},
    {"from": "multi_scale_summarizer", "to": "central_executive", "type": "sequential"},
    {"from": "central_executive", "to": "emu_generator", "type": "sequential"},
    {"from": "central_executive", "to": "fingerprint_matcher", "type": "parallel"},
    {"from": "central_executive", "to": "keyword_searcher", "type": "parallel"},
    {"from": "central_executive", "to": "vector_searcher", "type": "parallel"},
    {"from": "fingerprint_matcher", "to": "fusion_ranker", "type": "merge"},
    {"from": "keyword_searcher", "to": "fusion_ranker", "type": "merge"},
    {"from": "vector_searcher", "to": "fusion_ranker", "type": "merge"},
    {"from": "fusion_ranker", "to": "context_compressor", "type": "sequential"},
    {"from": "context_compressor", "to": "evidence_checker", "type": "sequential"},
    {"from": "evidence_checker", "to": "trust_weighter", "type": "sequential"},
    {"from": "trust_weighter", "to": "confidence_estimator", "type": "sequential"}
  ],
  "layers": [
    {"name": "perception", "label": "感知层", "color": "#3B82F6", "order": 0},
    {"name": "working", "label": "工作层", "color": "#10B981", "order": 1},
    {"name": "ltm_lifecycle", "label": "生命周期引擎", "color": "#F59E0B", "order": 2},
    {"name": "ltm_retrieval", "label": "CAR检索引擎", "color": "#8B5CF6", "order": 3},
    {"name": "meta_memory", "label": "元记忆引擎", "color": "#EF4444", "order": 4},
    {"name": "security", "label": "安全总线", "color": "#1E40AF", "order": 5}
  ]
}
```

### 6.3 GET /api/v1/traces

```json
{
  "traces": [
    {
      "traceId": "tr_20260217_163000_001",
      "requestType": "ProcessContext",
      "startTime": "2026-02-17T16:30:00.123",
      "totalLatencyMs": 16.8,
      "finalConfidence": 0.85,
      "decisionPath": "NORMAL_RETRIEVAL",
      "actionSuggested": true,
      "actionRejected": false,
      "inputSummary": "CLIMATE_ADJUST, afternoon, home_route",
      "spanCount": 16,
      "hasError": false
    }
  ],
  "totalCount": 156,
  "pageSize": 50
}
```

### 6.4 GET /api/v1/traces/:id

```json
{
  "traceId": "tr_20260217_163000_001",
  "requestType": "ProcessContext",
  "startTime": "2026-02-17T16:30:00.123",
  "endTime": "2026-02-17T16:30:00.140",
  "totalLatencyMs": 16.8,
  "inputSummary": "CLIMATE_ADJUST, afternoon, home_route, 28°C",
  "outputSummary": "action=CLIMATE_ADJUST(22°C), confidence=0.85",
  "decisionPath": "NORMAL_RETRIEVAL",
  "finalConfidence": 0.85,
  "actionSuggested": true,
  "actionRejected": false,
  "spans": [
    {
      "spanId": "sp_001",
      "moduleName": "uco_validator",
      "layerName": "perception",
      "startOffsetMs": 0.0,
      "latencyMs": 0.3,
      "inputSummary": "UCO JSON (1.2KB)",
      "outputSummary": "valid=true, schema_version=3.0",
      "attributes": {},
      "stateTransition": "",
      "hasError": false,
      "children": []
    },
    {
      "spanId": "sp_008",
      "moduleName": "car_retrieval",
      "layerName": "ltm_retrieval",
      "startOffsetMs": 3.9,
      "latencyMs": 8.5,
      "inputSummary": "fingerprint + query + embedding",
      "outputSummary": "3 parallel searches completed",
      "attributes": {},
      "children": [
        {
          "spanId": "sp_008a",
          "moduleName": "fingerprint_matcher",
          "layerName": "ltm_retrieval",
          "startOffsetMs": 3.9,
          "latencyMs": 0.3,
          "inputSummary": "fp_driver01_afternoon_homeroute_25C",
          "outputSummary": "match_found=true, score=0.0000",
          "attributes": {"fingerprint": "fp_...", "exact_match": "true"}
        },
        {
          "spanId": "sp_008b",
          "moduleName": "keyword_searcher",
          "layerName": "ltm_retrieval",
          "startOffsetMs": 3.9,
          "latencyMs": 2.1,
          "inputSummary": "CLIMATE_ADJUST home_route afternoon",
          "outputSummary": "hits=3, top_bm25=0.0012",
          "attributes": {"hit_count": "3"}
        },
        {
          "spanId": "sp_008c",
          "moduleName": "vector_searcher",
          "layerName": "ltm_retrieval",
          "startOffsetMs": 3.9,
          "latencyMs": 8.5,
          "inputSummary": "64D embedding vector",
          "outputSummary": "hits=5, top_distance=0.15",
          "attributes": {"hit_count": "5", "nprobe": "8"}
        }
      ]
    },
    {
      "spanId": "sp_015",
      "moduleName": "confidence_estimator",
      "layerName": "meta_memory",
      "startOffsetMs": 14.1,
      "latencyMs": 0.2,
      "inputSummary": "evidence + trust + strength",
      "outputSummary": "raw=0.73, final=0.85, rejected=false",
      "attributes": {
        "evidence_score": "0.80",
        "consistency_score": "0.90",
        "trust_score": "0.78",
        "strength_score": "0.85",
        "verification_score": "0.65",
        "raw_confidence": "0.73",
        "final_confidence": "0.85",
        "hallu_filter_pass_rate": "0.92"
      }
    }
  ]
}
```

### 6.5 GET /api/v1/memory

```json
{
  "emu": {
    "totalCount": 156,
    "stateDistribution": {
      "EMU_CREATED": 45,
      "CONSOLIDATING": 12,
      "SMK_FORMED": 38,
      "ACTIVE": 28,
      "REINFORCED": 15,
      "SKILL_PROMOTED": 3,
      "DECAYING": 10,
      "FORGOTTEN": 5
    },
    "strengthDistribution": {
      "0.0-0.2": 5,
      "0.2-0.4": 10,
      "0.4-0.6": 28,
      "0.6-0.8": 65,
      "0.8-1.0": 48
    },
    "actionTypeDistribution": {
      "CLIMATE_ADJUST": 45,
      "MEDIA_CONTROL": 32,
      "NAVIGATION": 28,
      "SEAT_ADJUST": 15,
      "CHILD_CARE": 12,
      "OTHERS": 24
    }
  },
  "smk": {
    "totalCount": 12,
    "scenes": [
      {"sceneType": "COMMUTE", "count": 4, "avgStrength": 0.82, "avgSuccessRate": 0.91},
      {"sceneType": "FAMILY_OUTING", "count": 2, "avgStrength": 0.75, "avgSuccessRate": 0.85},
      {"sceneType": "CHILD_PICKUP", "count": 1, "avgStrength": 0.70, "avgSuccessRate": 0.88},
      {"sceneType": "NIGHT_DRIVE", "count": 2, "avgStrength": 0.68, "avgSuccessRate": 0.80},
      {"sceneType": "WEATHER_ADAPT", "count": 3, "avgStrength": 0.72, "avgSuccessRate": 0.83}
    ]
  },
  "skill": {
    "totalCount": 3,
    "skills": [
      {"skillId": "climate_home", "strength": 0.95, "triggerCount": 120, "successRate": 0.94},
      {"skillId": "media_commute", "strength": 0.88, "triggerCount": 85, "successRate": 0.91},
      {"skillId": "nav_school", "strength": 0.82, "triggerCount": 45, "successRate": 0.87}
    ]
  },
  "cache": {
    "emuCacheSize": 128,
    "emuCacheCapacity": 500,
    "emuCacheHitRate": 0.85
  }
}
```

---

## 第七章 集成方案

### 7.1 编译集成

#### 7.1.1 CMake 配置

```cmake
# 在 CMakeLists.txt 中添加
option(NEUROMEM_ENABLE_INTROSPECTION "Enable runtime introspection dashboard" OFF)

if(NEUROMEM_ENABLE_INTROSPECTION)
    add_compile_definitions(NEUROMEM_ENABLE_INTROSPECTION=1)

    # Introspection library
    file(GLOB_RECURSE INTROSPECTION_SRCS src/introspection/*.cpp)
    add_library(neuromem_introspection STATIC ${INTROSPECTION_SRCS})
    target_include_directories(neuromem_introspection PUBLIC ${CMAKE_SOURCE_DIR}/src)
    target_link_libraries(neuromem_introspection PUBLIC neuromem_common)

    # Link to main executable
    target_link_libraries(neuromem_server PRIVATE neuromem_introspection)

    message(STATUS "  Introspection Dashboard: ENABLED (port 9090)")
else()
    message(STATUS "  Introspection Dashboard: DISABLED")
endif()
```

#### 7.1.2 Config 扩展

```cpp
// 在 Config 结构体中添加
struct IntrospectionConfig {
    bool enabled = false;
    int32_t httpPort = 9090;
    std::string bindAddress = "127.0.0.1";
    int32_t maxTraceHistory = 200;
    int32_t sseIntervalMs = 2000;    // 状态推送间隔
    bool traceProcessContext = true;
    bool traceRetrieveMemory = true;
    bool traceProvideFeedback = true;
};
```

### 7.2 服务启动集成

在 `src/main.cpp` 中添加内省模块的初始化：

```cpp
// main.cpp 中的集成点
#ifdef NEUROMEM_ENABLE_INTROSPECTION
#include "introspection/runtime_introspector.h"
#include "introspection/introspection_http_server.h"
#endif

int main(int argc, char* argv[]) {
    // ... 现有初始化代码 ...

    #ifdef NEUROMEM_ENABLE_INTROSPECTION
    if (config.introspection.enabled) {
        auto introspector = std::make_shared<RuntimeIntrospector>(service);
        IntrospectionHttpServer dashboardServer(
            config.introspection.httpPort, introspector);

        auto dashErr = dashboardServer.startAsync();
        if (dashErr == ErrorCode::OK) {
            NM_LOG_INFO("Introspection Dashboard available at http://127.0.0.1:%d",
                        config.introspection.httpPort);
        }
    }
    #endif

    // ... 现有主循环 ...
}
```

### 7.3 ProcessContext 埋点集成

在 `NeuroMemService::processContext()` 中添加追踪埋点：

```cpp
ProcessContextResult NeuroMemService::processContext(const std::string& ucoJson) {
    ProcessContextResult result;

    // === 创建追踪上下文 ===
    NM_TRACE_BEGIN("ProcessContext", summarizeUcoInput(ucoJson));

    // === 感知层 ===
    {
        NM_SPAN(ModuleName::UCO_VALIDATOR, LayerName::PERCEPTION,
                "UCO JSON (" + std::to_string(ucoJson.size()) + " bytes)");
        auto validationResult = impl_->ucoValidator->validate(ucoJson);
        NM_SPAN_OUTPUT("valid=" + std::to_string(validationResult.valid));
        if (!validationResult.valid) {
            NM_SPAN_ERROR(validationResult.errorMessage);
            // ... error handling ...
        }
    }

    {
        NM_SPAN(ModuleName::NOISE_PRUNER, LayerName::PERCEPTION, "validated UCO");
        auto pruneResult = impl_->noisePruner->prune(uco);
        NM_SPAN_OUTPUT("noise_score=" + std::to_string(pruneResult.noiseScore));
        NM_SPAN_ATTR("noise_score", std::to_string(pruneResult.noiseScore));
    }

    // ... 后续模块类似 ...

    // === CAR 三路并行检索 ===
    {
        NM_SPAN(ModuleName::FINGERPRINT_MATCHER, LayerName::LTM_RETRIEVAL,
                "fingerprint=" + fingerprint);
        // ... 并行执行 ...
    }

    // === 元记忆引擎 ===
    {
        NM_SPAN(ModuleName::CONFIDENCE_ESTIMATOR, LayerName::META_MEMORY,
                "evidence + trust + strength");
        auto confResult = impl_->confidenceEstimator->estimate(...);
        NM_SPAN_OUTPUT("raw=" + std::to_string(confResult.rawConfidence) +
                       ", final=" + std::to_string(confResult.finalConfidence));
        NM_SPAN_ATTR("evidence_score", std::to_string(confResult.evidenceScore));
        NM_SPAN_ATTR("raw_confidence", std::to_string(confResult.rawConfidence));
        NM_SPAN_ATTR("final_confidence", std::to_string(confResult.finalConfidence));
    }

    // === 结束追踪 ===
    NM_TRACE_END("action=" + result.suggestedAction.actionType +
                 ", confidence=" + std::to_string(result.suggestedAction.confidence));

    return result;
}
```

---

## 第八章 文件结构

```
src/introspection/
├── trace_context.h              # TraceContext / TraceSpan 数据结构
├── trace_collector.h            # TraceCollector 接口
├── trace_collector.cpp          # TraceCollector 实现
├── span_recorder.h              # SpanRecorder RAII 工具
├── span_recorder.cpp            # SpanRecorder 实现
├── runtime_introspector.h       # RuntimeIntrospector 接口
├── runtime_introspector.cpp     # RuntimeIntrospector 实现
├── introspection_http_server.h  # HTTP 服务接口
├── introspection_http_server.cpp# HTTP 服务实现
├── http_parser.h                # 极简 HTTP 解析器
├── http_parser.cpp              # HTTP 解析器实现
├── embedded_resources.h         # 嵌入式前端资源声明
├── embedded_resources.cpp       # 嵌入式 HTML/CSS/JS（编译期嵌入）
└── introspection_macros.h       # NM_TRACE_* / NM_SPAN_* 宏定义
```

---

## 第九章 安全与隐私

### 9.1 数据脱敏

| 数据类型 | 脱敏策略 | 示例 |
|---------|---------|------|
| 用户 ID | 仅显示前4位 + 掩码 | `driv****` |
| 位置信息 | 仅显示 geo_cluster | `home_route`（不显示经纬度） |
| 温度值 | 保留（非敏感） | `28°C` |
| 动作值 | 保留（非敏感） | `22°C` |
| 指纹哈希 | 截断显示 | `fp_driv****_afternoon_...` |
| UCO 原始 JSON | 不存储 | 仅存储摘要 |

### 9.2 访问控制

- HTTP 服务仅绑定 `127.0.0.1`，外部网络无法访问
- 生产环境通过编译开关 `NEUROMEM_ENABLE_INTROSPECTION=OFF` 完全移除
- 无认证机制（因为仅限本地访问）
- 不记录到审计日志（避免日志膨胀）

### 9.3 资源保护

- 环形缓冲区固定 200 条 Trace，不会无限增长
- SSE 订阅者最多 5 个，超过拒绝连接
- HTTP 请求超时 5 秒，防止慢连接占用线程
- 单个 Trace 的 Span 数量上限 50 个

---

## 第十章 性能预算

| 组件 | CPU 开销 | 内存开销 | 说明 |
|------|---------|---------|------|
| TraceContext 创建 | <0.01ms | ~2KB/trace | UUID 生成 + 结构体分配 |
| SpanRecorder | <0.05ms | ~200B/span | 时间戳采集 + 字符串拷贝 |
| 环形缓冲区 | - | ~400KB | 200 traces × ~2KB |
| RuntimeIntrospector | <0.1ms/query | ~50KB | JSON 序列化缓存 |
| HTTP Server | <0.5% CPU | ~200KB | 线程栈 + socket 缓冲 |
| 嵌入式前端 | - | ~100KB | gzip 后 ~30KB |
| **总计** | **<0.5ms/请求** | **<1.5MB** | **远低于 2MB 预算** |

---

## 第十一章 实施计划

| 阶段 | 任务 | 预计工时 | 优先级 |
|------|------|---------|-------|
| P1 | TraceContext + TraceSpan 数据结构 | 0.5天 | 高 |
| P1 | TraceCollector + SpanRecorder 实现 | 1天 | 高 |
| P1 | 埋点宏 + 编译开关 | 0.5天 | 高 |
| P2 | RuntimeIntrospector 实现 | 1天 | 高 |
| P2 | 极简 HTTP Server 实现 | 1.5天 | 高 |
| P2 | REST API 路由实现 | 1天 | 高 |
| P3 | 嵌入式 Dashboard HTML/CSS/JS | 2天 | 中 |
| P3 | 数据流动画实现 | 1天 | 中 |
| P3 | SSE 实时推送实现 | 0.5天 | 中 |
| P4 | ProcessContext 埋点集成 | 1天 | 高 |
| P4 | RetrieveMemory 埋点集成 | 0.5天 | 中 |
| P4 | ProvideFeedback 埋点集成 | 0.5天 | 低 |
| P5 | 集成测试 + 性能验证 | 1天 | 高 |
| **总计** | | **12天** | |

---

## 附录 A：Dashboard 交互流程

```
用户打开浏览器 → http://127.0.0.1:9090
│
├─ 加载 Dashboard HTML/CSS/JS
│
├─ 建立 SSE 连接 → /api/v1/events
│
├─ 初始化请求（并行）：
│  ├─ GET /api/v1/overview    → 填充系统总览
│  ├─ GET /api/v1/topology    → 绘制模块拓扑图
│  ├─ GET /api/v1/traces      → 填充请求列表
│  ├─ GET /api/v1/metrics     → 填充性能图表
│  └─ GET /api/v1/memory      → 填充记忆状态
│
├─ 实时更新循环：
│  ├─ SSE: trace_completed    → 更新请求列表 + 播放数据流动画
│  ├─ SSE: status_update      → 更新系统总览 + 性能图表
│  └─ 用户点击请求行          → GET /api/v1/traces/:id → 展开详情
│
└─ 用户操作：
   ├─ 切换 Tracing 开关      → POST /api/v1/config/tracing
   ├─ 点击 Span 查看详情      → 展开 Span 属性面板
   └─ 点击数据流动画重播      → 重播最近一次 Trace 的动画
```

## 附录 B：与现有 Metrics 系统的关系

| 维度 | 现有 Metrics | 新增 Introspection |
|------|-------------|-------------------|
| **粒度** | 全局聚合（Counter/Gauge/Histogram） | 请求级追踪（每次请求的完整链路） |
| **数据** | 数值型指标 | 结构化 Trace（含输入/输出/属性） |
| **用途** | 性能监控、告警 | 调试、数据流可视化、决策分析 |
| **存储** | 内存中累积 | 环形缓冲区（最近 200 条） |
| **关系** | Introspection 复用 Metrics 的聚合数据 | Metrics 不依赖 Introspection |

两者互补：Metrics 回答"系统整体表现如何"，Introspection 回答"这一次请求发生了什么"。

---

*文档结束*
