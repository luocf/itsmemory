#include "engine/entity_graph/graph_searcher.h"

namespace neuromem {

GraphSearcher::GraphSearcher(const Config& config, EntityGraphStore& store)
    : config_(config), store_(store) {}

std::vector<GraphMatch> GraphSearcher::search(const UserId& userId,
                                              const std::string& query,
                                              int32_t maxResults) const {
    if (!config_.entityGraph.enabled) {
        return {};
    }
    return store_.search(userId, query, maxResults);
}

} // namespace neuromem
