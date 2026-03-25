#pragma once

#include <string>
#include <vector>

#include "common/error_codes.h"

namespace neuromem {

// Request validation result
struct RequestValidation {
    ErrorCode errorCode = ErrorCode::OK;
    std::string errorMessage;

    bool isValid() const { return errorCode == ErrorCode::OK; }
};

// Request Validator - validates incoming gRPC requests
class RequestValidator {
public:
    // Validate ProcessContext request
    static RequestValidation validateProcessContext(const std::string& ucoJson,
                                                     const std::string& requestId);

    // Validate RetrieveMemory request
    static RequestValidation validateRetrieveMemory(const std::string& query,
                                                      const std::string& userId,
                                                      int32_t maxResults);

    // Validate ProvideFeedback request
    static RequestValidation validateProvideFeedback(const std::string& emuId,
                                                       const std::string& feedbackType,
                                                       const std::string& userId);

    // Validate ClearMemories request
    static RequestValidation validateClearMemories(const std::string& userId,
                                                     const std::string& scope);

    // Validate ExportSnapshot request
    static RequestValidation validateExportSnapshot(const std::string& userId);

    // Validate RebuildIndexes request
    static RequestValidation validateRebuildIndexes(const std::string& indexType);

    // Validate trip lifecycle requests
    static RequestValidation validateTripRequest(const std::string& tripId,
                                                   const std::string& userId);

private:
    static bool isValidFeedbackType(const std::string& type);
    static bool isValidClearScope(const std::string& scope);
    static bool isValidIndexType(const std::string& type);
};

} // namespace neuromem
