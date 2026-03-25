#pragma once

#include <string>
#include <vector>

#include "common/types.h"
#include "service/neuromem_service.h"

namespace neuromem {

// Response Builder - constructs gRPC response messages from service results
// Handles serialization of internal types to proto message fields
class ResponseBuilder {
public:
    // Build ProcessContext response fields
    static std::string buildProcessContextJson(const ProcessContextResult& result);

    // Build RetrieveMemory response fields
    static std::string buildRetrieveMemoryJson(const RetrieveMemoryResult& result);

    // Build ProvideFeedback response fields
    static std::string buildFeedbackJson(const FeedbackResult& result);

    // Build GetMemorySummary response fields
    static std::string buildMemorySummaryJson(const MemorySummaryResult& result);

    // Build ClearMemories response fields
    static std::string buildClearResultJson(const ClearResult& result);

    // Build GetSystemStatus response fields
    static std::string buildSystemStatusJson(const SystemStatus& status);

    // Build GetDiagnostics response fields
    static std::string buildDiagnosticsJson(const std::vector<DiagnosticEntry>& diagnostics);

    // Build TripEnd response fields
    static std::string buildTripEndJson(const TripEndResult& result);

    // Serialize SuggestedAction to JSON
    static std::string suggestedActionToJson(const SuggestedAction& action);

    // Serialize RetrievalResultItem to JSON
    static std::string retrievalResultToJson(const RetrievalResultItem& item);

private:
    static std::string escapeJson(const std::string& input);
    static std::string actionValueToString(const ActionValue& value);
    static std::string sourceTypeToString(MemorySourceType type);
};

} // namespace neuromem
