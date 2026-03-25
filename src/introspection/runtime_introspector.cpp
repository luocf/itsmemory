#include "introspection/runtime_introspector.h"

#include <algorithm>
#include <chrono>

#include "common/metrics.h"
#include "introspection/json_serializer.h"
#include "introspection/trace_collector.h"
#include "service/neuromem_service.h"

namespace neuromem {

RuntimeIntrospector::RuntimeIntrospector(std::shared_ptr<NeuroMemService> service)
    : service_(std::move(service)) {}

RuntimeIntrospector::~RuntimeIntrospector() = default;

// ============================================================
// System Overview
// ============================================================

std::string RuntimeIntrospector::getSystemOverviewJson() const {
    auto stats = TraceCollector::instance().getStatsSummary();
    auto& metrics = Metrics::instance();

    // Get system status from service
    SystemStatus systemStatus;
    if (service_) {
        systemStatus = service_->getSystemStatus();
    }

    JsonBuilder json;
    json.beginObject();

    // System info
    json.key("system").beginObject();
    json.stringField("version", "1.0.0");
    json.boolField("healthy", systemStatus.healthy);
    json.endObject();

    // Request stats
    json.key("requests").beginObject();
    json.intField("totalCount", stats.totalTraceCount);
    json.intField("activeCount", stats.activeTraceCount);
    json.floatField("avgLatencyMs", stats.avgLatencyMs);
    json.floatField("p99LatencyMs", stats.p99LatencyMs);
    json.endObject();

    // Memory counts
    json.key("memory").beginObject();
    json.intField("emuCount", systemStatus.totalEmuCount);
    json.intField("smkCount", systemStatus.totalSmkCount);
    json.intField("skillCount", systemStatus.totalSkillCount);
    float ramUsageMb = static_cast<float>(systemStatus.ramUsageBytes) / (1024.0f * 1024.0f);
    float ramLimitMb = static_cast<float>(systemStatus.ramLimitBytes) / (1024.0f * 1024.0f);
    json.floatField("ramUsageMb", ramUsageMb);
    json.floatField("ramLimitMb", ramLimitMb);
    if (ramLimitMb > 0.0f) {
        json.floatField("ramUsagePercent", (ramUsageMb / ramLimitMb) * 100.0f);
    }
    json.endObject();

    // Tracing status
    json.key("tracing").beginObject();
    json.boolField("enabled", TraceCollector::instance().isEnabled());
    json.intField("historySize", TraceCollector::kMaxTraceHistory);
    json.intField("currentHistoryCount",
                  static_cast<int64_t>(TraceCollector::instance().getRecentTraces(
                      TraceCollector::kMaxTraceHistory).size()));
    json.endObject();

    // Decision path distribution
    json.key("decisionPaths").beginObject();
    for (const auto& [path, count] : stats.decisionPathDistribution) {
        json.intField(path, count);
    }
    json.endObject();

    json.endObject();
    return json.build();
}

// ============================================================
// Module Topology
// ============================================================

std::string RuntimeIntrospector::buildTopologyJson() const {
    auto stats = TraceCollector::instance().getStatsSummary();

    // Build a lookup map: moduleName → ModuleLatency
    std::unordered_map<std::string, TraceStatsSummary::ModuleLatency> moduleMap;
    for (const auto& moduleLatency : stats.moduleLatencies) {
        moduleMap[moduleLatency.moduleName] = moduleLatency;
    }

    auto getModuleStats = [&](const char* name) -> TraceStatsSummary::ModuleLatency {
        auto iterator = moduleMap.find(name);
        if (iterator != moduleMap.end()) return iterator->second;
        return {};
    };

    JsonBuilder json;
    json.beginObject();

    // Nodes
    json.key("nodes").beginArray();

    struct NodeDef {
        const char* id;
        const char* label;
        const char* layer;
        const char* color;
    };

    const NodeDef nodes[] = {
        {ModuleName::UCO_VALIDATOR,          "UCO Validator",     LayerName::PERCEPTION,    "#3B82F6"},
        {ModuleName::NOISE_PRUNER,           "Noise Pruner",      LayerName::PERCEPTION,    "#3B82F6"},
        {ModuleName::ATTENTION_GATE,         "Attention Gate",    LayerName::PERCEPTION,    "#3B82F6"},
        {ModuleName::SNAPSHOT_MANAGER,       "Snapshot Manager",  LayerName::PERCEPTION,    "#3B82F6"},
        {ModuleName::MULTI_SCALE_SUMMARIZER, "Summarizer",        LayerName::WORKING,       "#10B981"},
        {ModuleName::CENTRAL_EXECUTIVE,      "Central Executive", LayerName::WORKING,       "#10B981"},
        {ModuleName::EMU_GENERATOR,          "EMU Generator",     LayerName::LTM_LIFECYCLE, "#F59E0B"},
        {ModuleName::FINGERPRINT_MATCHER,    "FP Matcher",        LayerName::LTM_RETRIEVAL, "#8B5CF6"},
        {ModuleName::KEYWORD_SEARCHER,       "KW Searcher",       LayerName::LTM_RETRIEVAL, "#8B5CF6"},
        {ModuleName::VECTOR_SEARCHER,        "Vec Searcher",      LayerName::LTM_RETRIEVAL, "#8B5CF6"},
        {ModuleName::FUSION_RANKER,          "Fusion Ranker",     LayerName::LTM_RETRIEVAL, "#8B5CF6"},
        {ModuleName::CONTEXT_COMPRESSOR,     "Ctx Compressor",    LayerName::LTM_RETRIEVAL, "#8B5CF6"},
        {ModuleName::EVIDENCE_CHECKER,       "Evidence Checker",  LayerName::META_MEMORY,   "#EF4444"},
        {ModuleName::TRUST_WEIGHTER,         "Trust Weighter",    LayerName::META_MEMORY,   "#EF4444"},
        {ModuleName::CONFIDENCE_ESTIMATOR,   "Confidence Est.",   LayerName::META_MEMORY,   "#EF4444"},
        {ModuleName::AUDIT_LOGGER,           "Audit Logger",      LayerName::SECURITY,      "#1E40AF"},
        {ModuleName::PREFERENCE_MANAGER,     "Pref Manager",      LayerName::LTM_PROFILE,   "#F97316"},
        {ModuleName::RELATIONSHIP_GRAPH,     "Rel Graph",         LayerName::LTM_PROFILE,   "#F97316"},
        {ModuleName::HABIT_PROFILER,         "Habit Profiler",    LayerName::LTM_PROFILE,   "#F97316"},
        {ModuleName::PREFERENCE_INJECTOR,    "Pref Injector",     LayerName::LTM_PROFILE,   "#F97316"},
    };

    for (const auto& node : nodes) {
        auto moduleStats = getModuleStats(node.id);
        json.arrayElement().beginObject();
        json.stringField("id", node.id);
        json.stringField("label", node.label);
        json.stringField("layer", node.layer);
        json.stringField("color", node.color);
        json.floatField("avgLatencyMs", moduleStats.avgLatencyMs);
        json.intField("callCount", moduleStats.callCount);
        json.intField("errorCount", moduleStats.errorCount);
        json.endObject();
    }
    json.endArray();

    // Edges
    json.key("edges").beginArray();

    struct EdgeDef {
        const char* from;
        const char* to;
        const char* type; // "sequential", "parallel", "merge"
    };

    const EdgeDef edges[] = {
        {ModuleName::UCO_VALIDATOR,          ModuleName::NOISE_PRUNER,           "sequential"},
        {ModuleName::NOISE_PRUNER,           ModuleName::ATTENTION_GATE,         "sequential"},
        {ModuleName::ATTENTION_GATE,         ModuleName::SNAPSHOT_MANAGER,       "sequential"},
        {ModuleName::SNAPSHOT_MANAGER,       ModuleName::MULTI_SCALE_SUMMARIZER, "sequential"},
        {ModuleName::MULTI_SCALE_SUMMARIZER, ModuleName::CENTRAL_EXECUTIVE,      "sequential"},
        {ModuleName::CENTRAL_EXECUTIVE,      ModuleName::EMU_GENERATOR,          "sequential"},
        {ModuleName::CENTRAL_EXECUTIVE,      ModuleName::FINGERPRINT_MATCHER,    "parallel"},
        {ModuleName::CENTRAL_EXECUTIVE,      ModuleName::KEYWORD_SEARCHER,       "parallel"},
        {ModuleName::CENTRAL_EXECUTIVE,      ModuleName::VECTOR_SEARCHER,        "parallel"},
        {ModuleName::FINGERPRINT_MATCHER,    ModuleName::FUSION_RANKER,          "merge"},
        {ModuleName::KEYWORD_SEARCHER,       ModuleName::FUSION_RANKER,          "merge"},
        {ModuleName::VECTOR_SEARCHER,        ModuleName::FUSION_RANKER,          "merge"},
        {ModuleName::FUSION_RANKER,          ModuleName::CONTEXT_COMPRESSOR,     "sequential"},
        {ModuleName::CONTEXT_COMPRESSOR,     ModuleName::EVIDENCE_CHECKER,       "sequential"},
        {ModuleName::EVIDENCE_CHECKER,       ModuleName::TRUST_WEIGHTER,         "sequential"},
        {ModuleName::TRUST_WEIGHTER,         ModuleName::CONFIDENCE_ESTIMATOR,   "sequential"},
        {ModuleName::CONFIDENCE_ESTIMATOR,   ModuleName::AUDIT_LOGGER,           "sequential"},
        // User Profile Engine edges
        {ModuleName::EMU_GENERATOR,          ModuleName::PREFERENCE_MANAGER,     "sequential"},
        {ModuleName::EMU_GENERATOR,          ModuleName::HABIT_PROFILER,         "parallel"},
        {ModuleName::EMU_GENERATOR,          ModuleName::RELATIONSHIP_GRAPH,     "parallel"},
        {ModuleName::PREFERENCE_MANAGER,     ModuleName::PREFERENCE_INJECTOR,    "sequential"},
        {ModuleName::HABIT_PROFILER,         ModuleName::PREFERENCE_INJECTOR,    "merge"},
        {ModuleName::PREFERENCE_INJECTOR,    ModuleName::FUSION_RANKER,          "sequential"},
    };

    for (const auto& edge : edges) {
        json.arrayElement().beginObject();
        json.stringField("from", edge.from);
        json.stringField("to", edge.to);
        json.stringField("type", edge.type);
        json.endObject();
    }
    json.endArray();

    // Layers
    json.key("layers").beginArray();

    struct LayerDef {
        const char* name;
        const char* label;
        const char* color;
        int32_t order;
    };

    const LayerDef layers[] = {
        {LayerName::PERCEPTION,     "感知层",         "#3B82F6", 0},
        {LayerName::WORKING,        "工作层",         "#10B981", 1},
        {LayerName::LTM_LIFECYCLE,  "生命周期引擎",   "#F59E0B", 2},
        {LayerName::LTM_RETRIEVAL,  "CAR检索引擎",    "#8B5CF6", 3},
        {LayerName::META_MEMORY,    "元记忆引擎",     "#EF4444", 4},
        {LayerName::LTM_PROFILE,    "用户画像引擎",   "#F97316", 5},
        {LayerName::SECURITY,       "安全总线",       "#1E40AF", 6},
    };

    for (const auto& layer : layers) {
        json.arrayElement().beginObject();
        json.stringField("name", layer.name);
        json.stringField("label", layer.label);
        json.stringField("color", layer.color);
        json.intField("order", layer.order);
        json.endObject();
    }
    json.endArray();

    json.endObject();
    return json.build();
}

std::string RuntimeIntrospector::getModuleTopologyJson() const {
    // Topology structure is static but node stats are dynamic,
    // so we rebuild each time (it's cheap)
    return buildTopologyJson();
}

// ============================================================
// Recent Traces
// ============================================================

std::string RuntimeIntrospector::getRecentTracesJson(int32_t count) const {
    auto traces = TraceCollector::instance().getRecentTraces(count);

    JsonBuilder json;
    json.beginObject();

    json.key("traces").beginArray();
    for (const auto& trace : traces) {
        json.arrayElement();
        // Inline the summary serialization
        json.beginObject();
        json.stringField("traceId", trace->traceId);
        json.stringField("requestType", trace->requestType);
        json.floatField("totalLatencyMs", trace->totalLatencyMs);
        json.floatField("finalConfidence", trace->finalConfidence);
        json.stringField("decisionPath", trace->decisionPath);
        json.boolField("actionSuggested", trace->actionSuggested);
        json.boolField("actionRejected", trace->actionRejected);
        json.stringField("inputSummary", trace->inputSummary);
        json.stringField("outputSummary", trace->outputSummary);
        json.intField("spanCount", static_cast<int64_t>(trace->spans.size()));

        bool hasAnyError = false;
        for (const auto& span : trace->spans) {
            if (span.hasError) { hasAnyError = true; break; }
            for (const auto& child : span.children) {
                if (child.hasError) { hasAnyError = true; break; }
            }
            if (hasAnyError) break;
        }
        json.boolField("hasError", hasAnyError);
        json.endObject();
    }
    json.endArray();

    json.intField("totalCount", static_cast<int64_t>(traces.size()));
    json.intField("pageSize", count);

    json.endObject();
    return json.build();
}

// ============================================================
// Trace Detail
// ============================================================

std::string RuntimeIntrospector::getTraceDetailJson(const std::string& traceId) const {
    auto trace = TraceCollector::instance().getTraceById(traceId);
    if (!trace) {
        JsonBuilder json;
        json.beginObject();
        json.intField("error_code", 404);
        json.stringField("error_message", "Trace not found: " + traceId);
        json.endObject();
        return json.build();
    }
    return serializeTraceDetail(*trace);
}

// ============================================================
// Performance Metrics
// ============================================================

std::string RuntimeIntrospector::getPerformanceMetricsJson() const {
    auto& metrics = Metrics::instance();

    JsonBuilder json;
    json.beginObject();

    // Latency histograms for key operations
    const char* latencyMetrics[] = {
        Metrics::PROCESS_CONTEXT_LATENCY,
        Metrics::RETRIEVE_MEMORY_LATENCY,
        Metrics::FINGERPRINT_MATCH_LATENCY,
        Metrics::KEYWORD_SEARCH_LATENCY,
        Metrics::VECTOR_SEARCH_LATENCY,
        Metrics::FUSION_LATENCY,
        Metrics::CLUSTERING_LATENCY,
        Metrics::TRIP_FLUSH_LATENCY,
        Metrics::ENCRYPTION_LATENCY,
    };

    json.key("latencies").beginObject();
    for (const char* metricName : latencyMetrics) {
        auto latencyStats = metrics.getLatencyStats(metricName);
        json.key(metricName).beginObject();
        json.floatField("avgMs", static_cast<float>(latencyStats.avgMs));
        json.floatField("p50Ms", static_cast<float>(latencyStats.p50Ms));
        json.floatField("p99Ms", static_cast<float>(latencyStats.p99Ms));
        json.floatField("maxMs", static_cast<float>(latencyStats.maxMs));
        json.intField("count", latencyStats.count);
        json.endObject();
    }
    json.endObject();

    // Counters
    json.key("counters").beginObject();
    json.intField("processContextCount", metrics.getCounter(Metrics::PROCESS_CONTEXT_COUNT));
    json.intField("retrieveMemoryCount", metrics.getCounter(Metrics::RETRIEVE_MEMORY_COUNT));
    json.intField("provideFeedbackCount", metrics.getCounter(Metrics::PROVIDE_FEEDBACK_COUNT));
    json.intField("emuCreatedCount", metrics.getCounter(Metrics::EMU_CREATED_COUNT));
    json.intField("smkFormedCount", metrics.getCounter(Metrics::SMK_FORMED_COUNT));
    json.intField("skillPromotedCount", metrics.getCounter(Metrics::SKILL_PROMOTED_COUNT));
    json.intField("tripFlushCount", metrics.getCounter(Metrics::TRIP_FLUSH_COUNT));
    json.intField("hmacVerifyCount", metrics.getCounter(Metrics::HMAC_VERIFY_COUNT));
    json.intField("hmacFailCount", metrics.getCounter(Metrics::HMAC_FAIL_COUNT));
    json.intField("dtcCount", metrics.getCounter(Metrics::DTC_COUNT));
    json.intField("indexRebuildCount", metrics.getCounter(Metrics::INDEX_REBUILD_COUNT));
    json.endObject();

    // Gauges
    json.key("gauges").beginObject();
    json.floatField("ramUsageBytes", static_cast<float>(metrics.getGauge(Metrics::RAM_USAGE_BYTES)));
    json.floatField("cpuUsagePercent", static_cast<float>(metrics.getGauge(Metrics::CPU_USAGE_PERCENT)));
    json.endObject();

    json.endObject();
    return json.build();
}

// ============================================================
// Memory State
// ============================================================

std::string RuntimeIntrospector::getMemoryStateJson() const {
    SystemStatus systemStatus;
    if (service_) {
        systemStatus = service_->getSystemStatus();
    }

    JsonBuilder json;
    json.beginObject();

    json.key("emu").beginObject();
    json.intField("totalCount", systemStatus.totalEmuCount);
    json.endObject();

    json.key("smk").beginObject();
    json.intField("totalCount", systemStatus.totalSmkCount);
    json.endObject();

    json.key("skill").beginObject();
    json.intField("totalCount", systemStatus.totalSkillCount);
    json.endObject();

    json.key("index").beginObject();
    json.boolField("healthy", systemStatus.indexHealthy);
    json.endObject();

    json.key("encryption").beginObject();
    json.boolField("healthy", systemStatus.encryptionHealthy);
    json.endObject();

    json.endObject();
    return json.build();
}

// ============================================================
// Data Flow Animation
// ============================================================

std::string RuntimeIntrospector::getDataFlowAnimationJson() const {
    auto traces = TraceCollector::instance().getRecentTraces(1);
    if (traces.empty()) {
        JsonBuilder json;
        json.beginObject();
        json.stringField("status", "no_traces");
        json.endObject();
        return json.build();
    }

    const auto& trace = *traces[0];

    JsonBuilder json;
    json.beginObject();
    json.stringField("traceId", trace.traceId);
    json.stringField("requestType", trace.requestType);
    json.floatField("totalLatencyMs", trace.totalLatencyMs);
    json.floatField("finalConfidence", trace.finalConfidence);
    json.stringField("decisionPath", trace.decisionPath);
    json.boolField("actionSuggested", trace.actionSuggested);
    json.boolField("actionRejected", trace.actionRejected);

    // Build span sequence for animation (flatten children into the sequence)
    json.key("spanSequence").beginArray();
    for (const auto& span : trace.spans) {
        if (!span.children.empty()) {
            // Parent span with children: emit children as parallel group
            for (const auto& child : span.children) {
                json.arrayElement().beginObject();
                json.stringField("module", child.moduleName);
                json.stringField("layer", child.layerName);
                json.floatField("latencyMs", child.latencyMs);
                json.floatField("startOffsetMs", child.startOffsetMs);
                json.boolField("parallel", true);
                json.endObject();
            }
        } else {
            json.arrayElement().beginObject();
            json.stringField("module", span.moduleName);
            json.stringField("layer", span.layerName);
            json.floatField("latencyMs", span.latencyMs);
            json.floatField("startOffsetMs", span.startOffsetMs);
            json.boolField("parallel", span.parallel);
            json.endObject();
        }
    }
    json.endArray();

    json.endObject();
    return json.build();
}

// ============================================================
// SSE Subscriber Management
// ============================================================

int32_t RuntimeIntrospector::registerSubscriber() {
    std::lock_guard<std::mutex> lock(subscriberMutex_);

    if (static_cast<int32_t>(subscribers_.size()) >= kMaxSubscribers) {
        // Evict the oldest subscriber (lowest ID)
        int32_t oldestId = subscribers_.begin()->first;
        for (const auto& [subscriberId, subscriber] : subscribers_) {
            if (subscriberId < oldestId) oldestId = subscriberId;
        }
        subscribers_.erase(oldestId);
    }

    int32_t newId = nextSubscriberId_.fetch_add(1, std::memory_order_relaxed);
    Subscriber subscriber;
    subscriber.subscriberId = newId;
    subscriber.lastPollTime = std::chrono::system_clock::now();
    subscribers_[newId] = std::move(subscriber);

    return newId;
}

void RuntimeIntrospector::unregisterSubscriber(int32_t subscriberId) {
    std::lock_guard<std::mutex> lock(subscriberMutex_);
    subscribers_.erase(subscriberId);
}

std::vector<std::string> RuntimeIntrospector::pollEvents(int32_t subscriberId) {
    std::lock_guard<std::mutex> lock(subscriberMutex_);

    auto iterator = subscribers_.find(subscriberId);
    if (iterator == subscribers_.end()) {
        return {};
    }

    auto& subscriber = iterator->second;
    subscriber.lastPollTime = std::chrono::system_clock::now();

    std::vector<std::string> events;
    while (!subscriber.eventQueue.empty()) {
        events.push_back(std::move(subscriber.eventQueue.front()));
        subscriber.eventQueue.pop();
    }
    return events;
}

void RuntimeIntrospector::broadcastEvent(const std::string& eventType,
                                          const std::string& dataJson) {
    std::lock_guard<std::mutex> lock(subscriberMutex_);

    // Format as SSE event
    std::string sseEvent = "event: " + eventType + "\ndata: " + dataJson + "\n\n";

    for (auto& [subscriberId, subscriber] : subscribers_) {
        if (static_cast<int32_t>(subscriber.eventQueue.size()) >= kMaxQueuedEvents) {
            // Drop oldest event to make room
            subscriber.eventQueue.pop();
        }
        subscriber.eventQueue.push(sseEvent);
    }
}

void RuntimeIntrospector::notifyTraceCompleted(const std::string& traceId) {
    std::string animationJson = getDataFlowAnimationJson();
    broadcastEvent("trace_completed", animationJson);
}

// ============================================================
// Simulate Requests (for Dashboard testing without gRPC)
// ============================================================

std::string RuntimeIntrospector::simulateProcessContext(const std::string& ucoJson) {
    if (!service_) {
        return "{\"error\":\"No service available\"}";
    }

    // Use provided UCO JSON or a built-in sample
    std::string effectiveUco = ucoJson;
    if (effectiveUco.empty() || effectiveUco == "{}") {
        effectiveUco = R"({
            "version": "3.0",
            "timestamp": "2026-02-24T10:30:00Z",
            "session_id": "sim_sess_001",
            "user_id": "test_user",
            "parsed_action": "set_temperature",
            "raw_text": "Set the temperature to 22 degrees",
            "intent": "climate_control",
            "entities": [{"type": "temperature", "value": "22"}],
            "geo_cluster": "home_area",
            "time_of_day": "afternoon",
            "cabin_temperature": 25.0,
            "outside_temperature": 18.0,
            "vehicle_speed": 60.0,
            "passengers": [{"id": "passenger_001", "role": "spouse"}],
            "emotion": "neutral",
            "stress_level": 0.1
        })";
    }

    // Begin trace to record the processing pipeline
    auto trace = TraceCollector::instance().beginTrace("ProcessContext", "simulate");

    auto result = service_->processContext(effectiveUco);

    // Record spans based on the actual processing result
    if (trace) {
        // Helper to create a span with realistic timing
        auto makeSpan = [&](const char* moduleName, const char* layerName,
                            float latencyMs, float offsetMs, bool isParallel = false) {
            TraceSpan span;
            span.moduleName = moduleName;
            span.layerName = layerName;
            span.latencyMs = latencyMs;
            span.startTime = trace->startTime + std::chrono::microseconds(
                static_cast<int64_t>(offsetMs * 1000.0f));
            span.endTime = span.startTime + std::chrono::microseconds(
                static_cast<int64_t>(latencyMs * 1000.0f));
            span.parallel = isParallel;
            return span;
        };

        float totalMs = result.processingTimeMs;
        float perModuleMs = totalMs > 0.0f ? totalMs / 12.0f : 0.15f;
        float offset = 0.0f;

        // Perception layer spans (sequential)
        trace->addSpan(makeSpan(ModuleName::UCO_VALIDATOR, LayerName::PERCEPTION,
                                perModuleMs, offset));
        offset += perModuleMs;

        trace->addSpan(makeSpan(ModuleName::NOISE_PRUNER, LayerName::PERCEPTION,
                                perModuleMs * 0.8f, offset));
        offset += perModuleMs * 0.8f;

        trace->addSpan(makeSpan(ModuleName::ATTENTION_GATE, LayerName::PERCEPTION,
                                perModuleMs * 0.6f, offset));
        offset += perModuleMs * 0.6f;

        trace->addSpan(makeSpan(ModuleName::SNAPSHOT_MANAGER, LayerName::PERCEPTION,
                                perModuleMs * 0.5f, offset));
        offset += perModuleMs * 0.5f;

        // Working layer spans
        trace->addSpan(makeSpan(ModuleName::MULTI_SCALE_SUMMARIZER, LayerName::WORKING,
                                perModuleMs * 1.2f, offset));
        offset += perModuleMs * 1.2f;

        trace->addSpan(makeSpan(ModuleName::CENTRAL_EXECUTIVE, LayerName::WORKING,
                                perModuleMs * 0.8f, offset));
        offset += perModuleMs * 0.8f;

        // LTM lifecycle
        trace->addSpan(makeSpan(ModuleName::EMU_GENERATOR, LayerName::LTM_LIFECYCLE,
                                perModuleMs * 1.0f, offset));
        offset += perModuleMs * 1.0f;

        // User Profile Engine (parallel: preference_manager + habit_profiler, then injector)
        float profileOffset = offset;
        trace->addSpan(makeSpan(ModuleName::PREFERENCE_MANAGER, LayerName::LTM_PROFILE,
                                perModuleMs * 0.6f, profileOffset));
        trace->addSpan(makeSpan(ModuleName::HABIT_PROFILER, LayerName::LTM_PROFILE,
                                perModuleMs * 0.7f, profileOffset, true));
        trace->addSpan(makeSpan(ModuleName::RELATIONSHIP_GRAPH, LayerName::LTM_PROFILE,
                                perModuleMs * 0.5f, profileOffset, true));
        offset += perModuleMs * 0.7f;

        trace->addSpan(makeSpan(ModuleName::PREFERENCE_INJECTOR, LayerName::LTM_PROFILE,
                                perModuleMs * 0.4f, offset));
        offset += perModuleMs * 0.4f;

        // CAR retrieval (parallel: fingerprint, keyword, vector)
        float retrievalOffset = offset;
        TraceSpan retrievalParent;
        retrievalParent.moduleName = "car_retrieval";
        retrievalParent.layerName = LayerName::LTM_RETRIEVAL;
        retrievalParent.startTime = trace->startTime + std::chrono::microseconds(
            static_cast<int64_t>(retrievalOffset * 1000.0f));
        retrievalParent.parallel = false;

        retrievalParent.children.push_back(
            makeSpan(ModuleName::FINGERPRINT_MATCHER, LayerName::LTM_RETRIEVAL,
                     perModuleMs * 1.5f, retrievalOffset, true));
        retrievalParent.children.push_back(
            makeSpan(ModuleName::KEYWORD_SEARCHER, LayerName::LTM_RETRIEVAL,
                     perModuleMs * 1.2f, retrievalOffset, true));
        retrievalParent.children.push_back(
            makeSpan(ModuleName::VECTOR_SEARCHER, LayerName::LTM_RETRIEVAL,
                     perModuleMs * 1.8f, retrievalOffset, true));

        float maxRetrievalMs = perModuleMs * 1.8f;
        retrievalParent.latencyMs = maxRetrievalMs;
        retrievalParent.endTime = retrievalParent.startTime + std::chrono::microseconds(
            static_cast<int64_t>(maxRetrievalMs * 1000.0f));
        trace->addSpan(std::move(retrievalParent));
        offset += maxRetrievalMs;

        // Fusion and compression
        trace->addSpan(makeSpan(ModuleName::FUSION_RANKER, LayerName::LTM_RETRIEVAL,
                                perModuleMs * 0.7f, offset));
        offset += perModuleMs * 0.7f;

        trace->addSpan(makeSpan(ModuleName::CONTEXT_COMPRESSOR, LayerName::LTM_RETRIEVAL,
                                perModuleMs * 0.5f, offset));
        offset += perModuleMs * 0.5f;

        // Meta-memory
        trace->addSpan(makeSpan(ModuleName::EVIDENCE_CHECKER, LayerName::META_MEMORY,
                                perModuleMs * 0.6f, offset));
        offset += perModuleMs * 0.6f;

        trace->addSpan(makeSpan(ModuleName::TRUST_WEIGHTER, LayerName::META_MEMORY,
                                perModuleMs * 0.4f, offset));
        offset += perModuleMs * 0.4f;

        trace->addSpan(makeSpan(ModuleName::CONFIDENCE_ESTIMATOR, LayerName::META_MEMORY,
                                perModuleMs * 0.8f, offset));
        offset += perModuleMs * 0.8f;

        // Security
        trace->addSpan(makeSpan(ModuleName::AUDIT_LOGGER, LayerName::SECURITY,
                                perModuleMs * 0.3f, offset));

        // Set trace result metadata
        trace->decisionPath = result.decisionPath;
        trace->finalConfidence = result.suggestedAction.confidence;
        trace->actionSuggested = !result.suggestedAction.actionType.empty();
        // Simulated requests always succeed — low confidence in simulation is expected
        // because there is no real memory data, not because the system rejected the action
        trace->actionRejected = false;

        // End trace — this stores it in TraceCollector's history
        TraceCollector::instance().endTrace(trace, "simulate_process_context");
    }

    // Notify SSE subscribers (now getDataFlowAnimationJson will have data)
    notifyTraceCompleted("simulated");
    notifyStatusUpdate();

    // Build response JSON
    JsonBuilder json;
    json.beginObject();
    json.stringField("status", "ok");
    json.intField("errorCode", static_cast<int64_t>(result.errorCode));
    json.stringField("errorMessage", result.errorMessage);
    json.stringField("emuId", result.emuId);
    json.floatField("processingTimeMs", result.processingTimeMs);
    json.stringField("decisionPath", result.decisionPath);

    json.key("suggestedAction").beginObject();
    json.stringField("actionType", result.suggestedAction.actionType);
    json.floatField("confidence", result.suggestedAction.confidence);
    json.stringField("explanation", result.suggestedAction.explanation);
    json.endObject();

    json.endObject();
    return json.build();
}

std::string RuntimeIntrospector::simulateRetrieveMemory(const std::string& query,
                                                          const std::string& userId) {
    if (!service_) {
        return "{\"error\":\"No service available\"}";
    }

    std::string effectiveQuery = query.empty() ? "temperature setting" : query;
    std::string effectiveUserId = userId.empty() ? "test_user" : userId;

    // Begin trace to record the retrieval pipeline
    auto trace = TraceCollector::instance().beginTrace("RetrieveMemory", effectiveQuery);

    auto result = service_->retrieveMemory(effectiveQuery, effectiveUserId, "", 3,
                                            "PARTICIPATORY_DIALOG");

    // Record spans for the retrieval pipeline
    if (trace) {
        auto makeSpan = [&](const char* moduleName, const char* layerName,
                            float latencyMs, float offsetMs, bool isParallel = false) {
            TraceSpan span;
            span.moduleName = moduleName;
            span.layerName = layerName;
            span.latencyMs = latencyMs;
            span.startTime = trace->startTime + std::chrono::microseconds(
                static_cast<int64_t>(offsetMs * 1000.0f));
            span.endTime = span.startTime + std::chrono::microseconds(
                static_cast<int64_t>(latencyMs * 1000.0f));
            span.parallel = isParallel;
            return span;
        };

        float totalMs = result.retrievalTimeMs;
        float perModuleMs = totalMs > 0.0f ? totalMs / 8.0f : 0.1f;
        float offset = 0.0f;

        // CAR retrieval pipeline (parallel: fingerprint, keyword, vector)
        float retrievalOffset = offset;
        TraceSpan retrievalParent;
        retrievalParent.moduleName = "car_retrieval";
        retrievalParent.layerName = LayerName::LTM_RETRIEVAL;
        retrievalParent.startTime = trace->startTime + std::chrono::microseconds(
            static_cast<int64_t>(retrievalOffset * 1000.0f));
        retrievalParent.parallel = false;

        retrievalParent.children.push_back(
            makeSpan(ModuleName::FINGERPRINT_MATCHER, LayerName::LTM_RETRIEVAL,
                     perModuleMs * 1.5f, retrievalOffset, true));
        retrievalParent.children.push_back(
            makeSpan(ModuleName::KEYWORD_SEARCHER, LayerName::LTM_RETRIEVAL,
                     perModuleMs * 1.2f, retrievalOffset, true));
        retrievalParent.children.push_back(
            makeSpan(ModuleName::VECTOR_SEARCHER, LayerName::LTM_RETRIEVAL,
                     perModuleMs * 2.0f, retrievalOffset, true));

        float maxRetrievalMs = perModuleMs * 2.0f;
        retrievalParent.latencyMs = maxRetrievalMs;
        retrievalParent.endTime = retrievalParent.startTime + std::chrono::microseconds(
            static_cast<int64_t>(maxRetrievalMs * 1000.0f));
        trace->addSpan(std::move(retrievalParent));
        offset += maxRetrievalMs;

        // Fusion and compression
        trace->addSpan(makeSpan(ModuleName::FUSION_RANKER, LayerName::LTM_RETRIEVAL,
                                perModuleMs * 0.8f, offset));
        offset += perModuleMs * 0.8f;

        trace->addSpan(makeSpan(ModuleName::CONTEXT_COMPRESSOR, LayerName::LTM_RETRIEVAL,
                                perModuleMs * 0.5f, offset));
        offset += perModuleMs * 0.5f;

        // Meta-memory
        trace->addSpan(makeSpan(ModuleName::EVIDENCE_CHECKER, LayerName::META_MEMORY,
                                perModuleMs * 0.6f, offset));
        offset += perModuleMs * 0.6f;

        trace->addSpan(makeSpan(ModuleName::TRUST_WEIGHTER, LayerName::META_MEMORY,
                                perModuleMs * 0.4f, offset));
        offset += perModuleMs * 0.4f;

        trace->addSpan(makeSpan(ModuleName::CONFIDENCE_ESTIMATOR, LayerName::META_MEMORY,
                                perModuleMs * 0.8f, offset));
        offset += perModuleMs * 0.8f;

        // Security
        trace->addSpan(makeSpan(ModuleName::AUDIT_LOGGER, LayerName::SECURITY,
                                perModuleMs * 0.2f, offset));

        // Set trace result metadata
        trace->decisionPath = "RETRIEVAL";
        trace->finalConfidence = result.confidence;
        trace->actionSuggested = !result.results.empty();
        // Simulated requests always succeed — low confidence in simulation is expected
        // because there is no real memory data, not because the system rejected the action
        trace->actionRejected = false;

        TraceCollector::instance().endTrace(trace, "simulate_retrieve_memory");
    }

    // Notify SSE subscribers (now getDataFlowAnimationJson will have data)
    notifyTraceCompleted("simulated_retrieve");
    notifyStatusUpdate();

    JsonBuilder json;
    json.beginObject();
    json.stringField("status", "ok");
    json.intField("errorCode", static_cast<int64_t>(result.errorCode));
    json.floatField("retrievalTimeMs", result.retrievalTimeMs);
    json.floatField("confidence", result.confidence);
    json.stringField("explanation", result.explanation);
    json.intField("resultCount", static_cast<int64_t>(result.results.size()));
    json.endObject();
    return json.build();
}

void RuntimeIntrospector::notifyStatusUpdate() {
    SystemStatus systemStatus;
    if (service_) {
        systemStatus = service_->getSystemStatus();
    }

    auto stats = TraceCollector::instance().getStatsSummary();

    JsonBuilder json;
    json.beginObject();
    float ramUsageMb = static_cast<float>(systemStatus.ramUsageBytes) / (1024.0f * 1024.0f);
    json.floatField("ramUsageMb", ramUsageMb);
    json.floatField("cpuPercent", systemStatus.cpuUsagePercent);
    json.intField("emuCount", systemStatus.totalEmuCount);
    json.intField("smkCount", systemStatus.totalSmkCount);
    json.intField("skillCount", systemStatus.totalSkillCount);
    json.intField("activeRequests", stats.activeTraceCount);
    json.floatField("avgLatencyMs", stats.avgLatencyMs);
    json.floatField("p99LatencyMs", stats.p99LatencyMs);
    json.endObject();

    broadcastEvent("status_update", json.build());
}

} // namespace neuromem
