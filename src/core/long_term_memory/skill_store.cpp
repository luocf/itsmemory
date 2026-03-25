#include "core/long_term_memory/skill_store.h"

#include <sqlite3.h>
#include <chrono>

#include "common/logger.h"
#include "common/metrics.h"

namespace neuromem {

namespace {

std::string tsToStr(Timestamp ts) {
    auto timeT = std::chrono::system_clock::to_time_t(ts);
    std::tm localTime{};
    gmtime_r(&timeT, &localTime);
    char buffer[32];
    snprintf(buffer, sizeof(buffer), "%04d-%02d-%02dT%02d:%02d:%02dZ",
             localTime.tm_year + 1900, localTime.tm_mon + 1, localTime.tm_mday,
             localTime.tm_hour, localTime.tm_min, localTime.tm_sec);
    return std::string(buffer);
}

Timestamp strToTs(const std::string& str) {
    if (str.empty()) return {};
    std::tm tm{};
    sscanf(str.c_str(), "%d-%d-%dT%d:%d:%dZ",
           &tm.tm_year, &tm.tm_mon, &tm.tm_mday,
           &tm.tm_hour, &tm.tm_min, &tm.tm_sec);
    tm.tm_year -= 1900;
    tm.tm_mon -= 1;
    return std::chrono::system_clock::from_time_t(timegm(&tm));
}

const char* colTxt(sqlite3_stmt* stmt, int col) {
    auto text = sqlite3_column_text(stmt, col);
    return text ? reinterpret_cast<const char*>(text) : "";
}

} // anonymous namespace

struct SkillStore::Impl {
    sqlite3* database = nullptr;
    std::string databasePath;
};

SkillStore::SkillStore(const Config& config)
    : config_(config)
    , impl_(std::make_unique<Impl>()) {
    impl_->databasePath = config.general.dataDir + "/indexes/skill_store.db";
}

SkillStore::~SkillStore() {
    shutdown();
}

ErrorCode SkillStore::initialize() {
    int result = sqlite3_open(impl_->databasePath.c_str(), &impl_->database);
    if (result != SQLITE_OK) {
        NM_LOG_ERROR("Failed to open Skill database: %s", sqlite3_errmsg(impl_->database));
        return ErrorCode::STORAGE_ERROR;
    }

    sqlite3_exec(impl_->database, "PRAGMA journal_mode=WAL;", nullptr, nullptr, nullptr);
    return createTables();
}

void SkillStore::shutdown() {
    if (impl_->database) {
        sqlite3_close(impl_->database);
        impl_->database = nullptr;
    }
}

ErrorCode SkillStore::createTables() {
    const char* sql = R"SQL(
        CREATE TABLE IF NOT EXISTS skill (
            skill_id TEXT PRIMARY KEY,
            source_smk_id TEXT NOT NULL,
            trigger_condition TEXT NOT NULL,
            action_type TEXT NOT NULL,
            action_value TEXT NOT NULL,
            confidence REAL NOT NULL DEFAULT 0.0,
            invocation_count INTEGER NOT NULL DEFAULT 0,
            last_invoked TEXT,
            promotion_success_rate REAL NOT NULL DEFAULT 0.0,
            promotion_trigger_count INTEGER NOT NULL DEFAULT 0,
            created_at TEXT NOT NULL,
            user_id_hash TEXT NOT NULL
        );
        CREATE INDEX IF NOT EXISTS idx_skill_trigger ON skill(trigger_condition);
        CREATE INDEX IF NOT EXISTS idx_skill_user ON skill(user_id_hash);
        CREATE INDEX IF NOT EXISTS idx_skill_confidence ON skill(confidence);
    )SQL";

    char* errorMessage = nullptr;
    int result = sqlite3_exec(impl_->database, sql, nullptr, nullptr, &errorMessage);
    if (result != SQLITE_OK) {
        NM_LOG_ERROR("Failed to create skill tables: %s", errorMessage);
        sqlite3_free(errorMessage);
        return ErrorCode::STORAGE_ERROR;
    }
    return ErrorCode::OK;
}

ErrorCode SkillStore::save(const SkillPrototype& skill) {
    if (!impl_->database) {
        NM_LOG_ERROR("Cannot save skill %s: database not initialized", skill.skillId.c_str());
        return ErrorCode::STORAGE_ERROR;
    }

    const char* sql = R"SQL(
        INSERT OR REPLACE INTO skill
        (skill_id, source_smk_id, trigger_condition, action_type, action_value,
         confidence, invocation_count, last_invoked, promotion_success_rate,
         promotion_trigger_count, created_at, user_id_hash)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?);
    )SQL";

    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);

    // Serialize action value
    std::string actionValueStr;
    if (auto* intVal = std::get_if<int32_t>(&skill.actionValue)) {
        actionValueStr = std::to_string(*intVal);
    } else if (auto* floatVal = std::get_if<float>(&skill.actionValue)) {
        actionValueStr = std::to_string(*floatVal);
    } else if (auto* strVal = std::get_if<std::string>(&skill.actionValue)) {
        actionValueStr = *strVal;
    } else if (auto* boolVal = std::get_if<bool>(&skill.actionValue)) {
        actionValueStr = *boolVal ? "true" : "false";
    }

    std::string lastInvokedStr = tsToStr(skill.lastInvoked);
    std::string createdAtStr = tsToStr(skill.createdAt);

    sqlite3_bind_text(stmt, 1, skill.skillId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, skill.sourceSmkId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, skill.triggerCondition.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, skill.actionType.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 5, actionValueStr.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 6, skill.confidence);
    sqlite3_bind_int(stmt, 7, skill.invocationCount);
    sqlite3_bind_text(stmt, 8, lastInvokedStr.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 9, skill.promotionSuccessRate);
    sqlite3_bind_int(stmt, 10, skill.promotionTriggerCount);
    sqlite3_bind_text(stmt, 11, createdAtStr.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 12, skill.userIdHash.c_str(), -1, SQLITE_TRANSIENT);

    int result = sqlite3_step(stmt);
    sqlite3_finalize(stmt);

    if (result != SQLITE_DONE) {
        NM_LOG_ERROR("Failed to save skill %s: %s", skill.skillId.c_str(),
                     sqlite3_errmsg(impl_->database));
        return ErrorCode::STORAGE_ERROR;
    }

    Metrics::instance().incrementCounter(Metrics::SKILL_PROMOTED_COUNT);
    NM_LOG_INFO("Saved skill: %s (action=%s, confidence=%.2f)",
                skill.skillId.c_str(), skill.actionType.c_str(), skill.confidence);
    return ErrorCode::OK;
}

SkillPrototype SkillStore::rowToSkill(void* stmtPtr) {
    auto* stmt = static_cast<sqlite3_stmt*>(stmtPtr);
    SkillPrototype skill;

    skill.skillId = colTxt(stmt, 0);
    skill.sourceSmkId = colTxt(stmt, 1);
    skill.triggerCondition = colTxt(stmt, 2);
    skill.actionType = colTxt(stmt, 3);

    // Parse action value - try integer first, then string
    std::string valueStr = colTxt(stmt, 4);
    try {
        skill.actionValue = std::stoi(valueStr);
    } catch (...) {
        try {
            skill.actionValue = std::stof(valueStr);
        } catch (...) {
            if (valueStr == "true") skill.actionValue = true;
            else if (valueStr == "false") skill.actionValue = false;
            else skill.actionValue = valueStr;
        }
    }

    skill.confidence = static_cast<float>(sqlite3_column_double(stmt, 5));
    skill.invocationCount = sqlite3_column_int(stmt, 6);
    skill.lastInvoked = strToTs(colTxt(stmt, 7));
    skill.promotionSuccessRate = static_cast<float>(sqlite3_column_double(stmt, 8));
    skill.promotionTriggerCount = sqlite3_column_int(stmt, 9);
    skill.createdAt = strToTs(colTxt(stmt, 10));
    skill.userIdHash = colTxt(stmt, 11);

    return skill;
}

std::optional<SkillPrototype> SkillStore::findById(const SkillId& skillId) {
    const char* sql = "SELECT * FROM skill WHERE skill_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, skillId.c_str(), -1, SQLITE_TRANSIENT);

    std::optional<SkillPrototype> result;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        result = rowToSkill(stmt);
    }
    sqlite3_finalize(stmt);
    return result;
}

std::optional<SkillPrototype> SkillStore::findByFingerprint(const Fingerprint& fingerprint) {
    // Trigger condition contains the fingerprint pattern
    const char* sql = "SELECT * FROM skill WHERE trigger_condition = ? AND confidence >= ? ORDER BY confidence DESC LIMIT 1;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, fingerprint.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 2, config_.workingMemory.skillConfidenceThreshold);

    std::optional<SkillPrototype> result;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        result = rowToSkill(stmt);
    }
    sqlite3_finalize(stmt);
    return result;
}

std::vector<SkillPrototype> SkillStore::findByUser(const UserIdHash& userIdHash) {
    const char* sql = "SELECT * FROM skill WHERE user_id_hash = ? ORDER BY confidence DESC;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, userIdHash.c_str(), -1, SQLITE_TRANSIENT);

    std::vector<SkillPrototype> results;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        results.push_back(rowToSkill(stmt));
    }
    sqlite3_finalize(stmt);
    return results;
}

std::vector<SkillPrototype> SkillStore::findAll() {
    const char* sql = "SELECT * FROM skill ORDER BY confidence DESC;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);

    std::vector<SkillPrototype> results;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        results.push_back(rowToSkill(stmt));
    }
    sqlite3_finalize(stmt);
    return results;
}

ErrorCode SkillStore::update(const SkillPrototype& skill) {
    return save(skill);
}

ErrorCode SkillStore::remove(const SkillId& skillId) {
    const char* sql = "DELETE FROM skill WHERE skill_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, skillId.c_str(), -1, SQLITE_TRANSIENT);
    int result = sqlite3_step(stmt);
    sqlite3_finalize(stmt);

    if (result != SQLITE_DONE) return ErrorCode::STORAGE_ERROR;
    NM_AUDIT("SKILL_DELETED", "skill_id=" + skillId);
    return ErrorCode::OK;
}

ErrorCode SkillStore::removeByUser(const UserIdHash& userIdHash) {
    const char* sql = "DELETE FROM skill WHERE user_id_hash = ?;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, userIdHash.c_str(), -1, SQLITE_TRANSIENT);
    int result = sqlite3_step(stmt);
    sqlite3_finalize(stmt);

    if (result != SQLITE_DONE) return ErrorCode::STORAGE_ERROR;
    NM_AUDIT("SKILL_USER_DELETE", "user=" + userIdHash);
    return ErrorCode::OK;
}

std::optional<SkillPrototype> SkillStore::matchTrigger(const Fingerprint& fingerprint,
                                                        float minConfidence) {
    const char* sql = "SELECT * FROM skill WHERE trigger_condition = ? AND confidence >= ? ORDER BY confidence DESC LIMIT 1;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, fingerprint.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 2, minConfidence);

    std::optional<SkillPrototype> result;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        result = rowToSkill(stmt);
    }
    sqlite3_finalize(stmt);
    return result;
}

ErrorCode SkillStore::incrementInvocation(const SkillId& skillId) {
    std::string now = tsToStr(std::chrono::system_clock::now());
    const char* sql = "UPDATE skill SET invocation_count = invocation_count + 1, last_invoked = ? WHERE skill_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, now.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, skillId.c_str(), -1, SQLITE_TRANSIENT);
    int result = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return (result == SQLITE_DONE) ? ErrorCode::OK : ErrorCode::STORAGE_ERROR;
}

ErrorCode SkillStore::updateConfidence(const SkillId& skillId, Confidence newConfidence) {
    const char* sql = "UPDATE skill SET confidence = ? WHERE skill_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    sqlite3_bind_double(stmt, 1, newConfidence);
    sqlite3_bind_text(stmt, 2, skillId.c_str(), -1, SQLITE_TRANSIENT);
    int result = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return (result == SQLITE_DONE) ? ErrorCode::OK : ErrorCode::STORAGE_ERROR;
}

int64_t SkillStore::totalCount() {
    if (!impl_->database) return 0;
    const char* sql = "SELECT COUNT(*) FROM skill;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    int64_t count = 0;
    if (stmt && sqlite3_step(stmt) == SQLITE_ROW) {
        count = sqlite3_column_int64(stmt, 0);
    }
    if (stmt) sqlite3_finalize(stmt);
    return count;
}

} // namespace neuromem
