#include "core/long_term_memory/smk_store.h"

#include <sqlite3.h>
#include <chrono>
#include <sstream>

#include "common/logger.h"
#include "common/metrics.h"
#include "common/timer.h"

namespace neuromem {

namespace {

std::string timestampToStr(Timestamp ts) {
    auto timeT = std::chrono::system_clock::to_time_t(ts);
    std::tm localTime{};
    gmtime_r(&timeT, &localTime);
    char buffer[32];
    snprintf(buffer, sizeof(buffer), "%04d-%02d-%02dT%02d:%02d:%02dZ",
             localTime.tm_year + 1900, localTime.tm_mon + 1, localTime.tm_mday,
             localTime.tm_hour, localTime.tm_min, localTime.tm_sec);
    return std::string(buffer);
}

Timestamp strToTimestamp(const std::string& str) {
    if (str.empty()) return {};
    std::tm tm{};
    sscanf(str.c_str(), "%d-%d-%dT%d:%d:%dZ",
           &tm.tm_year, &tm.tm_mon, &tm.tm_mday,
           &tm.tm_hour, &tm.tm_min, &tm.tm_sec);
    tm.tm_year -= 1900;
    tm.tm_mon -= 1;
    return std::chrono::system_clock::from_time_t(timegm(&tm));
}

const char* colText(sqlite3_stmt* stmt, int col) {
    auto text = sqlite3_column_text(stmt, col);
    return text ? reinterpret_cast<const char*>(text) : "";
}

} // anonymous namespace

struct SmkStore::Impl {
    sqlite3* database = nullptr;
    std::string databasePath;
};

SmkStore::SmkStore(const Config& config)
    : config_(config)
    , impl_(std::make_unique<Impl>()) {
    impl_->databasePath = config.general.dataDir + "/indexes/smk_store.db";
}

SmkStore::~SmkStore() {
    shutdown();
}

ErrorCode SmkStore::initialize() {
    int result = sqlite3_open(impl_->databasePath.c_str(), &impl_->database);
    if (result != SQLITE_OK) {
        NM_LOG_ERROR("Failed to open SMK database: %s", sqlite3_errmsg(impl_->database));
        return ErrorCode::STORAGE_ERROR;
    }

    sqlite3_exec(impl_->database, "PRAGMA journal_mode=WAL;", nullptr, nullptr, nullptr);
    sqlite3_exec(impl_->database, "PRAGMA synchronous=NORMAL;", nullptr, nullptr, nullptr);

    return createTables();
}

void SmkStore::shutdown() {
    if (impl_->database) {
        sqlite3_close(impl_->database);
        impl_->database = nullptr;
    }
}

ErrorCode SmkStore::createTables() {
    const char* sql = R"SQL(
        CREATE TABLE IF NOT EXISTS smk (
            smk_id TEXT PRIMARY KEY,
            scene_type INTEGER NOT NULL,
            summary TEXT NOT NULL,
            pattern TEXT NOT NULL,
            action_sequence TEXT NOT NULL,
            emu_ids TEXT,
            engram_strength REAL NOT NULL DEFAULT 0.5,
            success_rate REAL NOT NULL DEFAULT 0.0,
            trigger_count INTEGER NOT NULL DEFAULT 0,
            last_updated TEXT NOT NULL,
            user_id_hash TEXT NOT NULL
        );
        CREATE INDEX IF NOT EXISTS idx_smk_scene_type ON smk(scene_type);
        CREATE INDEX IF NOT EXISTS idx_smk_user ON smk(user_id_hash);
        CREATE INDEX IF NOT EXISTS idx_smk_strength ON smk(engram_strength);
    )SQL";

    char* errorMessage = nullptr;
    int result = sqlite3_exec(impl_->database, sql, nullptr, nullptr, &errorMessage);
    if (result != SQLITE_OK) {
        NM_LOG_ERROR("Failed to create SMK tables: %s", errorMessage);
        sqlite3_free(errorMessage);
        return ErrorCode::STORAGE_ERROR;
    }
    return ErrorCode::OK;
}

ErrorCode SmkStore::save(const SceneMemory& smk) {
    const char* sql = R"SQL(
        INSERT OR REPLACE INTO smk
        (smk_id, scene_type, summary, pattern, action_sequence, emu_ids,
         engram_strength, success_rate, trigger_count, last_updated, user_id_hash)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?);
    )SQL";

    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);

    std::string patternJson = serializePattern(smk.pattern);
    std::string actionsJson = serializeActionSequence(smk.actionSequence);
    std::string lastUpdatedStr = timestampToStr(smk.lastUpdated);

    // Serialize EMU IDs
    std::string emuIdsStr;
    for (size_t i = 0; i < smk.emuIds.size(); ++i) {
        if (i > 0) emuIdsStr += ",";
        emuIdsStr += smk.emuIds[i];
    }

    sqlite3_bind_text(stmt, 1, smk.smkId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 2, static_cast<int>(smk.sceneType));
    sqlite3_bind_text(stmt, 3, smk.summary.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, patternJson.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 5, actionsJson.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 6, emuIdsStr.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 7, smk.engramStrength);
    sqlite3_bind_double(stmt, 8, smk.successRate);
    sqlite3_bind_int(stmt, 9, smk.triggerCount);
    sqlite3_bind_text(stmt, 10, lastUpdatedStr.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 11, smk.userIdHash.c_str(), -1, SQLITE_TRANSIENT);

    int result = sqlite3_step(stmt);
    sqlite3_finalize(stmt);

    if (result != SQLITE_DONE) {
        NM_LOG_ERROR("Failed to save SMK %s: %s", smk.smkId.c_str(), sqlite3_errmsg(impl_->database));
        return ErrorCode::STORAGE_ERROR;
    }

    Metrics::instance().incrementCounter(Metrics::SMK_FORMED_COUNT);
    NM_LOG_DEBUG("Saved SMK: %s (type=%d, strength=%.2f)", smk.smkId.c_str(),
                 static_cast<int>(smk.sceneType), smk.engramStrength);
    return ErrorCode::OK;
}

SceneMemory SmkStore::rowToSmk(void* stmtPtr) {
    auto* stmt = static_cast<sqlite3_stmt*>(stmtPtr);
    SceneMemory smk;

    smk.smkId = colText(stmt, 0);
    smk.sceneType = static_cast<SceneType>(sqlite3_column_int(stmt, 1));
    smk.summary = colText(stmt, 2);
    smk.pattern = deserializePattern(colText(stmt, 3));
    smk.actionSequence = deserializeActionSequence(colText(stmt, 4));

    std::string emuIdsStr = colText(stmt, 5);
    if (!emuIdsStr.empty()) {
        std::istringstream stream(emuIdsStr);
        std::string id;
        while (std::getline(stream, id, ',')) {
            if (!id.empty()) smk.emuIds.push_back(id);
        }
    }

    smk.engramStrength = static_cast<float>(sqlite3_column_double(stmt, 6));
    smk.successRate = static_cast<float>(sqlite3_column_double(stmt, 7));
    smk.triggerCount = sqlite3_column_int(stmt, 8);
    smk.lastUpdated = strToTimestamp(colText(stmt, 9));
    smk.userIdHash = colText(stmt, 10);

    return smk;
}

std::optional<SceneMemory> SmkStore::findById(const SmkId& smkId) {
    const char* sql = "SELECT * FROM smk WHERE smk_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, smkId.c_str(), -1, SQLITE_TRANSIENT);

    std::optional<SceneMemory> result;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        result = rowToSmk(stmt);
    }
    sqlite3_finalize(stmt);
    return result;
}

std::vector<SceneMemory> SmkStore::query(const SmkQueryFilter& filter) {
    // Build parameterized query to prevent SQL injection
    std::string sql = "SELECT * FROM smk WHERE 1=1";

    if (filter.sceneType) {
        sql += " AND scene_type = ?";
    }
    if (filter.userIdHash) {
        sql += " AND user_id_hash = ?";
    }
    if (filter.minStrength) {
        sql += " AND engram_strength >= ?";
    }
    if (filter.minSuccessRate) {
        sql += " AND success_rate >= ?";
    }

    sql += " ORDER BY engram_strength DESC LIMIT ?;";

    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(impl_->database, sql.c_str(), -1, &stmt, nullptr);
    if (rc != SQLITE_OK) {
        NM_LOG_ERROR("Failed to prepare SMK query: %s", sqlite3_errmsg(impl_->database));
        return {};
    }

    // Bind parameters in the same order as the WHERE clauses above
    int paramIndex = 1;
    if (filter.sceneType) {
        sqlite3_bind_int(stmt, paramIndex++, static_cast<int>(*filter.sceneType));
    }
    if (filter.userIdHash) {
        sqlite3_bind_text(stmt, paramIndex++, filter.userIdHash->c_str(), -1, SQLITE_TRANSIENT);
    }
    if (filter.minStrength) {
        sqlite3_bind_double(stmt, paramIndex++, static_cast<double>(*filter.minStrength));
    }
    if (filter.minSuccessRate) {
        sqlite3_bind_double(stmt, paramIndex++, static_cast<double>(*filter.minSuccessRate));
    }
    sqlite3_bind_int(stmt, paramIndex, filter.limit);

    std::vector<SceneMemory> results;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        results.push_back(rowToSmk(stmt));
    }
    sqlite3_finalize(stmt);
    return results;
}

ErrorCode SmkStore::update(const SceneMemory& smk) {
    return save(smk);
}

ErrorCode SmkStore::remove(const SmkId& smkId) {
    const char* sql = "DELETE FROM smk WHERE smk_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, smkId.c_str(), -1, SQLITE_TRANSIENT);
    int result = sqlite3_step(stmt);
    sqlite3_finalize(stmt);

    if (result != SQLITE_DONE) return ErrorCode::STORAGE_ERROR;
    NM_AUDIT("SMK_DELETED", "smk_id=" + smkId);
    return ErrorCode::OK;
}

ErrorCode SmkStore::removeByUser(const UserIdHash& userIdHash) {
    const char* sql = "DELETE FROM smk WHERE user_id_hash = ?;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, userIdHash.c_str(), -1, SQLITE_TRANSIENT);
    int result = sqlite3_step(stmt);
    sqlite3_finalize(stmt);

    if (result != SQLITE_DONE) return ErrorCode::STORAGE_ERROR;
    NM_AUDIT("SMK_USER_DELETE", "user=" + userIdHash);
    return ErrorCode::OK;
}

std::vector<SceneMemory> SmkStore::findBySceneType(SceneType type, int32_t limit) {
    SmkQueryFilter filter;
    filter.sceneType = type;
    filter.limit = limit;
    return query(filter);
}

std::vector<SceneMemory> SmkStore::findActiveScenes(float minStrength) {
    SmkQueryFilter filter;
    filter.minStrength = minStrength;
    return query(filter);
}

std::vector<SceneMemory> SmkStore::findPromotionCandidates(float minSuccessRate, int32_t minTriggerCount) {
    std::string sql = "SELECT * FROM smk WHERE success_rate >= ? AND trigger_count >= ? ORDER BY success_rate DESC;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql.c_str(), -1, &stmt, nullptr);
    sqlite3_bind_double(stmt, 1, minSuccessRate);
    sqlite3_bind_int(stmt, 2, minTriggerCount);

    std::vector<SceneMemory> results;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        results.push_back(rowToSmk(stmt));
    }
    sqlite3_finalize(stmt);
    return results;
}

int64_t SmkStore::totalCount() {
    const char* sql = "SELECT COUNT(*) FROM smk;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    int64_t count = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        count = sqlite3_column_int64(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return count;
}

ErrorCode SmkStore::updateStrength(const SmkId& smkId, Strength newStrength) {
    newStrength = clampStrength(newStrength);
    const char* sql = "UPDATE smk SET engram_strength = ?, last_updated = ? WHERE smk_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    sqlite3_bind_double(stmt, 1, newStrength);
    std::string now = timestampToStr(std::chrono::system_clock::now());
    sqlite3_bind_text(stmt, 2, now.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, smkId.c_str(), -1, SQLITE_TRANSIENT);
    int result = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return (result == SQLITE_DONE) ? ErrorCode::OK : ErrorCode::STORAGE_ERROR;
}

ErrorCode SmkStore::updateSuccessRate(const SmkId& smkId, float newRate) {
    const char* sql = "UPDATE smk SET success_rate = ?, last_updated = ? WHERE smk_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    sqlite3_bind_double(stmt, 1, newRate);
    std::string now = timestampToStr(std::chrono::system_clock::now());
    sqlite3_bind_text(stmt, 2, now.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, smkId.c_str(), -1, SQLITE_TRANSIENT);
    int result = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return (result == SQLITE_DONE) ? ErrorCode::OK : ErrorCode::STORAGE_ERROR;
}

ErrorCode SmkStore::incrementTriggerCount(const SmkId& smkId) {
    const char* sql = "UPDATE smk SET trigger_count = trigger_count + 1, last_updated = ? WHERE smk_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    std::string now = timestampToStr(std::chrono::system_clock::now());
    sqlite3_bind_text(stmt, 1, now.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, smkId.c_str(), -1, SQLITE_TRANSIENT);
    int result = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return (result == SQLITE_DONE) ? ErrorCode::OK : ErrorCode::STORAGE_ERROR;
}

std::string SmkStore::serializePattern(const ScenePattern& pattern) {
    std::ostringstream json;
    json << "{";
    json << "\"typicalTimeBin\":" << static_cast<int>(pattern.typicalTimeBin);
    json << ",\"typicalDayType\":" << static_cast<int>(pattern.typicalDayType);
    json << ",\"typicalGeoCluster\":\"" << pattern.typicalGeoCluster << "\"";
    json << ",\"typicalPassengerCount\":" << pattern.typicalPassengerCount;
    json << ",\"typicalMood\":" << static_cast<int>(pattern.typicalMood);
    json << "}";
    return json.str();
}

ScenePattern SmkStore::deserializePattern(const std::string& json) {
    ScenePattern pattern;
    if (json.empty()) return pattern;

    // Helper to extract integer value for a given key
    auto extractInt = [&json](const std::string& key) -> int {
        auto pos = json.find("\"" + key + "\":");
        if (pos == std::string::npos) return 0;
        pos += key.size() + 3;
        return std::atoi(json.c_str() + pos);
    };

    pattern.typicalTimeBin = static_cast<TimeBin>(extractInt("typicalTimeBin"));
    pattern.typicalDayType = static_cast<DayType>(extractInt("typicalDayType"));
    pattern.typicalPassengerCount = extractInt("typicalPassengerCount");
    pattern.typicalMood = static_cast<DriverMood>(extractInt("typicalMood"));

    // Parse typicalGeoCluster string
    auto geoPos = json.find("\"typicalGeoCluster\":\"");
    if (geoPos != std::string::npos) {
        geoPos += 21;
        auto end = json.find("\"", geoPos);
        if (end != std::string::npos) {
            pattern.typicalGeoCluster = json.substr(geoPos, end - geoPos);
        }
    }

    return pattern;
}

std::string SmkStore::serializeActionSequence(const std::vector<SequencedAction>& actions) {
    std::ostringstream json;
    json << "[";
    for (size_t i = 0; i < actions.size(); ++i) {
        if (i > 0) json << ",";
        json << "{\"actionType\":\"" << actions[i].actionType << "\",\"value\":";

        if (auto* intVal = std::get_if<int32_t>(&actions[i].value)) {
            json << *intVal;
        } else if (auto* floatVal = std::get_if<float>(&actions[i].value)) {
            json << *floatVal;
        } else if (auto* strVal = std::get_if<std::string>(&actions[i].value)) {
            json << "\"" << *strVal << "\"";
        } else if (auto* boolVal = std::get_if<bool>(&actions[i].value)) {
            json << (*boolVal ? "true" : "false");
        }

        json << ",\"sequenceOrder\":" << actions[i].sequenceOrder
             << ",\"frequency\":" << actions[i].frequency << "}";
    }
    json << "]";
    return json.str();
}

std::vector<SequencedAction> SmkStore::deserializeActionSequence(const std::string& json) {
    std::vector<SequencedAction> actions;
    if (json.empty() || json == "[]") return actions;

    // Simple parsing: find each {...} block
    size_t pos = 0;
    while (pos < json.size()) {
        auto start = json.find("{", pos);
        if (start == std::string::npos) break;
        auto end = json.find("}", start);
        if (end == std::string::npos) break;

        std::string block = json.substr(start, end - start + 1);
        SequencedAction action;

        // Extract actionType
        auto atPos = block.find("\"actionType\":\"");
        if (atPos != std::string::npos) {
            atPos += 14;
            auto atEnd = block.find("\"", atPos);
            if (atEnd != std::string::npos) {
                action.actionType = block.substr(atPos, atEnd - atPos);
            }
        }

        // Extract sequenceOrder
        auto soPos = block.find("\"sequenceOrder\":");
        if (soPos != std::string::npos) {
            soPos += 16;
            action.sequenceOrder = std::atoi(block.c_str() + soPos);
        }

        // Extract frequency
        auto frPos = block.find("\"frequency\":");
        if (frPos != std::string::npos) {
            frPos += 12;
            action.frequency = static_cast<float>(std::atof(block.c_str() + frPos));
        }

        // Extract value
        auto valPos = block.find("\"value\":");
        if (valPos != std::string::npos) {
            valPos += 8;
            if (block[valPos] == '"') {
                auto valEnd = block.find("\"", valPos + 1);
                action.value = block.substr(valPos + 1, valEnd - valPos - 1);
            } else {
                std::string numStr;
                for (size_t i = valPos; i < block.size() && (isdigit(block[i]) || block[i] == '.' || block[i] == '-'); ++i) {
                    numStr += block[i];
                }
                if (numStr.find('.') != std::string::npos) {
                    action.value = std::stof(numStr);
                } else if (!numStr.empty()) {
                    action.value = std::stoi(numStr);
                }
            }
        }

        actions.push_back(action);
        pos = end + 1;
    }

    return actions;
}

} // namespace neuromem
