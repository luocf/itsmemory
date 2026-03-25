#include "engine/engram_lifecycle/consolidation_trigger.h"

#include <algorithm>
#include <chrono>

#include "common/logger.h"

namespace neuromem {

ConsolidationTrigger::ConsolidationTrigger(const Config& config,
                                             DbscanReorganizer& reorganizer,
                                             SmkBuilder& smkBuilder)
    : config_(config), reorganizer_(reorganizer), smkBuilder_(smkBuilder) {}

void ConsolidationTrigger::setSmkPersistCallback(SmkPersistCallback callback) {
    smkPersistCallback_ = std::move(callback);
}

void ConsolidationTrigger::setSkillPersistCallback(SkillPersistCallback callback) {
    skillPersistCallback_ = std::move(callback);
}

bool ConsolidationTrigger::shouldTrigger(const TripChainId& tripChainId,
                                           int32_t emuCountInTrip) const {
    return emuCountInTrip >= config_.engramLifecycle.consolidationMinEmuCount;
}

ConsolidationResult ConsolidationTrigger::consolidate(
    std::vector<EventMemoryUnit>& candidateEmus,
    std::vector<SceneMemory>& existingSmks,
    ConsolidationTriggerType triggerType) {

    auto startTime = SteadyClock::now();
    ConsolidationResult result;
    result.triggerType = triggerType;

    // Step 1: Filter candidates (exclude low-strength and already-forgotten EMUs)
    auto filtered = filterCandidates(candidateEmus);
    result.candidateEmuCount = static_cast<int32_t>(filtered.size());

    if (filtered.size() < static_cast<size_t>(config_.dbscan.minSamples)) {
        NM_LOG_DEBUG("Consolidation skipped: only %zu candidates (min=%d)",
                     filtered.size(), config_.dbscan.minSamples);
        return result;
    }

    // Step 2: Run DBSCAN clustering
    auto clusteringResult = reorganizer_.cluster(filtered);
    result.clustersFormed = clusteringResult.totalClusters;
    result.noisePoints = clusteringResult.totalNoise;

    // Step 3: For each cluster, merge into existing SMK or create new one
    for (const auto& cluster : clusteringResult.clusters) {
        if (cluster.memberIndices.empty()) continue;
        mergeOrCreateSmk(cluster, filtered, existingSmks, result);
    }

    // Step 4: Update EMU states for clustered members
    for (const auto& cluster : clusteringResult.clusters) {
        for (size_t idx : cluster.memberIndices) {
            if (idx < filtered.size()) {
                // Find the original EMU and update its state
                for (auto& emu : candidateEmus) {
                    if (emu.emuId == filtered[idx].emuId &&
                        emu.state == MemoryState::EMU_CREATED) {
                        emu.state = MemoryState::CONSOLIDATING;
                        break;
                    }
                }
            }
        }
    }

    // Step 5: Check skill promotion for all SMKs
    checkSkillPromotion(existingSmks, result);

    auto endTime = SteadyClock::now();
    result.executionTimeMs = static_cast<float>(
        std::chrono::duration_cast<std::chrono::microseconds>(endTime - startTime).count()) / 1000.0f;

    NM_LOG_INFO("Consolidation complete: trigger=%d, candidates=%d, "
                "clusters=%d, smks_created=%d, smks_updated=%d, "
                "skills_promoted=%d, noise=%d, time=%.2fms",
                static_cast<int>(triggerType), result.candidateEmuCount,
                result.clustersFormed, result.smksCreated, result.smksUpdated,
                result.skillsPromoted, result.noisePoints, result.executionTimeMs);

    return result;
}

void ConsolidationTrigger::onEmuAdded(const TripChainId& tripChainId,
                                        const EmuId& emuId) {
    std::lock_guard<std::mutex> lock(tripMutex_);
    tripEmuTracker_[tripChainId].push_back(emuId);
}

int32_t ConsolidationTrigger::getEmuCountForTrip(const TripChainId& tripChainId) const {
    std::lock_guard<std::mutex> lock(tripMutex_);
    auto it = tripEmuTracker_.find(tripChainId);
    if (it != tripEmuTracker_.end()) {
        return static_cast<int32_t>(it->second.size());
    }
    return 0;
}

void ConsolidationTrigger::resetTripTracking(const TripChainId& tripChainId) {
    std::lock_guard<std::mutex> lock(tripMutex_);
    tripEmuTracker_.erase(tripChainId);
}

std::vector<EventMemoryUnit> ConsolidationTrigger::filterCandidates(
    const std::vector<EventMemoryUnit>& emus) const {

    std::vector<EventMemoryUnit> filtered;
    filtered.reserve(emus.size());

    for (const auto& emu : emus) {
        // Skip forgotten and skill-promoted EMUs
        if (emu.state == MemoryState::FORGOTTEN ||
            emu.state == MemoryState::SKILL_PROMOTED) {
            continue;
        }

        // Skip EMUs with very low strength
        if (emu.engramStrength < config_.engramLifecycle.forgottenThreshold) {
            continue;
        }

        // Only include EMU_CREATED and ACTIVE states for clustering
        if (emu.state == MemoryState::EMU_CREATED ||
            emu.state == MemoryState::ACTIVE ||
            emu.state == MemoryState::REINFORCED) {
            filtered.push_back(emu);
        }
    }

    return filtered;
}

void ConsolidationTrigger::mergeOrCreateSmk(
    const Cluster& cluster,
    const std::vector<EventMemoryUnit>& emus,
    std::vector<SceneMemory>& existingSmks,
    ConsolidationResult& result) {

    // Try to find an existing SMK that matches this cluster
    SceneMemory* matchingSmk = findMatchingSmk(cluster, emus, existingSmks);

    if (matchingSmk) {
        // Merge into existing SMK
        std::vector<EventMemoryUnit> clusterEmus;
        for (size_t idx : cluster.memberIndices) {
            if (idx < emus.size()) {
                clusterEmus.push_back(emus[idx]);
            }
        }
        smkBuilder_.updateSmk(*matchingSmk, clusterEmus);
        result.smksUpdated++;

        if (smkPersistCallback_) {
            smkPersistCallback_(*matchingSmk);
        }

        NM_LOG_DEBUG("SMK updated: %s (merged %zu new EMUs)",
                     matchingSmk->smkId.c_str(), clusterEmus.size());
    } else {
        // Create new SMK
        auto newSmk = smkBuilder_.buildFromCluster(cluster, emus);
        existingSmks.push_back(newSmk);
        result.smksCreated++;

        if (smkPersistCallback_) {
            smkPersistCallback_(newSmk);
        }

        NM_LOG_DEBUG("New SMK created: %s (scene=%d, members=%d)",
                     newSmk.smkId.c_str(), static_cast<int>(newSmk.sceneType),
                     newSmk.memberEmuCount);
    }
}

void ConsolidationTrigger::checkSkillPromotion(
    std::vector<SceneMemory>& smks,
    ConsolidationResult& result) {

    for (auto& smk : smks) {
        if (smkBuilder_.shouldPromoteToSkill(smk)) {
            auto skill = smkBuilder_.buildSkillPrototype(smk);

            if (skillPersistCallback_) {
                skillPersistCallback_(skill);
            }

            result.skillsPromoted++;

            NM_LOG_INFO("Skill promoted from SMK %s: skill=%s, confidence=%.3f",
                        smk.smkId.c_str(), skill.skillId.c_str(), skill.confidence);
        }
    }
}

SceneMemory* ConsolidationTrigger::findMatchingSmk(
    const Cluster& cluster,
    const std::vector<EventMemoryUnit>& emus,
    std::vector<SceneMemory>& existingSmks) const {

    if (cluster.memberIndices.empty() || existingSmks.empty()) {
        return nullptr;
    }

    // Determine the dominant action type and location in this cluster
    std::unordered_map<std::string, int32_t> actionCounts;
    std::unordered_map<std::string, int32_t> locationCounts;

    for (size_t idx : cluster.memberIndices) {
        if (idx < emus.size()) {
            std::string actionStr = parsedActionToString(emus[idx].eventType);
            actionCounts[actionStr]++;
            locationCounts[emus[idx].contextSnapshot.locationCluster]++;
        }
    }

    // Find dominant action and location
    std::string dominantAction;
    int32_t maxActionCount = 0;
    for (const auto& [action, count] : actionCounts) {
        if (count > maxActionCount) {
            maxActionCount = count;
            dominantAction = action;
        }
    }

    std::string dominantLocation;
    int32_t maxLocationCount = 0;
    for (const auto& [location, count] : locationCounts) {
        if (count > maxLocationCount) {
            maxLocationCount = count;
            dominantLocation = location;
        }
    }

    // Find matching SMK by scene type + location + dominant action
    for (auto& smk : existingSmks) {
        bool locationMatch = smk.pattern.typicalGeoCluster == dominantLocation;
        bool actionMatch = false;
        for (const auto& action : smk.actionSequence) {
            if (action.actionType == dominantAction) {
                actionMatch = true;
                break;
            }
        }

        if (locationMatch && actionMatch) {
            return &smk;
        }
    }

    return nullptr;
}

} // namespace neuromem
