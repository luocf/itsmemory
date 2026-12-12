#pragma once

#include <memory>
#include <string>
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

    // GraphBoost search — fourth CAR channel
    std::vector<GraphMatch> search(const UserId& userId,
                                   const std::string& query,
                                   int32_t maxResults) const;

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
    std::string selfEntityId(const UserId& userId) const;

    struct Impl;
    std::unique_ptr<Impl> impl_;
    const Config& config_;
};

} // namespace neuromem
