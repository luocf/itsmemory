#pragma once

#include <atomic>
#include <chrono>
#include <cstdint>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

namespace neuromem {

// Thread-safe metrics collector for performance monitoring
class Metrics {
public:
    static Metrics& instance() {
        static Metrics metrics;
        return metrics;
    }

    // Counter operations
    void incrementCounter(const std::string& name, int64_t delta = 1) {
        std::lock_guard<std::mutex> lock(mutex_);
        counters_[name] += delta;
    }

    int64_t getCounter(const std::string& name) const {
        std::lock_guard<std::mutex> lock(mutex_);
        auto iterator = counters_.find(name);
        return (iterator != counters_.end()) ? iterator->second : 0;
    }

    // Gauge operations (current value)
    void setGauge(const std::string& name, double value) {
        std::lock_guard<std::mutex> lock(mutex_);
        gauges_[name] = value;
    }

    double getGauge(const std::string& name) const {
        std::lock_guard<std::mutex> lock(mutex_);
        auto iterator = gauges_.find(name);
        return (iterator != gauges_.end()) ? iterator->second : 0.0;
    }

    // Histogram operations (latency tracking)
    void recordLatency(const std::string& name, double latencyMs) {
        std::lock_guard<std::mutex> lock(mutex_);
        auto& histogram = histograms_[name];
        histogram.samples.push_back(latencyMs);
        histogram.totalMs += latencyMs;
        histogram.count++;
        if (latencyMs > histogram.maxMs) histogram.maxMs = latencyMs;
        if (histogram.minMs < 0 || latencyMs < histogram.minMs) histogram.minMs = latencyMs;

        // Keep only last 1000 samples for percentile calculation
        if (histogram.samples.size() > 1000) {
            histogram.samples.erase(histogram.samples.begin(),
                                     histogram.samples.begin() + 500);
        }
    }

    struct LatencyStats {
        double avgMs = 0.0;
        double p50Ms = 0.0;
        double p99Ms = 0.0;
        double maxMs = 0.0;
        double minMs = 0.0;
        int64_t count = 0;
    };

    LatencyStats getLatencyStats(const std::string& name) const {
        std::lock_guard<std::mutex> lock(mutex_);
        auto iterator = histograms_.find(name);
        if (iterator == histograms_.end()) return {};

        const auto& histogram = iterator->second;
        LatencyStats stats;
        stats.count = histogram.count;
        stats.maxMs = histogram.maxMs;
        stats.minMs = histogram.minMs;
        stats.avgMs = (histogram.count > 0) ? (histogram.totalMs / histogram.count) : 0.0;

        // Calculate percentiles from samples
        if (!histogram.samples.empty()) {
            auto sorted = histogram.samples;
            std::sort(sorted.begin(), sorted.end());
            stats.p50Ms = sorted[sorted.size() / 2];
            stats.p99Ms = sorted[static_cast<size_t>(sorted.size() * 0.99)];
        }

        return stats;
    }

    // Get all metrics as a formatted string
    std::string dumpMetrics() const {
        std::lock_guard<std::mutex> lock(mutex_);
        std::string result;

        result += "=== Counters ===\n";
        for (const auto& [name, value] : counters_) {
            result += "  " + name + ": " + std::to_string(value) + "\n";
        }

        result += "=== Gauges ===\n";
        for (const auto& [name, value] : gauges_) {
            result += "  " + name + ": " + std::to_string(value) + "\n";
        }

        result += "=== Histograms ===\n";
        for (const auto& [name, histogram] : histograms_) {
            double avg = (histogram.count > 0) ? (histogram.totalMs / histogram.count) : 0.0;
            result += "  " + name + ": count=" + std::to_string(histogram.count) +
                      " avg=" + std::to_string(avg) + "ms" +
                      " max=" + std::to_string(histogram.maxMs) + "ms\n";
        }

        return result;
    }

    // Reset all metrics
    void reset() {
        std::lock_guard<std::mutex> lock(mutex_);
        counters_.clear();
        gauges_.clear();
        histograms_.clear();
    }

    // Predefined metric names
    static constexpr const char* PROCESS_CONTEXT_COUNT = "process_context.count";
    static constexpr const char* PROCESS_CONTEXT_LATENCY = "process_context.latency_ms";
    static constexpr const char* RETRIEVE_MEMORY_COUNT = "retrieve_memory.count";
    static constexpr const char* RETRIEVE_MEMORY_LATENCY = "retrieve_memory.latency_ms";
    static constexpr const char* PROVIDE_FEEDBACK_COUNT = "provide_feedback.count";
    static constexpr const char* EMU_CREATED_COUNT = "emu.created_count";
    static constexpr const char* SMK_FORMED_COUNT = "smk.formed_count";
    static constexpr const char* SKILL_PROMOTED_COUNT = "skill.promoted_count";
    static constexpr const char* CLUSTERING_LATENCY = "clustering.latency_ms";
    static constexpr const char* DECAY_SCAN_LATENCY = "decay_scan.latency_ms";
    static constexpr const char* TRIP_FLUSH_LATENCY = "trip_flush.latency_ms";
    static constexpr const char* TRIP_FLUSH_COUNT = "trip_flush.count";
    static constexpr const char* FINGERPRINT_MATCH_LATENCY = "fingerprint_match.latency_ms";
    static constexpr const char* KEYWORD_SEARCH_LATENCY = "keyword_search.latency_ms";
    static constexpr const char* VECTOR_SEARCH_LATENCY = "vector_search.latency_ms";
    static constexpr const char* FUSION_LATENCY = "fusion.latency_ms";
    static constexpr const char* RAM_USAGE_BYTES = "resource.ram_usage_bytes";
    static constexpr const char* CPU_USAGE_PERCENT = "resource.cpu_usage_percent";
    static constexpr const char* ENCRYPTION_LATENCY = "encryption.latency_ms";
    static constexpr const char* HMAC_VERIFY_COUNT = "hmac.verify_count";
    static constexpr const char* HMAC_FAIL_COUNT = "hmac.fail_count";
    static constexpr const char* DTC_COUNT = "dtc.count";
    static constexpr const char* INDEX_REBUILD_COUNT = "index.rebuild_count";

private:
    Metrics() = default;
    Metrics(const Metrics&) = delete;
    Metrics& operator=(const Metrics&) = delete;

    struct Histogram {
        std::vector<double> samples;
        double totalMs = 0.0;
        double maxMs = 0.0;
        double minMs = -1.0;
        int64_t count = 0;
    };

    mutable std::mutex mutex_;
    std::unordered_map<std::string, int64_t> counters_;
    std::unordered_map<std::string, double> gauges_;
    std::unordered_map<std::string, Histogram> histograms_;
};

// RAII latency recorder
class ScopedLatencyRecorder {
public:
    ScopedLatencyRecorder(const char* metricName)
        : metricName_(metricName)
        , startTime_(std::chrono::steady_clock::now()) {}

    ~ScopedLatencyRecorder() {
        auto elapsed = std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - startTime_).count() / 1000.0;
        Metrics::instance().recordLatency(metricName_, elapsed);
    }

private:
    const char* metricName_;
    std::chrono::steady_clock::time_point startTime_;
};

#define NM_RECORD_LATENCY(name) \
    neuromem::ScopedLatencyRecorder _latencyRecorder_##__LINE__(name)

} // namespace neuromem
