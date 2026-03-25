#pragma once

#include <functional>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "common/config.h"
#include "common/types.h"
#include "engine/engram_lifecycle/dbscan_reorganizer.h"
#include "engine/engram_lifecycle/emu_generator.h"
#include "engine/engram_lifecycle/smk_builder.h"

namespace neuromem {

// Consolidation trigger type
enum class ConsolidationTriggerType : int32_t {
    EVENT_DRIVEN = 0,    // Same trip chain EMU count >= threshold
    PROFILE_DRIVEN = 1,  // User profile key dimension changed
    SCHEDULED = 2,       // Periodic (e.g., weekly)
    TRIP_END = 3,        // Trip ended with high-frequency patterns
};

// Consolidation job result
struct ConsolidationResult {
    int32_t candidateEmuCount = 0;
    int32_t clustersFormed = 0;
    int32_t smksCreated = 0;
    int32_t smksUpdated = 0;
    int32_t skillsPromoted = 0;
    int32_t noisePoints = 0;
    float executionTimeMs = 0.0f;
    ConsolidationTriggerType triggerType = ConsolidationTriggerType::EVENT_DRIVEN;
};

// Callback for SMK persistence
using SmkPersistCallback = std::function<void(const SceneMemory& smk)>;
using SkillPersistCallback = std::function<void(const SkillPrototype& skill)>;

// Consolidation Trigger Manager — orchestrates the semantic consolidation
// pipeline: EMU collection → DBSCAN clustering → SMK generation → Skill promotion
//
// Design doc reference: §3 Semantic Consolidation (doc 02)
//   - Event-driven: same trip chain EMU >= 5
//   - Profile-driven: user profile key dimension changed
//   - Scheduled: weekly at 02:00
//   - Trip-end: high-frequency patterns detected during trip flush
class ConsolidationTrigger {
public:
    explicit ConsolidationTrigger(const Config& config,
                                   DbscanReorganizer& reorganizer,
                                   SmkBuilder& smkBuilder);

    // Set persistence callbacks
    void setSmkPersistCallback(SmkPersistCallback callback);
    void setSkillPersistCallback(SkillPersistCallback callback);

    // Check if consolidation should be triggered for a trip chain
    bool shouldTrigger(const TripChainId& tripChainId,
                        int32_t emuCountInTrip) const;

    // Run consolidation on a set of candidate EMUs
    ConsolidationResult consolidate(
        std::vector<EventMemoryUnit>& candidateEmus,
        std::vector<SceneMemory>& existingSmks,
        ConsolidationTriggerType triggerType);

    // Record EMU addition for trip-based trigger tracking
    void onEmuAdded(const TripChainId& tripChainId, const EmuId& emuId);

    // Get EMU count for a trip chain
    int32_t getEmuCountForTrip(const TripChainId& tripChainId) const;

    // Reset trip tracking (called on trip end)
    void resetTripTracking(const TripChainId& tripChainId);

private:
    // Filter candidate EMUs for consolidation
    std::vector<EventMemoryUnit> filterCandidates(
        const std::vector<EventMemoryUnit>& emus) const;

    // Merge new cluster into existing SMKs or create new ones
    void mergeOrCreateSmk(const Cluster& cluster,
                           const std::vector<EventMemoryUnit>& emus,
                           std::vector<SceneMemory>& existingSmks,
                           ConsolidationResult& result);

    // Check and execute skill promotion for qualifying SMKs
    void checkSkillPromotion(std::vector<SceneMemory>& smks,
                              ConsolidationResult& result);

    // Find existing SMK that matches a new cluster
    SceneMemory* findMatchingSmk(const Cluster& cluster,
                                  const std::vector<EventMemoryUnit>& emus,
                                  std::vector<SceneMemory>& existingSmks) const;

    const Config& config_;
    DbscanReorganizer& reorganizer_;
    SmkBuilder& smkBuilder_;

    SmkPersistCallback smkPersistCallback_;
    SkillPersistCallback skillPersistCallback_;

    // Trip chain → EMU count tracking
    mutable std::mutex tripMutex_;
    std::unordered_map<TripChainId, std::vector<EmuId>> tripEmuTracker_;
};

} // namespace neuromem
