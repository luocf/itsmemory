#include "core/long_term_memory/emu_store.h"

#include <sqlite3.h>
#include <chrono>
#include <cstring>
#include <sstream>
#include <string>

#include "common/logger.h"
#include "common/metrics.h"
#include "common/timer.h"

namespace neuromem {

namespace {

// Timestamp helpers
std::string timestampToString(Timestamp ts) {
    auto timeT = std::chrono::system_clock::to_time_t(ts);
    std::tm localTime{};
    gmtime_r(&timeT, &localTime);
    char buffer[32];
    snprintf(buffer, sizeof(buffer), "%04d-%02d-%02dT%02d:%02d:%02dZ",
             localTime.tm_year + 1900, localTime.tm_mon + 1, localTime.tm_mday,
             localTime.tm_hour, localTime.tm_min, localTime.tm_sec);
    return std::string(buffer);
}

Timestamp stringToTimestamp(const std::string& str) {
    if (str.empty()) return {};
    std::tm tm{};
    sscanf(str.c_str(), "%d-%d-%dT%d:%d:%dZ",
           &tm.tm_year, &tm.tm_mon, &tm.tm_mday,
           &tm.tm_hour, &tm.tm_min, &tm.tm_sec);
    tm.tm_year -= 1900;
    tm.tm_mon -= 1;
    auto timeT = timegm(&tm);
    return std::chrono::system_clock::from_time_t(timeT);
}

const char* getColumnText(sqlite3_stmt* stmt, int col) {
    auto text = sqlite3_column_text(stmt, col);
    return text ? reinterpret_cast<const char*>(text) : "";
}

} // anonymous namespace

struct EmuStore::Impl {
    sqlite3* database = nullptr;
    std::string databasePath;
};

EmuStore::EmuStore(const Config& config)
    : config_(config)
    , impl_(std::make_unique<Impl>()) {
    impl_->databasePath = config.general.dataDir + "/indexes/emu_store.db";
}

EmuStore::~EmuStore() {
    shutdown();
}

ErrorCode EmuStore::initialize() {
    int result = sqlite3_open(impl_->databasePath.c_str(), &impl_->database);
    if (result != SQLITE_OK) {
        NM_LOG_ERROR("Failed to open EMU database: %s", sqlite3_errmsg(impl_->database));
        return ErrorCode::STORAGE_ERROR;
    }

    // Enable WAL mode for better concurrent read performance
    sqlite3_exec(impl_->database, "PRAGMA journal_mode=WAL;", nullptr, nullptr, nullptr);
    sqlite3_exec(impl_->database, "PRAGMA synchronous=NORMAL;", nullptr, nullptr, nullptr);
    sqlite3_exec(impl_->database, "PRAGMA cache_size=-8000;", nullptr, nullptr, nullptr);

    auto tableResult = createTables();
    if (tableResult != ErrorCode::OK) return tableResult;

    auto indexResult = createIndexes();
    if (indexResult != ErrorCode::OK) return indexResult;

    NM_LOG_INFO("EMU store initialized: %s", impl_->databasePath.c_str());
    return ErrorCode::OK;
}

void EmuStore::shutdown() {
    if (impl_->database) {
        sqlite3_close(impl_->database);
        impl_->database = nullptr;
        NM_LOG_INFO("%s", "EMU store shutdown");
    }
}

ErrorCode EmuStore::createTables() {
    const char* createEmuTable = R"SQL(
        CREATE TABLE IF NOT EXISTS emu (
            emu_id TEXT PRIMARY KEY,
            timestamp TEXT NOT NULL,
            trip_chain_id TEXT NOT NULL,
            user_id TEXT NOT NULL DEFAULT '',
            event_type INTEGER NOT NULL,
            context_fingerprint TEXT NOT NULL,
            context_snapshot TEXT NOT NULL,
            action_record TEXT NOT NULL,
            raw_text TEXT NOT NULL DEFAULT '',
            engram_strength REAL NOT NULL DEFAULT 0.5,
            state INTEGER NOT NULL DEFAULT 0,
            access_count INTEGER NOT NULL DEFAULT 0,
            last_access_time TEXT,
            created_time TEXT NOT NULL
        );
    )SQL";

    // FTS5 virtual table for keyword search
    const char* createFtsTable = R"SQL(
        CREATE VIRTUAL TABLE IF NOT EXISTS emu_fts USING fts5(
            emu_id,
            trip_chain_id,
            event_type_text,
            context_fingerprint,
            location_cluster,
            action_type,
            content='emu',
            content_rowid='rowid'
        );
    )SQL";

    // Triggers to keep FTS in sync
    const char* createInsertTrigger = R"SQL(
        CREATE TRIGGER IF NOT EXISTS emu_fts_insert AFTER INSERT ON emu BEGIN
            INSERT INTO emu_fts(rowid, emu_id, trip_chain_id, event_type_text,
                                context_fingerprint, location_cluster, action_type)
            VALUES (new.rowid, new.emu_id, new.trip_chain_id,
                    CAST(new.event_type AS TEXT), new.context_fingerprint,
                    json_extract(new.context_snapshot, '$.locationCluster'),
                    json_extract(new.action_record, '$.actionType'));
        END;
    )SQL";

    const char* createDeleteTrigger = R"SQL(
        CREATE TRIGGER IF NOT EXISTS emu_fts_delete AFTER DELETE ON emu BEGIN
            INSERT INTO emu_fts(emu_fts, rowid, emu_id, trip_chain_id,
                                event_type_text, context_fingerprint,
                                location_cluster, action_type)
            VALUES ('delete', old.rowid, old.emu_id, old.trip_chain_id,
                    CAST(old.event_type AS TEXT), old.context_fingerprint,
                    json_extract(old.context_snapshot, '$.locationCluster'),
                    json_extract(old.action_record, '$.actionType'));
        END;
    )SQL";

    char* errorMessage = nullptr;
    const char* statements[] = {createEmuTable, createFtsTable, createInsertTrigger, createDeleteTrigger};

    for (const auto* sql : statements) {
        int result = sqlite3_exec(impl_->database, sql, nullptr, nullptr, &errorMessage);
        if (result != SQLITE_OK) {
            NM_LOG_ERROR("Failed to create table: %s", errorMessage);
            sqlite3_free(errorMessage);
            return ErrorCode::STORAGE_ERROR;
        }
    }

    return ErrorCode::OK;
}

ErrorCode EmuStore::createIndexes() {
    const char* indexes[] = {
        "CREATE INDEX IF NOT EXISTS idx_emu_fingerprint ON emu(context_fingerprint);",
        "CREATE INDEX IF NOT EXISTS idx_emu_trip_chain ON emu(trip_chain_id);",
        // Robot-facing alias name for the same column (session_id ≡ trip_chain_id).
        "CREATE INDEX IF NOT EXISTS idx_emu_session_id ON emu(trip_chain_id);",
        "CREATE INDEX IF NOT EXISTS idx_emu_state ON emu(state);",
        "CREATE INDEX IF NOT EXISTS idx_emu_strength ON emu(engram_strength);",
        "CREATE INDEX IF NOT EXISTS idx_emu_timestamp ON emu(timestamp);",
        "CREATE INDEX IF NOT EXISTS idx_emu_event_type ON emu(event_type);",
        "CREATE INDEX IF NOT EXISTS idx_emu_state_strength ON emu(state, engram_strength);",
    };

    char* errorMessage = nullptr;
    for (const auto* sql : indexes) {
        int result = sqlite3_exec(impl_->database, sql, nullptr, nullptr, &errorMessage);
        if (result != SQLITE_OK) {
            NM_LOG_WARN("Failed to create index: %s", errorMessage);
            sqlite3_free(errorMessage);
        }
    }

    return ensureSessionIdDualWrite();
}

ErrorCode EmuStore::ensureSessionIdDualWrite() {
    char* errorMessage = nullptr;

    // Detect existing session_id column
    bool hasSessionCol = false;
    sqlite3_stmt* info = nullptr;
    if (sqlite3_prepare_v2(impl_->database, "PRAGMA table_info(emu);", -1, &info, nullptr) == SQLITE_OK) {
        while (sqlite3_step(info) == SQLITE_ROW) {
            const char* name = reinterpret_cast<const char*>(sqlite3_column_text(info, 1));
            if (name && std::string(name) == "session_id") {
                hasSessionCol = true;
                break;
            }
        }
        sqlite3_finalize(info);
    }
    if (!hasSessionCol) {
        if (sqlite3_exec(impl_->database, "ALTER TABLE emu ADD COLUMN session_id TEXT;",
                         nullptr, nullptr, &errorMessage) != SQLITE_OK) {
            NM_LOG_WARN("Failed to add emu.session_id: %s", errorMessage);
            sqlite3_free(errorMessage);
            errorMessage = nullptr;
        } else {
            NM_LOG_INFO("Added emu.session_id dual-write column");
        }
    }

    sqlite3_exec(impl_->database,
                 "UPDATE emu SET session_id = trip_chain_id "
                 "WHERE session_id IS NULL OR session_id = '';",
                 nullptr, nullptr, nullptr);
    sqlite3_exec(impl_->database,
                 "CREATE INDEX IF NOT EXISTS idx_emu_session_id_col ON emu(session_id);",
                 nullptr, nullptr, nullptr);

    // Keep session_id in sync for any writers that only touch trip_chain_id.
    sqlite3_exec(impl_->database, "DROP TRIGGER IF EXISTS emu_session_id_ai;", nullptr, nullptr, nullptr);
    sqlite3_exec(impl_->database, "DROP TRIGGER IF EXISTS emu_session_id_au;", nullptr, nullptr, nullptr);
    const char* trigIns = R"SQL(
        CREATE TRIGGER emu_session_id_ai AFTER INSERT ON emu
        WHEN NEW.session_id IS NULL OR NEW.session_id = ''
        BEGIN
            UPDATE emu SET session_id = NEW.trip_chain_id WHERE rowid = NEW.rowid;
        END;
    )SQL";
    const char* trigUpd = R"SQL(
        CREATE TRIGGER emu_session_id_au AFTER UPDATE OF trip_chain_id ON emu
        BEGIN
            UPDATE emu SET session_id = NEW.trip_chain_id WHERE rowid = NEW.rowid;
        END;
    )SQL";
    if (sqlite3_exec(impl_->database, trigIns, nullptr, nullptr, &errorMessage) != SQLITE_OK) {
        NM_LOG_WARN("emu_session_id_ai: %s", errorMessage);
        sqlite3_free(errorMessage);
        errorMessage = nullptr;
    }
    if (sqlite3_exec(impl_->database, trigUpd, nullptr, nullptr, &errorMessage) != SQLITE_OK) {
        NM_LOG_WARN("emu_session_id_au: %s", errorMessage);
        sqlite3_free(errorMessage);
        errorMessage = nullptr;
    }

    sqlite3_exec(impl_->database, "DROP VIEW IF EXISTS emu_by_session;", nullptr, nullptr, nullptr);
    const char* sessionView = R"SQL(
        CREATE VIEW emu_by_session AS
        SELECT emu_id, timestamp,
               COALESCE(NULLIF(session_id, ''), trip_chain_id) AS session_id,
               trip_chain_id,
               user_id, event_type, context_fingerprint, context_snapshot,
               action_record, raw_text, engram_strength, state, access_count,
               last_access_time, created_time
        FROM emu;
    )SQL";
    if (sqlite3_exec(impl_->database, sessionView, nullptr, nullptr, &errorMessage) != SQLITE_OK) {
        NM_LOG_WARN("Failed to create emu_by_session view: %s", errorMessage);
        sqlite3_free(errorMessage);
    }

    return ErrorCode::OK;
}

ErrorCode EmuStore::save(const EventMemoryUnit& emu) {
    ScopedTimer timer("EmuStore::save", 10);

    const char* sql = R"SQL(
        INSERT OR REPLACE INTO emu
        (emu_id, timestamp, trip_chain_id, session_id, user_id, event_type, context_fingerprint,
         context_snapshot, action_record, raw_text, engram_strength, state,
         access_count, last_access_time, created_time)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?);
    )SQL";

    sqlite3_stmt* stmt = nullptr;
    int result = sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    if (result != SQLITE_OK) {
        NM_LOG_ERROR("Failed to prepare save statement: %s", sqlite3_errmsg(impl_->database));
        return ErrorCode::STORAGE_ERROR;
    }

    std::string snapshotJson = serializeContextSnapshot(emu.contextSnapshot);
    std::string actionJson = serializeActionRecord(emu.action);
    std::string timestampStr = timestampToString(emu.timestamp);
    std::string createdTimeStr = timestampToString(emu.createdTime);
    std::string lastAccessTimeStr = timestampToString(emu.lastAccessTime);

    sqlite3_bind_text(stmt, 1, emu.emuId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, timestampStr.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, emu.tripChainId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, emu.tripChainId.c_str(), -1, SQLITE_TRANSIENT);  // session_id dual-write
    sqlite3_bind_text(stmt, 5, emu.userId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 6, static_cast<int>(emu.eventType));
    sqlite3_bind_text(stmt, 7, emu.contextFingerprint.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 8, snapshotJson.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 9, actionJson.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 10, emu.rawText.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 11, emu.engramStrength);
    sqlite3_bind_int(stmt, 12, static_cast<int>(emu.state));
    sqlite3_bind_int(stmt, 13, emu.accessCount);
    sqlite3_bind_text(stmt, 14, lastAccessTimeStr.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 15, createdTimeStr.c_str(), -1, SQLITE_TRANSIENT);

    result = sqlite3_step(stmt);
    sqlite3_finalize(stmt);

    if (result != SQLITE_DONE) {
        NM_LOG_ERROR("Failed to save EMU %s: %s", emu.emuId.c_str(), sqlite3_errmsg(impl_->database));
        return ErrorCode::STORAGE_ERROR;
    }

    Metrics::instance().incrementCounter(Metrics::EMU_CREATED_COUNT);
    NM_LOG_DEBUG("Saved EMU: %s (strength=%.2f, state=%s)",
                 emu.emuId.c_str(), emu.engramStrength,
                 memoryStateToString(emu.state).c_str());
    return ErrorCode::OK;
}

ErrorCode EmuStore::saveBatch(const std::vector<EventMemoryUnit>& emus) {
    sqlite3_exec(impl_->database, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);
    for (const auto& emu : emus) {
        auto result = save(emu);
        if (result != ErrorCode::OK) {
            sqlite3_exec(impl_->database, "ROLLBACK;", nullptr, nullptr, nullptr);
            return result;
        }
    }
    sqlite3_exec(impl_->database, "COMMIT;", nullptr, nullptr, nullptr);
    return ErrorCode::OK;
}

EventMemoryUnit EmuStore::rowToEmu(void* stmtPtr) {
    auto* stmt = static_cast<sqlite3_stmt*>(stmtPtr);
    EventMemoryUnit emu;

    emu.emuId = getColumnText(stmt, 0);
    emu.timestamp = stringToTimestamp(getColumnText(stmt, 1));
    emu.tripChainId = getColumnText(stmt, 2);
    emu.userId = getColumnText(stmt, 3);
    emu.eventType = static_cast<ParsedAction>(sqlite3_column_int(stmt, 4));
    emu.contextFingerprint = getColumnText(stmt, 5);
    emu.contextSnapshot = deserializeContextSnapshot(getColumnText(stmt, 6));
    emu.action = deserializeActionRecord(getColumnText(stmt, 7));
    emu.rawText = getColumnText(stmt, 8);
    emu.engramStrength = static_cast<float>(sqlite3_column_double(stmt, 9));
    emu.state = static_cast<MemoryState>(sqlite3_column_int(stmt, 10));
    emu.accessCount = sqlite3_column_int(stmt, 11);
    emu.lastAccessTime = stringToTimestamp(getColumnText(stmt, 12));
    emu.createdTime = stringToTimestamp(getColumnText(stmt, 13));

    return emu;
}

std::optional<EventMemoryUnit> EmuStore::findById(const EmuId& emuId) {
    const char* sql = "SELECT * FROM emu WHERE emu_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, emuId.c_str(), -1, SQLITE_TRANSIENT);

    std::optional<EventMemoryUnit> result;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        result = rowToEmu(stmt);
    }
    sqlite3_finalize(stmt);
    return result;
}

std::vector<EventMemoryUnit> EmuStore::query(const EmuQueryFilter& filter) {
    std::string sql = "SELECT * FROM emu WHERE 1=1";
    std::vector<std::string> params;

    if (filter.tripChainId) {
        sql += " AND trip_chain_id = ?";
        params.push_back(*filter.tripChainId);
    }
    if (filter.fingerprint) {
        sql += " AND context_fingerprint = ?";
        params.push_back(*filter.fingerprint);
    }
    if (filter.eventType) {
        sql += " AND event_type = " + std::to_string(static_cast<int>(*filter.eventType));
    }
    if (filter.state) {
        sql += " AND state = " + std::to_string(static_cast<int>(*filter.state));
    }
    if (filter.minStrength) {
        sql += " AND engram_strength >= " + std::to_string(*filter.minStrength);
    }
    if (filter.afterTimestamp) {
        sql += " AND timestamp >= ?";
        params.push_back(timestampToString(*filter.afterTimestamp));
    }
    if (filter.beforeTimestamp) {
        sql += " AND timestamp <= ?";
        params.push_back(timestampToString(*filter.beforeTimestamp));
    }

    if (filter.orderByStrengthDesc) {
        sql += " ORDER BY engram_strength DESC";
    } else {
        sql += " ORDER BY timestamp DESC";
    }

    sql += " LIMIT " + std::to_string(filter.limit) + ";";

    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql.c_str(), -1, &stmt, nullptr);

    for (size_t i = 0; i < params.size(); ++i) {
        sqlite3_bind_text(stmt, static_cast<int>(i + 1), params[i].c_str(), -1, SQLITE_TRANSIENT);
    }

    std::vector<EventMemoryUnit> results;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        results.push_back(rowToEmu(stmt));
    }
    sqlite3_finalize(stmt);
    return results;
}

ErrorCode EmuStore::update(const EventMemoryUnit& emu) {
    return save(emu); // INSERT OR REPLACE handles update
}

ErrorCode EmuStore::remove(const EmuId& emuId) {
    const char* sql = "DELETE FROM emu WHERE emu_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, emuId.c_str(), -1, SQLITE_TRANSIENT);
    int result = sqlite3_step(stmt);
    sqlite3_finalize(stmt);

    if (result != SQLITE_DONE) {
        return ErrorCode::STORAGE_ERROR;
    }
    NM_AUDIT("EMU_DELETED", "emu_id=" + emuId);
    return ErrorCode::OK;
}

ErrorCode EmuStore::removeBefore(Timestamp before) {
    const char* sql = "DELETE FROM emu WHERE timestamp < ?;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    std::string beforeStr = timestampToString(before);
    sqlite3_bind_text(stmt, 1, beforeStr.c_str(), -1, SQLITE_TRANSIENT);
    int result = sqlite3_step(stmt);
    int deletedCount = sqlite3_changes(impl_->database);
    sqlite3_finalize(stmt);

    if (result != SQLITE_DONE) {
        return ErrorCode::STORAGE_ERROR;
    }
    NM_AUDIT("EMU_BULK_DELETE", "before=" + beforeStr + " count=" + std::to_string(deletedCount));
    return ErrorCode::OK;
}

ErrorCode EmuStore::removeByUser(const UserIdHash& userIdHash) {
    const char* sql = "DELETE FROM emu WHERE user_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, userIdHash.c_str(), -1, SQLITE_TRANSIENT);
    int result = sqlite3_step(stmt);
    int deletedCount = sqlite3_changes(impl_->database);
    sqlite3_finalize(stmt);

    if (result != SQLITE_DONE) {
        return ErrorCode::STORAGE_ERROR;
    }
    NM_AUDIT("EMU_USER_DELETE", "user=" + userIdHash + " count=" + std::to_string(deletedCount));
    return ErrorCode::OK;
}

std::vector<EventMemoryUnit> EmuStore::findByFingerprint(const Fingerprint& fingerprint, int32_t limit) {
    EmuQueryFilter filter;
    filter.fingerprint = fingerprint;
    filter.limit = limit;
    return query(filter);
}

std::vector<EventMemoryUnit> EmuStore::findByTripChain(const TripChainId& tripChainId) {
    EmuQueryFilter filter;
    filter.tripChainId = tripChainId;
    filter.orderByStrengthDesc = false; // Order by time for trip chain
    return query(filter);
}

std::vector<EventMemoryUnit> EmuStore::findByState(MemoryState state, int32_t limit) {
    EmuQueryFilter filter;
    filter.state = state;
    filter.limit = limit;
    return query(filter);
}

std::vector<EventMemoryUnit> EmuStore::findDecayingMemories() {
    return findByState(MemoryState::DECAYING, 1000);
}

std::vector<EventMemoryUnit> EmuStore::findConsolidationCandidates(int32_t minCount) {
    // Find fingerprints that appear >= minCount times with high strength
    std::string sql = R"SQL(
        SELECT * FROM emu
        WHERE state IN (0, 1)
          AND engram_strength >= ?
          AND context_fingerprint IN (
              SELECT context_fingerprint FROM emu
              WHERE state IN (0, 1)
              GROUP BY context_fingerprint
              HAVING COUNT(*) >= ?
          )
        ORDER BY context_fingerprint, timestamp;
    )SQL";

    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql.c_str(), -1, &stmt, nullptr);
    sqlite3_bind_double(stmt, 1, config_.engramLifecycle.consolidationStrengthThreshold);
    sqlite3_bind_int(stmt, 2, minCount);

    std::vector<EventMemoryUnit> results;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        results.push_back(rowToEmu(stmt));
    }
    sqlite3_finalize(stmt);
    return results;
}

int64_t EmuStore::countByFingerprint(const Fingerprint& fingerprint) {
    const char* sql = "SELECT COUNT(*) FROM emu WHERE context_fingerprint = ?;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    sqlite3_bind_text(stmt, 1, fingerprint.c_str(), -1, SQLITE_TRANSIENT);

    int64_t count = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        count = sqlite3_column_int64(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return count;
}

int64_t EmuStore::totalCount() {
    const char* sql = "SELECT COUNT(*) FROM emu;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);

    int64_t count = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        count = sqlite3_column_int64(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return count;
}

ErrorCode EmuStore::updateState(const EmuId& emuId, MemoryState newState) {
    const char* sql = "UPDATE emu SET state = ? WHERE emu_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    sqlite3_bind_int(stmt, 1, static_cast<int>(newState));
    sqlite3_bind_text(stmt, 2, emuId.c_str(), -1, SQLITE_TRANSIENT);
    int result = sqlite3_step(stmt);
    sqlite3_finalize(stmt);

    if (result != SQLITE_DONE) return ErrorCode::STORAGE_ERROR;

    NM_AUDIT("STATE_TRANSITION", "emu_id=" + emuId + " new_state=" + memoryStateToString(newState));
    return ErrorCode::OK;
}

ErrorCode EmuStore::updateStrength(const EmuId& emuId, Strength newStrength) {
    newStrength = clampStrength(newStrength);
    const char* sql = "UPDATE emu SET engram_strength = ? WHERE emu_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    sqlite3_bind_double(stmt, 1, newStrength);
    sqlite3_bind_text(stmt, 2, emuId.c_str(), -1, SQLITE_TRANSIENT);
    int result = sqlite3_step(stmt);
    sqlite3_finalize(stmt);

    return (result == SQLITE_DONE) ? ErrorCode::OK : ErrorCode::STORAGE_ERROR;
}

ErrorCode EmuStore::updateStateAndStrength(const EmuId& emuId, MemoryState newState, Strength newStrength) {
    newStrength = clampStrength(newStrength);
    const char* sql = "UPDATE emu SET state = ?, engram_strength = ? WHERE emu_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);
    sqlite3_bind_int(stmt, 1, static_cast<int>(newState));
    sqlite3_bind_double(stmt, 2, newStrength);
    sqlite3_bind_text(stmt, 3, emuId.c_str(), -1, SQLITE_TRANSIENT);
    int result = sqlite3_step(stmt);
    sqlite3_finalize(stmt);

    if (result != SQLITE_DONE) return ErrorCode::STORAGE_ERROR;

    NM_AUDIT("STATE_STRENGTH_UPDATE",
             "emu_id=" + emuId + " state=" + memoryStateToString(newState) +
             " strength=" + std::to_string(newStrength));
    return ErrorCode::OK;
}

ErrorCode EmuStore::bulkUpdateStrength(const std::vector<EmuId>& emuIds, float strengthDelta) {
    sqlite3_exec(impl_->database, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);

    const char* sql = "UPDATE emu SET engram_strength = MAX(0.0, MIN(1.0, engram_strength + ?)) WHERE emu_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);

    for (const auto& emuId : emuIds) {
        sqlite3_reset(stmt);
        sqlite3_bind_double(stmt, 1, strengthDelta);
        sqlite3_bind_text(stmt, 2, emuId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt);
    }

    sqlite3_finalize(stmt);
    sqlite3_exec(impl_->database, "COMMIT;", nullptr, nullptr, nullptr);
    return ErrorCode::OK;
}

ErrorCode EmuStore::bulkUpdateState(const std::vector<EmuId>& emuIds, MemoryState newState) {
    sqlite3_exec(impl_->database, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);

    const char* sql = "UPDATE emu SET state = ? WHERE emu_id = ?;";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->database, sql, -1, &stmt, nullptr);

    for (const auto& emuId : emuIds) {
        sqlite3_reset(stmt);
        sqlite3_bind_int(stmt, 1, static_cast<int>(newState));
        sqlite3_bind_text(stmt, 2, emuId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt);
    }

    sqlite3_finalize(stmt);
    sqlite3_exec(impl_->database, "COMMIT;", nullptr, nullptr, nullptr);
    return ErrorCode::OK;
}

std::string EmuStore::serializeContextSnapshot(const ContextSnapshot& snapshot) {
    std::ostringstream json;
    json << "{";
    json << "\"locationCluster\":\"" << snapshot.locationCluster << "\",";
    json << "\"timeBin\":" << static_cast<int>(snapshot.timeBin) << ",";
    json << "\"cabinTemperatureCelsius\":" << snapshot.cabinTemperatureCelsius << ",";
    json << "\"passengerCount\":" << snapshot.passengerCount << ",";
    json << "\"driverMood\":" << static_cast<int>(snapshot.driverMood) << ",";
    json << "\"stressLevel\":" << snapshot.stressLevel << ",";
    json << "\"lightLevel\":" << static_cast<int>(snapshot.lightLevel);
    json << "}";
    return json.str();
}

ContextSnapshot EmuStore::deserializeContextSnapshot(const std::string& json) {
    ContextSnapshot snapshot;
    if (json.empty()) return snapshot;

    // Simple JSON parsing for known fields
    auto extractString = [&json](const std::string& key) -> std::string {
        auto pos = json.find("\"" + key + "\":\"");
        if (pos == std::string::npos) return "";
        pos += key.size() + 4;
        auto end = json.find("\"", pos);
        return (end != std::string::npos) ? json.substr(pos, end - pos) : "";
    };

    auto extractInt = [&json](const std::string& key) -> int {
        auto pos = json.find("\"" + key + "\":");
        if (pos == std::string::npos) return 0;
        pos += key.size() + 3;
        return std::atoi(json.c_str() + pos);
    };

    auto extractFloat = [&json](const std::string& key) -> float {
        auto pos = json.find("\"" + key + "\":");
        if (pos == std::string::npos) return 0.0f;
        pos += key.size() + 3;
        return std::atof(json.c_str() + pos);
    };

    snapshot.locationCluster = extractString("locationCluster");
    snapshot.timeBin = static_cast<TimeBin>(extractInt("timeBin"));
    snapshot.cabinTemperatureCelsius = extractFloat("cabinTemperatureCelsius");
    snapshot.passengerCount = extractInt("passengerCount");
    snapshot.driverMood = static_cast<DriverMood>(extractInt("driverMood"));
    snapshot.stressLevel = extractFloat("stressLevel");
    snapshot.lightLevel = static_cast<LightLevel>(extractInt("lightLevel"));

    return snapshot;
}

std::string EmuStore::serializeActionRecord(const ActionRecord& action) {
    std::ostringstream json;
    json << "{";
    json << "\"actionType\":\"" << action.actionType << "\",";

    // Serialize variant value
    json << "\"value\":";
    if (auto* intVal = std::get_if<int32_t>(&action.value)) {
        json << *intVal;
    } else if (auto* floatVal = std::get_if<float>(&action.value)) {
        json << *floatVal;
    } else if (auto* strVal = std::get_if<std::string>(&action.value)) {
        json << "\"" << *strVal << "\"";
    } else if (auto* boolVal = std::get_if<bool>(&action.value)) {
        json << (*boolVal ? "true" : "false");
    }

    json << ",\"userInitiated\":" << (action.userInitiated ? "true" : "false");
    json << ",\"userAccepted\":" << (action.userAccepted ? "true" : "false");
    json << "}";
    return json.str();
}

ActionRecord EmuStore::deserializeActionRecord(const std::string& json) {
    ActionRecord action;
    if (json.empty()) return action;

    auto extractString = [&json](const std::string& key) -> std::string {
        auto pos = json.find("\"" + key + "\":\"");
        if (pos == std::string::npos) return "";
        pos += key.size() + 4;
        auto end = json.find("\"", pos);
        return (end != std::string::npos) ? json.substr(pos, end - pos) : "";
    };

    auto extractBool = [&json](const std::string& key) -> bool {
        auto pos = json.find("\"" + key + "\":");
        if (pos == std::string::npos) return false;
        pos += key.size() + 3;
        return (json.substr(pos, 4) == "true");
    };

    action.actionType = extractString("actionType");
    action.userInitiated = extractBool("userInitiated");
    action.userAccepted = extractBool("userAccepted");

    // Parse value - try to determine type
    auto valuePos = json.find("\"value\":");
    if (valuePos != std::string::npos) {
        valuePos += 8;
        if (json[valuePos] == '"') {
            auto end = json.find("\"", valuePos + 1);
            action.value = json.substr(valuePos + 1, end - valuePos - 1);
        } else if (json[valuePos] == 't' || json[valuePos] == 'f') {
            action.value = (json[valuePos] == 't');
        } else {
            std::string numStr;
            for (size_t i = valuePos; i < json.size() && (isdigit(json[i]) || json[i] == '.' || json[i] == '-'); ++i) {
                numStr += json[i];
            }
            if (numStr.find('.') != std::string::npos) {
                action.value = std::stof(numStr);
            } else {
                action.value = std::stoi(numStr);
            }
        }
    }

    return action;
}

} // namespace neuromem
