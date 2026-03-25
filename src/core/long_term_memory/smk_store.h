#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "common/config.h"
#include "common/error_codes.h"
#include "common/types.h"
#include "engine/engram_lifecycle/smk_builder.h"

namespace neuromem {

// Query filter for SMK
struct SmkQueryFilter {
    std::optional<SceneType> sceneType;
    std::optional<UserIdHash> userIdHash;
    std::optional<float> minStrength;
    std::optional<float> minSuccessRate;
    int32_t limit = 50;
};

// SMK Store - manages scene memory persistence
class SmkStore {
public:
    explicit SmkStore(const Config& config);
    ~SmkStore();

    ErrorCode initialize();
    void shutdown();

    // CRUD
    ErrorCode save(const SceneMemory& smk);
    std::optional<SceneMemory> findById(const SmkId& smkId);
    std::vector<SceneMemory> query(const SmkQueryFilter& filter);
    ErrorCode update(const SceneMemory& smk);
    ErrorCode remove(const SmkId& smkId);
    ErrorCode removeByUser(const UserIdHash& userIdHash);

    // Specialized queries
    std::vector<SceneMemory> findBySceneType(SceneType type, int32_t limit = 10);
    std::vector<SceneMemory> findActiveScenes(float minStrength = 0.6f);
    std::vector<SceneMemory> findPromotionCandidates(float minSuccessRate, int32_t minTriggerCount);
    int64_t totalCount();

    // Updates
    ErrorCode updateStrength(const SmkId& smkId, Strength newStrength);
    ErrorCode updateSuccessRate(const SmkId& smkId, float newRate);
    ErrorCode incrementTriggerCount(const SmkId& smkId);

private:
    ErrorCode createTables();
    SceneMemory rowToSmk(void* statement);
    std::string serializePattern(const ScenePattern& pattern);
    ScenePattern deserializePattern(const std::string& json);
    std::string serializeActionSequence(const std::vector<SequencedAction>& actions);
    std::vector<SequencedAction> deserializeActionSequence(const std::string& json);

    [[maybe_unused]] const Config& config_;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace neuromem
