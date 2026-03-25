#pragma once

#include <string>
#include <vector>

#include "common/config.h"
#include "common/error_codes.h"
#include "common/types.h"

namespace neuromem {

// Privacy level for data handling
enum class PrivacyLevel : int32_t {
    PUBLIC = 0,        // Non-sensitive (e.g., vehicle manual)
    INTERNAL = 1,      // Internal use (e.g., aggregated patterns)
    CONFIDENTIAL = 2,  // User-specific data (e.g., EMU, profile)
    RESTRICTED = 3,    // Highly sensitive (e.g., location history)
};

// Data classification result
struct DataClassification {
    PrivacyLevel level = PrivacyLevel::CONFIDENTIAL;
    bool requiresEncryption = true;
    bool requiresAnonymization = false;
    bool requiresAuditLog = true;
    int32_t retentionDays = 90;
    std::string regulation; // GDPR, CCPA, PIPL
};

// Privacy Controller - enforces privacy policies on all data operations
class PrivacyController {
public:
    explicit PrivacyController(const Config& config);

    // Classify data privacy level
    DataClassification classifyData(const std::string& dataType,
                                     const std::string& userId) const;

    // Check if operation is allowed
    bool isOperationAllowed(const std::string& operation,
                             PrivacyLevel dataLevel) const;

    // Anonymize user ID (one-way hash)
    UserIdHash anonymizeUserId(const UserId& userId) const;

    // Sanitize data for export (remove PII)
    std::string sanitizeForExport(const std::string& data) const;

    // Check consent status
    bool hasUserConsent(const UserId& userId) const;

    // Validate data access request
    ErrorCode validateAccess(const UserId& requesterId,
                              const UserId& dataOwnerId,
                              const std::string& operation) const;

private:
    [[maybe_unused]] const Config& config_;
};

} // namespace neuromem
