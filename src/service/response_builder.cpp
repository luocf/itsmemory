#include "service/response_builder.h"

#include <sstream>

#include "common/error_codes.h"

namespace neuromem {

std::string ResponseBuilder::buildProcessContextJson(const ProcessContextResult& result) {
    std::ostringstream json;
    json << "{\"error_code\":" << static_cast<int32_t>(result.errorCode)
         << ",\"error_message\":\"" << escapeJson(result.errorMessage) << "\""
         << ",\"emu_id\":\"" << escapeJson(result.emuId) << "\""
         << ",\"suggested_action\":" << suggestedActionToJson(result.suggestedAction)
         << ",\"processing_time_ms\":" << result.processingTimeMs
         << ",\"decision_path\":\"" << escapeJson(result.decisionPath) << "\""
         << "}";
    return json.str();
}

std::string ResponseBuilder::buildRetrieveMemoryJson(const RetrieveMemoryResult& result) {
    std::ostringstream json;
    json << "{\"error_code\":" << static_cast<int32_t>(result.errorCode)
         << ",\"error_message\":\"" << escapeJson(result.errorMessage) << "\""
         << ",\"results\":[";

    for (size_t i = 0; i < result.results.size(); ++i) {
        if (i > 0) json << ",";
        json << retrievalResultToJson(result.results[i]);
    }

    json << "],\"retrieval_time_ms\":" << result.retrievalTimeMs
         << ",\"confidence\":" << result.confidence
         << ",\"explanation\":\"" << escapeJson(result.explanation) << "\""
         << "}";
    return json.str();
}

std::string ResponseBuilder::buildFeedbackJson(const FeedbackResult& result) {
    std::ostringstream json;
    json << "{\"error_code\":" << static_cast<int32_t>(result.errorCode)
         << ",\"error_message\":\"" << escapeJson(result.errorMessage) << "\""
         << ",\"new_strength\":" << result.newStrength
         << ",\"new_state\":\"" << escapeJson(result.newState) << "\""
         << "}";
    return json.str();
}

std::string ResponseBuilder::buildMemorySummaryJson(const MemorySummaryResult& result) {
    std::ostringstream json;
    json << "{\"error_code\":" << static_cast<int32_t>(result.errorCode)
         << ",\"total_emu_count\":" << result.totalEmuCount
         << ",\"total_smk_count\":" << result.totalSmkCount
         << ",\"total_skill_count\":" << result.totalSkillCount
         << ",\"working_memory_context\":\"" << escapeJson(result.workingMemoryContext) << "\""
         << "}";
    return json.str();
}

std::string ResponseBuilder::buildClearResultJson(const ClearResult& result) {
    std::ostringstream json;
    json << "{\"error_code\":" << static_cast<int32_t>(result.errorCode)
         << ",\"emus_deleted\":" << result.emusDeleted
         << ",\"smks_deleted\":" << result.smksDeleted
         << ",\"skills_deleted\":" << result.skillsDeleted
         << "}";
    return json.str();
}

std::string ResponseBuilder::buildSystemStatusJson(const SystemStatus& status) {
    std::ostringstream json;
    json << "{\"healthy\":" << (status.healthy ? "true" : "false")
         << ",\"ram_usage_bytes\":" << status.ramUsageBytes
         << ",\"ram_limit_bytes\":" << status.ramLimitBytes
         << ",\"cpu_usage_percent\":" << status.cpuUsagePercent
         << ",\"total_emu_count\":" << status.totalEmuCount
         << ",\"total_smk_count\":" << status.totalSmkCount
         << ",\"total_skill_count\":" << status.totalSkillCount
         << ",\"index_healthy\":" << (status.indexHealthy ? "true" : "false")
         << ",\"encryption_healthy\":" << (status.encryptionHealthy ? "true" : "false")
         << "}";
    return json.str();
}

std::string ResponseBuilder::buildDiagnosticsJson(
    const std::vector<DiagnosticEntry>& diagnostics) {

    std::ostringstream json;
    json << "{\"diagnostics\":[";

    for (size_t i = 0; i < diagnostics.size(); ++i) {
        if (i > 0) json << ",";
        const auto& diag = diagnostics[i];
        json << "{\"dtc_code\":" << diag.dtcCode
             << ",\"severity\":" << diag.severity
             << ",\"message\":\"" << escapeJson(diag.message) << "\""
             << ",\"resolved\":" << (diag.resolved ? "true" : "false")
             << "}";
    }

    json << "]}";
    return json.str();
}

std::string ResponseBuilder::buildTripEndJson(const TripEndResult& result) {
    std::ostringstream json;
    json << "{\"error_code\":" << static_cast<int32_t>(result.errorCode)
         << ",\"emus_flushed\":" << result.emusFlushed
         << ",\"flush_time_ms\":" << result.flushTimeMs
         << "}";
    return json.str();
}

std::string ResponseBuilder::suggestedActionToJson(const SuggestedAction& action) {
    std::ostringstream json;
    json << "{\"action_type\":\"" << escapeJson(action.actionType) << "\""
         << ",\"action_value\":\"" << escapeJson(actionValueToString(action.value)) << "\""
         << ",\"confidence\":" << action.confidence
         << ",\"explanation\":\"" << escapeJson(action.explanation) << "\""
         << ",\"source_reference\":\"" << escapeJson(action.sourceReference) << "\""
         << ",\"evidence_chain\":[";

    for (size_t i = 0; i < action.evidenceChain.size(); ++i) {
        if (i > 0) json << ",";
        const auto& evidence = action.evidenceChain[i];
        json << "{\"source_id\":\"" << escapeJson(evidence.sourceId) << "\""
             << ",\"source_type\":\"" << sourceTypeToString(evidence.sourceType) << "\""
             << ",\"support_count\":" << evidence.supportCount
             << ",\"trust_score\":" << evidence.trustScore
             << "}";
    }

    json << "],\"retrieval_latency_ms\":" << action.retrievalLatency.count()
         << ",\"context_tokens_used\":" << action.contextTokensUsed
         << "}";
    return json.str();
}

std::string ResponseBuilder::retrievalResultToJson(const RetrievalResultItem& item) {
    std::ostringstream json;
    json << "{\"memory_id\":\"" << escapeJson(item.memoryId) << "\""
         << ",\"source_type\":\"" << sourceTypeToString(item.sourceType) << "\""
         << ",\"score\":" << item.score
         << ",\"engram_strength\":" << item.engramStrength
         << ",\"snippet\":\"" << escapeJson(item.snippet) << "\""
         << ",\"source_reference\":\"" << escapeJson(item.sourceReference) << "\""
         << ",\"confidence\":" << item.confidence
         << ",\"explanation\":\"" << escapeJson(item.explanation) << "\""
         << "}";
    return json.str();
}

std::string ResponseBuilder::escapeJson(const std::string& input) {
    std::string output;
    output.reserve(input.size());
    for (char ch : input) {
        switch (ch) {
            case '"':  output += "\\\""; break;
            case '\\': output += "\\\\"; break;
            case '\n': output += "\\n"; break;
            case '\r': output += "\\r"; break;
            case '\t': output += "\\t"; break;
            default:   output += ch; break;
        }
    }
    return output;
}

std::string ResponseBuilder::actionValueToString(const ActionValue& value) {
    if (std::holds_alternative<int32_t>(value)) {
        return std::to_string(std::get<int32_t>(value));
    } else if (std::holds_alternative<float>(value)) {
        return std::to_string(std::get<float>(value));
    } else if (std::holds_alternative<std::string>(value)) {
        return std::get<std::string>(value);
    } else if (std::holds_alternative<bool>(value)) {
        return std::get<bool>(value) ? "true" : "false";
    }
    return "";
}

std::string ResponseBuilder::sourceTypeToString(MemorySourceType type) {
    switch (type) {
        case MemorySourceType::EMU: return "EMU";
        case MemorySourceType::SMK: return "SMK";
        case MemorySourceType::SKILL_PROTOTYPE: return "SKILL_PROTOTYPE";
        case MemorySourceType::SEMANTIC: return "SEMANTIC";
    }
    return "UNKNOWN";
}

} // namespace neuromem
