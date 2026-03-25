#include "service/request_validator.h"

namespace neuromem {

RequestValidation RequestValidator::validateProcessContext(
    const std::string& ucoJson, const std::string& requestId) {

    RequestValidation result;

    if (ucoJson.empty()) {
        result.errorCode = ErrorCode::INVALID_UCO;
        result.errorMessage = "UCO JSON cannot be empty";
        return result;
    }

    if (ucoJson.size() < 2 || ucoJson.front() != '{') {
        result.errorCode = ErrorCode::INVALID_UCO;
        result.errorMessage = "UCO JSON must be a valid JSON object";
        return result;
    }

    if (ucoJson.size() > 64 * 1024) {
        result.errorCode = ErrorCode::INVALID_UCO;
        result.errorMessage = "UCO JSON exceeds maximum size (64KB)";
        return result;
    }

    return result;
}

RequestValidation RequestValidator::validateRetrieveMemory(
    const std::string& query, const std::string& userId, int32_t maxResults) {

    RequestValidation result;

    if (query.empty()) {
        result.errorCode = ErrorCode::FIELD_MISSING;
        result.errorMessage = "Query cannot be empty";
        return result;
    }

    if (query.size() > 4096) {
        result.errorCode = ErrorCode::FIELD_OUT_OF_RANGE;
        result.errorMessage = "Query exceeds maximum length (4096 chars)";
        return result;
    }

    if (maxResults < 0 || maxResults > 100) {
        result.errorCode = ErrorCode::FIELD_OUT_OF_RANGE;
        result.errorMessage = "max_results must be between 0 and 100";
        return result;
    }

    return result;
}

RequestValidation RequestValidator::validateProvideFeedback(
    const std::string& emuId, const std::string& feedbackType,
    const std::string& userId) {

    RequestValidation result;

    if (emuId.empty()) {
        result.errorCode = ErrorCode::FIELD_MISSING;
        result.errorMessage = "EMU ID cannot be empty";
        return result;
    }

    if (!isValidFeedbackType(feedbackType)) {
        result.errorCode = ErrorCode::FIELD_OUT_OF_RANGE;
        result.errorMessage = "Invalid feedback type: " + feedbackType +
                              ". Must be ACCEPTED, REJECTED, MODIFIED, or IGNORED";
        return result;
    }

    return result;
}

RequestValidation RequestValidator::validateClearMemories(
    const std::string& userId, const std::string& scope) {

    RequestValidation result;

    if (userId.empty()) {
        result.errorCode = ErrorCode::FIELD_MISSING;
        result.errorMessage = "User ID cannot be empty";
        return result;
    }

    if (!isValidClearScope(scope)) {
        result.errorCode = ErrorCode::FIELD_OUT_OF_RANGE;
        result.errorMessage = "Invalid clear scope: " + scope +
                              ". Must be ALL, EMU_ONLY, SMK_ONLY, SKILL_ONLY, or SELECTIVE";
        return result;
    }

    return result;
}

RequestValidation RequestValidator::validateExportSnapshot(const std::string& userId) {
    RequestValidation result;

    if (userId.empty()) {
        result.errorCode = ErrorCode::FIELD_MISSING;
        result.errorMessage = "User ID cannot be empty";
        return result;
    }

    return result;
}

RequestValidation RequestValidator::validateRebuildIndexes(const std::string& indexType) {
    RequestValidation result;

    if (!isValidIndexType(indexType)) {
        result.errorCode = ErrorCode::FIELD_OUT_OF_RANGE;
        result.errorMessage = "Invalid index type: " + indexType +
                              ". Must be ALL, FTS5, FAISS, or FINGERPRINT";
        return result;
    }

    return result;
}

RequestValidation RequestValidator::validateTripRequest(
    const std::string& tripId, const std::string& userId) {

    RequestValidation result;

    if (tripId.empty()) {
        result.errorCode = ErrorCode::FIELD_MISSING;
        result.errorMessage = "Trip chain ID cannot be empty";
        return result;
    }

    if (userId.empty()) {
        result.errorCode = ErrorCode::FIELD_MISSING;
        result.errorMessage = "User ID cannot be empty";
        return result;
    }

    return result;
}

bool RequestValidator::isValidFeedbackType(const std::string& type) {
    return type == "ACCEPTED" || type == "REJECTED" ||
           type == "MODIFIED" || type == "IGNORED";
}

bool RequestValidator::isValidClearScope(const std::string& scope) {
    return scope == "ALL" || scope == "EMU_ONLY" || scope == "SMK_ONLY" ||
           scope == "SKILL_ONLY" || scope == "SELECTIVE";
}

bool RequestValidator::isValidIndexType(const std::string& type) {
    return type == "ALL" || type == "FTS5" || type == "FAISS" || type == "FINGERPRINT";
}

} // namespace neuromem
