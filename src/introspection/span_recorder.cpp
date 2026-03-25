#include "introspection/span_recorder.h"

#include <chrono>

namespace neuromem {

static std::string generateSpanId() {
    static std::atomic<uint32_t> counter{0};
    uint32_t sequence = counter.fetch_add(1, std::memory_order_relaxed);
    char buffer[16];
    snprintf(buffer, sizeof(buffer), "sp_%06u", sequence % 1000000);
    return std::string(buffer);
}

SpanRecorder::SpanRecorder(std::shared_ptr<TraceContext> trace,
                           const char* moduleName,
                           const char* layerName,
                           const std::string& inputSummary)
    : trace_(std::move(trace))
    , startTime_(SteadyClock::now()) {
    if (!trace_) return;

    active_ = true;
    span_.spanId = generateSpanId();
    span_.moduleName = moduleName;
    span_.layerName = layerName;
    span_.inputSummary = inputSummary;
    span_.startTime = startTime_;
}

SpanRecorder::SpanRecorder(std::shared_ptr<TraceContext> trace,
                           TraceSpan* parentSpan,
                           const char* moduleName,
                           const char* layerName,
                           const std::string& inputSummary)
    : trace_(std::move(trace))
    , parentSpan_(parentSpan)
    , startTime_(SteadyClock::now()) {
    if (!trace_ || !parentSpan_) return;

    active_ = true;
    span_.spanId = generateSpanId();
    span_.moduleName = moduleName;
    span_.layerName = layerName;
    span_.inputSummary = inputSummary;
    span_.startTime = startTime_;
    span_.parallel = true;
}

SpanRecorder::~SpanRecorder() {
    if (!active_) return;

    span_.endTime = SteadyClock::now();
    span_.latencyMs = std::chrono::duration_cast<std::chrono::microseconds>(
        span_.endTime - startTime_).count() / 1000.0f;

    if (parentSpan_) {
        // Child span: add to parent's children list
        std::lock_guard<std::mutex> lock(trace_->mutex);
        parentSpan_->children.push_back(std::move(span_));
    } else {
        // Top-level span: add directly to trace
        trace_->addSpan(std::move(span_));
    }
}

void SpanRecorder::setOutputSummary(const std::string& summary) {
    if (!active_) return;
    span_.outputSummary = summary;
}

void SpanRecorder::setAttribute(const std::string& key, const std::string& value) {
    if (!active_) return;
    span_.attributes[key] = value;
}

void SpanRecorder::setStateTransition(const std::string& transition) {
    if (!active_) return;
    span_.stateTransition = transition;
}

void SpanRecorder::setParallel(bool parallel) {
    if (!active_) return;
    span_.parallel = parallel;
}

void SpanRecorder::setError(const std::string& errorMessage) {
    if (!active_) return;
    span_.hasError = true;
    span_.errorMessage = errorMessage;
}

float SpanRecorder::elapsedMs() const {
    if (!active_) return 0.0f;
    return std::chrono::duration_cast<std::chrono::microseconds>(
        SteadyClock::now() - startTime_).count() / 1000.0f;
}

} // namespace neuromem
