#include "core/long_term_memory/visual_memory_store.h"

#include <sqlite3.h>
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <sstream>
#include <string>
#include <unordered_set>

#include "common/logger.h"
#include "common/timer.h"

namespace neuromem {

// ============================================================
// Impl
// ============================================================

struct VisualMemoryStore::Impl {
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

        if (tls.conn && tls.openedPath == dbPath) return tls.conn;
        if (tls.conn) { sqlite3_close(tls.conn); tls.conn = nullptr; }

        int rc = sqlite3_open_v2(dbPath.c_str(), &tls.conn,
                                  SQLITE_OPEN_READONLY | SQLITE_OPEN_NOMUTEX, nullptr);
        if (rc != SQLITE_OK) {
            NM_LOG_ERROR("VisualMemoryStore: failed to open read conn: %s",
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

std::string VisualMemoryStore::serializeTimestamp(Timestamp ts) {
    auto epoch = std::chrono::duration_cast<std::chrono::milliseconds>(
        ts.time_since_epoch()).count();
    return std::to_string(epoch);
}

Timestamp VisualMemoryStore::deserializeTimestamp(const std::string& str) {
    if (str.empty()) return Timestamp{};
    int64_t epoch = std::stoll(str);
    return Timestamp(std::chrono::milliseconds(epoch));
}

// ============================================================
// Simple key-value serialization (pipe-delimited, no external JSON dep)
// Format: "key1=val1|key2=val2|..."
// ============================================================

static std::string kvEncode(const std::vector<std::pair<std::string, std::string>>& pairs) {
    std::string result;
    for (size_t i = 0; i < pairs.size(); ++i) {
        if (i > 0) result += '|';
        result += pairs[i].first + '=' + pairs[i].second;
    }
    return result;
}

static std::unordered_map<std::string, std::string> kvDecode(const std::string& encoded) {
    std::unordered_map<std::string, std::string> result;
    std::istringstream stream(encoded);
    std::string pair;
    while (std::getline(stream, pair, '|')) {
        auto eqPos = pair.find('=');
        if (eqPos != std::string::npos) {
            result[pair.substr(0, eqPos)] = pair.substr(eqPos + 1);
        }
    }
    return result;
}

std::string VisualMemoryStore::serializeObjectInfo(const VisualObjectInfo& info) {
    return kvEncode({
        {"objectType", info.objectType},
        {"displayName", info.displayName},
        {"locationInCabin", info.locationInCabin},
        {"ownerFaceId", info.ownerFaceId},
        {"ownerName", info.ownerName},
        {"detectionConfidence", std::to_string(info.detectionConfidence)},
    });
}

VisualObjectInfo VisualMemoryStore::deserializeObjectInfo(const std::string& encoded) {
    auto kv = kvDecode(encoded);
    VisualObjectInfo info;
    info.objectType = kv["objectType"];
    info.displayName = kv["displayName"];
    info.locationInCabin = kv["locationInCabin"];
    info.ownerFaceId = kv["ownerFaceId"];
    info.ownerName = kv["ownerName"];
    auto confIt = kv.find("detectionConfidence");
    if (confIt != kv.end() && !confIt->second.empty()) {
        info.detectionConfidence = std::stof(confIt->second);
    }
    return info;
}

std::string VisualMemoryStore::serializeActivityInfo(const VisualActivityInfo& info) {
    return kvEncode({
        {"activityType", info.activityType},
        {"personFaceId", info.personFaceId},
        {"personName", info.personName},
        {"durationMinutes", std::to_string(info.durationMinutes)},
        {"description", info.description},
        {"detectionConfidence", std::to_string(info.detectionConfidence)},
    });
}

VisualActivityInfo VisualMemoryStore::deserializeActivityInfo(const std::string& encoded) {
    auto kv = kvDecode(encoded);
    VisualActivityInfo info;
    info.activityType = kv["activityType"];
    info.personFaceId = kv["personFaceId"];
    info.personName = kv["personName"];
    auto durIt = kv.find("durationMinutes");
    if (durIt != kv.end() && !durIt->second.empty()) {
        info.durationMinutes = std::stof(durIt->second);
    }
    info.description = kv["description"];
    auto confIt = kv.find("detectionConfidence");
    if (confIt != kv.end() && !confIt->second.empty()) {
        info.detectionConfidence = std::stof(confIt->second);
    }
    return info;
}

std::string VisualMemoryStore::serializeTrafficInfo(const VisualTrafficInfo& info) {
    return kvEncode({
        {"eventType", info.eventType},
        {"status", info.status},
        {"latitude", std::to_string(info.locationGeo.latitude)},
        {"longitude", std::to_string(info.locationGeo.longitude)},
        {"locationName", info.locationName},
        {"vehicleAction", info.vehicleAction},
        {"detectionConfidence", std::to_string(info.detectionConfidence)},
    });
}

VisualTrafficInfo VisualMemoryStore::deserializeTrafficInfo(const std::string& encoded) {
    auto kv = kvDecode(encoded);
    VisualTrafficInfo info;
    info.eventType = kv["eventType"];
    info.status = kv["status"];
    auto latIt = kv.find("latitude");
    if (latIt != kv.end() && !latIt->second.empty()) {
        info.locationGeo.latitude = std::stod(latIt->second);
    }
    auto lonIt = kv.find("longitude");
    if (lonIt != kv.end() && !lonIt->second.empty()) {
        info.locationGeo.longitude = std::stod(lonIt->second);
    }
    info.locationName = kv["locationName"];
    info.vehicleAction = kv["vehicleAction"];
    auto confIt = kv.find("detectionConfidence");
    if (confIt != kv.end() && !confIt->second.empty()) {
        info.detectionConfidence = std::stof(confIt->second);
    }
    return info;
}

std::string VisualMemoryStore::serializeParkingInfo(const VisualParkingInfo& info) {
    return kvEncode({
        {"spotId", info.spotId},
        {"latitude", std::to_string(info.locationGeo.latitude)},
        {"longitude", std::to_string(info.locationGeo.longitude)},
        {"locationName", info.locationName},
        {"parkingLineValid", info.parkingLineValid ? "1" : "0"},
        {"parkingType", info.parkingType},
        {"detectionConfidence", std::to_string(info.detectionConfidence)},
    });
}

VisualParkingInfo VisualMemoryStore::deserializeParkingInfo(const std::string& encoded) {
    auto kv = kvDecode(encoded);
    VisualParkingInfo info;
    info.spotId = kv["spotId"];
    auto latIt = kv.find("latitude");
    if (latIt != kv.end() && !latIt->second.empty()) {
        info.locationGeo.latitude = std::stod(latIt->second);
    }
    auto lonIt = kv.find("longitude");
    if (lonIt != kv.end() && !lonIt->second.empty()) {
        info.locationGeo.longitude = std::stod(lonIt->second);
    }
    info.locationName = kv["locationName"];
    info.parkingLineValid = (kv["parkingLineValid"] != "0");
    info.parkingType = kv["parkingType"];
    auto confIt = kv.find("detectionConfidence");
    if (confIt != kv.end() && !confIt->second.empty()) {
        info.detectionConfidence = std::stof(confIt->second);
    }
    return info;
}

// ============================================================
// CJK segmentation (same pattern as keyword_searcher / conversation_memory_store)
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

VisualMemoryStore::VisualMemoryStore(const Config& config)
    : config_(config), impl_(std::make_unique<Impl>()) {}

VisualMemoryStore::~VisualMemoryStore() {
    shutdown();
}

ErrorCode VisualMemoryStore::initialize(const std::string& dbPath) {
    impl_->dbPath = dbPath;

    auto openDb = [&]() -> int {
        return sqlite3_open_v2(dbPath.c_str(), &impl_->db,
                               SQLITE_OPEN_READWRITE | SQLITE_OPEN_CREATE | SQLITE_OPEN_NOMUTEX,
                               nullptr);
    };

    auto closeDb = [&]() {
        if (impl_->db) {
            sqlite3_close(impl_->db);
            impl_->db = nullptr;
        }
    };

    auto recreateFiles = [&]() {
        closeDb();
        std::remove(dbPath.c_str());
        std::remove((dbPath + "-wal").c_str());
        std::remove((dbPath + "-shm").c_str());
    };

    auto probeWritable = [&]() -> bool {
        if (!impl_->db) return false;
        char* errMsg = nullptr;
        // Lightweight write probe — catches macOS/provenance readonly DBs early.
        const char* sql =
            "CREATE TABLE IF NOT EXISTS _nm_write_probe(x INTEGER);"
            "INSERT INTO _nm_write_probe(x) VALUES (1);"
            "DELETE FROM _nm_write_probe;";
        int prc = sqlite3_exec(impl_->db, sql, nullptr, nullptr, &errMsg);
        if (prc != SQLITE_OK) {
            NM_LOG_ERROR("VisualMemoryStore write probe failed: %s",
                         errMsg ? errMsg : sqlite3_errmsg(impl_->db));
            if (errMsg) sqlite3_free(errMsg);
            return false;
        }
        return true;
    };

    int rc = openDb();
    if (rc != SQLITE_OK) {
        NM_LOG_ERROR("VisualMemoryStore: failed to open db: %s",
                     impl_->db ? sqlite3_errmsg(impl_->db) : "null");
        closeDb();
        return ErrorCode::STORAGE_ERROR;
    }

    if (!probeWritable()) {
        NM_LOG_WARN("VisualMemoryStore: recreating readonly/corrupt db at %s",
                    dbPath.c_str());
        recreateFiles();
        rc = openDb();
        if (rc != SQLITE_OK || !probeWritable()) {
            NM_LOG_ERROR("VisualMemoryStore: still not writable after recreate");
            closeDb();
            return ErrorCode::STORAGE_ERROR;
        }
    }

    sqlite3_exec(impl_->db, "PRAGMA journal_mode=WAL;", nullptr, nullptr, nullptr);
    sqlite3_exec(impl_->db, "PRAGMA synchronous=NORMAL;", nullptr, nullptr, nullptr);

    auto tableResult = createTables();
    if (tableResult != ErrorCode::OK) return tableResult;

    auto ftsResult = createFtsIndex();
    if (ftsResult != ErrorCode::OK) return ftsResult;

    impl_->initialized = true;
    NM_LOG_INFO("VisualMemoryStore initialized: %s", dbPath.c_str());
    return ErrorCode::OK;
}

void VisualMemoryStore::shutdown() {
    if (impl_->db) {
        sqlite3_close(impl_->db);
        impl_->db = nullptr;
    }
    impl_->initialized = false;
}

ErrorCode VisualMemoryStore::createTables() {
    const char* sql = R"(
        CREATE TABLE IF NOT EXISTS visual_memories (
            vmu_id TEXT PRIMARY KEY,
            timestamp TEXT NOT NULL,
            trip_chain_id TEXT NOT NULL,
            user_id TEXT NOT NULL,
            visual_type INTEGER NOT NULL,
            type_info TEXT,
            engram_strength REAL DEFAULT 0.6,
            state INTEGER DEFAULT 0,
            location_cluster TEXT,
            time_bin INTEGER DEFAULT 1,
            cabin_temp REAL DEFAULT 0.0,
            passenger_count INTEGER DEFAULT 1,
            access_count INTEGER DEFAULT 0,
            last_access_time TEXT,
            created_time TEXT NOT NULL
        );

        CREATE INDEX IF NOT EXISTS idx_vmu_user ON visual_memories(user_id);
        CREATE INDEX IF NOT EXISTS idx_vmu_type ON visual_memories(visual_type);
        CREATE INDEX IF NOT EXISTS idx_vmu_trip ON visual_memories(trip_chain_id);
        CREATE INDEX IF NOT EXISTS idx_vmu_session_id ON visual_memories(trip_chain_id);
        CREATE INDEX IF NOT EXISTS idx_vmu_time ON visual_memories(timestamp);

        CREATE TABLE IF NOT EXISTS visual_objects (
            id INTEGER PRIMARY KEY AUTOINCREMENT,
            vmu_id TEXT NOT NULL,
            user_id TEXT NOT NULL,
            object_type TEXT NOT NULL,
            display_name TEXT NOT NULL,
            location_in_cabin TEXT,
            owner_face_id TEXT,
            owner_name TEXT,
            detection_confidence REAL DEFAULT 0.0,
            timestamp TEXT NOT NULL,
            FOREIGN KEY (vmu_id) REFERENCES visual_memories(vmu_id) ON DELETE CASCADE
        );

        CREATE INDEX IF NOT EXISTS idx_vobj_user ON visual_objects(user_id);
        CREATE INDEX IF NOT EXISTS idx_vobj_name ON visual_objects(display_name);
        CREATE INDEX IF NOT EXISTS idx_vobj_owner ON visual_objects(owner_face_id);
    )";

    char* errMsg = nullptr;
    int rc = sqlite3_exec(impl_->db, sql, nullptr, nullptr, &errMsg);
    if (rc != SQLITE_OK) {
        NM_LOG_ERROR("VisualMemoryStore: createTables failed: %s",
                     errMsg ? errMsg : "unknown");
        sqlite3_free(errMsg);
        return ErrorCode::STORAGE_ERROR;
    }

    bool hasSessionCol = false;
    sqlite3_stmt* info = nullptr;
    if (sqlite3_prepare_v2(impl_->db, "PRAGMA table_info(visual_memories);", -1, &info, nullptr) == SQLITE_OK) {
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
        sqlite3_exec(impl_->db, "ALTER TABLE visual_memories ADD COLUMN session_id TEXT;",
                     nullptr, nullptr, nullptr);
    }
    sqlite3_exec(impl_->db,
                 "UPDATE visual_memories SET session_id = trip_chain_id "
                 "WHERE session_id IS NULL OR session_id = '';",
                 nullptr, nullptr, nullptr);
    sqlite3_exec(impl_->db, "DROP VIEW IF EXISTS visual_memories_by_session;", nullptr, nullptr, nullptr);
    sqlite3_exec(impl_->db, R"(
        CREATE VIEW visual_memories_by_session AS
        SELECT vmu_id, timestamp,
               COALESCE(NULLIF(session_id, ''), trip_chain_id) AS session_id,
               trip_chain_id, user_id, visual_type, type_info, engram_strength, state,
               location_cluster, time_bin, cabin_temp, passenger_count,
               access_count, last_access_time, created_time
        FROM visual_memories;
    )", nullptr, nullptr, nullptr);

    return ErrorCode::OK;
}

ErrorCode VisualMemoryStore::createFtsIndex() {
    const char* sql = R"(
        CREATE VIRTUAL TABLE IF NOT EXISTS visual_fts USING fts5(
            vmu_id UNINDEXED,
            user_id UNINDEXED,
            visual_type_text,
            object_name,
            location_text,
            activity_description,
            tokenize='unicode61'
        );
    )";

    char* errMsg = nullptr;
    int rc = sqlite3_exec(impl_->db, sql, nullptr, nullptr, &errMsg);
    if (rc != SQLITE_OK) {
        NM_LOG_ERROR("VisualMemoryStore: createFtsIndex failed: %s",
                     errMsg ? errMsg : "unknown");
        sqlite3_free(errMsg);
        return ErrorCode::STORAGE_ERROR;
    }
    return ErrorCode::OK;
}

// ============================================================
// Helper: build FTS document fields from VMU
// ============================================================

struct FtsFields {
    std::string visualTypeText;
    std::string objectName;
    std::string locationText;
    std::string activityDescription;
};

static FtsFields buildFtsFields(const VisualMemoryUnit& vmu) {
    FtsFields fields;
    fields.visualTypeText = visualEventTypeToString(vmu.visualType);

    if (vmu.objectInfo.has_value()) {
        const auto& obj = vmu.objectInfo.value();
        fields.objectName = obj.displayName + " " + obj.objectType;
        fields.locationText = obj.locationInCabin;
        if (!obj.ownerName.empty()) {
            fields.activityDescription = obj.ownerName + " 放置 " + obj.displayName;
        }
    }
    if (vmu.activityInfo.has_value()) {
        const auto& act = vmu.activityInfo.value();
        fields.activityDescription = act.description;
        if (!act.personName.empty()) {
            fields.objectName = act.personName;
        }
        fields.locationText = act.activityType;
    }
    if (vmu.trafficInfo.has_value()) {
        const auto& trf = vmu.trafficInfo.value();
        fields.objectName = trf.eventType + " " + trf.status;
        fields.locationText = trf.locationName;
        fields.activityDescription = trf.vehicleAction;
    }
    if (vmu.parkingInfo.has_value()) {
        const auto& pkg = vmu.parkingInfo.value();
        fields.objectName = pkg.spotId;
        fields.locationText = pkg.locationName;
        fields.activityDescription = pkg.parkingType;
    }

    // Segment CJK for FTS5
    fields.visualTypeText = segmentCjk(fields.visualTypeText);
    fields.objectName = segmentCjk(fields.objectName);
    fields.locationText = segmentCjk(fields.locationText);
    fields.activityDescription = segmentCjk(fields.activityDescription);

    return fields;
}

// ============================================================
// CRUD: Save
// ============================================================

ErrorCode VisualMemoryStore::saveVisualMemory(const VisualMemoryUnit& vmu) {
    if (!impl_->db) return ErrorCode::STORAGE_ERROR;

    sqlite3_exec(impl_->db, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);

    // Serialize type-specific info
    std::string typeInfo;
    if (vmu.objectInfo.has_value()) typeInfo = serializeObjectInfo(vmu.objectInfo.value());
    else if (vmu.activityInfo.has_value()) typeInfo = serializeActivityInfo(vmu.activityInfo.value());
    else if (vmu.trafficInfo.has_value()) typeInfo = serializeTrafficInfo(vmu.trafficInfo.value());
    else if (vmu.parkingInfo.has_value()) typeInfo = serializeParkingInfo(vmu.parkingInfo.value());

    const char* insertSql = R"(
        INSERT OR REPLACE INTO visual_memories
        (vmu_id, timestamp, trip_chain_id, session_id, user_id, visual_type, type_info,
         engram_strength, state, location_cluster, time_bin, cabin_temp,
         passenger_count, access_count, last_access_time, created_time)
        VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?, ?)
    )";

    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(impl_->db, insertSql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) {
        sqlite3_exec(impl_->db, "ROLLBACK;", nullptr, nullptr, nullptr);
        return ErrorCode::STORAGE_ERROR;
    }

    auto now = serializeTimestamp(std::chrono::system_clock::now());
    sqlite3_bind_text(stmt, 1, vmu.vmuId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, serializeTimestamp(vmu.timestamp).c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, vmu.tripChainId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, vmu.tripChainId.c_str(), -1, SQLITE_TRANSIENT);  // session_id
    sqlite3_bind_text(stmt, 5, vmu.userId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 6, static_cast<int>(vmu.visualType));
    sqlite3_bind_text(stmt, 7, typeInfo.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 8, vmu.engramStrength);
    sqlite3_bind_int(stmt, 9, static_cast<int>(vmu.state));
    sqlite3_bind_text(stmt, 10, vmu.contextSnapshot.locationCluster.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 11, static_cast<int>(vmu.contextSnapshot.timeBin));
    sqlite3_bind_double(stmt, 12, vmu.contextSnapshot.cabinTemperatureCelsius);
    sqlite3_bind_int(stmt, 13, vmu.contextSnapshot.passengerCount);
    sqlite3_bind_int(stmt, 14, vmu.accessCount);
    sqlite3_bind_text(stmt, 15, serializeTimestamp(vmu.lastAccessTime).c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 16, now.c_str(), -1, SQLITE_TRANSIENT);

    rc = sqlite3_step(stmt);
    if (rc != SQLITE_DONE) {
        NM_LOG_ERROR("VisualMemoryStore INSERT failed: %s (sqlite_rc=%d)",
                     sqlite3_errmsg(impl_->db), rc);
        sqlite3_finalize(stmt);
        sqlite3_exec(impl_->db, "ROLLBACK;", nullptr, nullptr, nullptr);
        return ErrorCode::STORAGE_ERROR;
    }
    sqlite3_finalize(stmt);

    // Insert into visual_objects for OBJECT_PLACEMENT events (denormalized for fast recall)
    if (vmu.objectInfo.has_value()) {
        const auto& obj = vmu.objectInfo.value();
        const char* objSql = R"(
            INSERT INTO visual_objects
            (vmu_id, user_id, object_type, display_name, location_in_cabin,
             owner_face_id, owner_name, detection_confidence, timestamp)
            VALUES (?, ?, ?, ?, ?, ?, ?, ?, ?)
        )";
        rc = sqlite3_prepare_v2(impl_->db, objSql, -1, &stmt, nullptr);
        if (rc == SQLITE_OK) {
            sqlite3_bind_text(stmt, 1, vmu.vmuId.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 2, vmu.userId.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 3, obj.objectType.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 4, obj.displayName.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 5, obj.locationInCabin.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 6, obj.ownerFaceId.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(stmt, 7, obj.ownerName.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_double(stmt, 8, obj.detectionConfidence);
            sqlite3_bind_text(stmt, 9, serializeTimestamp(vmu.timestamp).c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_step(stmt);
            sqlite3_finalize(stmt);
        }
    }

    // Insert FTS document
    auto ftsFields = buildFtsFields(vmu);
    const char* ftsSql = R"(
        INSERT INTO visual_fts
        (vmu_id, user_id, visual_type_text, object_name, location_text, activity_description)
        VALUES (?, ?, ?, ?, ?, ?)
    )";
    rc = sqlite3_prepare_v2(impl_->db, ftsSql, -1, &stmt, nullptr);
    if (rc == SQLITE_OK) {
        sqlite3_bind_text(stmt, 1, vmu.vmuId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, vmu.userId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, ftsFields.visualTypeText.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 4, ftsFields.objectName.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 5, ftsFields.locationText.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 6, ftsFields.activityDescription.c_str(), -1, SQLITE_TRANSIENT);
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
// Helper: reconstruct VMU from DB row
// ============================================================

static VisualMemoryUnit reconstructVmu(sqlite3_stmt* stmt) {
    VisualMemoryUnit vmu;
    vmu.vmuId = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
    vmu.timestamp = VisualMemoryStore::deserializeTimestamp(
        reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1)));
    vmu.tripChainId = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 2));
    vmu.userId = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 3));
    vmu.visualType = static_cast<VisualEventType>(sqlite3_column_int(stmt, 4));

    auto typeInfoRaw = sqlite3_column_text(stmt, 5);
    std::string typeInfo = typeInfoRaw ? reinterpret_cast<const char*>(typeInfoRaw) : "";

    vmu.engramStrength = static_cast<float>(sqlite3_column_double(stmt, 6));
    vmu.state = static_cast<MemoryState>(sqlite3_column_int(stmt, 7));

    auto locCluster = sqlite3_column_text(stmt, 8);
    if (locCluster) vmu.contextSnapshot.locationCluster = reinterpret_cast<const char*>(locCluster);
    vmu.contextSnapshot.timeBin = static_cast<TimeBin>(sqlite3_column_int(stmt, 9));
    vmu.contextSnapshot.cabinTemperatureCelsius = static_cast<float>(sqlite3_column_double(stmt, 10));
    vmu.contextSnapshot.passengerCount = sqlite3_column_int(stmt, 11);
    vmu.accessCount = sqlite3_column_int(stmt, 12);

    auto lastAccess = sqlite3_column_text(stmt, 13);
    if (lastAccess) vmu.lastAccessTime = VisualMemoryStore::deserializeTimestamp(
        reinterpret_cast<const char*>(lastAccess));

    auto created = sqlite3_column_text(stmt, 14);
    if (created) vmu.createdTime = VisualMemoryStore::deserializeTimestamp(
        reinterpret_cast<const char*>(created));

    // Deserialize type-specific info
    if (!typeInfo.empty()) {
        switch (vmu.visualType) {
            case VisualEventType::OBJECT_PLACEMENT:
                vmu.objectInfo = VisualMemoryStore::deserializeObjectInfo(typeInfo);
                break;
            case VisualEventType::CABIN_ACTIVITY:
                vmu.activityInfo = VisualMemoryStore::deserializeActivityInfo(typeInfo);
                break;
            case VisualEventType::TRAFFIC_EVENT:
                vmu.trafficInfo = VisualMemoryStore::deserializeTrafficInfo(typeInfo);
                break;
            case VisualEventType::PARKING_EVENT:
                vmu.parkingInfo = VisualMemoryStore::deserializeParkingInfo(typeInfo);
                break;
            default:
                break;
        }
    }

    return vmu;
}

static const char* kSelectAllColumns = R"(
    SELECT vmu_id, timestamp, trip_chain_id, user_id, visual_type, type_info,
           engram_strength, state, location_cluster, time_bin, cabin_temp,
           passenger_count, access_count, last_access_time, created_time
    FROM visual_memories
)";

// ============================================================
// CRUD: Find by ID
// ============================================================

std::optional<VisualMemoryUnit> VisualMemoryStore::findById(const std::string& vmuId) {
    sqlite3* readDb = impl_->getThreadLocalReadConn();
    if (!readDb) readDb = impl_->db;
    if (!readDb) return std::nullopt;

    std::string sql = std::string(kSelectAllColumns) + " WHERE vmu_id = ?";
    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(readDb, sql.c_str(), -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return std::nullopt;

    sqlite3_bind_text(stmt, 1, vmuId.c_str(), -1, SQLITE_TRANSIENT);

    std::optional<VisualMemoryUnit> result;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        result = reconstructVmu(stmt);
    }
    sqlite3_finalize(stmt);
    return result;
}

// ============================================================
// CRUD: Find by user
// ============================================================

std::vector<VisualMemoryUnit> VisualMemoryStore::findByUser(
    const UserId& userId, int32_t maxResults) {

    std::vector<VisualMemoryUnit> results;
    sqlite3* readDb = impl_->getThreadLocalReadConn();
    if (!readDb) readDb = impl_->db;
    if (!readDb) return results;

    std::string sql = std::string(kSelectAllColumns) +
        " WHERE user_id = ? ORDER BY timestamp DESC LIMIT ?";
    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(readDb, sql.c_str(), -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return results;

    sqlite3_bind_text(stmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 2, maxResults);

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        results.push_back(reconstructVmu(stmt));
    }
    sqlite3_finalize(stmt);
    return results;
}

// ============================================================
// CRUD: Find by type
// ============================================================

std::vector<VisualMemoryUnit> VisualMemoryStore::findByType(
    const UserId& userId, VisualEventType type, int32_t maxResults) {

    std::vector<VisualMemoryUnit> results;
    sqlite3* readDb = impl_->getThreadLocalReadConn();
    if (!readDb) readDb = impl_->db;
    if (!readDb) return results;

    std::string sql = std::string(kSelectAllColumns) +
        " WHERE user_id = ? AND visual_type = ? ORDER BY timestamp DESC LIMIT ?";
    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(readDb, sql.c_str(), -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return results;

    sqlite3_bind_text(stmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 2, static_cast<int>(type));
    sqlite3_bind_int(stmt, 3, maxResults);

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        results.push_back(reconstructVmu(stmt));
    }
    sqlite3_finalize(stmt);
    return results;
}

// ============================================================
// CRUD: Find by time range
// ============================================================

std::vector<VisualMemoryUnit> VisualMemoryStore::findByTimeRange(
    const UserId& userId, Timestamp rangeStart, Timestamp rangeEnd,
    int32_t maxResults) {

    std::vector<VisualMemoryUnit> results;
    sqlite3* readDb = impl_->getThreadLocalReadConn();
    if (!readDb) readDb = impl_->db;
    if (!readDb) return results;

    std::string sql = std::string(kSelectAllColumns) +
        " WHERE user_id = ? AND timestamp >= ? AND timestamp <= ? ORDER BY timestamp DESC LIMIT ?";
    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(readDb, sql.c_str(), -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return results;

    sqlite3_bind_text(stmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, serializeTimestamp(rangeStart).c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, serializeTimestamp(rangeEnd).c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 4, maxResults);

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        results.push_back(reconstructVmu(stmt));
    }
    sqlite3_finalize(stmt);
    return results;
}

// ============================================================
// CRUD: Update
// ============================================================

ErrorCode VisualMemoryStore::updateVisualMemory(const VisualMemoryUnit& vmu) {
    if (!impl_->db) return ErrorCode::STORAGE_ERROR;

    std::string typeInfo;
    if (vmu.objectInfo.has_value()) typeInfo = serializeObjectInfo(vmu.objectInfo.value());
    else if (vmu.activityInfo.has_value()) typeInfo = serializeActivityInfo(vmu.activityInfo.value());
    else if (vmu.trafficInfo.has_value()) typeInfo = serializeTrafficInfo(vmu.trafficInfo.value());
    else if (vmu.parkingInfo.has_value()) typeInfo = serializeParkingInfo(vmu.parkingInfo.value());

    const char* sql = R"(
        UPDATE visual_memories SET
            type_info = ?, engram_strength = ?, state = ?,
            access_count = ?, last_access_time = ?
        WHERE vmu_id = ?
    )";

    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(impl_->db, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return ErrorCode::STORAGE_ERROR;

    sqlite3_bind_text(stmt, 1, typeInfo.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 2, vmu.engramStrength);
    sqlite3_bind_int(stmt, 3, static_cast<int>(vmu.state));
    sqlite3_bind_int(stmt, 4, vmu.accessCount);
    sqlite3_bind_text(stmt, 5, serializeTimestamp(vmu.lastAccessTime).c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 6, vmu.vmuId.c_str(), -1, SQLITE_TRANSIENT);

    rc = sqlite3_step(stmt);
    sqlite3_finalize(stmt);
    return (rc == SQLITE_DONE) ? ErrorCode::OK : ErrorCode::STORAGE_ERROR;
}

// ============================================================
// CRUD: Remove
// ============================================================

ErrorCode VisualMemoryStore::removeVisualMemory(const std::string& vmuId) {
    if (!impl_->db) return ErrorCode::STORAGE_ERROR;

    sqlite3_exec(impl_->db, "BEGIN TRANSACTION;", nullptr, nullptr, nullptr);

    sqlite3_stmt* stmt = nullptr;

    // Delete FTS
    const char* ftsSql = "DELETE FROM visual_fts WHERE vmu_id = ?";
    sqlite3_prepare_v2(impl_->db, ftsSql, -1, &stmt, nullptr);
    if (stmt) {
        sqlite3_bind_text(stmt, 1, vmuId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt); sqlite3_finalize(stmt);
    }

    // Delete objects
    const char* objSql = "DELETE FROM visual_objects WHERE vmu_id = ?";
    sqlite3_prepare_v2(impl_->db, objSql, -1, &stmt, nullptr);
    if (stmt) {
        sqlite3_bind_text(stmt, 1, vmuId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt); sqlite3_finalize(stmt);
    }

    // Delete main record
    const char* mainSql = "DELETE FROM visual_memories WHERE vmu_id = ?";
    sqlite3_prepare_v2(impl_->db, mainSql, -1, &stmt, nullptr);
    if (stmt) {
        sqlite3_bind_text(stmt, 1, vmuId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt); sqlite3_finalize(stmt);
    }

    sqlite3_exec(impl_->db, "COMMIT;", nullptr, nullptr, nullptr);
    return ErrorCode::OK;
}

ErrorCode VisualMemoryStore::removeByUser(const UserId& userId) {
    if (!impl_->db) return ErrorCode::STORAGE_ERROR;

    const char* sql = "SELECT vmu_id FROM visual_memories WHERE user_id = ?";
    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(impl_->db, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return ErrorCode::STORAGE_ERROR;

    sqlite3_bind_text(stmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);

    std::vector<std::string> vmuIds;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        vmuIds.emplace_back(reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0)));
    }
    sqlite3_finalize(stmt);

    for (const auto& vmuId : vmuIds) {
        removeVisualMemory(vmuId);
    }
    return ErrorCode::OK;
}

// ============================================================
// Object recall queries
// ============================================================

std::vector<VisualMemoryUnit> VisualMemoryStore::findObjectByName(
    const UserId& userId, const std::string& objectName, int32_t maxResults) {

    std::vector<VisualMemoryUnit> results;
    sqlite3* readDb = impl_->getThreadLocalReadConn();
    if (!readDb) readDb = impl_->db;
    if (!readDb) return results;

    // Search denormalized visual_objects table for fast object recall
    const char* sql = R"(
        SELECT o.vmu_id FROM visual_objects o
        JOIN visual_memories v ON o.vmu_id = v.vmu_id
        WHERE o.user_id = ?
          AND (o.display_name LIKE ? OR o.object_type LIKE ?)
          AND v.state != 7
        ORDER BY o.timestamp DESC
        LIMIT ?
    )";

    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(readDb, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return results;

    std::string pattern = "%" + objectName + "%";
    sqlite3_bind_text(stmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, pattern.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, pattern.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 4, maxResults);

    std::vector<std::string> vmuIds;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        vmuIds.emplace_back(reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0)));
    }
    sqlite3_finalize(stmt);

    for (const auto& vmuId : vmuIds) {
        auto vmu = findById(vmuId);
        if (vmu.has_value()) results.push_back(std::move(vmu.value()));
    }
    return results;
}

std::vector<VisualMemoryUnit> VisualMemoryStore::findObjectsByPerson(
    const UserId& userId, const std::string& faceId, int32_t maxResults) {

    std::vector<VisualMemoryUnit> results;
    sqlite3* readDb = impl_->getThreadLocalReadConn();
    if (!readDb) readDb = impl_->db;
    if (!readDb) return results;

    const char* sql = R"(
        SELECT o.vmu_id FROM visual_objects o
        JOIN visual_memories v ON o.vmu_id = v.vmu_id
        WHERE o.user_id = ? AND o.owner_face_id = ? AND v.state != 7
        ORDER BY o.timestamp DESC LIMIT ?
    )";

    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(readDb, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return results;

    sqlite3_bind_text(stmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, faceId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 3, maxResults);

    std::vector<std::string> vmuIds;
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        vmuIds.emplace_back(reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0)));
    }
    sqlite3_finalize(stmt);

    for (const auto& vmuId : vmuIds) {
        auto vmu = findById(vmuId);
        if (vmu.has_value()) results.push_back(std::move(vmu.value()));
    }
    return results;
}

// ============================================================
// Activity queries
// ============================================================

std::vector<VisualMemoryUnit> VisualMemoryStore::findActivitiesByPerson(
    const UserId& userId, const std::string& faceId, int32_t maxResults) {

    std::vector<VisualMemoryUnit> results;
    sqlite3* readDb = impl_->getThreadLocalReadConn();
    if (!readDb) readDb = impl_->db;
    if (!readDb) return results;

    std::string sql = std::string(kSelectAllColumns) +
        " WHERE user_id = ? AND visual_type = ? AND type_info LIKE ? AND state != 7"
        " ORDER BY timestamp DESC LIMIT ?";

    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(readDb, sql.c_str(), -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return results;

    std::string facePattern = "%personFaceId=" + faceId + "%";
    sqlite3_bind_text(stmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 2, static_cast<int>(VisualEventType::CABIN_ACTIVITY));
    sqlite3_bind_text(stmt, 3, facePattern.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 4, maxResults);

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        results.push_back(reconstructVmu(stmt));
    }
    sqlite3_finalize(stmt);
    return results;
}

// ============================================================
// Parking queries
// ============================================================

std::vector<VisualMemoryUnit> VisualMemoryStore::findRecentParking(
    const UserId& userId, int32_t maxResults) {

    std::vector<VisualMemoryUnit> results;
    sqlite3* readDb = impl_->getThreadLocalReadConn();
    if (!readDb) readDb = impl_->db;
    if (!readDb) return results;

    std::string sql = std::string(kSelectAllColumns) +
        " WHERE user_id = ? AND visual_type = ? AND state != 7"
        " ORDER BY timestamp DESC LIMIT ?";

    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(readDb, sql.c_str(), -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return results;

    sqlite3_bind_text(stmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 2, static_cast<int>(VisualEventType::PARKING_EVENT));
    sqlite3_bind_int(stmt, 3, maxResults);

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        results.push_back(reconstructVmu(stmt));
    }
    sqlite3_finalize(stmt);
    return results;
}

// ============================================================
// Traffic queries (geo-proximity using Haversine approximation)
// ============================================================

std::vector<VisualMemoryUnit> VisualMemoryStore::findTrafficNearLocation(
    const UserId& userId, double latitude, double longitude,
    double radiusKm, int32_t maxResults) {

    std::vector<VisualMemoryUnit> results;
    sqlite3* readDb = impl_->getThreadLocalReadConn();
    if (!readDb) readDb = impl_->db;
    if (!readDb) return results;

    // Load all traffic events for this user, then filter by distance in-memory
    // (SQLite does not have native geo functions; for small datasets this is efficient)
    std::string sql = std::string(kSelectAllColumns) +
        " WHERE user_id = ? AND visual_type = ? AND state != 7"
        " ORDER BY timestamp DESC";

    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(readDb, sql.c_str(), -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return results;

    sqlite3_bind_text(stmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int(stmt, 2, static_cast<int>(VisualEventType::TRAFFIC_EVENT));

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        auto vmu = reconstructVmu(stmt);
        if (!vmu.trafficInfo.has_value()) continue;

        const auto& geo = vmu.trafficInfo.value().locationGeo;

        // Haversine distance approximation
        double dLat = (geo.latitude - latitude) * M_PI / 180.0;
        double dLon = (geo.longitude - longitude) * M_PI / 180.0;
        double lat1Rad = latitude * M_PI / 180.0;
        double lat2Rad = geo.latitude * M_PI / 180.0;

        double haversineA = std::sin(dLat / 2) * std::sin(dLat / 2) +
                            std::cos(lat1Rad) * std::cos(lat2Rad) *
                            std::sin(dLon / 2) * std::sin(dLon / 2);
        double haversineC = 2 * std::atan2(std::sqrt(haversineA), std::sqrt(1 - haversineA));
        double distanceKm = 6371.0 * haversineC;

        if (distanceKm <= radiusKm) {
            results.push_back(std::move(vmu));
            if (static_cast<int32_t>(results.size()) >= maxResults) break;
        }
    }
    sqlite3_finalize(stmt);
    return results;
}

// ============================================================
// Full-text search
// ============================================================

std::vector<VisualMemoryStore::VisualSearchResult> VisualMemoryStore::search(
    const std::string& query, const UserId& userId, int32_t maxResults) const {

    std::vector<VisualSearchResult> results;
    sqlite3* readDb = impl_->getThreadLocalReadConn();
    if (!readDb) readDb = impl_->db;
    if (!readDb) return results;

    std::string ftsQuery = buildSearchQuery(query);

    const char* sql = R"(
        SELECT f.vmu_id, rank,
               snippet(visual_fts, 3, '<b>', '</b>', '...', 20),
               v.visual_type, v.engram_strength, v.timestamp
        FROM visual_fts f
        JOIN visual_memories v ON f.vmu_id = v.vmu_id
        WHERE visual_fts MATCH ?
          AND f.user_id = ?
          AND v.state != 7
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
        VisualSearchResult result;
        result.vmuId = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
        result.score = static_cast<float>(-sqlite3_column_double(stmt, 1));
        auto snippet = sqlite3_column_text(stmt, 2);
        if (snippet) result.matchedSnippet = reinterpret_cast<const char*>(snippet);
        result.visualType = static_cast<VisualEventType>(sqlite3_column_int(stmt, 3));
        result.engramStrength = static_cast<float>(sqlite3_column_double(stmt, 4));
        result.timestamp = deserializeTimestamp(
            reinterpret_cast<const char*>(sqlite3_column_text(stmt, 5)));
        results.push_back(std::move(result));
    }
    sqlite3_finalize(stmt);

    if (!results.empty()) {
        float maxScore = results[0].score;
        if (maxScore > 0) {
            for (auto& r : results) r.score /= maxScore;
        }
    }

    return results;
}

// ============================================================
// Maintenance
// ============================================================

int64_t VisualMemoryStore::countByUser(const UserId& userId) const {
    sqlite3* readDb = impl_->getThreadLocalReadConn();
    if (!readDb) readDb = impl_->db;
    if (!readDb) return 0;

    const char* sql = "SELECT COUNT(*) FROM visual_memories WHERE user_id = ?";
    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(readDb, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return 0;

    sqlite3_bind_text(stmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
    int64_t count = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW) count = sqlite3_column_int64(stmt, 0);
    sqlite3_finalize(stmt);
    return count;
}

int64_t VisualMemoryStore::totalCount() const {
    sqlite3* readDb = impl_->getThreadLocalReadConn();
    if (!readDb) readDb = impl_->db;
    if (!readDb) return 0;

    const char* sql = "SELECT COUNT(*) FROM visual_memories";
    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(readDb, sql, -1, &stmt, nullptr);
    if (rc != SQLITE_OK) return 0;

    int64_t count = 0;
    if (sqlite3_step(stmt) == SQLITE_ROW) count = sqlite3_column_int64(stmt, 0);
    sqlite3_finalize(stmt);
    return count;
}

ErrorCode VisualMemoryStore::decayStrengths(float decayDelta, int32_t olderThanDays) {
    if (!impl_->db) return ErrorCode::STORAGE_ERROR;

    auto cutoff = std::chrono::system_clock::now() - std::chrono::hours(24 * olderThanDays);
    std::string cutoffStr = serializeTimestamp(cutoff);

    const char* sql = R"(
        UPDATE visual_memories SET engram_strength = MAX(0.0, engram_strength - ?)
        WHERE timestamp < ? AND state NOT IN (5, 7)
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

ErrorCode VisualMemoryStore::removeForgotten(float strengthThreshold) {
    if (!impl_->db) return ErrorCode::STORAGE_ERROR;

    const char* findSql = R"(
        SELECT vmu_id FROM visual_memories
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

    for (const auto& vmuId : toRemove) removeVisualMemory(vmuId);

    NM_LOG_DEBUG("VisualMemoryStore: removed %zu forgotten visual memories", toRemove.size());
    return ErrorCode::OK;
}

ErrorCode VisualMemoryStore::removeExpired() {
    if (!impl_->db) return ErrorCode::STORAGE_ERROR;

    auto now = std::chrono::system_clock::now();

    // Remove expired traffic events
    auto trafficCutoff = now - std::chrono::hours(24 * config_.visualMemory.trafficRetentionDays);
    std::string trafficCutoffStr = serializeTimestamp(trafficCutoff);

    const char* trafficSql = R"(
        SELECT vmu_id FROM visual_memories
        WHERE visual_type = ? AND timestamp < ?
    )";

    sqlite3_stmt* stmt = nullptr;
    int rc = sqlite3_prepare_v2(impl_->db, trafficSql, -1, &stmt, nullptr);
    if (rc == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, static_cast<int>(VisualEventType::TRAFFIC_EVENT));
        sqlite3_bind_text(stmt, 2, trafficCutoffStr.c_str(), -1, SQLITE_TRANSIENT);

        std::vector<std::string> toRemove;
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            toRemove.emplace_back(reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0)));
        }
        sqlite3_finalize(stmt);
        for (const auto& vmuId : toRemove) removeVisualMemory(vmuId);
    }

    // Remove expired object placement events
    auto objectCutoff = now - std::chrono::hours(24 * config_.visualMemory.objectRetentionDays);
    std::string objectCutoffStr = serializeTimestamp(objectCutoff);

    const char* objectSql = R"(
        SELECT vmu_id FROM visual_memories
        WHERE visual_type = ? AND timestamp < ?
    )";

    rc = sqlite3_prepare_v2(impl_->db, objectSql, -1, &stmt, nullptr);
    if (rc == SQLITE_OK) {
        sqlite3_bind_int(stmt, 1, static_cast<int>(VisualEventType::OBJECT_PLACEMENT));
        sqlite3_bind_text(stmt, 2, objectCutoffStr.c_str(), -1, SQLITE_TRANSIENT);

        std::vector<std::string> toRemove;
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            toRemove.emplace_back(reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0)));
        }
        sqlite3_finalize(stmt);
        for (const auto& vmuId : toRemove) removeVisualMemory(vmuId);
    }

    return ErrorCode::OK;
}

void VisualMemoryStore::checkpoint() {
    if (impl_->db) {
        sqlite3_wal_checkpoint_v2(impl_->db, nullptr, SQLITE_CHECKPOINT_PASSIVE,
                                   nullptr, nullptr);
    }
}

void VisualMemoryStore::shrinkMemory() {
    if (impl_->db) {
        sqlite3_db_release_memory(impl_->db);
    }
}

} // namespace neuromem
