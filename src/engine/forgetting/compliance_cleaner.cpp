#include "engine/forgetting/compliance_cleaner.h"

#include "common/logger.h"
#include "common/timer.h"

namespace neuromem {

ComplianceCleaner::ComplianceCleaner(const Config& config) : config_(config) {}

ComplianceCleanResult ComplianceCleaner::clearUserData(
    const UserId& userId, const StorageCallbacks& callbacks) {

    ScopedTimer timer("ComplianceCleaner::clearUserData");
    ComplianceCleanResult result;
    result.regulation = "GDPR/CCPA/PIPL";

    NM_LOG_INFO("Compliance: clearing all data for user %s", userId.c_str());
    NM_AUDIT("COMPLIANCE_CLEAR_START", "user=" + userId);

    // Delete all EMUs
    if (callbacks.getUserEmuIds && callbacks.deleteEmu) {
        auto emuIds = callbacks.getUserEmuIds(userId);
        for (const auto& emuId : emuIds) {
            auto err = callbacks.deleteEmu(emuId);
            if (err == ErrorCode::OK) {
                result.emusDeleted++;
            } else {
                NM_LOG_ERROR("Failed to delete EMU %s: %s",
                             emuId.c_str(), errorCodeToString(err).c_str());
            }
        }
    }

    // Delete all SMKs
    if (callbacks.getUserSmkIds && callbacks.deleteSmk) {
        auto smkIds = callbacks.getUserSmkIds(userId);
        for (const auto& smkId : smkIds) {
            auto err = callbacks.deleteSmk(smkId);
            if (err == ErrorCode::OK) {
                result.smksDeleted++;
            } else {
                NM_LOG_ERROR("Failed to delete SMK %s: %s",
                             smkId.c_str(), errorCodeToString(err).c_str());
            }
        }
    }

    // Delete all Skills
    if (callbacks.getUserSkillIds && callbacks.deleteSkill) {
        auto skillIds = callbacks.getUserSkillIds(userId);
        for (const auto& skillId : skillIds) {
            auto err = callbacks.deleteSkill(skillId);
            if (err == ErrorCode::OK) {
                result.skillsDeleted++;
            } else {
                NM_LOG_ERROR("Failed to delete Skill %s: %s",
                             skillId.c_str(), errorCodeToString(err).c_str());
            }
        }
    }

    // Delete user profile
    if (callbacks.deleteProfile) {
        auto err = callbacks.deleteProfile(userId);
        if (err == ErrorCode::OK) {
            result.profilesDeleted++;
        }
    }

    result.auditLogsWritten = 1;

    NM_LOG_INFO("Compliance clear completed: %d EMUs, %d SMKs, %d Skills, %d Profiles deleted",
                result.emusDeleted, result.smksDeleted,
                result.skillsDeleted, result.profilesDeleted);

    NM_AUDIT("COMPLIANCE_CLEAR_DONE",
             "user=" + userId +
             " emus=" + std::to_string(result.emusDeleted) +
             " smks=" + std::to_string(result.smksDeleted) +
             " skills=" + std::to_string(result.skillsDeleted));

    return result;
}

ComplianceCleanResult ComplianceCleaner::clearEmusByIds(
    const std::vector<EmuId>& emuIds, const DeleteEmuFn& deleteEmu) {

    ComplianceCleanResult result;
    result.regulation = "User-initiated";

    for (const auto& emuId : emuIds) {
        auto err = deleteEmu(emuId);
        if (err == ErrorCode::OK) {
            result.emusDeleted++;
        }
    }

    NM_AUDIT("SELECTIVE_CLEAR", "emus_deleted=" + std::to_string(result.emusDeleted));
    return result;
}

ComplianceCleanResult ComplianceCleaner::autoExpire(
    const std::vector<EmuId>& expiredEmuIds,
    const std::vector<SmkId>& expiredSmkIds,
    const DeleteEmuFn& deleteEmu,
    const DeleteSmkFn& deleteSmk) {

    ComplianceCleanResult result;
    result.regulation = "Auto-expire";

    if (!isAutoExpireEnabled()) {
        NM_LOG_DEBUG("Auto-expire is disabled");
        return result;
    }

    for (const auto& emuId : expiredEmuIds) {
        auto err = deleteEmu(emuId);
        if (err == ErrorCode::OK) {
            result.emusDeleted++;
        }
    }

    for (const auto& smkId : expiredSmkIds) {
        auto err = deleteSmk(smkId);
        if (err == ErrorCode::OK) {
            result.smksDeleted++;
        }
    }

    if (result.emusDeleted > 0 || result.smksDeleted > 0) {
        NM_LOG_INFO("Auto-expire: %d EMUs, %d SMKs expired",
                    result.emusDeleted, result.smksDeleted);
        NM_AUDIT("AUTO_EXPIRE",
                 "emus=" + std::to_string(result.emusDeleted) +
                 " smks=" + std::to_string(result.smksDeleted));
    }

    return result;
}

DataExport ComplianceCleaner::exportUserData(const UserId& userId,
                                               const std::string& userData) const {
    DataExport exportResult;
    exportResult.userId = userId;
    exportResult.exportFormat = "JSON";
    exportResult.exportData = userData;
    exportResult.exportTime = std::chrono::system_clock::now();
    exportResult.anonymized = false;

    NM_LOG_INFO("Data export for user %s: %zu bytes",
                userId.c_str(), userData.size());
    NM_AUDIT("DATA_EXPORT", "user=" + userId + " size=" + std::to_string(userData.size()));

    return exportResult;
}

bool ComplianceCleaner::isAutoExpireEnabled() const {
    return config_.security.complianceAutoExpire;
}

} // namespace neuromem
