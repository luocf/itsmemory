#pragma once

#include <memory>
#include <string>
#include <vector>

#include "common/config.h"
#include "engine/entity_graph/entity_graph_store.h"
#include "engine/entity_graph/entity_graph_types.h"

namespace neuromem {

// Thin facade for CAR GraphBoost channel (P0)
class GraphSearcher {
public:
    explicit GraphSearcher(const Config& config, EntityGraphStore& store);

    std::vector<GraphMatch> search(const UserId& userId,
                                   const std::string& query,
                                   int32_t maxResults) const;

private:
    const Config& config_;
    EntityGraphStore& store_;
};

} // namespace neuromem
