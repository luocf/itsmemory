#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>

namespace neuromem {

enum class ErrorCode : int32_t {
    OK = 0,
    INVALID_UCO = 1,
    STORAGE_ERROR = 2,
    INDEX_CORRUPTED = 3,
    ENCRYPTION_ERROR = 4,
    TIMEOUT = 5,
    MEMORY_PRESSURE = 6,
    USER_NOT_FOUND = 7,
    PERMISSION_DENIED = 8,
    RATE_LIMITED = 9,
    INTERNAL_ERROR = 10,

    // Extended error codes
    SCHEMA_VALIDATION_FAILED = 100,
    FIELD_MISSING = 101,
    FIELD_OUT_OF_RANGE = 102,
    FINGERPRINT_COLLISION = 103,

    STATE_TRANSITION_INVALID = 200,
    STATE_MACHINE_ERROR = 201,
    CONSOLIDATION_FAILED = 202,
    SKILL_PROMOTION_FAILED = 203,

    RETRIEVAL_TIMEOUT = 300,
    RETRIEVAL_NO_RESULTS = 301,
    FUSION_ERROR = 302,
    COMPRESSION_ERROR = 303,

    HMAC_VERIFICATION_FAILED = 400,
    KEY_NOT_AVAILABLE = 401,
    DECRYPTION_FAILED = 402,
    AUDIT_LOG_FAILED = 403,

    EMU_NOT_FOUND = 404,
    PRIVACY_VIOLATION = 405,
    INVALID_FEEDBACK = 406,
    INVALID_STATE_TRANSITION = 407,

    TRIP_FLUSH_FAILED = 500,
    TRIP_FLUSH_TIMEOUT = 501,

    CLUSTERING_TIMEOUT = 600,
    CLUSTERING_FAILED = 601,

    INDEX_REBUILD_REQUIRED = 700,
    INDEX_REBUILD_IN_PROGRESS = 701,
};

// DTC (Diagnostic Trouble Code) mapping
enum class DiagnosticCode : int32_t {
    NM_E001_INDEX_REBUILD_REQUIRED = 1001,
    NM_E002_STORAGE_WRITE_FAILED = 1002,
    NM_E003_ENCRYPTION_KEY_MISSING = 1003,
    NM_E004_MEMORY_OVERFLOW = 1004,
    NM_E005_CLUSTERING_TIMEOUT = 1005,
    NM_E006_TRIP_FLUSH_FAILED = 1006,
    NM_E007_HMAC_VERIFICATION_FAILED = 1007,
    NM_E008_FAISS_INDEX_CORRUPTED = 1008,
    NM_E009_WATCHDOG_TIMEOUT = 1009,
    NM_E010_COMPLIANCE_VIOLATION = 1010,
};

enum class DiagnosticSeverity : int32_t {
    INFO = 0,
    WARNING = 1,
    ERROR = 2,
    CRITICAL = 3,
};

inline std::string errorCodeToString(ErrorCode code) {
    static const std::unordered_map<ErrorCode, std::string> errorMessages = {
        {ErrorCode::OK, "Success"},
        {ErrorCode::INVALID_UCO, "Invalid UCO: schema validation failed"},
        {ErrorCode::STORAGE_ERROR, "Storage read/write error"},
        {ErrorCode::INDEX_CORRUPTED, "Index corrupted, rebuild required"},
        {ErrorCode::ENCRYPTION_ERROR, "Encryption/decryption failed"},
        {ErrorCode::TIMEOUT, "Processing timeout"},
        {ErrorCode::MEMORY_PRESSURE, "Memory pressure, insufficient RAM"},
        {ErrorCode::USER_NOT_FOUND, "User not found"},
        {ErrorCode::PERMISSION_DENIED, "Permission denied"},
        {ErrorCode::RATE_LIMITED, "Request rate limited"},
        {ErrorCode::INTERNAL_ERROR, "Internal error"},
        {ErrorCode::SCHEMA_VALIDATION_FAILED, "UCO schema validation failed"},
        {ErrorCode::FIELD_MISSING, "Required UCO field missing"},
        {ErrorCode::FIELD_OUT_OF_RANGE, "UCO field value out of range"},
        {ErrorCode::FINGERPRINT_COLLISION, "Context fingerprint collision detected"},
        {ErrorCode::STATE_TRANSITION_INVALID, "Invalid state transition"},
        {ErrorCode::STATE_MACHINE_ERROR, "State machine error"},
        {ErrorCode::CONSOLIDATION_FAILED, "Memory consolidation failed"},
        {ErrorCode::SKILL_PROMOTION_FAILED, "Skill promotion failed"},
        {ErrorCode::RETRIEVAL_TIMEOUT, "Retrieval timeout"},
        {ErrorCode::RETRIEVAL_NO_RESULTS, "No retrieval results found"},
        {ErrorCode::FUSION_ERROR, "Retrieval fusion error"},
        {ErrorCode::COMPRESSION_ERROR, "Context compression error"},
        {ErrorCode::HMAC_VERIFICATION_FAILED, "HMAC verification failed"},
        {ErrorCode::KEY_NOT_AVAILABLE, "Encryption key not available"},
        {ErrorCode::DECRYPTION_FAILED, "Decryption failed"},
        {ErrorCode::AUDIT_LOG_FAILED, "Audit log write failed"},
        {ErrorCode::EMU_NOT_FOUND, "EMU not found"},
        {ErrorCode::PRIVACY_VIOLATION, "Privacy policy violation"},
        {ErrorCode::INVALID_FEEDBACK, "Invalid feedback type"},
        {ErrorCode::INVALID_STATE_TRANSITION, "Invalid state transition"},
        {ErrorCode::TRIP_FLUSH_FAILED, "Trip flush failed"},
        {ErrorCode::TRIP_FLUSH_TIMEOUT, "Trip flush timeout"},
        {ErrorCode::CLUSTERING_TIMEOUT, "DBSCAN clustering timeout"},
        {ErrorCode::CLUSTERING_FAILED, "DBSCAN clustering failed"},
        {ErrorCode::INDEX_REBUILD_REQUIRED, "Index rebuild required"},
        {ErrorCode::INDEX_REBUILD_IN_PROGRESS, "Index rebuild in progress"},
    };

    auto iterator = errorMessages.find(code);
    if (iterator != errorMessages.end()) {
        return iterator->second;
    }
    return "Unknown error code: " + std::to_string(static_cast<int32_t>(code));
}

inline DiagnosticSeverity getDiagnosticSeverity(DiagnosticCode code) {
    switch (code) {
        case DiagnosticCode::NM_E001_INDEX_REBUILD_REQUIRED:
        case DiagnosticCode::NM_E005_CLUSTERING_TIMEOUT:
        case DiagnosticCode::NM_E006_TRIP_FLUSH_FAILED:
            return DiagnosticSeverity::WARNING;

        case DiagnosticCode::NM_E002_STORAGE_WRITE_FAILED:
        case DiagnosticCode::NM_E004_MEMORY_OVERFLOW:
        case DiagnosticCode::NM_E008_FAISS_INDEX_CORRUPTED:
            return DiagnosticSeverity::ERROR;

        case DiagnosticCode::NM_E003_ENCRYPTION_KEY_MISSING:
        case DiagnosticCode::NM_E007_HMAC_VERIFICATION_FAILED:
        case DiagnosticCode::NM_E009_WATCHDOG_TIMEOUT:
        case DiagnosticCode::NM_E010_COMPLIANCE_VIOLATION:
            return DiagnosticSeverity::CRITICAL;
    }
    return DiagnosticSeverity::INFO;
}

inline std::string diagnosticCodeToString(DiagnosticCode code) {
    static const std::unordered_map<DiagnosticCode, std::string> dtcMessages = {
        {DiagnosticCode::NM_E001_INDEX_REBUILD_REQUIRED, "NM_E001: Index rebuild required"},
        {DiagnosticCode::NM_E002_STORAGE_WRITE_FAILED, "NM_E002: Storage write failed"},
        {DiagnosticCode::NM_E003_ENCRYPTION_KEY_MISSING, "NM_E003: Encryption key missing"},
        {DiagnosticCode::NM_E004_MEMORY_OVERFLOW, "NM_E004: Memory overflow"},
        {DiagnosticCode::NM_E005_CLUSTERING_TIMEOUT, "NM_E005: Clustering timeout"},
        {DiagnosticCode::NM_E006_TRIP_FLUSH_FAILED, "NM_E006: Trip flush failed"},
        {DiagnosticCode::NM_E007_HMAC_VERIFICATION_FAILED, "NM_E007: HMAC verification failed"},
        {DiagnosticCode::NM_E008_FAISS_INDEX_CORRUPTED, "NM_E008: FAISS index corrupted"},
        {DiagnosticCode::NM_E009_WATCHDOG_TIMEOUT, "NM_E009: Watchdog timeout"},
        {DiagnosticCode::NM_E010_COMPLIANCE_VIOLATION, "NM_E010: Compliance violation"},
    };

    auto iterator = dtcMessages.find(code);
    if (iterator != dtcMessages.end()) {
        return iterator->second;
    }
    return "Unknown DTC: " + std::to_string(static_cast<int32_t>(code));
}

} // namespace neuromem
