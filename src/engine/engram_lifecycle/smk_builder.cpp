#include "engine/engram_lifecycle/smk_builder.h"

#include <algorithm>
#include <chrono>
#include <random>
#include <sstream>
#include <unordered_map>

#include "common/logger.h"

namespace neuromem {

SmkBuilder::SmkBuilder(const Config& config) : config_(config) {}

SceneMemory SmkBuilder::buildFromCluster(const Cluster& cluster,
                                          const std::vector<EventMemoryUnit>& allEmus) {
    // Gather EMUs belonging to this cluster
    std::vector<EventMemoryUnit> clusterEmus;
    for (size_t idx : cluster.memberIndices) {
        if (idx < allEmus.size()) {
            clusterEmus.push_back(allEmus[idx]);
        }
    }

    SceneMemory smk;
    smk.smkId = generateSmkId();
    smk.createdTime = std::chrono::system_clock::now();
    smk.lastUpdatedTime = smk.createdTime;
    smk.memberEmuCount = static_cast<int32_t>(clusterEmus.size());

    // Collect source EMU IDs
    for (const auto& emu : clusterEmus) {
        smk.sourceEmuIds.push_back(emu.emuId);
    }

    // Extract pattern from cluster
    smk.pattern = extractPattern(clusterEmus);

    // Infer scene type
    smk.sceneType = inferSceneType(smk.pattern, clusterEmus);

    // Extract action sequence
    smk.actionSequence = extractActionSequence(clusterEmus);

    // Compute metrics
    smk.successRate = computeSuccessRate(clusterEmus);
    smk.engramStrength = computeAggregateStrength(clusterEmus);
    smk.triggerCount = static_cast<int32_t>(clusterEmus.size());

    // Generate summary
    smk.summary = generateSummary(smk, clusterEmus);

    NM_LOG_INFO("SMK built: id=%s, scene=%d, members=%d, strength=%.3f, success=%.2f",
                smk.smkId.c_str(), static_cast<int>(smk.sceneType),
                smk.memberEmuCount, smk.engramStrength, smk.successRate);

    return smk;
}

void SmkBuilder::updateSmk(SceneMemory& smk, const std::vector<EventMemoryUnit>& newEmus) {
    smk.lastUpdatedTime = std::chrono::system_clock::now();

    for (const auto& emu : newEmus) {
        smk.sourceEmuIds.push_back(emu.emuId);
    }
    smk.memberEmuCount += static_cast<int32_t>(newEmus.size());
    smk.triggerCount += static_cast<int32_t>(newEmus.size());

    // Update action sequence with new data
    auto newActions = extractActionSequence(newEmus);
    for (const auto& newAction : newActions) {
        bool found = false;
        for (auto& existing : smk.actionSequence) {
            if (existing.actionType == newAction.actionType) {
                // Update frequency with exponential moving average
                existing.frequency = 0.7f * existing.frequency + 0.3f * newAction.frequency;
                found = true;
                break;
            }
        }
        if (!found) {
            smk.actionSequence.push_back(newAction);
        }
    }

    // Update success rate with exponential moving average
    float newSuccessRate = computeSuccessRate(newEmus);
    smk.successRate = 0.8f * smk.successRate + 0.2f * newSuccessRate;

    // Update strength
    float newStrength = computeAggregateStrength(newEmus);
    smk.engramStrength = std::max(smk.engramStrength, newStrength);

    NM_LOG_DEBUG("SMK updated: id=%s, members=%d, strength=%.3f",
                 smk.smkId.c_str(), smk.memberEmuCount, smk.engramStrength);
}

SmkId SmkBuilder::generateSmkId() {
    auto now = std::chrono::system_clock::now();
    auto epochMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        now.time_since_epoch()).count();

    static std::mt19937 rng(std::random_device{}());
    std::uniform_int_distribution<uint32_t> dist(0, 0xFFFFFFFF);
    uint32_t randomPart = dist(rng);

    char idBuf[64];
    snprintf(idBuf, sizeof(idBuf), "smk_%lld_%08x",
             static_cast<long long>(epochMs), randomPart);
    return std::string(idBuf);
}

bool SmkBuilder::shouldPromoteToSkill(const SceneMemory& smk) const {
    return smk.successRate >= config_.skillPromotion.minSuccessRate &&
           smk.triggerCount >= config_.skillPromotion.minTriggerCount &&
           smk.engramStrength >= 0.65f;
}

SkillPrototype SmkBuilder::buildSkillPrototype(const SceneMemory& smk) const {
    SkillPrototype skill;

    auto now = std::chrono::system_clock::now();
    auto epochMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        now.time_since_epoch()).count();
    static std::mt19937 rng(std::random_device{}());
    std::uniform_int_distribution<uint32_t> dist(0, 0xFFFFFFFF);
    char idBuf[64];
    snprintf(idBuf, sizeof(idBuf), "skill_%lld_%08x",
             static_cast<long long>(epochMs), dist(rng));

    skill.skillId = std::string(idBuf);
    skill.sourceSmkId = smk.smkId;
    skill.confidence = smk.successRate;
    skill.triggerCount = smk.triggerCount;
    skill.successRate = smk.successRate;
    skill.createdTime = std::chrono::system_clock::now();
    skill.lastTriggeredTime = skill.createdTime;

    // Populate persistence fields for SkillStore
    skill.invocationCount = 0;
    skill.lastInvoked = skill.createdTime;
    skill.promotionSuccessRate = smk.successRate;
    skill.promotionTriggerCount = smk.triggerCount;
    skill.createdAt = skill.createdTime;
    skill.userIdHash = smk.userIdHash;

    // Build trigger condition from pattern
    std::ostringstream trigger;
    trigger << static_cast<int>(smk.pattern.typicalTimeBin) << "|"
            << static_cast<int>(smk.pattern.typicalDayType) << "|"
            << smk.pattern.typicalGeoCluster << "|"
            << smk.pattern.typicalPassengerCount;
    skill.triggerCondition = trigger.str();

    // Use most frequent action as skill action
    if (!smk.actionSequence.empty()) {
        auto bestAction = std::max_element(smk.actionSequence.begin(),
                                            smk.actionSequence.end(),
                                            [](const SequencedAction& a, const SequencedAction& b) {
                                                return a.frequency < b.frequency;
                                            });
        skill.actionType = bestAction->actionType;
        skill.actionValue = bestAction->value;
    }

    NM_LOG_INFO("Skill promoted: id=%s, source=%s, confidence=%.3f",
                skill.skillId.c_str(), skill.sourceSmkId.c_str(), skill.confidence);

    NM_AUDIT("SKILL_PROMOTED", "id=" + skill.skillId + " source=" + skill.sourceSmkId);

    return skill;
}

SceneType SmkBuilder::inferSceneType(const ScenePattern& pattern,
                                      const std::vector<EventMemoryUnit>& emus) const {
    // Infer scene type from pattern characteristics
    if (pattern.typicalDayType == DayType::WEEKDAY &&
        (pattern.typicalTimeBin == TimeBin::MORNING ||
         pattern.typicalTimeBin == TimeBin::EVENING)) {
        return SceneType::COMMUTE;
    }

    if (pattern.typicalPassengerCount > 2) {
        // Check for child-related actions
        for (const auto& emu : emus) {
            if (emu.eventType == ParsedAction::CHILD_CARE) {
                return SceneType::CHILD_PICKUP;
            }
        }
        return SceneType::FAMILY_OUTING;
    }

    if (pattern.typicalTimeBin == TimeBin::EVENING ||
        pattern.typicalTimeBin == TimeBin::EARLY_MORNING) {
        return SceneType::NIGHT_DRIVE;
    }

    // Check for weather-related actions
    for (const auto& emu : emus) {
        if (emu.eventType == ParsedAction::CLIMATE_ADJUST ||
            emu.eventType == ParsedAction::WINDOW_CONTROL) {
            if (emu.contextSnapshot.cabinTemperatureCelsius > 35.0f ||
                emu.contextSnapshot.cabinTemperatureCelsius < 5.0f) {
                return SceneType::WEATHER_ADAPT;
            }
        }
    }

    return SceneType::UNKNOWN;
}

std::string SmkBuilder::generateSummary(const SceneMemory& smk,
                                         const std::vector<EventMemoryUnit>& emus) const {
    std::ostringstream summary;

    // Scene type description
    static const std::unordered_map<SceneType, std::string> sceneNames = {
        {SceneType::COMMUTE, "通勤场景"},
        {SceneType::FAMILY_OUTING, "家庭出行"},
        {SceneType::CHILD_PICKUP, "接送孩子"},
        {SceneType::NIGHT_DRIVE, "夜间驾驶"},
        {SceneType::LONG_TRIP, "长途出行"},
        {SceneType::WEATHER_ADAPT, "天气适应"},
        {SceneType::UNKNOWN, "未知场景"},
    };

    auto nameIt = sceneNames.find(smk.sceneType);
    summary << (nameIt != sceneNames.end() ? nameIt->second : "未知场景");

    // Time pattern
    static const std::string timeBinNames[] = {"凌晨", "上午", "下午", "傍晚"};
    int timeBinIdx = static_cast<int>(smk.pattern.typicalTimeBin);
    if (timeBinIdx >= 0 && timeBinIdx < 4) {
        summary << " | " << timeBinNames[timeBinIdx];
    }

    // Location
    if (!smk.pattern.typicalGeoCluster.empty()) {
        summary << " | " << smk.pattern.typicalGeoCluster;
    }

    // Key actions
    summary << " | 常见操作: ";
    int actionCount = 0;
    for (const auto& action : smk.actionSequence) {
        if (actionCount > 0) summary << ", ";
        summary << action.actionType;
        if (action.frequency > 0.5f) {
            summary << "(高频)";
        }
        actionCount++;
        if (actionCount >= 3) break;
    }

    return summary.str();
}

ScenePattern SmkBuilder::extractPattern(const std::vector<EventMemoryUnit>& emus) const {
    ScenePattern pattern;
    if (emus.empty()) return pattern;

    // Find most common values using frequency counting
    std::unordered_map<int, int> timeBinCounts;
    std::unordered_map<int, int> dayTypeCounts;
    std::unordered_map<std::string, int> geoCounts;
    std::unordered_map<int, int> moodCounts;
    int totalPassengers = 0;

    for (const auto& emu : emus) {
        timeBinCounts[static_cast<int>(emu.contextSnapshot.timeBin)]++;
        // Infer day type from time bin and context
        if (emu.contextSnapshot.timeBin == TimeBin::MORNING ||
            emu.contextSnapshot.timeBin == TimeBin::EVENING) {
            dayTypeCounts[static_cast<int>(DayType::WEEKDAY)]++;
        } else {
            dayTypeCounts[static_cast<int>(DayType::WEEKEND)]++;
        }
        if (!emu.contextSnapshot.locationCluster.empty()) {
            geoCounts[emu.contextSnapshot.locationCluster]++;
        }
        moodCounts[static_cast<int>(emu.contextSnapshot.driverMood)]++;
        totalPassengers += emu.contextSnapshot.passengerCount;
    }

    // Most common time bin
    auto maxTimeBin = std::max_element(timeBinCounts.begin(), timeBinCounts.end(),
        [](const auto& a, const auto& b) { return a.second < b.second; });
    if (maxTimeBin != timeBinCounts.end()) {
        pattern.typicalTimeBin = static_cast<TimeBin>(maxTimeBin->first);
    }

    // Most common day type
    auto maxDayType = std::max_element(dayTypeCounts.begin(), dayTypeCounts.end(),
        [](const auto& a, const auto& b) { return a.second < b.second; });
    if (maxDayType != dayTypeCounts.end()) {
        pattern.typicalDayType = static_cast<DayType>(maxDayType->first);
    }

    // Most common geo cluster
    auto maxGeo = std::max_element(geoCounts.begin(), geoCounts.end(),
        [](const auto& a, const auto& b) { return a.second < b.second; });
    if (maxGeo != geoCounts.end()) {
        pattern.typicalGeoCluster = maxGeo->first;
    }

    // Most common mood
    auto maxMood = std::max_element(moodCounts.begin(), moodCounts.end(),
        [](const auto& a, const auto& b) { return a.second < b.second; });
    if (maxMood != moodCounts.end()) {
        pattern.typicalMood = static_cast<DriverMood>(maxMood->first);
    }

    // Average passenger count
    pattern.typicalPassengerCount = totalPassengers / static_cast<int32_t>(emus.size());
    if (pattern.typicalPassengerCount < 1) pattern.typicalPassengerCount = 1;

    return pattern;
}

std::vector<SequencedAction> SmkBuilder::extractActionSequence(
    const std::vector<EventMemoryUnit>& emus) const {

    // Count action frequencies and find typical values
    struct ActionStats {
        std::string actionType;
        int32_t count = 0;
        ActionValue mostCommonValue;
        Timestamp earliestTime;
    };

    std::unordered_map<std::string, ActionStats> actionMap;

    for (const auto& emu : emus) {
        std::string actionType = parsedActionToString(emu.eventType);
        auto& stats = actionMap[actionType];
        stats.actionType = actionType;
        stats.count++;
        stats.mostCommonValue = emu.action.value;
        if (stats.count == 1 || emu.timestamp < stats.earliestTime) {
            stats.earliestTime = emu.timestamp;
        }
    }

    // Convert to sequenced actions, sorted by earliest occurrence
    std::vector<SequencedAction> sequence;
    for (const auto& [actionType, stats] : actionMap) {
        SequencedAction seqAction;
        seqAction.actionType = stats.actionType;
        seqAction.value = stats.mostCommonValue;
        seqAction.frequency = static_cast<float>(stats.count) /
                              static_cast<float>(emus.size());
        sequence.push_back(seqAction);
    }

    // Sort by frequency (descending)
    std::sort(sequence.begin(), sequence.end(),
              [](const SequencedAction& a, const SequencedAction& b) {
                  return a.frequency > b.frequency;
              });

    // Assign sequence order
    for (int32_t i = 0; i < static_cast<int32_t>(sequence.size()); ++i) {
        sequence[i].sequenceOrder = i;
    }

    return sequence;
}

float SmkBuilder::computeSuccessRate(const std::vector<EventMemoryUnit>& emus) const {
    if (emus.empty()) return 0.0f;

    int32_t accepted = 0;
    int32_t total = 0;

    for (const auto& emu : emus) {
        if (emu.action.userInitiated || emu.action.userAccepted) {
            accepted++;
        }
        total++;
    }

    return (total > 0) ? static_cast<float>(accepted) / static_cast<float>(total) : 0.0f;
}

Strength SmkBuilder::computeAggregateStrength(const std::vector<EventMemoryUnit>& emus) const {
    if (emus.empty()) return 0.0f;

    // Aggregate strength = weighted average with recency bias
    float totalWeight = 0.0f;
    float weightedStrength = 0.0f;

    auto now = std::chrono::system_clock::now();
    for (const auto& emu : emus) {
        auto hoursSinceCreation = std::chrono::duration_cast<std::chrono::hours>(
            now - emu.createdTime).count();
        float recencyWeight = std::exp(-0.01f * static_cast<float>(hoursSinceCreation));
        weightedStrength += emu.engramStrength * recencyWeight;
        totalWeight += recencyWeight;
    }

    return (totalWeight > 0.0f) ? (weightedStrength / totalWeight) : 0.0f;
}

} // namespace neuromem
