#pragma once

#include <chrono>
#include <cstdio>
#include <string>
#include <unordered_map>
#include <vector>

#include "introspection/trace_context.h"
#include "common/types.h"

namespace neuromem {

// Lightweight JSON builder that avoids dependency on nlohmann_json.
// Produces compact JSON strings for the introspection REST API.
class JsonBuilder {
public:
    // Start a JSON object
    JsonBuilder& beginObject() {
        appendRaw("{");
        depth_++;
        firstInScope_.push_back(true);
        return *this;
    }

    JsonBuilder& endObject() {
        depth_--;
        firstInScope_.pop_back();
        appendRaw("}");
        return *this;
    }

    // Start a JSON array
    JsonBuilder& beginArray() {
        appendRaw("[");
        depth_++;
        firstInScope_.push_back(true);
        return *this;
    }

    JsonBuilder& endArray() {
        depth_--;
        firstInScope_.pop_back();
        appendRaw("]");
        return *this;
    }

    // Key-value pairs
    JsonBuilder& key(const std::string& keyName) {
        comma();
        appendQuoted(keyName);
        appendRaw(":");
        return *this;
    }

    JsonBuilder& valueString(const std::string& value) {
        appendQuoted(value);
        return *this;
    }

    JsonBuilder& valueInt(int64_t value) {
        appendRaw(std::to_string(value));
        return *this;
    }

    JsonBuilder& valueFloat(float value) {
        char buffer[32];
        snprintf(buffer, sizeof(buffer), "%.2f", static_cast<double>(value));
        appendRaw(buffer);
        return *this;
    }

    JsonBuilder& valueDouble(double value) {
        char buffer[32];
        snprintf(buffer, sizeof(buffer), "%.4f", value);
        appendRaw(buffer);
        return *this;
    }

    JsonBuilder& valueBool(bool value) {
        appendRaw(value ? "true" : "false");
        return *this;
    }

    // Convenience: key + string value
    JsonBuilder& stringField(const std::string& keyName, const std::string& value) {
        return key(keyName).valueString(value);
    }

    // Convenience: key + int value
    JsonBuilder& intField(const std::string& keyName, int64_t value) {
        return key(keyName).valueInt(value);
    }

    // Convenience: key + float value
    JsonBuilder& floatField(const std::string& keyName, float value) {
        return key(keyName).valueFloat(value);
    }

    // Convenience: key + bool value
    JsonBuilder& boolField(const std::string& keyName, bool value) {
        return key(keyName).valueBool(value);
    }

    // Array element separator
    JsonBuilder& arrayElement() {
        comma();
        return *this;
    }

    // Build the final JSON string
    std::string build() const { return buffer_; }

private:
    void comma() {
        if (!firstInScope_.empty() && firstInScope_.back()) {
            firstInScope_.back() = false;
        } else {
            buffer_ += ',';
        }
    }

    void appendRaw(const std::string& raw) {
        buffer_ += raw;
    }

    void appendQuoted(const std::string& value) {
        buffer_ += '"';
        for (char character : value) {
            switch (character) {
                case '"':  buffer_ += "\\\""; break;
                case '\\': buffer_ += "\\\\"; break;
                case '\n': buffer_ += "\\n"; break;
                case '\r': buffer_ += "\\r"; break;
                case '\t': buffer_ += "\\t"; break;
                default:   buffer_ += character; break;
            }
        }
        buffer_ += '"';
    }

    std::string buffer_;
    int32_t depth_ = 0;
    std::vector<bool> firstInScope_;
};

// Serialize a TraceSpan to JSON
inline void serializeSpan(JsonBuilder& json, const TraceSpan& span) {
    json.beginObject();
    json.stringField("spanId", span.spanId);
    json.stringField("moduleName", span.moduleName);
    json.stringField("layerName", span.layerName);
    json.floatField("startOffsetMs", span.startOffsetMs);
    json.floatField("latencyMs", span.latencyMs);
    json.stringField("inputSummary", span.inputSummary);
    json.stringField("outputSummary", span.outputSummary);
    json.boolField("parallel", span.parallel);
    json.boolField("hasError", span.hasError);

    if (span.hasError) {
        json.stringField("errorMessage", span.errorMessage);
    }
    if (!span.stateTransition.empty()) {
        json.stringField("stateTransition", span.stateTransition);
    }

    // Attributes
    json.key("attributes").beginObject();
    for (const auto& [attrKey, attrValue] : span.attributes) {
        json.stringField(attrKey, attrValue);
    }
    json.endObject();

    // Children
    if (!span.children.empty()) {
        json.key("children").beginArray();
        for (const auto& child : span.children) {
            json.arrayElement();
            serializeSpan(json, child);
        }
        json.endArray();
    }

    json.endObject();
}

// Serialize a TraceContext summary (for list view)
inline std::string serializeTraceSummary(const TraceContext& trace) {
    JsonBuilder json;
    json.beginObject();
    json.stringField("traceId", trace.traceId);
    json.stringField("requestType", trace.requestType);
    json.floatField("totalLatencyMs", trace.totalLatencyMs);
    json.floatField("finalConfidence", trace.finalConfidence);
    json.stringField("decisionPath", trace.decisionPath);
    json.boolField("actionSuggested", trace.actionSuggested);
    json.boolField("actionRejected", trace.actionRejected);
    json.stringField("inputSummary", trace.inputSummary);
    json.stringField("outputSummary", trace.outputSummary);
    json.intField("spanCount", static_cast<int64_t>(trace.spans.size()));

    bool hasAnyError = false;
    for (const auto& span : trace.spans) {
        if (span.hasError) { hasAnyError = true; break; }
        for (const auto& child : span.children) {
            if (child.hasError) { hasAnyError = true; break; }
        }
        if (hasAnyError) break;
    }
    json.boolField("hasError", hasAnyError);

    json.endObject();
    return json.build();
}

// Serialize a full TraceContext with all spans (for detail view)
inline std::string serializeTraceDetail(const TraceContext& trace) {
    JsonBuilder json;
    json.beginObject();
    json.stringField("traceId", trace.traceId);
    json.stringField("requestType", trace.requestType);
    json.floatField("totalLatencyMs", trace.totalLatencyMs);
    json.stringField("inputSummary", trace.inputSummary);
    json.stringField("outputSummary", trace.outputSummary);
    json.stringField("decisionPath", trace.decisionPath);
    json.floatField("finalConfidence", trace.finalConfidence);
    json.boolField("actionSuggested", trace.actionSuggested);
    json.boolField("actionRejected", trace.actionRejected);

    if (trace.actionRejected) {
        json.stringField("rejectionReason", trace.rejectionReason);
    }

    json.key("spans").beginArray();
    for (const auto& span : trace.spans) {
        json.arrayElement();
        serializeSpan(json, span);
    }
    json.endArray();

    json.endObject();
    return json.build();
}

// Serialize TraceStatsSummary
inline std::string serializeStatsSummary(const TraceStatsSummary& stats) {
    JsonBuilder json;
    json.beginObject();
    json.intField("totalTraceCount", stats.totalTraceCount);
    json.intField("activeTraceCount", stats.activeTraceCount);
    json.floatField("avgLatencyMs", stats.avgLatencyMs);
    json.floatField("p99LatencyMs", stats.p99LatencyMs);

    json.key("moduleLatencies").beginArray();
    for (const auto& moduleLatency : stats.moduleLatencies) {
        json.arrayElement().beginObject();
        json.stringField("moduleName", moduleLatency.moduleName);
        json.stringField("layerName", moduleLatency.layerName);
        json.floatField("avgLatencyMs", moduleLatency.avgLatencyMs);
        json.floatField("maxLatencyMs", moduleLatency.maxLatencyMs);
        json.intField("callCount", moduleLatency.callCount);
        json.intField("errorCount", moduleLatency.errorCount);
        json.endObject();
    }
    json.endArray();

    json.key("decisionPathDistribution").beginObject();
    for (const auto& [path, count] : stats.decisionPathDistribution) {
        json.intField(path, count);
    }
    json.endObject();

    json.key("requestTypeDistribution").beginObject();
    for (const auto& [reqType, count] : stats.requestTypeDistribution) {
        json.intField(reqType, count);
    }
    json.endObject();

    json.endObject();
    return json.build();
}

} // namespace neuromem
