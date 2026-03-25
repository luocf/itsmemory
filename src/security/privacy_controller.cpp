#include "security/privacy_controller.h"

#include <functional>
#include <sstream>

#include "common/error_codes.h"
#include "common/logger.h"

namespace neuromem {

PrivacyController::PrivacyController(const Config& config) : config_(config) {}

DataClassification PrivacyController::classifyData(const std::string& dataType,
                                                     const std::string& userId) const {
    DataClassification classification;

    if (dataType == "emu" || dataType == "event_memory") {
        classification.level = PrivacyLevel::CONFIDENTIAL;
        classification.requiresEncryption = true;
        classification.requiresAuditLog = true;
        classification.retentionDays = 90;
    } else if (dataType == "smk" || dataType == "scene_memory") {
        classification.level = PrivacyLevel::CONFIDENTIAL;
        classification.requiresEncryption = true;
        classification.requiresAuditLog = true;
        classification.retentionDays = 180;
    } else if (dataType == "skill" || dataType == "skill_prototype") {
        classification.level = PrivacyLevel::INTERNAL;
        classification.requiresEncryption = true;
        classification.requiresAuditLog = false;
        classification.retentionDays = -1; // No expiry
    } else if (dataType == "profile" || dataType == "user_profile") {
        classification.level = PrivacyLevel::RESTRICTED;
        classification.requiresEncryption = true;
        classification.requiresAnonymization = true;
        classification.requiresAuditLog = true;
        classification.retentionDays = 365;
    } else if (dataType == "location" || dataType == "geo_cluster") {
        classification.level = PrivacyLevel::RESTRICTED;
        classification.requiresEncryption = true;
        classification.requiresAnonymization = true;
        classification.requiresAuditLog = true;
        classification.retentionDays = 30;
    } else if (dataType == "semantic" || dataType == "manual") {
        classification.level = PrivacyLevel::PUBLIC;
        classification.requiresEncryption = false;
        classification.requiresAuditLog = false;
        classification.retentionDays = -1;
    } else {
        classification.level = PrivacyLevel::CONFIDENTIAL;
        classification.requiresEncryption = true;
        classification.requiresAuditLog = true;
        classification.retentionDays = 90;
    }

    classification.regulation = "GDPR/CCPA/PIPL";
    return classification;
}

bool PrivacyController::isOperationAllowed(const std::string& operation,
                                            PrivacyLevel dataLevel) const {
    // All operations allowed on PUBLIC data
    if (dataLevel == PrivacyLevel::PUBLIC) return true;

    // RESTRICTED data: only read/delete allowed, no bulk export without anonymization
    if (dataLevel == PrivacyLevel::RESTRICTED) {
        if (operation == "bulk_export") return false;
        if (operation == "share") return false;
    }

    return true;
}

UserIdHash PrivacyController::anonymizeUserId(const UserId& userId) const {
    // FNV-1a hash for anonymization
    uint64_t hash = 14695981039346656037ULL;
    // Add salt for security
    std::string salted = "neuromem_salt_v3_" + userId;
    for (char ch : salted) {
        hash ^= static_cast<uint64_t>(ch);
        hash *= 1099511628211ULL;
    }

    char hashBuf[17];
    snprintf(hashBuf, sizeof(hashBuf), "%016llx", static_cast<unsigned long long>(hash));
    return std::string(hashBuf);
}

std::string PrivacyController::sanitizeForExport(const std::string& data) const {
    std::string sanitized = data;

    // Mask user_id values: "user_id":"<value>" → "user_id":"***"
    {
        const std::string userIdKey = "\"user_id\":\"";
        size_t pos = 0;
        while ((pos = sanitized.find(userIdKey, pos)) != std::string::npos) {
            size_t valueStart = pos + userIdKey.size();
            size_t valueEnd = sanitized.find('"', valueStart);
            if (valueEnd != std::string::npos && valueEnd > valueStart) {
                sanitized.replace(valueStart, valueEnd - valueStart, "***");
                pos = valueStart + 3;
            } else {
                pos = valueStart;
            }
        }
    }

    // Mask geo_cluster / location values: "geo_cluster":"<value>" → "geo_cluster":"***"
    for (const auto& key : {"\"geo_cluster\":\"", "\"location\":\"", "\"locationName\":\""}) {
        std::string keyStr(key);
        size_t pos = 0;
        while ((pos = sanitized.find(keyStr, pos)) != std::string::npos) {
            size_t valueStart = pos + keyStr.size();
            size_t valueEnd = sanitized.find('"', valueStart);
            if (valueEnd != std::string::npos && valueEnd > valueStart) {
                sanitized.replace(valueStart, valueEnd - valueStart, "***");
                pos = valueStart + 3;
            } else {
                pos = valueStart;
            }
        }
    }

    // Mask face_id values: "face_id":"<value>" → "face_id":"***"
    {
        const std::string faceIdKey = "\"face_id\":\"";
        size_t pos = 0;
        while ((pos = sanitized.find(faceIdKey, pos)) != std::string::npos) {
            size_t valueStart = pos + faceIdKey.size();
            size_t valueEnd = sanitized.find('"', valueStart);
            if (valueEnd != std::string::npos && valueEnd > valueStart) {
                sanitized.replace(valueStart, valueEnd - valueStart, "***");
                pos = valueStart + 3;
            } else {
                pos = valueStart;
            }
        }
    }

    return sanitized;
}

bool PrivacyController::hasUserConsent(const UserId& userId) const {
    // In production, check consent database
    // Default: assume consent granted (opt-in model)
    return !userId.empty();
}

ErrorCode PrivacyController::validateAccess(const UserId& requesterId,
                                              const UserId& dataOwnerId,
                                              const std::string& operation) const {
    // Self-access is always allowed
    if (requesterId == dataOwnerId) return ErrorCode::OK;

    // System operations (empty requester) are allowed
    if (requesterId.empty()) return ErrorCode::OK;

    // Cross-user access is not allowed
    NM_LOG_WARN("Access denied: user %s attempted to %s data of user %s",
                requesterId.c_str(), operation.c_str(), dataOwnerId.c_str());
    NM_AUDIT("ACCESS_DENIED", "requester=" + requesterId +
             " owner=" + dataOwnerId + " op=" + operation);

    return ErrorCode::PRIVACY_VIOLATION;
}

} // namespace neuromem
