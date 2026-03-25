#pragma once

#include <atomic>
#include <deque>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "introspection/trace_context.h"

namespace neuromem {

// Singleton trace collector that manages TraceContext lifecycle and history.
// Thread-safe. Can be disabled at runtime for zero overhead.
class TraceCollector {
public:
    static TraceCollector& instance();

    // Runtime enable/disable (compile-time guard is separate)
    bool isEnabled() const { return enabled_.load(std::memory_order_relaxed); }
    void setEnabled(bool enabled) { enabled_.store(enabled, std::memory_order_relaxed); }

    // Begin a new trace for an incoming request.
    // Returns nullptr if tracing is disabled.
    std::shared_ptr<TraceContext> beginTrace(const std::string& requestType,
                                              const std::string& inputSummary);

    // End a trace and move it into the history ring buffer.
    void endTrace(std::shared_ptr<TraceContext> trace,
                  const std::string& outputSummary);

    // Retrieve the most recent N completed traces (newest first).
    std::vector<std::shared_ptr<TraceContext>> getRecentTraces(int32_t count = 50) const;

    // Look up a single trace by its ID.
    std::shared_ptr<TraceContext> getTraceById(const std::string& traceId) const;

    // Compute aggregated statistics across the history buffer.
    TraceStatsSummary getStatsSummary() const;

    // Get the count of currently active (in-flight) traces.
    int32_t getActiveTraceCount() const;

    // Maximum number of completed traces kept in the ring buffer.
    static constexpr int32_t kMaxTraceHistory = 200;

private:
    TraceCollector() = default;
    TraceCollector(const TraceCollector&) = delete;
    TraceCollector& operator=(const TraceCollector&) = delete;

    // Generate a unique trace ID like "tr_20260217_163000_001"
    std::string generateTraceId() const;

    std::atomic<bool> enabled_{true};
    mutable std::mutex mutex_;

    // Ring buffer of completed traces (front = newest)
    std::deque<std::shared_ptr<TraceContext>> traceHistory_;

    // Currently active traces keyed by traceId
    std::unordered_map<std::string, std::shared_ptr<TraceContext>> activeTraces_;

    // Monotonic counter for unique trace IDs within the same second
    mutable std::atomic<uint32_t> traceSequence_{0};

    // Lifetime counter (never reset)
    std::atomic<int64_t> totalTraceCount_{0};
};

} // namespace neuromem
