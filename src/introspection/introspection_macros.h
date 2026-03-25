#pragma once

// Compile-time guard: when NEUROMEM_ENABLE_INTROSPECTION is not defined,
// all tracing macros expand to no-ops with zero runtime cost.

#ifdef NEUROMEM_ENABLE_INTROSPECTION

#include "introspection/trace_collector.h"
#include "introspection/span_recorder.h"

// Begin a new trace for the current request scope.
// Declares a local shared_ptr<TraceContext> named _nmTrace.
#define NM_TRACE_BEGIN(requestType, inputSummary) \
    auto _nmTrace = neuromem::TraceCollector::instance().isEnabled() \
        ? neuromem::TraceCollector::instance().beginTrace(requestType, inputSummary) \
        : nullptr

// End the current trace and record the output summary.
#define NM_TRACE_END(outputSummary) \
    do { if (_nmTrace) neuromem::TraceCollector::instance().endTrace(_nmTrace, outputSummary); } while(0)

// Set the decision path on the current trace.
#define NM_TRACE_SET_DECISION(path) \
    do { if (_nmTrace) _nmTrace->decisionPath = (path); } while(0)

// Set final confidence on the current trace.
#define NM_TRACE_SET_CONFIDENCE(conf) \
    do { if (_nmTrace) _nmTrace->finalConfidence = (conf); } while(0)

// Set action suggested flag on the current trace.
#define NM_TRACE_SET_ACTION_SUGGESTED(suggested) \
    do { if (_nmTrace) _nmTrace->actionSuggested = (suggested); } while(0)

// Set action rejected flag and reason on the current trace.
#define NM_TRACE_SET_REJECTED(rejected, reason) \
    do { if (_nmTrace) { _nmTrace->actionRejected = (rejected); _nmTrace->rejectionReason = (reason); } } while(0)

// Create a scoped span for a module. The span is automatically recorded
// when it goes out of scope. Uses line number to create unique variable names.
#define NM_SPAN_CONCAT_INNER(a, b) a##b
#define NM_SPAN_CONCAT(a, b) NM_SPAN_CONCAT_INNER(a, b)
#define NM_SPAN_VAR NM_SPAN_CONCAT(_nmSpan_, __LINE__)

#define NM_SPAN(moduleName, layerName, inputSummary) \
    neuromem::SpanRecorder NM_SPAN_VAR(nullptr, moduleName, layerName, inputSummary)

// Set output summary on the most recently created span in the current scope.
// Note: caller must use the same line's variable. For convenience, use
// NM_SPAN_NAMED for explicit naming.
#define NM_SPAN_NAMED(varName, moduleName, layerName, inputSummary) \
    neuromem::SpanRecorder varName(_nmTrace, moduleName, layerName, inputSummary)

// Convenience setters that work with NM_SPAN_NAMED
#define NM_SPAN_SET_OUTPUT(varName, summary) (varName).setOutputSummary(summary)
#define NM_SPAN_SET_ATTR(varName, key, value) (varName).setAttribute(key, value)
#define NM_SPAN_SET_STATE(varName, transition) (varName).setStateTransition(transition)
#define NM_SPAN_SET_ERROR(varName, msg) (varName).setError(msg)
#define NM_SPAN_SET_PARALLEL(varName, parallel) (varName).setParallel(parallel)

// Create a child span under a parent span (for parallel execution branches)
#define NM_CHILD_SPAN(varName, parentVarName, moduleName, layerName, inputSummary) \
    neuromem::SpanRecorder varName(_nmTrace, (parentVarName).rawSpan(), moduleName, layerName, inputSummary)

#else // NEUROMEM_ENABLE_INTROSPECTION not defined

#define NM_TRACE_BEGIN(requestType, inputSummary) ((void)0)
#define NM_TRACE_END(outputSummary) ((void)0)
#define NM_TRACE_SET_DECISION(path) ((void)0)
#define NM_TRACE_SET_CONFIDENCE(conf) ((void)0)
#define NM_TRACE_SET_ACTION_SUGGESTED(suggested) ((void)0)
#define NM_TRACE_SET_REJECTED(rejected, reason) ((void)0)
#define NM_SPAN(moduleName, layerName, inputSummary) ((void)0)
#define NM_SPAN_NAMED(varName, moduleName, layerName, inputSummary) ((void)0)
#define NM_SPAN_SET_OUTPUT(varName, summary) ((void)0)
#define NM_SPAN_SET_ATTR(varName, key, value) ((void)0)
#define NM_SPAN_SET_STATE(varName, transition) ((void)0)
#define NM_SPAN_SET_ERROR(varName, msg) ((void)0)
#define NM_SPAN_SET_PARALLEL(varName, parallel) ((void)0)
#define NM_CHILD_SPAN(varName, parentVarName, moduleName, layerName, inputSummary) ((void)0)

#endif // NEUROMEM_ENABLE_INTROSPECTION
