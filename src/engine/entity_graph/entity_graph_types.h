#pragma once

#include <cstdint>
#include <string>

#include "common/types.h"

namespace neuromem {

// Entity node in the knowledge graph (P0)
enum class EntityType : int32_t {
    UNKNOWN = 0,
    PERSON = 1,
    PLACE = 2,
    PREFERENCE_SLOT = 3,
    ORGANIZATION = 4,
    EMU_REF = 5,
    OBJECT = 6,  // robot household objects (keys, cup, remote, ...)
};

inline std::string entityTypeToString(EntityType type) {
    switch (type) {
        case EntityType::PERSON: return "PERSON";
        case EntityType::PLACE: return "PLACE";
        case EntityType::PREFERENCE_SLOT: return "PREFERENCE_SLOT";
        case EntityType::ORGANIZATION: return "ORGANIZATION";
        case EntityType::EMU_REF: return "EMU_REF";
        case EntityType::OBJECT: return "OBJECT";
        default: return "UNKNOWN";
    }
}

inline EntityType entityTypeFromExtracted(const std::string& extractedType) {
    if (extractedType == "PERSON" || extractedType == "RELATIONSHIP") {
        return EntityType::PERSON;
    }
    if (extractedType == "LOCATION" || extractedType == "POI" || extractedType == "PLACE") {
        return EntityType::PLACE;
    }
    if (extractedType == "PREFERENCE" || extractedType == "FOOD" || extractedType == "SONG") {
        return EntityType::PREFERENCE_SLOT;
    }
    if (extractedType == "ORG" || extractedType == "COMPANY") {
        return EntityType::ORGANIZATION;
    }
    if (extractedType == "OBJECT" || extractedType == "ITEM") {
        return EntityType::OBJECT;
    }
    return EntityType::UNKNOWN;
}

// Typed edge (zero-LLM, rule-based)
enum class GraphRelType : int32_t {
    MENTIONS = 0,
    PREFERS_VALUE = 1,
    SPOUSE_OF = 2,
    PARENT_OF = 3,
    COLLEAGUE_OF = 4,
    COMMUTE_TO = 5,
    RELATED_TO = 6,
    SUPERSEDES = 7,
    LOCATED_IN = 8,  // object → place (current location fact)
    NEAR = 9,        // object ↔ landmark / nearby object
    OWNED_BY = 10,   // object → person (household ownership)
};

inline std::string graphRelTypeToString(GraphRelType rel) {
    switch (rel) {
        case GraphRelType::MENTIONS: return "mentions";
        case GraphRelType::PREFERS_VALUE: return "prefers_value";
        case GraphRelType::SPOUSE_OF: return "spouse_of";
        case GraphRelType::PARENT_OF: return "parent_of";
        case GraphRelType::COLLEAGUE_OF: return "colleague_of";
        case GraphRelType::COMMUTE_TO: return "commute_to";
        case GraphRelType::RELATED_TO: return "related_to";
        case GraphRelType::SUPERSEDES: return "supersedes";
        case GraphRelType::LOCATED_IN: return "located_in";
        case GraphRelType::NEAR: return "near";
        case GraphRelType::OWNED_BY: return "owned_by";
        default: return "mentions";
    }
}

struct GraphEntity {
    std::string entityId;
    UserId userId;
    EntityType type = EntityType::UNKNOWN;
    std::string displayName;
    std::string normalizedName;
};

struct GraphEdge {
    std::string edgeId;
    UserId userId;
    std::string srcEntityId;
    std::string dstEntityId;
    GraphRelType relType = GraphRelType::MENTIONS;
    float weight = 1.0f;
    EmuId sourceEmuId;
};

// CAR fourth-channel match
struct GraphMatch {
    EmuId emuId;
    float score = 0.0f;
    Strength engramStrength = 0.0f;
    std::string matchedEntityName;
    int32_t hopDistance = 0;
};

struct EntityGraphStats {
    int64_t entityCount = 0;
    int64_t edgeCount = 0;
    int64_t mentionCount = 0;
};

// P3: consolidation audit record
struct GraphContradiction {
    std::string kind;
    std::string entityId;
    std::string details;
    std::string resolution;
};

struct GraphConsolidationResult {
    int32_t duplicatesMerged = 0;
    int32_t edgesDeduped = 0;
    int32_t contradictionsFound = 0;
    int32_t contradictionsResolved = 0;
    std::vector<GraphContradiction> contradictions;
};

} // namespace neuromem
