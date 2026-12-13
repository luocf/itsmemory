#pragma once

#include <memory>
#include <string>
#include <unordered_set>
#include <vector>

#include "common/config.h"
#include "common/error_codes.h"
#include "common/types.h"
#include "engine/engram_lifecycle/emu_generator.h"
#include "engine/entity_graph/entity_graph_types.h"

namespace neuromem {

class EntityGraphStore {
public:
    explicit EntityGraphStore(const Config& config);
    ~EntityGraphStore();

    ErrorCode initialize(const std::string& dbPath);

    // Index EMU + UCO entities (called after EMU creation)
    void indexFromEmu(const EventMemoryUnit& emu,
                      const std::vector<ExtractedEntity>& entities);

    // P2: link new EMU as superseding older preference EMUs
    void addSupersedesEdges(const UserId& userId,
                            const EmuId& newEmuId,
                            const std::vector<EmuId>& supersededEmuIds);

    // Round2 / R2: object→place location fact; supersedes prior LOCATED_IN EMUs.
    // Returns superseded EMU ids (also written as SUPERSEDES edges).
    std::vector<EmuId> upsertObjectLocation(const UserId& userId,
                                            const EmuId& emuId,
                                            const std::string& objectName,
                                            const std::string& placeName,
                                            float confidence = 0.85f);

    // R3: object→person ownership (OWNED_BY). Replaces prior owned_by for the object.
    void upsertObjectOwnership(const UserId& userId,
                               const EmuId& emuId,
                               const std::string& objectName,
                               const std::string& ownerName,
                               float confidence = 0.85f);

    // GraphBoost search — fourth CAR channel
    std::vector<GraphMatch> search(const UserId& userId,
                                   const std::string& query,
                                   int32_t maxResults) const;

    // EMU ids that appear as SUPERSEDES targets (Graphiti-style invalid facts).
    // Used by CAR fusion to demote stale location/preference memories.
    std::unordered_set<EmuId> listSupersededEmuIds(const UserId& userId) const;

    ErrorCode clearForUser(const UserId& userId);
    ErrorCode clearAll();

    EntityGraphStats getStats() const;

    // P3: post-consolidation graph maintenance (dedup + contradiction scan)
    GraphConsolidationResult runConsolidation(const UserId& userId);

    void close();

private:
    void mergeEntityInto(const UserId& userId,
                         const std::string& canonicalId,
                         const std::string& duplicateId);
    bool hasSupersedesPath(const UserId& userId,
                           const EmuId& newerEmu,
                           const EmuId& olderEmu) const;
    std::string upsertEntity(const UserId& userId,
                            EntityType type,
                            const std::string& displayName);
    void linkEmuMention(const UserId& userId,
                        const EmuId& emuId,
                        const std::string& entityId);
    void upsertEdge(const UserId& userId,
                    const std::string& srcId,
                    const std::string& dstId,
                    GraphRelType rel,
                    float weight,
                    const EmuId& sourceEmuId);
    std::vector<EmuId> findLocatedInSourceEmus(const UserId& userId,
                                               const std::string& objectEntityId) const;
    void indexObjectLocationsFromEmu(const EventMemoryUnit& emu,
                                     const std::vector<ExtractedEntity>& entities);
    void indexOwnershipFromEmu(const EventMemoryUnit& emu,
                               const std::vector<ExtractedEntity>& entities);
    std::string selfEntityId(const UserId& userId) const;

    struct Impl;
    std::unique_ptr<Impl> impl_;
    const Config& config_;
};

} // namespace neuromem
