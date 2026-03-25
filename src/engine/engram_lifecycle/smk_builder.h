#pragma once

#include <string>
#include <vector>

#include "common/config.h"
#include "common/types.h"
#include "engine/engram_lifecycle/dbscan_reorganizer.h"
#include "engine/engram_lifecycle/emu_generator.h"

namespace neuromem {

// Sequenced action within a scene
struct SequencedAction {
    int32_t sequenceOrder = 0;
    std::string actionType;
    ActionValue value;
    float frequency = 0.0f; // How often this action appears in the cluster
};

// Scene pattern extracted from cluster
struct ScenePattern {
    TimeBin typicalTimeBin = TimeBin::MORNING;
    DayType typicalDayType = DayType::WEEKDAY;
    std::string typicalGeoCluster;
    int32_t typicalPassengerCount = 1;
    DriverMood typicalMood = DriverMood::NEUTRAL;
};

// Scene Memory (SMK) - aggregated from EMU cluster
struct SceneMemory {
    SmkId smkId;
    SceneType sceneType = SceneType::UNKNOWN;
    std::string summary;
    ScenePattern pattern;
    std::vector<SequencedAction> actionSequence;
    Strength engramStrength = 0.5f;
    float successRate = 0.0f;
    int32_t triggerCount = 0;
    int32_t memberEmuCount = 0;
    std::vector<EmuId> sourceEmuIds;
    Timestamp createdTime;
    Timestamp lastUpdatedTime;

    // Persistence fields (used by SmkStore)
    std::vector<EmuId> emuIds;       // Alias for sourceEmuIds in store context
    Timestamp lastUpdated;           // Alias for lastUpdatedTime in store context
    UserIdHash userIdHash;
};

// SMK Builder - builds Scene Memory from DBSCAN clusters
class SmkBuilder {
public:
    explicit SmkBuilder(const Config& config);

    // Build SMK from a cluster of EMUs
    SceneMemory buildFromCluster(const Cluster& cluster,
                                  const std::vector<EventMemoryUnit>& emus);

    // Update existing SMK with new EMUs
    void updateSmk(SceneMemory& smk, const std::vector<EventMemoryUnit>& newEmus);

    // Generate a unique SMK ID
    static SmkId generateSmkId();

    // Check if SMK should be promoted to SkillPrototype
    bool shouldPromoteToSkill(const SceneMemory& smk) const;

    // Build SkillPrototype from SMK
    struct SkillPrototype buildSkillPrototype(const SceneMemory& smk) const;

private:
    SceneType inferSceneType(const ScenePattern& pattern,
                              const std::vector<EventMemoryUnit>& emus) const;
    std::string generateSummary(const SceneMemory& smk,
                                 const std::vector<EventMemoryUnit>& emus) const;
    ScenePattern extractPattern(const std::vector<EventMemoryUnit>& emus) const;
    std::vector<SequencedAction> extractActionSequence(
        const std::vector<EventMemoryUnit>& emus) const;
    float computeSuccessRate(const std::vector<EventMemoryUnit>& emus) const;
    Strength computeAggregateStrength(const std::vector<EventMemoryUnit>& emus) const;

    const Config& config_;
};

// SkillPrototype - high-confidence action pattern
struct SkillPrototype {
    SkillId skillId;
    SmkId sourceSmkId;
    std::string triggerCondition; // Fingerprint pattern
    std::string actionType;
    ActionValue actionValue;
    Confidence confidence = 0.0f;
    int32_t triggerCount = 0;
    float successRate = 0.0f;
    Timestamp createdTime;
    Timestamp lastTriggeredTime;

    // Persistence fields (used by SkillStore)
    int32_t invocationCount = 0;
    Timestamp lastInvoked;
    float promotionSuccessRate = 0.0f;
    int32_t promotionTriggerCount = 0;
    Timestamp createdAt;
    UserIdHash userIdHash;
};

} // namespace neuromem
