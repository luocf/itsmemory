#pragma once

#include <memory>
#include <string>

#include "introspection/trace_context.h"

namespace neuromem {

// RAII span recorder: starts timing on construction, records the completed
// span into the parent TraceContext on destruction.
//
// Usage:
//   {
//       SpanRecorder span(trace, ModuleName::UCO_VALIDATOR,
//                         LayerName::PERCEPTION, "UCO JSON (1.2KB)");
//       // ... do work ...
//       span.setOutputSummary("valid=true");
//       span.setAttribute("schema_version", "3.0");
//   } // span automatically recorded into trace
class SpanRecorder {
public:
    // Construct a top-level span attached to the given trace.
    // If trace is nullptr, all operations become no-ops.
    SpanRecorder(std::shared_ptr<TraceContext> trace,
                 const char* moduleName,
                 const char* layerName,
                 const std::string& inputSummary = "");

    // Construct a child span (for parallel execution branches).
    // The child will be added to parentSpan->children on destruction.
    SpanRecorder(std::shared_ptr<TraceContext> trace,
                 TraceSpan* parentSpan,
                 const char* moduleName,
                 const char* layerName,
                 const std::string& inputSummary = "");

    ~SpanRecorder();

    // Non-copyable, non-movable (RAII semantics)
    SpanRecorder(const SpanRecorder&) = delete;
    SpanRecorder& operator=(const SpanRecorder&) = delete;
    SpanRecorder(SpanRecorder&&) = delete;
    SpanRecorder& operator=(SpanRecorder&&) = delete;

    // Set the output summary after processing completes
    void setOutputSummary(const std::string& summary);

    // Add a key-value attribute (module-specific metadata)
    void setAttribute(const std::string& key, const std::string& value);

    // Record a state transition (e.g. "EMU_CREATED → REINFORCED")
    void setStateTransition(const std::string& transition);

    // Mark this span as having executed in parallel with siblings
    void setParallel(bool parallel);

    // Mark an error on this span
    void setError(const std::string& errorMessage);

    // Get elapsed time so far (useful for mid-span checks)
    float elapsedMs() const;

    // Access the underlying span (for creating child spans)
    TraceSpan* rawSpan() { return active_ ? &span_ : nullptr; }

private:
    std::shared_ptr<TraceContext> trace_;
    TraceSpan span_;
    TraceSpan* parentSpan_ = nullptr;  // non-null for child spans
    SteadyTimestamp startTime_;
    bool active_ = false;              // false when trace is nullptr
};

} // namespace neuromem
