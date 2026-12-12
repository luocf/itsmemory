#include "core/long_term_memory/conversation_memory_store.h"

#include <sqlite3.h>
#include <algorithm>
#include <sstream>
#include <string>
#include <unordered_set>

#include "common/logger.h"
#include "common/timer.h"

namespace neuromem {

// ============================================================
// Impl
// ============================================================

struct ConversationMemoryStore::Impl {
    sqlite3* db = nullptr;
    std::string dbPath;
    bool initialized = false;
    int32_t writesSinceCheckpoint = 0;

    sqlite3* getThreadLocalReadConn() const {
        thread_local struct ThreadConn {
            sqlite3* conn = nullptr;
            std::string openedPath;
            ~ThreadConn() {
                if (conn) sqlite3_close(conn);
            }
        } tls;

        if (tls.conn && tls.openedPath == dbPath) {
            return tls.conn;
        }
        if (tls.conn) { sqlite3_close(tls.conn); tls.conn = nullptr; }

        int rc = sqlite3_open_v2(dbPath.c_str(), &tls.conn,
                                  SQLITE_OPEN_READONLY | SQLITE_OPEN_NOMUTEX, nullptr);
        if (rc != SQLITE_OK) {
            NM_LOG_ERROR("ConversationMemoryStore: failed to open read conn: %s",
                         sqlite3_errmsg(tls.conn));
            tls.conn = nullptr;
            return nullptr;
        }
        tls.openedPath = dbPath;
        return tls.conn;
    }
};

// ============================================================
// Timestamp helpers
// ============================================================

std::string ConversationMemoryStore::serializeTimestamp(Timestamp ts) {
    auto epoch = std::chrono::duration_cast<std::chrono::milliseconds>(
        ts.time_since_epoch()).count();
    return std::to_string(epoch);
}

Timestamp ConversationMemoryStore::deserializeTimestamp(const std::string& str) {
    if (str.empty()) return Timestamp{};
    int64_t epoch = std::stoll(str);
    return Timestamp(std::chrono::milliseconds(epoch));
}

// ============================================================
// CJK segmentation (reuse pattern from keyword_searcher.cpp)
// ============================================================

static bool isCjkCodepoint(uint32_t cp) {
    return (cp >= 0x4E00 && cp <= 0x9FFF) ||
           (cp >= 0x3400 && cp <= 0x4DBF) ||
           (cp >= 0x20000 && cp <= 0x2A6DF);
}

static uint32_t decodeUtf8(const std::string& data, size_t& pos) {
    uint8_t byte = static_cast<uint8_t>(data[pos]);
    uint32_t cp = 0;
    int extra = 0;
    if (byte < 0x80) { cp = byte; extra = 0; }
    else if ((byte & 0xE0) == 0xC0) { cp = byte & 0x1F; extra = 1; }
    else if ((byte & 0xF0) == 0xE0) { cp = byte & 0x0F; extra = 2; }
    else if ((byte & 0xF8) == 0xF0) { cp = byte & 0x07; extra = 3; }
    else { ++pos; return 0xFFFD; }
    ++pos;
    for (int i = 0; i < extra && pos < data.size(); ++i, ++pos) {
        cp = (cp << 6) | (static_cast<uint8_t>(data[pos]) & 0x3F);
    }
    return cp;
}

static void encodeUtf8(uint32_t cp, std::string& out) {
    if (cp < 0x80) { out += static_cast<char>(cp); }
    else if (cp < 0x800) {
        out += static_cast<char>(0xC0 | (cp >> 6));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else if (cp < 0x10000) {
        out += static_cast<char>(0xE0 | (cp >> 12));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    } else {
        out += static_cast<char>(0xF0 | (cp >> 18));
        out += static_cast<char>(0x80 | ((cp >> 12) & 0x3F));
        out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
        out += static_cast<char>(0x80 | (cp & 0x3F));
    }
}

static bool containsMultibyte(const std::string& text) {
    for (unsigned char ch : text) {
        if (ch >= 0x80) return true;
    }
    return false;
}

static std::string segmentCjk(const std::string& text) {
    if (!containsMultibyte(text)) return text;
    std::string result;
    result.reserve(text.size() * 2);
    size_t pos = 0;
    while (pos < text.size()) {
        uint32_t cp = decodeUtf8(text, pos);
        if (isCjkCodepoint(cp)) {
            if (!result.empty() && result.back() != ' ') result += ' ';
            encodeUtf8(cp, result);
            result += ' ';
        } else {
            encodeUtf8(cp, result);
        }
    }
    while (!result.empty() && result.back() == ' ') result.pop_back();
    return result;
}

static std::string buildSearchQuery(const std::string& query) {
    std::vector<std::string> tokens;
    size_t pos = 0;
    std::string asciiWord;
    while (pos < query.size()) {
        uint32_t cp = decodeUtf8(query, pos);
        if (isCjkCodepoint(cp)) {
            if (!asciiWord.empty()) { tokens.push_back(asciiWord); asciiWord.clear(); }
            std::string charStr;
            encodeUtf8(cp, charStr);
            tokens.push_back(charStr);
        } else if ((cp >= 'A' && cp <= 'Z') || (cp >= 'a' && cp <= 'z') ||
                   (cp >= '0' && cp <= '9') || cp == '_') {
            encodeUtf8(cp, asciiWord);
        } else {
            if (!asciiWord.empty()) { tokens.push_back(asciiWord); asciiWord.clear(); }
        }
    }
    if (!asciiWord.empty()) tokens.push_back(asciiWord);
    if (tokens.empty()) return query;

    // Deduplicate and cap at 6 tokens
    std::vector<std::string> unique;
    std::unordered_set<std::string> seen;
    for (const auto& t : tokens) {
        if (seen.insert(t).second) unique.push_back(t);
    }
    if (unique.size() > 6) unique.resize(6);

    std::string result;
    for (size_t i = 0; i < unique.size(); ++i) {
        if (i > 0) result += " OR ";
        result += unique[i];
    }
    return result;
}

// ============================================================
// Lifecycle
// ============================================================

ConversationMemoryStore::ConversationMemoryStore(const Config& config)
    : config_(config), impl_(std::make_unique<Impl>()) {}

ConversationMemoryStore::~ConversationMemoryStore() {
    shutdown();
}

ErrorCode ConversationMemoryStore::initialize(const std::string& dbPath) {
    impl_->dbPath = dbPath;

    int rc = sqlite3_open_v2(dbPath.c_str(), &impl_->db,
                              SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX,
                              nullptr);
    if (rc != SQLITE_OK) {
        NM_LOG_ERROR("ConversationMemoryStore: failed to open db: %s",
                     sqlite3_errmsg(impl_->db));
        return ErrorCode::STORAGE_ERROR;
    }

    // Enable WAL mode for concurrent reads
    sqlite3_exec(impl_->db, "PRAGMA journal_mode=WAL;", nullptr, nullptr, nullptr);
    sqlite3_exec(impl_->db, "PRAGMA synchronous=NORMAL;", nullptr, nullptr, nullptr);

    auto tableResult = createTables();
    if (tableResult != ErrorCode::OK) return tableResult;

    auto ftsResult = createFtsIndex();
    if (ftsResult != ErrorCode::OK) return ftsResult;

    impl_->initialized = true;
    NM_LOG_INFO("ConversationMemoryStore initialized: %s", dbPath.c_str());
    return ErrorCode::OK;
}

void ConversationMemoryStore::shutdown() {
    if (impl_->db) {
        sqlite3_close(impl_->db);
        impl_->db = nullptr;
    }
    impl_->initialized = false;
}

ErrorCode ConversationMemoryStore::createTables() {
    const char* sql = R"(
        CREATE TABLE IF NOT EXISTS conversations (
            conversation_id TEXT PRIMARY KEY,
            trip_chain_id TEXT NOT NULL,
            user_id TEXT NOT NULL,
            start_time TEXT NOT NULL,
            end_time TEXT,
            summary TEXT,
            engram_strength REAL DEFAULT 0.7,
            state INTEGER DEFAULT 0,
            access_count INTEGER DEFAULT 0,
            last_access_time TEXT,
            created_at TEXT NOT NULL
        );

        CREATE INDEX IF NOT EXISTS idx_conv_user ON conversations(user_id);
        CREATE INDEX IF NOT EXISTS idx_conv_trip ON conversations(trip_chain_id);
        CREATE INDEX IF NOT EXISTS idx_conv_start ON conversations(start_time);

        CREATE TABLE IF NOT EXISTS conversation_turns (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            conversation_id TEXT NOT NULL,
            turn_index INTEGER NOT NULL,
            role TEXT NOT NULL,
            text TEXT NOT NULL,
            timestamp TEXT NOT NULL,
            speaker_face_id TEXT,
            speaker_name TEXT,
            FOREIGN KEY (conversation_id) REFERENCES conversations(conversation_id) ON DELETE CASCADE
        );

        CREATE INDEX IF NOT EXISTS idx_turns_conv ON conversation_turns(conversation_id);

        CREATE TABLE IF NOT EXISTS conversation_entities (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            conversation_id TEXT NOT NULL,
            entity_type TEXT NOT NULL,
            entity_value TEXT NOT NULL,
            entity_context TEXT,
            confidence REAL DEFAULT 0.0,
            related_person_face_id TEXT,
            FOREIGN KEY (conversation_id) REFERENCES conversations(conversation_id) ON DELETE CASCADE
        );

        CREATE INDEX IF NOT EXISTS idx_entities_conv ON conversation_entities(conversation_id);
        CREATE INDEX IF NOT EXISTS idx_entities_type ON conversation_entities(entity_type);

        CREATE INDEX IF NOT EXISTS idx_conv_session_id ON conversations(trip_chain_id);
    )";

    char* errMsg = nullptr;
    int rc = sqlite3_exec(impl_->db, sql, nullptr, nullptr, &errMsg);
    if (rc != SQLITE_OK) {
        NM_LOG_ERROR("ConversationMemoryStore: createTables failed: %s",
                     errMsg ? errMsg : "unknown");
        sqlite3_free(errMsg);
        return ErrorCode::STORAGE_ERROR;
    }

    // Soft migration: dual-write session_id beside trip_chain_id.
    bool hasSessionCol = false;
    sqlite3_stmt* info = nullptr;
    if (sqlite3_prepare_v2(impl_->db, "PRAGMA table_info(conversations);", -1, &info, nullptr) == SQLITE_OK) {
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
        sqlite3_exec(impl_->db, "ALTER TABLE conversations ADD COLUMN session_id TEXT;",
                     nullptr, nullptr, nullptr);
    }
    sqlite3_exec(impl_->db,
                 "UPDATE conversations SET session_id = trip_chain_id "
                 "WHERE session_id IS NULL OR session_id = '';",
                 nullptr, nullptr, nullptr);
    sqlite3_exec(impl_->db, "DROP VIEW IF EXISTS conversations_by_session;", nullptr, nullptr, nullptr);
    sqlite3_exec(impl_->db, R"(
        CREATE VIEW conversations_by_session AS
        SELECT conversation_id,
               COALESCE(NULLIF(session_id, ''), trip_chain_id) AS session_id,
               trip_chain_id, user_id, start_time, end_time, summary,
               engram_strength, state, access_count, last_access_time, created_at
        FROM conversations;
    )", nullptr, nullptr, nullptr);

    return ErrorCode::OK;
}

ErrorCode ConversationMemoryStore::createFtsIndex() {
    const char* sql = R"(
        CREATE VIRTUAL TABLE IF NOT EXISTS conversation_fts USING fts5(
            conversation_id UNINDEXED,
            user_id UNINDEXED,
            dialog_text,
            summary,
            entity_values,
            tokenize='unicode61'
        );
    )";

    char* errMsg = nullptr;
    int rc = sqlite3_exec(impl_->db, sql, nullptr, nullptr, &errMsg);
    if (rc != SQLITE_OK) {
        NM_LOG_ERROR("ConversationMemoryStore: createFtsIndex failed: %s",
                     errMsg ? errMsg : "unknown");
        sqlite3_free(errMsg);
        return ErrorCode::STORAGE_ERROR;
    }
    return ErrorCode::OK;
}

// ============================================================
// CRUD: Save conversation
// ============================================================

ErrorCode ConversationMemoryStore::saveConversation(const ConversationMemory& conv) {
    if (!impl_->db) return ErrorCode::STORAGE_ERROR;

    sqlite3_exec(impl_->db, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);

    // Insert conversation metadata
    const char* insertConvSql = R"(
        INSERT OR REPLACE INTO conversations
        (conversation_id, trip_chain_id, session_id, user_id, start_time, end_time,
         summary, engram_strength, state, access_count, last_access_time, created_at)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
    )";

    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(impl_->db, insertConvSql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) {
        sqlite3_exec(impl_->db, "ROLLBACK;", nullptr, nullptr, nullptr);
        return ErrorCode::STORAGE_ERROR;
    }

    auto now = serializeTimestamp(std::chrono::system_clock::now());
    sqlite3_bind_text(stmt, 1, conv.conversationId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, conv.tripChainId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, conv.tripChainId.c_str(), -1, SQLITE_TRANSIENT);  // session_id
    sqlite3_bind_text(stmt, 4, conv.userId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 5, serializeTimestamp(conv.startTime).c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 6, serializeTimestamp(conv.endTime).c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 7, conv.summary.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 8, conv.engramStrength);
    sqlite3_bind_int(stmt, 9, static_cast<int>(conv.state));
    sqlite3_bind_int(stmt, 10, conv.accessCount);
    sqlite3_bind_text(stmt, 11, serializeTimestamp(conv.lastAccessTime).c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 12, now.c_str(), -1, SQLITE_TRANSIENT);

    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    if (rc != SQLITE_DONE) {
        sqlite3_exec(impl_->db, "ROLLBACK;", nullptr, nullptr, nullptr);
        return ErrorCode::STORAGE_ERROR;
    }

    // Insert turns
    const char* insertTurnSql = R"(
        INSERT INTO conversation_turns
        (conversation_id, turn_index, role, text, timestamp, speaker_face_id, speaker_name)
        VALUES (?, ?, ?, ?, ?, ?, ?)
    )";

    for (int32_t i = 0; i < static_cast<int32_t>(conv.turns.size()); ++i) {
        const auto& turn = conv.turns[i];
        rc = sqlite3_prepare_v2(impl_->db, insertTurnSql, -1, &stmt, nullptr);
        if (rc != SQLITE_OK) continue;

        sqlite3_bind_text(stmt, 1, conv.conversationId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 2, i);
        sqlite3_bind_text(stmt, 3, turn.role.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 4, turn.text.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 5, serializeTimestamp(turn.timestamp).c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 6, turn.speakerFaceId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 7, turn.speakerName.c_str(), -1, SQLITE_TRANSIENT);

        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }

    // Insert entities
    const char* insertEntitySql = R"(
        INSERT INTO conversation_entities
        (conversation_id, entity_type, entity_value, entity_context, confidence, related_person_face_id)
        VALUES (?, ?, ?, ?, ?, ?)
    )";

    for (const auto& entity : conv.extractedEntities) {
        rc = sqlite3_prepare_v2(impl_->db, insertEntitySql, -1, &stmt, nullptr);
        if (rc != SQLITE_OK) continue;

        sqlite3_bind_text(stmt, 1, conv.conversationId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, entity.entityType.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, entity.entityValue.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 4, entity.entityContext.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_double(stmt, 5, entity.confidence);
        sqlite3_bind_text(stmt, 6, entity.relatedPersonFaceId.c_str(), -1, SQLITE_TRANSIENT);

        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }

    // Build FTS5 document: concatenate all turn texts + summary + entity values
    std::string dialogText;
    for (const auto& turn : conv.turns) {
        if (!dialogText.empty()) dialogText += " ";
        dialogText += turn.text;
    }

    std::string entityValues;
    for (const auto& entity : conv.extractedEntities) {
        if (!entityValues.empty()) entityValues += " ";
        entityValues += entity.entityValue;
    }

    // Segment CJK characters for FTS5 unicode61 tokenizer
    std::string segmentedDialog = segmentCjk(dialogText);
    std::string segmentedSummary = segmentCjk(conv.summary);
    std::string segmentedEntities = segmentCjk(entityValues);

    const char* insertFtsSql = R"(
        INSERT INTO conversation_fts
        (conversation_id, user_id, dialog_text, summary, entity_values)
        VALUES (?, ?, ?, ?, ?)
    )";

    rc = sqlite3_prepare_v2(impl_->db, insertFtsSql, -1, &stmt, nullptr);
    if (rc == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, conv.conversationId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, conv.userId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, segmentedDialog.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 4, segmentedSummary.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 5, segmentedEntities.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }

    sqlite3_exec(impl_->db, "COMMIT;", nullptr, nullptr, nullptr);

    impl_->writesSinceCheckpoint++;
    if (impl_->writesSinceCheckpoint >= 50) {
        checkpoint();
        impl_->writesSinceCheckpoint = 0;
    }

    return ErrorCode::OK;
}

// ============================================================
// CRUD: Find by ID
// ============================================================

std::optional<ConversationMemory> ConversationMemoryStore::findById(
    const std::string& conversationId) {

    sqlite3* readDb = impl_->getThreadLocalReadConn();
    if (!readDb) readDb = impl_->db;
    if (!readDb) return std::nullopt;

    const char* sql = R"(
        SELECT conversation_id, trip_chain_id, user_id, start_time, end_time,
               summary, engram_strength, state, access_count, last_access_time
        FROM conversations WHERE conversation_id = ?
    )";

    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(readDb, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return std::nullopt;

    sqlite3_bind_text(stmt, 1, conversationId.c_str(), -1, SQLITE_TRANSIENT);

    ConversationMemory conv;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        conv.conversationId = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
        conv.tripChainId = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
        conv.userId = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 2));
        conv.startTime = deserializeTimestamp(
            reinterpret_cast<const char*>(sqlite3_column_text(stmt, 3)));
        auto endTimeStr = sqlite3_column_text(stmt, 4);
        if (endTimeStr) conv.endTime = deserializeTimestamp(
            reinterpret_cast<const char*>(endTimeStr));
        auto summaryStr = sqlite3_column_text(stmt, 5);
        if (summaryStr) conv.summary = reinterpret_cast<const char*>(summaryStr);
        conv.engramStrength = static_cast<float>(sqlite3_column_double(stmt, 6));
        conv.state = static_cast<MemoryState>(sqlite3_column_int(stmt, 7));
        conv.accessCount = sqlite3_column_int(stmt, 8);
        auto lastAccessStr = sqlite3_column_text(stmt, 9);
        if (lastAccessStr) conv.lastAccessTime = deserializeTimestamp(
            reinterpret_cast<const char*>(lastAccessStr));
    } else {
        sqlite3_finalize(stmt);
        return std::nullopt;
    }
    sqlite3_finalize(stmt);

    // Load turns
    const char* turnsSql = R"(
        SELECT role, text, timestamp, speaker_face_id, speaker_name
        FROM conversation_turns WHERE conversation_id = ?
        ORDER BY turn_index ASC
    )";
    rc = sqlite3_prepare_v2(readDb, turnsSql, -1, &stmt, nullptr);
    if (rc == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, conversationId.c_str(), -1, SQLITE_TRANSIENT);
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            DialogTurn turn;
            turn.role = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
            turn.text = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
            turn.timestamp = deserializeTimestamp(
                reinterpret_cast<const char*>(sqlite3_column_text(stmt, 2)));
            auto faceId = sqlite3_column_text(stmt, 3);
            if (faceId) turn.speakerFaceId = reinterpret_cast<const char*>(faceId);
            auto name = sqlite3_column_text(stmt, 4);
            if (name) turn.speakerName = reinterpret_cast<const char*>(name);
            conv.turns.push_back(std::move(turn));
        }
        sqlite3_finalize(stmt);
    }

    // Load entities
    const char* entitiesSql = R"(
        SELECT entity_type, entity_value, entity_context, confidence, related_person_face_id
        FROM conversation_entities WHERE conversation_id = ?
    )";
    rc = sqlite3_prepare_v2(readDb, entitiesSql, -1, &stmt, nullptr);
    if (rc == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, conversationId.c_str(), -1, SQLITE_TRANSIENT);
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            ExtractedEntity entity;
            entity.entityType = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
            entity.entityValue = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
            auto ctx = sqlite3_column_text(stmt, 2);
            if (ctx) entity.entityContext = reinterpret_cast<const char*>(ctx);
            entity.confidence = static_cast<float>(sqlite3_column_double(stmt, 3));
            auto faceId = sqlite3_column_text(stmt, 4);
            if (faceId) entity.relatedPersonFaceId = reinterpret_cast<const char*>(faceId);
            conv.extractedEntities.push_back(std::move(entity));
        }
        sqlite3_finalize(stmt);
    }

    return conv;
}

// ============================================================
// CRUD: Find by user
// ============================================================

std::vector<ConversationMemory> ConversationMemoryStore::findByUser(
    const UserId& userId, int32_t maxResults) {

    std::vector<ConversationMemory> results;
    sqlite3* readDb = impl_->getThreadLocalReadConn();
    if (!readDb) readDb = impl_->db;
    if (!readDb) return results;

    const char* sql = R"(
        SELECT conversation_id FROM conversations
        WHERE user_id = ? ORDER BY start_time DESC LIMIT ?
    )";

    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(readDb, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return results;

    sqlite3_bind_text(stmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 2, maxResults);

    std::vector<std::string> convIds;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        convIds.emplace_back(reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0)));
    }
    sqlite3_finalize(stmt);

    for (const auto& convId : convIds) {
        auto conv = findById(convId);
        if (conv.has_value()) {
            results.push_back(std::move(conv.value()));
        }
    }
    return results;
}

// ============================================================
// CRUD: Find by time range
// ============================================================

std::vector<ConversationMemory> ConversationMemoryStore::findByTimeRange(
    const UserId& userId, Timestamp rangeStart, Timestamp rangeEnd,
    int32_t maxResults) {

    std::vector<ConversationMemory> results;
    sqlite3* readDb = impl_->getThreadLocalReadConn();
    if (!readDb) readDb = impl_->db;
    if (!readDb) return results;

    const char* sql = R"(
        SELECT conversation_id FROM conversations
        WHERE user_id = ? AND start_time >= ? AND start_time <= ?
        ORDER BY start_time DESC LIMIT ?
    )";

    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(readDb, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return results;

    sqlite3_bind_text(stmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, serializeTimestamp(rangeStart).c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, serializeTimestamp(rangeEnd).c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 4, maxResults);

    std::vector<std::string> convIds;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        convIds.emplace_back(reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0)));
    }
    sqlite3_finalize(stmt);

    for (const auto& convId : convIds) {
        auto conv = findById(convId);
        if (conv.has_value()) results.push_back(std::move(conv.value()));
    }
    return results;
}

// ============================================================
// CRUD: Find by trip
// ============================================================

std::vector<ConversationMemory> ConversationMemoryStore::findByTrip(
    const TripChainId& tripId) {

    std::vector<ConversationMemory> results;
    sqlite3* readDb = impl_->getThreadLocalReadConn();
    if (!readDb) readDb = impl_->db;
    if (!readDb) return results;

    const char* sql = R"(
        SELECT conversation_id FROM conversations
        WHERE trip_chain_id = ? ORDER BY start_time ASC
    )";

    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(readDb, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return results;

    sqlite3_bind_text(stmt, 1, tripId.c_str(), -1, SQLITE_TRANSIENT);

    std::vector<std::string> convIds;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        convIds.emplace_back(reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0)));
    }
    sqlite3_finalize(stmt);

    for (const auto& convId : convIds) {
        auto conv = findById(convId);
        if (conv.has_value()) results.push_back(std::move(conv.value()));
    }
    return results;
}

// ============================================================
// CRUD: Update conversation
// ============================================================

ErrorCode ConversationMemoryStore::updateConversation(const ConversationMemory& conv) {
    if (!impl_->db) return ErrorCode::STORAGE_ERROR;

    const char* sql = R"(
        UPDATE conversations SET
            summary = ?, engram_strength = ?, state = ?,
            access_count = ?, last_access_time = ?, end_time = ?
        WHERE conversation_id = ?
    )";

    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(impl_->db, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return ErrorCode::STORAGE_ERROR;

    sqlite3_bind_text(stmt, 1, conv.summary.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 2, conv.engramStrength);
    sqlite3_bind_int(stmt, 3, static_cast<int>(conv.state));
    sqlite3_bind_int(stmt, 4, conv.accessCount);
    sqlite3_bind_text(stmt, 5, serializeTimestamp(conv.lastAccessTime).c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 6, serializeTimestamp(conv.endTime).c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 7, conv.conversationId.c_str(), -1, SQLITE_TRANSIENT);

    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return (rc == SQLITE_DONE) ? ErrorCode::OK : ErrorCode::STORAGE_ERROR;
}

// ============================================================
// CRUD: Append turns
// ============================================================

ErrorCode ConversationMemoryStore::appendTurns(
    const std::string& conversationId,
    const std::vector<DialogTurn>& newTurns) {

    if (!impl_->db || newTurns.empty()) return ErrorCode::STORAGE_ERROR;

    // Get current max turn_index
    const char* maxIdxSql = R"(
        SELECT COALESCE(MAX(turn_index), -1) FROM conversation_turns
        WHERE conversation_id = ?
    )";

    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(impl_->db, maxIdxSql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return ErrorCode::STORAGE_ERROR;

    sqlite3_bind_text(stmt, 1, conversationId.c_str(), -1, SQLITE_TRANSIENT);
    int32_t maxIndex = -1;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        maxIndex = sqlite3_column_int(stmt, 0);
    }
    sqlite3_finalize(stmt);

    sqlite3_exec(impl_->db, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);

    const char* insertTurnSql = R"(
        INSERT INTO conversation_turns
        (conversation_id, turn_index, role, text, timestamp, speaker_face_id, speaker_name)
        VALUES (?, ?, ?, ?, ?, ?, ?)
    )";

    std::string newDialogText;
    for (int32_t i = 0; i < static_cast<int32_t>(newTurns.size()); ++i) {
        const auto& turn = newTurns[i];
        rc = sqlite3_prepare_v2(impl_->db, insertTurnSql, -1, &stmt, nullptr);
        if (rc != SQLITE_OK) continue;

        sqlite3_bind_text(stmt, 1, conversationId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_int(stmt, 2, maxIndex + 1 + i);
        sqlite3_bind_text(stmt, 3, turn.role.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 4, turn.text.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 5, serializeTimestamp(turn.timestamp).c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 6, turn.speakerFaceId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 7, turn.speakerName.c_str(), -1, SQLITE_TRANSIENT);

        sqlite3_step(stmt);
        sqlite3_finalize(stmt);

        if (!newDialogText.empty()) newDialogText += " ";
        newDialogText += turn.text;
    }

    // Update FTS5: delete old entry and re-insert with appended text
    // First get existing dialog_text from FTS
    const char* getFtsSql = R"(
        SELECT dialog_text, summary, entity_values FROM conversation_fts
        WHERE conversation_id = ?
    )";
    std::string existingDialog, existingSummary, existingEntities;
    rc = sqlite3_prepare_v2(impl_->db, getFtsSql, -1, &stmt, nullptr);
    if (rc == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, conversationId.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            auto d = sqlite3_column_text(stmt, 0);
            if (d) existingDialog = reinterpret_cast<const char*>(d);
            auto s = sqlite3_column_text(stmt, 1);
            if (s) existingSummary = reinterpret_cast<const char*>(s);
            auto e = sqlite3_column_text(stmt, 2);
            if (e) existingEntities = reinterpret_cast<const char*>(e);
        }
        sqlite3_finalize(stmt);
    }

    // Delete old FTS entry
    const char* deleteFtsSql = "DELETE FROM conversation_fts WHERE conversation_id = ?";
    rc = sqlite3_prepare_v2(impl_->db, deleteFtsSql, -1, &stmt, nullptr);
    if (rc == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, conversationId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }

    // Re-insert with updated dialog text
    std::string updatedDialog = existingDialog;
    if (!updatedDialog.empty()) updatedDialog += " ";
    updatedDialog += segmentCjk(newDialogText);

    // Get user_id for FTS
    const char* getUserSql = "SELECT user_id FROM conversations WHERE conversation_id = ?";
    std::string userId;
    rc = sqlite3_prepare_v2(impl_->db, getUserSql, -1, &stmt, nullptr);
    if (rc == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, conversationId.c_str(), -1, SQLITE_TRANSIENT);
        if (sqlite3_step(stmt) == SQLITE_ROW) {
            userId = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
        }
        sqlite3_finalize(stmt);
    }

    const char* insertFtsSql = R"(
        INSERT INTO conversation_fts
        (conversation_id, user_id, dialog_text, summary, entity_values)
        VALUES (?, ?, ?, ?, ?)
    )";
    rc = sqlite3_prepare_v2(impl_->db, insertFtsSql, -1, &stmt, nullptr);
    if (rc == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, conversationId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, userId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, updatedDialog.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 4, existingSummary.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 5, existingEntities.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }

    sqlite3_exec(impl_->db, "COMMIT;", nullptr, nullptr, nullptr);
    return ErrorCode::OK;
}

// ============================================================
// CRUD: Remove
// ============================================================

ErrorCode ConversationMemoryStore::removeConversation(const std::string& conversationId) {
    if (!impl_->db) return ErrorCode::STORAGE_ERROR;

    sqlite3_exec(impl_->db, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);

    // Delete from FTS
    const char* deleteFtsSql = "DELETE FROM conversation_fts WHERE conversation_id = ?";
    sqlite3_stmt* stmt = nullptr;
    sqlite3_prepare_v2(impl_->db, deleteFtsSql, -1, &stmt, nullptr);
    if (stmt) {
        sqlite3_bind_text(stmt, 1, conversationId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }

    // Delete entities
    const char* deleteEntSql = "DELETE FROM conversation_entities WHERE conversation_id = ?";
    sqlite3_prepare_v2(impl_->db, deleteEntSql, -1, &stmt, nullptr);
    if (stmt) {
        sqlite3_bind_text(stmt, 1, conversationId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }

    // Delete turns
    const char* deleteTurnsSql = "DELETE FROM conversation_turns WHERE conversation_id = ?";
    sqlite3_prepare_v2(impl_->db, deleteTurnsSql, -1, &stmt, nullptr);
    if (stmt) {
        sqlite3_bind_text(stmt, 1, conversationId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }

    // Delete conversation
    const char* deleteConvSql = "DELETE FROM conversations WHERE conversation_id = ?";
    sqlite3_prepare_v2(impl_->db, deleteConvSql, -1, &stmt, nullptr);
    if (stmt) {
        sqlite3_bind_text(stmt, 1, conversationId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    }

    sqlite3_exec(impl_->db, "COMMIT;", nullptr, nullptr, nullptr);
    return ErrorCode::OK;
}

ErrorCode ConversationMemoryStore::removeByUser(const UserId& userId) {
    if (!impl_->db) return ErrorCode::STORAGE_ERROR;

    // Get all conversation IDs for this user
    const char* sql = "SELECT conversation_id FROM conversations WHERE user_id = ?";
    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(impl_->db, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return ErrorCode::STORAGE_ERROR;

    sqlite3_bind_text(stmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);

    std::vector<std::string> convIds;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        convIds.emplace_back(reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0)));
    }
    sqlite3_finalize(stmt);

    for (const auto& convId : convIds) {
        removeConversation(convId);
    }
    return ErrorCode::OK;
}

// ============================================================
// Full-text search
// ============================================================

std::vector<ConversationMemoryStore::ConversationSearchResult>
ConversationMemoryStore::search(const std::string& query,
                                 const UserId& userId,
                                 int32_t maxResults) const {

    std::vector<ConversationSearchResult> results;
    sqlite3* readDb = impl_->getThreadLocalReadConn();
    if (!readDb) readDb = impl_->db;
    if (!readDb) return results;

    std::string ftsQuery = buildSearchQuery(query);

    const char* sql = R"(
        SELECT f.conversation_id, rank, snippet(conversation_fts, 2, '<b>', '</b>', '...', 20),
               c.engram_strength, c.start_time
        FROM conversation_fts f
        JOIN conversations c ON f.conversation_id = c.conversation_id
        WHERE conversation_fts MATCH ?
          AND f.user_id = ?
          AND c.state != 7
        ORDER BY rank
        LIMIT ?
    )";

    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(readDb, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return results;

    sqlite3_bind_text(stmt, 1, ftsQuery.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, userId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 3, maxResults);

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        ConversationSearchResult result;
        result.conversationId = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
        result.score = static_cast<float>(-sqlite3_column_double(stmt, 1));
        auto snippet = sqlite3_column_text(stmt, 2);
        if (snippet) result.matchedSnippet = reinterpret_cast<const char*>(snippet);
        result.engramStrength = static_cast<float>(sqlite3_column_double(stmt, 3));
        result.startTime = deserializeTimestamp(
            reinterpret_cast<const char*>(sqlite3_column_text(stmt, 4)));
        results.push_back(std::move(result));
    }
    sqlite3_finalize(stmt);

    // Normalize scores
    if (!results.empty()) {
        float maxScore = results[0].score;
        if (maxScore > 0) {
            for (auto& r : results) r.score /= maxScore;
        }
    }

    return results;
}

std::vector<ConversationMemoryStore::ConversationSearchResult>
ConversationMemoryStore::searchByEntity(
    const std::string& entityType,
    const std::string& entityValue,
    const UserId& userId,
    int32_t maxResults) const {

    std::vector<ConversationSearchResult> results;
    sqlite3* readDb = impl_->getThreadLocalReadConn();
    if (!readDb) readDb = impl_->db;
    if (!readDb) return results;

    const char* sql = R"(
        SELECT DISTINCT e.conversation_id, c.engram_strength, c.start_time
        FROM conversation_entities e
        JOIN conversations c ON e.conversation_id = c.conversation_id
        WHERE e.entity_type = ? AND e.entity_value LIKE ?
          AND c.user_id = ? AND c.state != 7
        ORDER BY c.start_time DESC
        LIMIT ?
    )";

    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(readDb, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return results;

    std::string likePattern = "%" + entityValue + "%";
    sqlite3_bind_text(stmt, 1, entityType.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, likePattern.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, userId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 4, maxResults);

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        ConversationSearchResult result;
        result.conversationId = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
        result.score = 1.0f; // exact entity match
        result.engramStrength = static_cast<float>(sqlite3_column_double(stmt, 1));
        result.startTime = deserializeTimestamp(
            reinterpret_cast<const char*>(sqlite3_column_text(stmt, 2)));
        result.matchedSnippet = entityType + ": " + entityValue;
        results.push_back(std::move(result));
    }
    sqlite3_finalize(stmt);
    return results;
}

// ============================================================
// Entity queries
// ============================================================

std::vector<ExtractedEntity> ConversationMemoryStore::findEntitiesByType(
    const UserId& userId, const std::string& entityType,
    int32_t maxResults) const {

    std::vector<ExtractedEntity> results;
    sqlite3* readDb = impl_->getThreadLocalReadConn();
    if (!readDb) readDb = impl_->db;
    if (!readDb) return results;

    const char* sql = R"(
        SELECT e.entity_type, e.entity_value, e.entity_context,
               e.confidence, e.related_person_face_id
        FROM conversation_entities e
        JOIN conversations c ON e.conversation_id = c.conversation_id
        WHERE c.user_id = ? AND e.entity_type = ? AND c.state != 7
        ORDER BY e.confidence DESC
        LIMIT ?
    )";

    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(readDb, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return results;

    sqlite3_bind_text(stmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, entityType.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 3, maxResults);

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        ExtractedEntity entity;
        entity.entityType = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
        entity.entityValue = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
        auto ctx = sqlite3_column_text(stmt, 2);
        if (ctx) entity.entityContext = reinterpret_cast<const char*>(ctx);
        entity.confidence = static_cast<float>(sqlite3_column_double(stmt, 3));
        auto faceId = sqlite3_column_text(stmt, 4);
        if (faceId) entity.relatedPersonFaceId = reinterpret_cast<const char*>(faceId);
        results.push_back(std::move(entity));
    }
    sqlite3_finalize(stmt);
    return results;
}

std::vector<ExtractedEntity> ConversationMemoryStore::findEntitiesByPerson(
    const UserId& userId, const std::string& faceId,
    int32_t maxResults) const {

    std::vector<ExtractedEntity> results;
    sqlite3* readDb = impl_->getThreadLocalReadConn();
    if (!readDb) readDb = impl_->db;
    if (!readDb) return results;

    const char* sql = R"(
        SELECT e.entity_type, e.entity_value, e.entity_context,
               e.confidence, e.related_person_face_id
        FROM conversation_entities e
        JOIN conversations c ON e.conversation_id = c.conversation_id
        WHERE c.user_id = ? AND e.related_person_face_id = ? AND c.state != 7
        ORDER BY e.confidence DESC
        LIMIT ?
    )";

    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(readDb, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return results;

    sqlite3_bind_text(stmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, faceId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 3, maxResults);

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        ExtractedEntity entity;
        entity.entityType = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
        entity.entityValue = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
        auto ctx = sqlite3_column_text(stmt, 2);
        if (ctx) entity.entityContext = reinterpret_cast<const char*>(ctx);
        entity.confidence = static_cast<float>(sqlite3_column_double(stmt, 3));
        auto faceId2 = sqlite3_column_text(stmt, 4);
        if (faceId2) entity.relatedPersonFaceId = reinterpret_cast<const char*>(faceId2);
        results.push_back(std::move(entity));
    }
    sqlite3_finalize(stmt);
    return results;
}

// ============================================================
// Maintenance
// ============================================================

int64_t ConversationMemoryStore::countByUser(const UserId& userId) const {
    sqlite3* readDb = impl_->getThreadLocalReadConn();
    if (!readDb) readDb = impl_->db;
    if (!readDb) return 0;

    const char* sql = "SELECT COUNT(*) FROM conversations WHERE user_id = ?";
    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(readDb, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return 0;

    sqlite3_bind_text(stmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
    int64_t count = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        count = sqlite3_column_int64(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return count;
}

int64_t ConversationMemoryStore::totalCount() const {
    sqlite3* readDb = impl_->getThreadLocalReadConn();
    if (!readDb) readDb = impl_->db;
    if (!readDb) return 0;

    const char* sql = "SELECT COUNT(*) FROM conversations";
    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(readDb, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return 0;

    int64_t count = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        count = sqlite3_column_int64(stmt, 0);
    }
    sqlite3_finalize(stmt);
    return count;
}

ErrorCode ConversationMemoryStore::decayStrengths(float decayDelta, int32_t olderThanDays) {
    if (!impl_->db) return ErrorCode::STORAGE_ERROR;

    auto cutoff = std::chrono::system_clock::now() - std::chrono::hours(24 * olderThanDays);
    std::string cutoffStr = serializeTimestamp(cutoff);

    const char* sql = R"(
        UPDATE conversations SET engram_strength = MAX(0.0, engram_strength - ?)
        WHERE start_time < ? AND state NOT IN (5, 7)
    )";

    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(impl_->db, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return ErrorCode::STORAGE_ERROR;

    sqlite3_bind_double(stmt, 1, decayDelta);
    sqlite3_bind_text(stmt, 2, cutoffStr.c_str(), -1, SQLITE_TRANSIENT);

    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return (rc == SQLITE_DONE) ? ErrorCode::OK : ErrorCode::STORAGE_ERROR;
}

ErrorCode ConversationMemoryStore::removeForgotten(float strengthThreshold) {
    if (!impl_->db) return ErrorCode::STORAGE_ERROR;

    // Find conversations below threshold
    const char* findSql = R"(
        SELECT conversation_id FROM conversations
        WHERE engram_strength < ? AND state = 7
    )";

    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(impl_->db, findSql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return ErrorCode::STORAGE_ERROR;

    sqlite3_bind_double(stmt, 1, strengthThreshold);

    std::vector<std::string> toRemove;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        toRemove.emplace_back(reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0)));
    }
    sqlite3_finalize(stmt);

    for (const auto& convId : toRemove) {
        removeConversation(convId);
    }

    NM_LOG_DEBUG("ConversationMemoryStore: removed %zu forgotten conversations",
                 toRemove.size());
    return ErrorCode::OK;
}

void ConversationMemoryStore::checkpoint() {
    if (impl_->db) {
        sqlite3_wal_checkpoint_v2(impl_->db, nullptr, SQLITE_CHECKPOINT_PASSIVE,
                                   nullptr, nullptr);
    }
}

void ConversationMemoryStore::shrinkMemory() {
    if (impl_->db) {
        sqlite3_db_release_memory(impl_->db);
    }
}

} // namespace neuromem
