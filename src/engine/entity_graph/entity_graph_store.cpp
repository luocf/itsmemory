#include "engine/entity_graph/entity_graph_store.h"

#include <sqlite3.h>
#include <algorithm>
#include <cctype>
#include <cmath>
#include <sstream>
#include <unordered_map>
#include <unordered_set>

#include "common/logger.h"

namespace neuromem {

namespace {

uint64_t fnv1a64(const std::string& s) {
    uint64_t hash = 14695981039346656037ULL;
    for (unsigned char ch : s) {
        hash ^= static_cast<uint64_t>(ch);
        hash *= 1099511628211ULL;
    }
    return hash;
}

std::string normalizeEntityName(const std::string& name) {
    std::string out;
    out.reserve(name.size());
    for (unsigned char ch : name) {
        if (std::isspace(ch)) {
            if (!out.empty() && out.back() != ' ') {
                out += ' ';
            }
        } else if (ch < 0x80) {
            out += static_cast<char>(std::tolower(ch));
        } else {
            out += static_cast<char>(ch);
        }
    }
    while (!out.empty() && out.back() == ' ') {
        out.pop_back();
    }
    return out;
}

bool containsUtf8Substring(const std::string& haystack, const std::string& needle) {
    if (needle.empty() || haystack.empty()) {
        return false;
    }
    return haystack.find(needle) != std::string::npos;
}

GraphRelType inferRelationshipFromContext(const std::string& context) {
    if (context.find("老婆") != std::string::npos ||
        context.find("妻子") != std::string::npos ||
        context.find("老公") != std::string::npos ||
        context.find("丈夫") != std::string::npos) {
        return GraphRelType::SPOUSE_OF;
    }
    if (context.find("孩子") != std::string::npos ||
        context.find("儿子") != std::string::npos ||
        context.find("女儿") != std::string::npos ||
        context.find("宝宝") != std::string::npos) {
        return GraphRelType::PARENT_OF;
    }
    if (context.find("同事") != std::string::npos) {
        return GraphRelType::COLLEAGUE_OF;
    }
    return GraphRelType::RELATED_TO;
}

std::string makeEntityId(const UserId& userId, EntityType type, const std::string& normalized) {
    std::string key = userId + "|" + entityTypeToString(type) + "|" + normalized;
    uint64_t h = fnv1a64(key);
    char buf[64];
    snprintf(buf, sizeof(buf), "ent_%016llx", static_cast<unsigned long long>(h));
    return std::string(buf);
}

std::string makeEdgeId(const std::string& src, const std::string& dst, GraphRelType rel) {
    std::string key = src + "|" + dst + "|" + graphRelTypeToString(rel);
    uint64_t h = fnv1a64(key);
    char buf[64];
    snprintf(buf, sizeof(buf), "edge_%016llx", static_cast<unsigned long long>(h));
    return std::string(buf);
}

} // namespace

struct EntityGraphStore::Impl {
    sqlite3* db = nullptr;
    std::string dbPath;
};

EntityGraphStore::EntityGraphStore(const Config& config) : config_(config) {
    impl_ = std::make_unique<Impl>();
}

EntityGraphStore::~EntityGraphStore() {
    close();
}

ErrorCode EntityGraphStore::initialize(const std::string& dbPath) {
    impl_->dbPath = dbPath;
    int rc = sqlite3_open(dbPath.c_str(), &impl_->db);
    if (rc != SQLITE_OK) {
        NM_LOG_ERROR("EntityGraphStore: failed to open %s: %s",
                     dbPath.c_str(), sqlite3_errmsg(impl_->db));
        return ErrorCode::STORAGE_ERROR;
    }

    sqlite3_exec(impl_->db, "PRAGMA journal_mode=WAL;", nullptr, nullptr, nullptr);
    sqlite3_exec(impl_->db, "PRAGMA synchronous=NORMAL;", nullptr, nullptr, nullptr);

    const char* schema = R"(
        CREATE TABLE IF NOT EXISTS entities (
            entity_id TEXT PRIMARY KEY,
            user_id TEXT NOT NULL,
            entity_type TEXT NOT NULL,
            display_name TEXT NOT NULL,
            normalized_name TEXT NOT NULL,
            created_at INTEGER NOT NULL,
            updated_at INTEGER NOT NULL
        );
        CREATE INDEX IF NOT EXISTS idx_entities_user_norm
            ON entities(user_id, normalized_name);

        CREATE TABLE IF NOT EXISTS graph_edges (
            edge_id TEXT PRIMARY KEY,
            user_id TEXT NOT NULL,
            src_entity_id TEXT NOT NULL,
            dst_entity_id TEXT NOT NULL,
            rel_type TEXT NOT NULL,
            weight REAL NOT NULL DEFAULT 1.0,
            source_emu_id TEXT,
            created_at INTEGER NOT NULL,
            UNIQUE(user_id, src_entity_id, dst_entity_id, rel_type)
        );
        CREATE INDEX IF NOT EXISTS idx_edges_src ON graph_edges(user_id, src_entity_id);
        CREATE INDEX IF NOT EXISTS idx_edges_dst ON graph_edges(user_id, dst_entity_id);

        CREATE TABLE IF NOT EXISTS emu_mentions (
            emu_id TEXT NOT NULL,
            entity_id TEXT NOT NULL,
            user_id TEXT NOT NULL,
            PRIMARY KEY(emu_id, entity_id)
        );
        CREATE INDEX IF NOT EXISTS idx_mentions_entity
            ON emu_mentions(user_id, entity_id);
    )";

    char* errMsg = nullptr;
    rc = sqlite3_exec(impl_->db, schema, nullptr, nullptr, &errMsg);
    if (rc != SQLITE_OK) {
        NM_LOG_ERROR("EntityGraphStore schema error: %s", errMsg ? errMsg : "unknown");
        sqlite3_free(errMsg);
        return ErrorCode::STORAGE_ERROR;
    }

    NM_LOG_INFO("EntityGraphStore initialized: %s", dbPath.c_str());
    return ErrorCode::OK;
}

void EntityGraphStore::close() {
    if (impl_->db) {
        sqlite3_close(impl_->db);
        impl_->db = nullptr;
    }
}

std::string EntityGraphStore::selfEntityId(const UserId& userId) const {
    return makeEntityId(userId, EntityType::PERSON, "self");
}

std::string EntityGraphStore::upsertEntity(const UserId& userId,
                                          EntityType type,
                                          const std::string& displayName) {
    if (userId.empty() || displayName.empty()) {
        return {};
    }

    std::string normalized = normalizeEntityName(displayName);
    if (normalized.empty()) {
        return {};
    }

    std::string entityId = makeEntityId(userId, type, normalized);
    auto now = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();

    const char* sql = R"(
        INSERT INTO entities(entity_id, user_id, entity_type, display_name, normalized_name, created_at, updated_at)
        VALUES(?, ?, ?, ?, ?, ?, ?)
        ON CONFLICT(entity_id) DO UPDATE SET
            display_name = excluded.display_name,
            updated_at = excluded.updated_at
    )";

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(impl_->db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        return entityId;
    }

    std::string typeStr = entityTypeToString(type);
    sqlite3_bind_text(stmt, 1, entityId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, userId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, typeStr.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, displayName.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 5, normalized.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 6, now);
    sqlite3_bind_int64(stmt, 7, now);
    sqlite3_step(stmt);
    sqlite3_finalize(stmt);

    return entityId;
}

void EntityGraphStore::linkEmuMention(const UserId& userId,
                                      const EmuId& emuId,
                                      const std::string& entityId) {
    if (userId.empty() || emuId.empty() || entityId.empty()) {
        return;
    }

    const char* sql = R"(
        INSERT OR IGNORE INTO emu_mentions(emu_id, entity_id, user_id)
        VALUES(?, ?, ?)
    )";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(impl_->db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        return;
    }
    sqlite3_bind_text(stmt, 1, emuId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, entityId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, userId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_step(stmt);
    sqlite3_finalize(stmt);
}

void EntityGraphStore::upsertEdge(const UserId& userId,
                                  const std::string& srcId,
                                  const std::string& dstId,
                                  GraphRelType rel,
                                  float weight,
                                  const EmuId& sourceEmuId) {
    if (userId.empty() || srcId.empty() || dstId.empty() || srcId == dstId) {
        return;
    }

    std::string edgeId = makeEdgeId(srcId, dstId, rel);
    auto now = std::chrono::duration_cast<std::chrono::seconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    std::string relStr = graphRelTypeToString(rel);

    const char* sql = R"(
        INSERT INTO graph_edges(edge_id, user_id, src_entity_id, dst_entity_id, rel_type, weight, source_emu_id, created_at)
        VALUES(?, ?, ?, ?, ?, ?, ?, ?)
        ON CONFLICT(user_id, src_entity_id, dst_entity_id, rel_type) DO UPDATE SET
            weight = MAX(graph_edges.weight, excluded.weight),
            source_emu_id = COALESCE(excluded.source_emu_id, graph_edges.source_emu_id)
    )";

    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(impl_->db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        return;
    }

    sqlite3_bind_text(stmt, 1, edgeId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, userId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 3, srcId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 4, dstId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 5, relStr.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_double(stmt, 6, weight);
    sqlite3_bind_text(stmt, 7, sourceEmuId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_int64(stmt, 8, now);
    sqlite3_step(stmt);
    sqlite3_finalize(stmt);
}

void EntityGraphStore::indexFromEmu(const EventMemoryUnit& emu,
                                    const std::vector<ExtractedEntity>& entities) {
    if (!config_.entityGraph.enabled || !impl_->db) {
        return;
    }

    UserId userId = emu.userId;
    if (userId.empty()) {
        return;
    }

    const std::string selfId = upsertEntity(userId, EntityType::PERSON, "self");
    linkEmuMention(userId, emu.emuId, selfId);

    // Preference slot from action type
    if (emu.eventType == ParsedAction::CLIMATE_ADJUST) {
        std::string slotName = "preference:ac_temp";
        std::string slotId = upsertEntity(userId, EntityType::PREFERENCE_SLOT, slotName);
        linkEmuMention(userId, emu.emuId, slotId);
        upsertEdge(userId, selfId, slotId, GraphRelType::PREFERS_VALUE, emu.engramStrength, emu.emuId);
    } else if (emu.eventType == ParsedAction::MEDIA_CONTROL) {
        std::string slotName = "preference:music";
        std::string slotId = upsertEntity(userId, EntityType::PREFERENCE_SLOT, slotName);
        linkEmuMention(userId, emu.emuId, slotId);
        upsertEdge(userId, selfId, slotId, GraphRelType::PREFERS_VALUE, emu.engramStrength, emu.emuId);
    }

    for (const auto& ent : entities) {
        EntityType etype = entityTypeFromExtracted(ent.entityType);
        if (etype == EntityType::UNKNOWN) {
            continue;
        }

        std::string entityId = upsertEntity(userId, etype, ent.entityValue);
        if (entityId.empty()) {
            continue;
        }
        linkEmuMention(userId, emu.emuId, entityId);

        if (etype == EntityType::PERSON && ent.entityType == "RELATIONSHIP") {
            GraphRelType rel = inferRelationshipFromContext(ent.entityContext);
            upsertEdge(userId, selfId, entityId, rel, ent.confidence > 0 ? ent.confidence : 0.8f,
                       emu.emuId);
        } else if (etype == EntityType::PLACE) {
            // Robot-only branch: places are rooms/landmarks, not commute destinations.
            const GraphRelType placeRel =
                (config_.domain.name == "robot" || emu.eventType == ParsedAction::ITEM_PLACEMENT)
                    ? GraphRelType::RELATED_TO
                    : GraphRelType::COMMUTE_TO;
            upsertEdge(userId, selfId, entityId, placeRel,
                       ent.confidence > 0 ? ent.confidence : 0.7f, emu.emuId);
        } else if (etype == EntityType::OBJECT) {
            upsertEdge(userId, selfId, entityId, GraphRelType::RELATED_TO,
                       ent.confidence > 0 ? ent.confidence : 0.7f, emu.emuId);
            // Default household ownership: object OWNED_BY self (host user).
            if (config_.domain.name == "robot") {
                upsertEdge(userId, entityId, selfId, GraphRelType::OWNED_BY,
                           ent.confidence > 0 ? ent.confidence : 0.7f, emu.emuId);
            }
        } else {
            upsertEdge(userId, selfId, entityId, GraphRelType::RELATED_TO,
                       ent.confidence > 0 ? ent.confidence : 0.6f, emu.emuId);
        }
    }

    // Robot / placement: write LOCATED_IN and supersede previous object locations
    if (emu.eventType == ParsedAction::ITEM_PLACEMENT ||
        emu.eventType == ParsedAction::VOICE_COMMAND) {
        indexObjectLocationsFromEmu(emu, entities);
        indexOwnershipFromEmu(emu, entities);
    }

    // Backfill mentions: entity names appearing in EMU raw text
    const char* sql = R"(
        SELECT entity_id, display_name, normalized_name FROM entities WHERE user_id = ?
    )";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(impl_->db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        return;
    }
    sqlite3_bind_text(stmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);

    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const char* eid = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
        const char* display = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
        const char* norm = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 2));
        if (!eid || !display || !norm) {
            continue;
        }
        std::string normStr(norm);
        if (normStr == "self" || normStr.size() < 2) {
            continue;
        }
        if (containsUtf8Substring(emu.rawText, display) ||
            containsUtf8Substring(emu.rawText, normStr)) {
            linkEmuMention(userId, emu.emuId, eid);
        }
    }
    sqlite3_finalize(stmt);
}

std::unordered_set<EmuId> EntityGraphStore::listSupersededEmuIds(
    const UserId& userId) const {
    std::unordered_set<EmuId> out;
    if (!config_.entityGraph.enabled || !impl_->db || userId.empty()) {
        return out;
    }
    // dst EMU_REF of a supersedes edge is the stale fact (new SUPERSEDES old).
    const char* sql = R"(
        SELECT DISTINCT e.display_name
        FROM graph_edges ge
        JOIN entities e
          ON e.user_id = ge.user_id AND e.entity_id = ge.dst_entity_id
        WHERE ge.user_id = ?
          AND ge.rel_type = 'supersedes'
          AND e.entity_type = 'EMU_REF'
          AND e.display_name IS NOT NULL
          AND e.display_name != ''
    )";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(impl_->db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        return out;
    }
    sqlite3_bind_text(stmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const char* name = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
        if (name && name[0] != '\0') {
            out.insert(name);
        }
    }
    sqlite3_finalize(stmt);
    return out;
}

void EntityGraphStore::addSupersedesEdges(const UserId& userId,
                                         const EmuId& newEmuId,
                                         const std::vector<EmuId>& supersededEmuIds) {
    if (!config_.entityGraph.enabled || !impl_->db || userId.empty() || newEmuId.empty()) {
        return;
    }

    const std::string newRefId = upsertEntity(userId, EntityType::EMU_REF, newEmuId);
    linkEmuMention(userId, newEmuId, newRefId);

    for (const auto& oldEmuId : supersededEmuIds) {
        if (oldEmuId.empty() || oldEmuId == newEmuId) {
            continue;
        }
        const std::string oldRefId = upsertEntity(userId, EntityType::EMU_REF, oldEmuId);
        linkEmuMention(userId, oldEmuId, oldRefId);
        upsertEdge(userId, newRefId, oldRefId, GraphRelType::SUPERSEDES, 1.0f, newEmuId);
    }
}

std::vector<EmuId> EntityGraphStore::findLocatedInSourceEmus(
    const UserId& userId, const std::string& objectEntityId) const {
    std::vector<EmuId> out;
    if (!impl_->db || userId.empty() || objectEntityId.empty()) {
        return out;
    }
    const char* sql = R"(
        SELECT DISTINCT source_emu_id FROM graph_edges
        WHERE user_id = ? AND src_entity_id = ? AND rel_type = 'located_in'
          AND source_emu_id IS NOT NULL AND source_emu_id != ''
    )";
    sqlite3_stmt* stmt = nullptr;
    if (sqlite3_prepare_v2(impl_->db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
        return out;
    }
    sqlite3_bind_text(stmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
    sqlite3_bind_text(stmt, 2, objectEntityId.c_str(), -1, SQLITE_TRANSIENT);
    while (sqlite3_step(stmt) == SQLITE_ROW) {
        const char* emu = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
        if (emu) {
            out.emplace_back(emu);
        }
    }
    sqlite3_finalize(stmt);
    return out;
}

std::vector<EmuId> EntityGraphStore::upsertObjectLocation(
    const UserId& userId,
    const EmuId& emuId,
    const std::string& objectName,
    const std::string& placeName,
    float confidence) {
    std::vector<EmuId> superseded;
    if (!config_.entityGraph.enabled || !impl_->db || userId.empty() || emuId.empty() ||
        objectName.empty() || placeName.empty()) {
        return superseded;
    }

    const std::string objectId = upsertEntity(userId, EntityType::OBJECT, objectName);
    const std::string placeId = upsertEntity(userId, EntityType::PLACE, placeName);
    if (objectId.empty() || placeId.empty()) {
        return superseded;
    }

    linkEmuMention(userId, emuId, objectId);
    linkEmuMention(userId, emuId, placeId);

    superseded = findLocatedInSourceEmus(userId, objectId);
    superseded.erase(std::remove(superseded.begin(), superseded.end(), emuId), superseded.end());

    // Replace prior located_in edges for this object (one active location).
    const char* delSql = R"(
        DELETE FROM graph_edges
        WHERE user_id = ? AND src_entity_id = ? AND rel_type = 'located_in'
    )";
    sqlite3_stmt* delStmt = nullptr;
    if (sqlite3_prepare_v2(impl_->db, delSql, -1, &delStmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(delStmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(delStmt, 2, objectId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(delStmt);
        sqlite3_finalize(delStmt);
    }

    const float weight = confidence > 0.0f ? confidence : 0.85f;
    upsertEdge(userId, objectId, placeId, GraphRelType::LOCATED_IN, weight, emuId);

    // Optional NEAR edge to place landmark text (helps graph recall).
    upsertEdge(userId, objectId, placeId, GraphRelType::NEAR, weight * 0.5f, emuId);

    if (!superseded.empty()) {
        addSupersedesEdges(userId, emuId, superseded);
        NM_LOG_INFO("Object location supersede: object=%s place=%s new=%s old=%zu",
                    objectName.c_str(), placeName.c_str(), emuId.c_str(), superseded.size());
    }
    return superseded;
}

void EntityGraphStore::indexObjectLocationsFromEmu(
    const EventMemoryUnit& emu, const std::vector<ExtractedEntity>& entities) {
    if (emu.userId.empty() || emu.emuId.empty()) {
        return;
    }

    std::vector<std::string> objects;
    std::vector<std::string> places;

    for (const auto& ent : entities) {
        const EntityType etype = entityTypeFromExtracted(ent.entityType);
        if (etype == EntityType::OBJECT && !ent.entityValue.empty()) {
            objects.push_back(ent.entityValue);
        } else if (etype == EntityType::PLACE && !ent.entityValue.empty()) {
            places.push_back(ent.entityValue);
        }
    }

    // Heuristic Chinese placement patterns when entities are sparse.
    auto tryPattern = [&](const std::string& marker) {
        const auto pos = emu.rawText.find(marker);
        if (pos == std::string::npos) {
            return;
        }
        std::string left = emu.rawText.substr(0, pos);
        std::string right = emu.rawText.substr(pos + marker.size());
        // Trim common prefixes "把"
        const std::string prefix = "把";
        if (left.size() >= prefix.size() &&
            left.compare(left.size() - prefix.size(), prefix.size(), prefix) == 0) {
            left = left.substr(0, left.size() - prefix.size());
        }
        auto trimPunct = [](std::string s) {
            auto endsWith = [](const std::string& str, const std::string& suf) {
                return str.size() >= suf.size() &&
                       str.compare(str.size() - suf.size(), suf.size(), suf) == 0;
            };
            auto startsWith = [](const std::string& str, const std::string& pre) {
                return str.size() >= pre.size() && str.compare(0, pre.size(), pre) == 0;
            };
            while (!s.empty() &&
                   (endsWith(s, ",") || endsWith(s, ".") || endsWith(s, " ") ||
                    endsWith(s, ")") || endsWith(s, "\xEF\xBC\x8C") /*，*/ ||
                    endsWith(s, "\xE3\x80\x82") /*。*/ || endsWith(s, "\xEF\xBC\x89") /*）*/)) {
                if (endsWith(s, "\xEF\xBC\x8C") || endsWith(s, "\xE3\x80\x82") ||
                    endsWith(s, "\xEF\xBC\x89")) {
                    s.resize(s.size() - 3);
                } else {
                    s.pop_back();
                }
            }
            while (!s.empty() &&
                   (startsWith(s, " ") || startsWith(s, "(") ||
                    startsWith(s, "\xEF\xBC\x88") /*（*/)) {
                if (startsWith(s, "\xEF\xBC\x88")) {
                    s.erase(0, 3);
                } else {
                    s.erase(s.begin());
                }
            }
            if (s.size() > 48) {
                s = s.substr(0, 48);
            }
            return s;
        };
        left = trimPunct(left);
        right = trimPunct(right);
        // Prefer last short token on left as object
        if (left.size() > 18) {
            left = left.substr(left.size() - 18);
        }
        if (!left.empty()) {
            objects.push_back(left);
        }
        if (!right.empty()) {
            places.push_back(right);
        }
    };

    if (objects.empty() || places.empty()) {
        tryPattern("改放到");
        tryPattern("放在");
        tryPattern("放到");
    }

    if (places.empty() && !emu.contextSnapshot.locationCluster.empty() &&
        emu.contextSnapshot.locationCluster != "default") {
        places.push_back(emu.contextSnapshot.locationCluster);
    }

    // Strip place_id style home_kitchen → keep as-is for graph; also add readable aliases later.
    if (objects.empty() || places.empty()) {
        return;
    }

    // Pair first object with first place (primary fact).
    upsertObjectLocation(emu.userId, emu.emuId, objects.front(), places.front(), 0.88f);
}

void EntityGraphStore::upsertObjectOwnership(const UserId& userId,
                                             const EmuId& emuId,
                                             const std::string& objectName,
                                             const std::string& ownerName,
                                             float confidence) {
    if (!config_.entityGraph.enabled || !impl_->db || userId.empty() || emuId.empty() ||
        objectName.empty() || ownerName.empty()) {
        return;
    }

    const std::string objectId = upsertEntity(userId, EntityType::OBJECT, objectName);
    const std::string ownerId = upsertEntity(userId, EntityType::PERSON, ownerName);
    if (objectId.empty() || ownerId.empty()) {
        return;
    }

    linkEmuMention(userId, emuId, objectId);
    linkEmuMention(userId, emuId, ownerId);

    // One active owner per object.
    const char* delSql = R"(
        DELETE FROM graph_edges
        WHERE user_id = ? AND src_entity_id = ? AND rel_type = 'owned_by'
    )";
    sqlite3_stmt* delStmt = nullptr;
    if (sqlite3_prepare_v2(impl_->db, delSql, -1, &delStmt, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(delStmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(delStmt, 2, objectId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(delStmt);
        sqlite3_finalize(delStmt);
    }

    const float weight = confidence > 0.0f ? confidence : 0.85f;
    upsertEdge(userId, objectId, ownerId, GraphRelType::OWNED_BY, weight, emuId);
}

void EntityGraphStore::indexOwnershipFromEmu(
    const EventMemoryUnit& emu, const std::vector<ExtractedEntity>& entities) {
    if (emu.userId.empty() || emu.emuId.empty()) {
        return;
    }

    // Prefer explicit PERSON + OBJECT entity pairs.
    std::vector<std::string> persons;
    std::vector<std::string> objects;
    for (const auto& ent : entities) {
        const EntityType etype = entityTypeFromExtracted(ent.entityType);
        if (etype == EntityType::PERSON && !ent.entityValue.empty() &&
            ent.entityValue != "self") {
            persons.push_back(ent.entityValue);
        } else if (etype == EntityType::OBJECT && !ent.entityValue.empty()) {
            objects.push_back(ent.entityValue);
        }
    }

    // Chinese possessive heuristic: 「爸爸的眼镜」→ owner=爸爸, object=眼镜
    if (persons.empty() || objects.empty()) {
        const std::string marker = "的";
        const auto pos = emu.rawText.find(marker);
        if (pos != std::string::npos && pos > 0) {
            std::string left = emu.rawText.substr(0, pos);
            std::string right = emu.rawText.substr(pos + marker.size());
            auto trim = [](std::string s) {
                while (!s.empty() && (s.back() == ' ' || s.back() == ',' || s.back() == '.')) {
                    s.pop_back();
                }
                while (!s.empty() && s.front() == ' ') {
                    s.erase(s.begin());
                }
                // Drop leading 「把」
                const std::string ba = "把";
                if (s.size() >= ba.size() && s.compare(0, ba.size(), ba) == 0) {
                    s = s.substr(ba.size());
                }
                if (s.size() > 24) {
                    s = s.substr(0, 24);
                }
                return s;
            };
            left = trim(left);
            right = trim(right);
            // Keep short owner / object spans
            if (left.size() > 18) {
                left = left.substr(left.size() - 18);
            }
            // Cut object at first placement verb
            for (const char* cut : {"放在", "放到", "改放到", "在"}) {
                const auto cutPos = right.find(cut);
                if (cutPos != std::string::npos && cutPos > 0) {
                    right = right.substr(0, cutPos);
                    break;
                }
            }
            right = trim(right);
            if (!left.empty() && persons.empty()) {
                persons.push_back(left);
            }
            if (!right.empty() && objects.empty()) {
                objects.push_back(right);
            }
        }
    }

    if (!persons.empty() && !objects.empty()) {
        upsertObjectOwnership(emu.userId, emu.emuId, objects.front(), persons.front(), 0.86f);
    }
}

std::vector<GraphMatch> EntityGraphStore::search(const UserId& userId,
                                                 const std::string& query,
                                                 int32_t maxResults) const {
    std::vector<GraphMatch> results;
    if (!config_.entityGraph.enabled || !impl_->db || userId.empty() || query.empty()) {
        return results;
    }

    if (maxResults <= 0) {
        maxResults = config_.carRetrieval.maxResults;
    }

    std::string normQuery = normalizeEntityName(query);
    const int32_t maxHop = config_.entityGraph.maxHopDepth;

    // Seed entities: name appears in query (or query in name for short tokens)
    std::vector<std::pair<std::string, float>> seeds; // entity_id, seed_score
    {
        const char* sql = R"(
            SELECT entity_id, display_name, normalized_name FROM entities WHERE user_id = ?
        )";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(impl_->db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            return results;
        }
        sqlite3_bind_text(stmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);

        while (sqlite3_step(stmt) == SQLITE_ROW) {
            const char* eid = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
            const char* display = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 1));
            const char* norm = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 2));
            if (!eid || !display || !norm) {
                continue;
            }
            std::string normName(norm);
            if (normName == "self") {
                continue;
            }

            float seedScore = 0.0f;
            if (containsUtf8Substring(normQuery, normName) ||
                containsUtf8Substring(normName, normQuery)) {
                seedScore = 1.0f;
            } else if (containsUtf8Substring(query, display) ||
                       containsUtf8Substring(display, query)) {
                seedScore = 0.85f;
            } else if (normName.size() >= 2 && containsUtf8Substring(query, normName)) {
                seedScore = 0.7f;
            }

            if (seedScore > 0.0f) {
                seeds.emplace_back(eid, seedScore);
            }
        }
        sqlite3_finalize(stmt);
    }

    if (seeds.empty()) {
        return results;
    }

  if (static_cast<int32_t>(seeds.size()) > config_.entityGraph.maxEntitiesPerQuery) {
        seeds.resize(static_cast<size_t>(config_.entityGraph.maxEntitiesPerQuery));
    }

    // BFS: entity_id -> (hop, accumulated_score, matched_name)
    struct Frontier {
        std::string entityId;
        int32_t hop = 0;
        float score = 0.0f;
        std::string matchedName;
    };

    std::unordered_map<std::string, float> entityBestScore;
    std::unordered_map<std::string, GraphMatch> emuScores;

    auto loadDisplayName = [&](const std::string& entityId) -> std::string {
        const char* sql = "SELECT display_name FROM entities WHERE entity_id = ?";
        sqlite3_stmt* stmt = nullptr;
        std::string name;
        if (sqlite3_prepare_v2(impl_->db, sql, -1, &stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(stmt, 1, entityId.c_str(), -1, SQLITE_TRANSIENT);
            if (sqlite3_step(stmt) == SQLITE_ROW) {
                const char* d = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
                if (d) name = d;
            }
            sqlite3_finalize(stmt);
        }
        return name;
    };

    auto collectEmusForEntity = [&](const std::string& entityId, float entityScore, int32_t hop,
                                    const std::string& matchedName) {
        const char* mentionSql = R"(
            SELECT emu_id FROM emu_mentions WHERE user_id = ? AND entity_id = ?
        )";
        sqlite3_stmt* mstmt = nullptr;
        if (sqlite3_prepare_v2(impl_->db, mentionSql, -1, &mstmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(mstmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(mstmt, 2, entityId.c_str(), -1, SQLITE_TRANSIENT);
            while (sqlite3_step(mstmt) == SQLITE_ROW) {
                const char* emuId = reinterpret_cast<const char*>(sqlite3_column_text(mstmt, 0));
                if (!emuId) continue;
                float hopDecay = 1.0f / (1.0f + 0.35f * static_cast<float>(hop));
                float score = entityScore * hopDecay;
                auto it = emuScores.find(emuId);
                if (it == emuScores.end() || score > it->second.score) {
                    GraphMatch gm;
                    gm.emuId = emuId;
                    gm.score = std::min(1.0f, score);
                    gm.matchedEntityName = matchedName;
                    gm.hopDistance = hop;
                    emuScores[emuId] = gm;
                }
            }
            sqlite3_finalize(mstmt);
        }

        const char* edgeSql = R"(
            SELECT source_emu_id, weight FROM graph_edges
            WHERE user_id = ? AND (src_entity_id = ? OR dst_entity_id = ?)
              AND source_emu_id IS NOT NULL AND source_emu_id != ''
        )";
        sqlite3_stmt* estmt = nullptr;
        if (sqlite3_prepare_v2(impl_->db, edgeSql, -1, &estmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(estmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(estmt, 2, entityId.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(estmt, 3, entityId.c_str(), -1, SQLITE_TRANSIENT);
            while (sqlite3_step(estmt) == SQLITE_ROW) {
                const char* emuId = reinterpret_cast<const char*>(sqlite3_column_text(estmt, 0));
                float w = static_cast<float>(sqlite3_column_double(estmt, 1));
                if (!emuId) continue;
                float hopDecay = 1.0f / (1.0f + 0.35f * static_cast<float>(hop));
                float score = entityScore * w * hopDecay;
                auto it = emuScores.find(emuId);
                if (it == emuScores.end() || score > it->second.score) {
                    GraphMatch gm;
                    gm.emuId = emuId;
                    gm.score = std::min(1.0f, score);
                    gm.matchedEntityName = matchedName;
                    gm.hopDistance = hop;
                    emuScores[emuId] = gm;
                }
            }
            sqlite3_finalize(estmt);
        }
    };

    std::vector<Frontier> queue;
    for (const auto& [eid, seedScore] : seeds) {
        entityBestScore[eid] = seedScore;
        queue.push_back({eid, 0, seedScore, loadDisplayName(eid)});
        collectEmusForEntity(eid, seedScore, 0, loadDisplayName(eid));
    }

    size_t head = 0;
    while (head < queue.size()) {
        Frontier cur = queue[head++];
        if (cur.hop >= maxHop) {
            continue;
        }

        const char* edgeSql = R"(
            SELECT dst_entity_id, weight FROM graph_edges WHERE user_id = ? AND src_entity_id = ?
            UNION
            SELECT src_entity_id, weight FROM graph_edges WHERE user_id = ? AND dst_entity_id = ?
        )";
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(impl_->db, edgeSql, -1, &stmt, nullptr) != SQLITE_OK) {
            continue;
        }
        sqlite3_bind_text(stmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, cur.entityId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, userId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 4, cur.entityId.c_str(), -1, SQLITE_TRANSIENT);

        while (sqlite3_step(stmt) == SQLITE_ROW) {
            const char* neighbor = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
            float w = static_cast<float>(sqlite3_column_double(stmt, 1));
            if (!neighbor) continue;

            int32_t nextHop = cur.hop + 1;
            float nextScore = cur.score * w * (1.0f / (1.0f + 0.25f * static_cast<float>(nextHop)));
            auto it = entityBestScore.find(neighbor);
            if (it != entityBestScore.end() && it->second >= nextScore) {
                continue;
            }
            entityBestScore[neighbor] = nextScore;
            std::string name = loadDisplayName(neighbor);
            queue.push_back({neighbor, nextHop, nextScore, name});
            collectEmusForEntity(neighbor, nextScore, nextHop, name);
        }
        sqlite3_finalize(stmt);
    }

    results.reserve(emuScores.size());
    for (auto& [emuId, match] : emuScores) {
        results.push_back(std::move(match));
    }

    std::sort(results.begin(), results.end(),
              [](const GraphMatch& a, const GraphMatch& b) {
                  return a.score > b.score;
              });

    if (static_cast<int32_t>(results.size()) > maxResults) {
        results.resize(static_cast<size_t>(maxResults));
    }

    return results;
}

ErrorCode EntityGraphStore::clearForUser(const UserId& userId) {
    if (!impl_->db || userId.empty()) {
        return ErrorCode::OK;
    }

    const char* stmts[] = {
        "DELETE FROM emu_mentions WHERE user_id = ?",
        "DELETE FROM graph_edges WHERE user_id = ?",
        "DELETE FROM entities WHERE user_id = ?",
    };

    for (const char* sql : stmts) {
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(impl_->db, sql, -1, &stmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(stmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_step(stmt);
            sqlite3_finalize(stmt);
        }
    }
    return ErrorCode::OK;
}

ErrorCode EntityGraphStore::clearAll() {
    if (!impl_->db) {
        return ErrorCode::OK;
    }
    sqlite3_exec(impl_->db, "DELETE FROM emu_mentions;", nullptr, nullptr, nullptr);
    sqlite3_exec(impl_->db, "DELETE FROM graph_edges;", nullptr, nullptr, nullptr);
    sqlite3_exec(impl_->db, "DELETE FROM entities;", nullptr, nullptr, nullptr);
    return ErrorCode::OK;
}

void EntityGraphStore::mergeEntityInto(const UserId& userId,
                                       const std::string& canonicalId,
                                       const std::string& duplicateId) {
    if (!impl_->db || canonicalId.empty() || duplicateId.empty() ||
        canonicalId == duplicateId) {
        return;
    }

    auto rebindColumn = [&](const char* sql, const std::string& fromId, const std::string& toId) {
        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(impl_->db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            return;
        }
        sqlite3_bind_text(stmt, 1, toId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, userId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 3, fromId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(stmt);
        sqlite3_finalize(stmt);
    };

    rebindColumn(
        "UPDATE emu_mentions SET entity_id = ? WHERE user_id = ? AND entity_id = ?",
        duplicateId, canonicalId);
    rebindColumn(
        "UPDATE graph_edges SET src_entity_id = ? WHERE user_id = ? AND src_entity_id = ?",
        duplicateId, canonicalId);
    rebindColumn(
        "UPDATE graph_edges SET dst_entity_id = ? WHERE user_id = ? AND dst_entity_id = ?",
        duplicateId, canonicalId);

  sqlite3_stmt* del = nullptr;
    if (sqlite3_prepare_v2(impl_->db,
                           "DELETE FROM entities WHERE user_id = ? AND entity_id = ?",
                           -1, &del, nullptr) == SQLITE_OK) {
        sqlite3_bind_text(del, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(del, 2, duplicateId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_step(del);
        sqlite3_finalize(del);
    }
}

bool EntityGraphStore::hasSupersedesPath(const UserId& userId,
                                         const EmuId& newerEmu,
                                         const EmuId& olderEmu) const {
    if (!impl_->db || newerEmu.empty() || olderEmu.empty() || newerEmu == olderEmu) {
        return false;
    }

    const std::string newRef = makeEntityId(userId, EntityType::EMU_REF, newerEmu);
    const std::string oldRef = makeEntityId(userId, EntityType::EMU_REF, olderEmu);

    std::unordered_set<std::string> visited;
    std::vector<std::string> queue = {newRef};
    visited.insert(newRef);

    const char* sql = R"(
        SELECT dst_entity_id FROM graph_edges
        WHERE user_id = ? AND src_entity_id = ? AND rel_type = 'supersedes'
    )";

    size_t head = 0;
    while (head < queue.size()) {
        const std::string& cur = queue[head++];
        if (cur == oldRef) {
            return true;
        }

        sqlite3_stmt* stmt = nullptr;
        if (sqlite3_prepare_v2(impl_->db, sql, -1, &stmt, nullptr) != SQLITE_OK) {
            continue;
        }
        sqlite3_bind_text(stmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(stmt, 2, cur.c_str(), -1, SQLITE_TRANSIENT);
        while (sqlite3_step(stmt) == SQLITE_ROW) {
            const char* dst = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
            if (!dst) continue;
            std::string next(dst);
            if (visited.insert(next).second) {
                queue.push_back(next);
            }
        }
        sqlite3_finalize(stmt);
    }

    return false;
}

GraphConsolidationResult EntityGraphStore::runConsolidation(const UserId& userId) {
    GraphConsolidationResult result;
    if (!config_.entityGraph.enabled || !impl_->db || userId.empty()) {
        return result;
    }

    const std::string selfId = selfEntityId(userId);
    const std::string prefersRel = graphRelTypeToString(GraphRelType::PREFERS_VALUE);
    const std::string spouseRel = graphRelTypeToString(GraphRelType::SPOUSE_OF);

    // --- Entity dedup: same normalized_name + entity_type ---
    {
        const char* dupSql = R"(
            SELECT normalized_name, entity_type
            FROM entities
            WHERE user_id = ?
            GROUP BY normalized_name, entity_type
            HAVING COUNT(*) > 1
        )";
        sqlite3_stmt* dupStmt = nullptr;
        if (sqlite3_prepare_v2(impl_->db, dupSql, -1, &dupStmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(dupStmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
            while (sqlite3_step(dupStmt) == SQLITE_ROW) {
                const char* norm = reinterpret_cast<const char*>(sqlite3_column_text(dupStmt, 0));
                const char* type = reinterpret_cast<const char*>(sqlite3_column_text(dupStmt, 1));
                if (!norm || !type) continue;

                const char* idsSql = R"(
                    SELECT entity_id FROM entities
                    WHERE user_id = ? AND normalized_name = ? AND entity_type = ?
                    ORDER BY created_at ASC, entity_id ASC
                )";
                sqlite3_stmt* idsStmt = nullptr;
                if (sqlite3_prepare_v2(impl_->db, idsSql, -1, &idsStmt, nullptr) != SQLITE_OK) {
                    continue;
                }
                sqlite3_bind_text(idsStmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(idsStmt, 2, norm, -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(idsStmt, 3, type, -1, SQLITE_TRANSIENT);

                std::string canonicalId;
                std::vector<std::string> duplicates;
                while (sqlite3_step(idsStmt) == SQLITE_ROW) {
                    const char* eid = reinterpret_cast<const char*>(sqlite3_column_text(idsStmt, 0));
                    if (!eid) continue;
                    if (canonicalId.empty()) {
                        canonicalId = eid;
                    } else {
                        duplicates.push_back(eid);
                    }
                }
                sqlite3_finalize(idsStmt);

                for (const auto& dupId : duplicates) {
                    mergeEntityInto(userId, canonicalId, dupId);
                    result.duplicatesMerged += 1;
                }
            }
            sqlite3_finalize(dupStmt);
        }
    }

    // --- Edge dedup: drop weaker reverse RELATED_TO duplicates ---
    {
        const char* edgeSql = R"(
            SELECT e1.edge_id, e1.weight, e2.edge_id, e2.weight
            FROM graph_edges e1
            JOIN graph_edges e2
              ON e1.user_id = e2.user_id
             AND e1.src_entity_id = e2.dst_entity_id
             AND e1.dst_entity_id = e2.src_entity_id
             AND e1.rel_type = e2.rel_type
             AND e1.edge_id < e2.edge_id
            WHERE e1.user_id = ? AND e1.rel_type = 'related_to'
        )";
        sqlite3_stmt* estmt = nullptr;
        if (sqlite3_prepare_v2(impl_->db, edgeSql, -1, &estmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(estmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
            while (sqlite3_step(estmt) == SQLITE_ROW) {
                const char* e1 = reinterpret_cast<const char*>(sqlite3_column_text(estmt, 0));
                float w1 = static_cast<float>(sqlite3_column_double(estmt, 1));
                const char* e2 = reinterpret_cast<const char*>(sqlite3_column_text(estmt, 2));
                float w2 = static_cast<float>(sqlite3_column_double(estmt, 3));
                if (!e1 || !e2) continue;
                const char* dropId = (w1 >= w2) ? e2 : e1;
                sqlite3_stmt* del = nullptr;
                if (sqlite3_prepare_v2(impl_->db,
                                       "DELETE FROM graph_edges WHERE edge_id = ?",
                                       -1, &del, nullptr) == SQLITE_OK) {
                    sqlite3_bind_text(del, 1, dropId, -1, SQLITE_TRANSIENT);
                    sqlite3_step(del);
                    sqlite3_finalize(del);
                    result.edgesDeduped += 1;
                }
            }
            sqlite3_finalize(estmt);
        }
    }

    // --- Contradiction: multiple spouse_of from self ---
    {
        const char* spouseSql = R"(
            SELECT dst_entity_id, display_name FROM graph_edges ge
            JOIN entities en ON ge.dst_entity_id = en.entity_id
            WHERE ge.user_id = ? AND ge.src_entity_id = ? AND ge.rel_type = ?
            ORDER BY ge.weight DESC, ge.created_at DESC
        )";
        sqlite3_stmt* sstmt = nullptr;
        if (sqlite3_prepare_v2(impl_->db, spouseSql, -1, &sstmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(sstmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(sstmt, 2, selfId.c_str(), -1, SQLITE_TRANSIENT);
            sqlite3_bind_text(sstmt, 3, spouseRel.c_str(), -1, SQLITE_TRANSIENT);

            std::vector<std::pair<std::string, std::string>> spouses;
            while (sqlite3_step(sstmt) == SQLITE_ROW) {
                const char* eid = reinterpret_cast<const char*>(sqlite3_column_text(sstmt, 0));
                const char* name = reinterpret_cast<const char*>(sqlite3_column_text(sstmt, 1));
                if (eid) {
                    spouses.emplace_back(eid, name ? name : eid);
                }
            }
            sqlite3_finalize(sstmt);

            if (spouses.size() > 1) {
                result.contradictionsFound += 1;
                GraphContradiction c;
                c.kind = "multiple_spouses";
                c.entityId = spouses[0].first;
                c.details = "spouses=" + spouses[0].second + " vs " + spouses[1].second;
                c.resolution = "kept_highest_weight";
                result.contradictions.push_back(c);

                for (size_t i = 1; i < spouses.size(); ++i) {
                    sqlite3_stmt* demote = nullptr;
                    if (sqlite3_prepare_v2(impl_->db,
                        "UPDATE graph_edges SET weight = weight * 0.5 "
                        "WHERE user_id = ? AND src_entity_id = ? AND dst_entity_id = ? AND rel_type = ?",
                        -1, &demote, nullptr) == SQLITE_OK) {
                        sqlite3_bind_text(demote, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
                        sqlite3_bind_text(demote, 2, selfId.c_str(), -1, SQLITE_TRANSIENT);
                        sqlite3_bind_text(demote, 3, spouses[i].first.c_str(), -1, SQLITE_TRANSIENT);
                        sqlite3_bind_text(demote, 4, spouseRel.c_str(), -1, SQLITE_TRANSIENT);
                        sqlite3_step(demote);
                        sqlite3_finalize(demote);
                    }
                }
                result.contradictionsResolved += 1;
            }
        }
    }

    // --- Contradiction: same preference slot mentioned by multiple EMUs without supersede ---
    // PREFERS_VALUE edges are UNIQUE(user,src,dst,rel), so later writes overwrite source_emu_id.
    // Detect conflicts via emu_mentions on PREFERENCE_SLOT entities instead.
    {
        const char* slotSql = R"(
            SELECT entity_id FROM entities
            WHERE user_id = ? AND entity_type = 'PREFERENCE_SLOT'
        )";
        sqlite3_stmt* slotStmt = nullptr;
        if (sqlite3_prepare_v2(impl_->db, slotSql, -1, &slotStmt, nullptr) == SQLITE_OK) {
            sqlite3_bind_text(slotStmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);

            while (sqlite3_step(slotStmt) == SQLITE_ROW) {
                const char* slotIdC = reinterpret_cast<const char*>(sqlite3_column_text(slotStmt, 0));
                if (!slotIdC) continue;
                const std::string slotId(slotIdC);

                const char* mentionSql = R"(
                    SELECT emu_id FROM emu_mentions
                    WHERE user_id = ? AND entity_id = ?
                    ORDER BY emu_id ASC
                )";
                sqlite3_stmt* mstmt = nullptr;
                if (sqlite3_prepare_v2(impl_->db, mentionSql, -1, &mstmt, nullptr) != SQLITE_OK) {
                    continue;
                }
                sqlite3_bind_text(mstmt, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
                sqlite3_bind_text(mstmt, 2, slotId.c_str(), -1, SQLITE_TRANSIENT);

                std::vector<EmuId> slotEmus;
                while (sqlite3_step(mstmt) == SQLITE_ROW) {
                    const char* emuId = reinterpret_cast<const char*>(sqlite3_column_text(mstmt, 0));
                    if (emuId && *emuId) {
                        slotEmus.emplace_back(emuId);
                    }
                }
                sqlite3_finalize(mstmt);

                if (slotEmus.size() < 2) {
                    continue;
                }

                bool allLinked = true;
                for (size_t i = 0; i < slotEmus.size() && allLinked; ++i) {
                    for (size_t j = i + 1; j < slotEmus.size(); ++j) {
                        if (!hasSupersedesPath(userId, slotEmus[i], slotEmus[j]) &&
                            !hasSupersedesPath(userId, slotEmus[j], slotEmus[i])) {
                            allLinked = false;
                            break;
                        }
                    }
                }
                if (allLinked) {
                    continue;
                }

                result.contradictionsFound += 1;
                GraphContradiction c;
                c.kind = "conflicting_preference";
                c.entityId = slotId;
                c.details = "emu_count=" + std::to_string(slotEmus.size()) +
                            " without_supersede_chain";
                c.resolution = "demoted_prefers_edge";
                result.contradictions.push_back(c);

                // Soft-demote the (single) PREFERS_VALUE edge until evolution is linked
                sqlite3_stmt* demote = nullptr;
                if (sqlite3_prepare_v2(impl_->db,
                        "UPDATE graph_edges SET weight = weight * 0.5 "
                        "WHERE user_id = ? AND src_entity_id = ? AND dst_entity_id = ? "
                        "AND rel_type = ?",
                        -1, &demote, nullptr) == SQLITE_OK) {
                    sqlite3_bind_text(demote, 1, userId.c_str(), -1, SQLITE_TRANSIENT);
                    sqlite3_bind_text(demote, 2, selfId.c_str(), -1, SQLITE_TRANSIENT);
                    sqlite3_bind_text(demote, 3, slotId.c_str(), -1, SQLITE_TRANSIENT);
                    sqlite3_bind_text(demote, 4, prefersRel.c_str(), -1, SQLITE_TRANSIENT);
                    sqlite3_step(demote);
                    sqlite3_finalize(demote);
                }
                result.contradictionsResolved += 1;
            }
            sqlite3_finalize(slotStmt);
        }
    }

    if (result.duplicatesMerged > 0 || result.edgesDeduped > 0 ||
        result.contradictionsFound > 0) {
        NM_LOG_INFO("EntityGraph consolidation user=%s merged=%d edges_deduped=%d contradictions=%d",
                    userId.c_str(), result.duplicatesMerged, result.edgesDeduped,
                    result.contradictionsFound);
    }

    return result;
}

EntityGraphStats EntityGraphStore::getStats() const {
    EntityGraphStats stats;
    if (!impl_->db) {
        return stats;
    }

    auto countTable = [&](const char* table) -> int64_t {
        std::string sql = std::string("SELECT COUNT(*) FROM ") + table;
        sqlite3_stmt* stmt = nullptr;
        int64_t count = 0;
        if (sqlite3_prepare_v2(impl_->db, sql.c_str(), -1, &stmt, nullptr) == SQLITE_OK) {
            if (sqlite3_step(stmt) == SQLITE_ROW) {
                count = sqlite3_column_int64(stmt, 0);
            }
            sqlite3_finalize(stmt);
        }
        return count;
    };

    stats.entityCount = countTable("entities");
    stats.edgeCount = countTable("graph_edges");
    stats.mentionCount = countTable("emu_mentions");
    return stats;
}

} // namespace neuromem
