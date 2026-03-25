#pragma once

#include <string>
#include <vector>

#include "common/config.h"
#include "common/error_codes.h"
#include "common/types.h"

namespace neuromem {

// Compliance clean result
struct ComplianceCleanResult {
    int32_t emusDeleted = 0;
    int32_t smksDeleted = 0;
    int32_t skillsDeleted = 0;
    int32_t profilesDeleted = 0;
    int32_t indexEntriesRemoved = 0;
    int32_t auditLogsWritten = 0;
    float executionTimeMs = 0.0f;
    std::string regulation; // GDPR, CCPA, 个保法
};

// Data export for GDPR data portability
struct DataExport {
    std::string userId;
    std::string exportFormat = "JSON";
    std::string exportData;
    Timestamp exportTime;
    bool anonymized = false;
};

// Compliance Cleaner - handles regulatory data deletion and export
// Supports GDPR, CCPA, 个保法 (China PIPL)
class ComplianceCleaner {
public:
    explicit ComplianceCleaner(const Config& config);

    // User-initiated data clear (GDPR Article 17 - Right to Erasure)
    using DeleteEmuFn = std::function<ErrorCode(const EmuId&)>;
    using DeleteSmkFn = std::function<ErrorCode(const SmkId&)>;
    using DeleteSkillFn = std::function<ErrorCode(const SkillId&)>;
    using DeleteProfileFn = std::function<ErrorCode(const UserIdHash&)>;
    using GetUserEmuIdsFn = std::function<std::vector<EmuId>(const UserId&)>;
    using GetUserSmkIdsFn = std::function<std::vector<SmkId>(const UserId&)>;
    using GetUserSkillIdsFn = std::function<std::vector<SkillId>(const UserId&)>;

    struct StorageCallbacks {
        DeleteEmuFn deleteEmu;
        DeleteSmkFn deleteSmk;
        DeleteSkillFn deleteSkill;
        DeleteProfileFn deleteProfile;
        GetUserEmuIdsFn getUserEmuIds;
        GetUserSmkIdsFn getUserSmkIds;
        GetUserSkillIdsFn getUserSkillIds;
    };

    // Clear all data for a user
    ComplianceCleanResult clearUserData(const UserId& userId,
                                         const StorageCallbacks& callbacks);

    // Clear specific memory types
    ComplianceCleanResult clearEmusByIds(const std::vector<EmuId>& emuIds,
                                          const DeleteEmuFn& deleteEmu);

    // Auto-expire based on TTL policy
    ComplianceCleanResult autoExpire(const std::vector<EmuId>& expiredEmuIds,
                                      const std::vector<SmkId>& expiredSmkIds,
                                      const DeleteEmuFn& deleteEmu,
                                      const DeleteSmkFn& deleteSmk);

    // Export user data (GDPR Article 20 - Data Portability)
    DataExport exportUserData(const UserId& userId,
                               const std::string& userData) const;

    // Check if auto-expire is enabled
    bool isAutoExpireEnabled() const;

private:
    const Config& config_;
};

} // namespace neuromem
