#include "introspection/trace_collector.h"

#include <algorithm>
#include <chrono>
#include <ctime>
#include <numeric>

namespace neuromem {

TraceCollector& TraceCollector::instance() {
    static TraceCollector collector;
    return collector;
}

std::string TraceCollector::generateTraceId() const {
    auto now = std::chrono::system_clock::now();
    auto timeT = std::chrono::system_clock::to_time_t(now);
    std::tm localTime{};
    localtime_r(&timeT, &localTime);

    uint32_t sequence = traceSequence_.fetch_add(1, std::memory_order_relaxed);

    char buffer[64];
    snprintf(buffer, sizeof(buffer), "tr_%04d%02d%02d_%02d%02d%02d_%03u",
             localTime.tm_year + 1900, localTime.tm_mon + 1, localTime.tm_mday,
             localTime.tm_hour, localTime.tm_min, localTime.tm_sec,
             sequence % 1000);
    return std::string(buffer);
}

std::shared_ptr<TraceContext> TraceCollector::beginTrace(
        const std::string& requestType,
        const std::string& inputSummary) {
    if (!enabled_.load(std::memory_order_relaxed)) {
        return nullptr;
    }

    auto trace = std::make_shared<TraceContext>();
    trace->traceId = generateTraceId();
    trace->requestType = requestType;
    trace->inputSummary = inputSummary;
    trace->startTime = SteadyClock::now();

    {
        std::lock_guard<std::mutex> lock(mutex_);
        activeTraces_[trace->traceId] = trace;
    }

    return trace;
}

void TraceCollector::endTrace(std::shared_ptr<TraceContext> trace,
                               const std::string& outputSummary) {
    if (!trace) return;

    trace->outputSummary = outputSummary;
    trace->finalize();

    totalTraceCount_.fetch_add(1, std::memory_order_relaxed);

    std::lock_guard<std::mutex> lock(mutex_);

    // Remove from active set
    activeTraces_.erase(trace->traceId);

    // Push to front of history ring buffer
    traceHistory_.push_front(trace);

    // Evict oldest if over capacity
    while (static_cast<int32_t>(traceHistory_.size()) > kMaxTraceHistory) {
        traceHistory_.pop_back();
    }
}

std::vector<std::shared_ptr<TraceContext>> TraceCollector::getRecentTraces(
        int32_t count) const {
    std::lock_guard<std::mutex> lock(mutex_);

    int32_t resultCount = std::min(count, static_cast<int32_t>(traceHistory_.size()));
    std::vector<std::shared_ptr<TraceContext>> result;
    result.reserve(resultCount);

    for (int32_t i = 0; i < resultCount; ++i) {
        result.push_back(traceHistory_[i]);
    }
    return result;
}

std::shared_ptr<TraceContext> TraceCollector::getTraceById(
        const std::string& traceId) const {
    std::lock_guard<std::mutex> lock(mutex_);

    // Check active traces first
    auto activeIterator = activeTraces_.find(traceId);
    if (activeIterator != activeTraces_.end()) {
        return activeIterator->second;
    }

    // Search history
    for (const auto& trace : traceHistory_) {
        if (trace->traceId == traceId) {
            return trace;
        }
    }
    return nullptr;
}

int32_t TraceCollector::getActiveTraceCount() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return static_cast<int32_t>(activeTraces_.size());
}

TraceStatsSummary TraceCollector::getStatsSummary() const {
    std::lock_guard<std::mutex> lock(mutex_);

    TraceStatsSummary summary;
    summary.totalTraceCount = totalTraceCount_.load(std::memory_order_relaxed);
    summary.activeTraceCount = static_cast<int64_t>(activeTraces_.size());

    if (traceHistory_.empty()) {
        return summary;
    }

    // Collect latencies for percentile calculation
    std::vector<float> latencies;
    latencies.reserve(traceHistory_.size());

    // Per-module accumulators
    struct ModuleAccumulator {
        std::string layerName;
        double totalLatencyMs = 0.0;
        float maxLatencyMs = 0.0f;
        int64_t callCount = 0;
        int64_t errorCount = 0;
    };
    std::unordered_map<std::string, ModuleAccumulator> moduleAccumulators;

    for (const auto& trace : traceHistory_) {
        latencies.push_back(trace->totalLatencyMs);

        // Decision path distribution
        if (!trace->decisionPath.empty()) {
            summary.decisionPathDistribution[trace->decisionPath]++;
        }

        // Request type distribution
        summary.requestTypeDistribution[trace->requestType]++;

        // Accumulate per-module stats from all spans (including children)
        auto accumulateSpan = [&](const TraceSpan& span) {
            auto& accumulator = moduleAccumulators[span.moduleName];
            accumulator.layerName = span.layerName;
            accumulator.totalLatencyMs += span.latencyMs;
            if (span.latencyMs > accumulator.maxLatencyMs) {
                accumulator.maxLatencyMs = span.latencyMs;
            }
            accumulator.callCount++;
            if (span.hasError) {
                accumulator.errorCount++;
            }
        };

        for (const auto& span : trace->spans) {
            accumulateSpan(span);
            for (const auto& child : span.children) {
                accumulateSpan(child);
            }
        }
    }

    // Compute average and P99 latency
    float totalLatency = std::accumulate(latencies.begin(), latencies.end(), 0.0f);
    summary.avgLatencyMs = totalLatency / static_cast<float>(latencies.size());

    std::sort(latencies.begin(), latencies.end());
    size_t p99Index = static_cast<size_t>(latencies.size() * 0.99);
    if (p99Index >= latencies.size()) p99Index = latencies.size() - 1;
    summary.p99LatencyMs = latencies[p99Index];

    // Build module latency list
    summary.moduleLatencies.reserve(moduleAccumulators.size());
    for (const auto& [moduleName, accumulator] : moduleAccumulators) {
        TraceStatsSummary::ModuleLatency moduleLatency;
        moduleLatency.moduleName = moduleName;
        moduleLatency.layerName = accumulator.layerName;
        moduleLatency.avgLatencyMs = static_cast<float>(
            accumulator.totalLatencyMs / accumulator.callCount);
        moduleLatency.maxLatencyMs = accumulator.maxLatencyMs;
        moduleLatency.callCount = accumulator.callCount;
        moduleLatency.errorCount = accumulator.errorCount;
        summary.moduleLatencies.push_back(moduleLatency);
    }

    // Sort modules by average latency descending
    std::sort(summary.moduleLatencies.begin(), summary.moduleLatencies.end(),
              [](const auto& lhs, const auto& rhs) {
                  return lhs.avgLatencyMs > rhs.avgLatencyMs;
              });

    return summary;
}

} // namespace neuromem
