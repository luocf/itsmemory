#pragma once

#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "common/types.h"

namespace neuromem {

// Module name constants for all traceable components
namespace ModuleName {
    // Perception Layer
    constexpr const char* UCO_VALIDATOR      = "uco_validator";
    constexpr const char* NOISE_PRUNER       = "noise_pruner";
    constexpr const char* ATTENTION_GATE     = "attention_gate";
    constexpr const char* SNAPSHOT_MANAGER   = "snapshot_manager";

    // Working Layer
    constexpr const char* MULTI_SCALE_SUMMARIZER = "multi_scale_summarizer";
    constexpr const char* CENTRAL_EXECUTIVE      = "central_executive";

    // LTM - Engram Lifecycle Engine
    constexpr const char* EMU_GENERATOR      = "emu_generator";
    constexpr const char* STATE_MACHINE      = "state_machine";
    constexpr const char* STRENGTH_UPDATER   = "strength_updater";
    constexpr const char* DBSCAN_REORGANIZER = "dbscan_reorganizer";
    constexpr const char* SMK_BUILDER        = "smk_builder";

    // LTM - CAR Retrieval Engine
    constexpr const char* FINGERPRINT_MATCHER = "fingerprint_matcher";
    constexpr const char* KEYWORD_SEARCHER    = "keyword_searcher";
    constexpr const char* VECTOR_SEARCHER     = "vector_searcher";
    constexpr const char* FUSION_RANKER       = "fusion_ranker";
    constexpr const char* CONTEXT_COMPRESSOR  = "context_compressor";

    // LTM - Forgetting Manager Engine
    constexpr const char* DECAY_SCHEDULER     = "decay_scheduler";
    constexpr const char* VALUE_ASSESSOR      = "value_assessor";
    constexpr const char* COMPLIANCE_CLEANER  = "compliance_cleaner";

    // LTM - Meta-Memory Engine
    constexpr const char* EVIDENCE_CHECKER     = "evidence_checker";
    constexpr const char* TRUST_WEIGHTER       = "trust_weighter";
    constexpr const char* CONFIDENCE_ESTIMATOR = "confidence_estimator";

    // Security Bus
    constexpr const char* PRIVACY_CONTROLLER  = "privacy_controller";
    constexpr const char* TRIP_FLUSHER        = "trip_flusher";
    constexpr const char* HMAC_VERIFIER       = "hmac_verifier";
    constexpr const char* AUDIT_LOGGER        = "audit_logger";

    // LTM - User Profile Engine
    constexpr const char* PREFERENCE_MANAGER  = "preference_manager";
    constexpr const char* RELATIONSHIP_GRAPH  = "relationship_graph";
    constexpr const char* HABIT_PROFILER      = "habit_profiler";
    constexpr const char* PREFERENCE_INJECTOR = "preference_injector";

    // Infrastructure
    constexpr const char* CIRCUIT_BREAKER     = "circuit_breaker";
    constexpr const char* INDEX_HEALER        = "index_healer";
    constexpr const char* LRU_CACHE           = "lru_cache";
}

// Layer name constants with associated display colors
namespace LayerName {
    constexpr const char* PERCEPTION     = "perception";       // #3B82F6 blue
    constexpr const char* WORKING        = "working";          // #10B981 green
    constexpr const char* LTM_LIFECYCLE  = "ltm_lifecycle";    // #F59E0B amber
    constexpr const char* LTM_RETRIEVAL  = "ltm_retrieval";    // #8B5CF6 purple
    constexpr const char* LTM_FORGETTING = "ltm_forgetting";   // #6B7280 gray
    constexpr const char* META_MEMORY    = "meta_memory";      // #EF4444 red
    constexpr const char* SECURITY       = "security";         // #1E40AF dark blue
    constexpr const char* LTM_PROFILE   = "ltm_profile";      // #F97316 orange
    constexpr const char* INFRA          = "infra";            // #9CA3AF light gray
}

// A single execution span within a trace, representing one module's processing
struct TraceSpan {
    std::string spanId;
    std::string moduleName;
    std::string layerName;

    SteadyTimestamp startTime;
    SteadyTimestamp endTime;
    float latencyMs = 0.0f;

    // Offset from trace start (computed when trace completes)
    float startOffsetMs = 0.0f;

    // Data summaries (sanitized, no PII)
    std::string inputSummary;
    std::string outputSummary;

    // Module-specific key-value attributes
    std::unordered_map<std::string, std::string> attributes;

    // State transition (if any, e.g. "EMU_CREATED → REINFORCED")
    std::string stateTransition;

    // Child spans for parallel execution (e.g. CAR three-way retrieval)
    std::vector<TraceSpan> children;

    // Whether this span ran in parallel with siblings
    bool parallel = false;

    // Error tracking
    bool hasError = false;
    std::string errorMessage;
};

// Complete trace context for a single request lifecycle
struct TraceContext {
    std::string traceId;
    std::string requestType;   // "ProcessContext", "RetrieveMemory", etc.

    SteadyTimestamp startTime;
    SteadyTimestamp endTime;
    float totalLatencyMs = 0.0f;

    // Sanitized request/response summaries
    std::string inputSummary;
    std::string outputSummary;
    std::string decisionPath;  // "SKILL_FAST_PATH", "NORMAL_RETRIEVAL", etc.

    // All spans in chronological order
    std::vector<TraceSpan> spans;

    // Final result summary
    float finalConfidence = 0.0f;
    bool actionSuggested = false;
    bool actionRejected = false;
    std::string rejectionReason;

    // Thread safety for concurrent span additions
    mutable std::mutex mutex;

    // Add a completed span to this trace
    void addSpan(TraceSpan span) {
        std::lock_guard<std::mutex> lock(mutex);
        spans.push_back(std::move(span));
    }

    // Finalize the trace: compute offsets and total latency
    void finalize() {
        std::lock_guard<std::mutex> lock(mutex);
        endTime = SteadyClock::now();
        totalLatencyMs = std::chrono::duration_cast<std::chrono::microseconds>(
            endTime - startTime).count() / 1000.0f;

        for (auto& span : spans) {
            span.startOffsetMs = std::chrono::duration_cast<std::chrono::microseconds>(
                span.startTime - startTime).count() / 1000.0f;
            for (auto& child : span.children) {
                child.startOffsetMs = std::chrono::duration_cast<std::chrono::microseconds>(
                    child.startTime - startTime).count() / 1000.0f;
            }
        }
    }
};

// Aggregated statistics across recent traces
struct TraceStatsSummary {
    int64_t totalTraceCount = 0;
    int64_t activeTraceCount = 0;
    float avgLatencyMs = 0.0f;
    float p99LatencyMs = 0.0f;

    struct ModuleLatency {
        std::string moduleName;
        std::string layerName;
        float avgLatencyMs = 0.0f;
        float maxLatencyMs = 0.0f;
        int64_t callCount = 0;
        int64_t errorCount = 0;
    };
    std::vector<ModuleLatency> moduleLatencies;

    std::unordered_map<std::string, int64_t> decisionPathDistribution;
    std::unordered_map<std::string, int64_t> requestTypeDistribution;
};

} // namespace neuromem
