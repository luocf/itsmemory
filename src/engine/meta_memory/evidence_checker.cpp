#include "engine/meta_memory/evidence_checker.h"

#include <algorithm>
#include <cmath>
#include <unordered_set>

#include "common/logger.h"

namespace neuromem {

EvidenceChecker::EvidenceChecker(const Config& config) : config_(config) {}

ConsistencyResult EvidenceChecker::checkConsistency(
    const std::vector<RetrievalResultItem>& results) const {

    ConsistencyResult consistency;
    consistency.totalSources = static_cast<int32_t>(results.size());

    if (results.size() < 2) {
        consistency.supportingSources = consistency.totalSources;
        return consistency;
    }

    std::unordered_set<std::string> conflictingSourceIds;
    for (size_t i = 0; i < results.size(); ++i) {
        for (size_t j = i + 1; j < results.size(); ++j) {
            float severity = computeConflictSeverity(results[i], results[j]);
            if (severity > 0.3f) {
                ConflictResult conflict;
                conflict.hasConflict = true;
                conflict.conflictType = ConflictType::VALUE_DISAGREEMENT;
                conflict.conflictingSourceIds = {results[i].memoryId, results[j].memoryId};
                conflict.conflictSeverity = severity;
                conflict.conflictDescription =
                    "Conflict between " + results[i].memoryId +
                    " (score=" + std::to_string(results[i].score).substr(0, 4) +
                    ") and " + results[j].memoryId +
                    " (score=" + std::to_string(results[j].score).substr(0, 4) + ")";
                conflict.resolution = resolveConflict(conflict, results);
                consistency.conflicts.push_back(conflict);
                conflictingSourceIds.insert(results[i].memoryId);
                conflictingSourceIds.insert(results[j].memoryId);
            }
        }
    }

    consistency.conflictingSources = static_cast<int32_t>(conflictingSourceIds.size());
    consistency.supportingSources = consistency.totalSources - consistency.conflictingSources;
    consistency.isConsistent = consistency.conflicts.empty();

    if (consistency.totalSources > 0) {
        consistency.overallConsistency =
            static_cast<float>(consistency.supportingSources) /
            static_cast<float>(consistency.totalSources);
    }

    if (!consistency.isConsistent) {
        NM_LOG_WARN("Evidence inconsistency detected: %zu conflicts among %d sources",
                    consistency.conflicts.size(), consistency.totalSources);
    }

    return consistency;
}

ConsistencyResult EvidenceChecker::checkTemporalConsistency(
    const std::vector<RetrievalResultItem>& results,
    const std::vector<Timestamp>& timestamps) const {

    ConsistencyResult consistency;
    consistency.totalSources = static_cast<int32_t>(results.size());

    if (results.size() < 2 || timestamps.size() != results.size()) {
        consistency.supportingSources = consistency.totalSources;
        return consistency;
    }

    // Check temporal ordering coherence
    int32_t orderViolations = 0;
    std::unordered_set<std::string> conflictingSourceIds;
    for (size_t i = 0; i < results.size(); ++i) {
        for (size_t j = i + 1; j < results.size(); ++j) {
            float severity = computeConflictSeverity(results[i], results[j]);
            if (severity <= 0.3f) continue;

            float temporalGap = computeTemporalGapHours(timestamps[i], timestamps[j]);

            // Classify the conflict type based on temporal information
            ConflictType conflictType = classifyConflict(results[i], results[j], temporalGap);

            ConflictResult conflict;
            conflict.hasConflict = true;
            conflict.conflictType = conflictType;
            conflict.conflictingSourceIds = {results[i].memoryId, results[j].memoryId};
            conflict.conflictSeverity = severity;
            conflict.temporalGapHours = temporalGap;

            switch (conflictType) {
                case ConflictType::TEMPORAL_OVERRIDE: {
                    // Newer memory overrides older — reduce severity
                    conflict.conflictSeverity *= 0.5f;
                    bool iNewer = timestamps[i] > timestamps[j];
                    conflict.preferredSourceId = iNewer ? results[i].memoryId : results[j].memoryId;
                    conflict.resolution = "Temporal override: prefer " +
                        conflict.preferredSourceId + " (newer by " +
                        std::to_string(static_cast<int>(temporalGap)) + "h)";
                    conflict.conflictDescription =
                        "Preference updated: " + results[i].memoryId + " vs " + results[j].memoryId;
                    consistency.temporalOverrides++;
                    break;
                }
                case ConflictType::CONTEXT_DEPENDENT: {
                    // Different contexts justify different values — minimal severity
                    conflict.conflictSeverity *= 0.3f;
                    conflict.resolution = "Context-dependent: both valid in different situations";
                    conflict.conflictDescription =
                        "Context-dependent values: " + results[i].memoryId +
                        " vs " + results[j].memoryId;
                    consistency.contextDependentConflicts++;
                    break;
                }
                case ConflictType::CONTRADICTORY: {
                    // True contradiction — full severity
                    conflict.resolution = resolveConflict(conflict, results);
                    conflict.conflictDescription =
                        "Contradictory evidence: " + results[i].memoryId +
                        " vs " + results[j].memoryId;
                    break;
                }
                default: {
                    conflict.resolution = resolveConflict(conflict, results);
                    conflict.conflictDescription =
                        "Value disagreement: " + results[i].memoryId +
                        " vs " + results[j].memoryId;
                    break;
                }
            }

            consistency.conflicts.push_back(conflict);
            conflictingSourceIds.insert(results[i].memoryId);
            conflictingSourceIds.insert(results[j].memoryId);

            // Track temporal ordering violations
            if (timestamps[i] > timestamps[j] &&
                results[i].engramStrength < results[j].engramStrength) {
                orderViolations++;
            }
        }
    }

    consistency.conflictingSources = static_cast<int32_t>(conflictingSourceIds.size());
    consistency.supportingSources = consistency.totalSources - consistency.conflictingSources;
    consistency.isConsistent = consistency.conflicts.empty();

    if (consistency.totalSources > 0) {
        consistency.overallConsistency =
            static_cast<float>(consistency.supportingSources) /
            static_cast<float>(consistency.totalSources);
    }

    // Temporal coherence: penalize ordering violations
    int32_t totalPairs = static_cast<int32_t>(results.size() * (results.size() - 1) / 2);
    if (totalPairs > 0) {
        consistency.temporalCoherence = 1.0f -
            static_cast<float>(orderViolations) / static_cast<float>(totalPairs);
    }

    return consistency;
}

ConflictResult EvidenceChecker::checkPairwiseConflict(
    const EventMemoryUnit& emu1, const EventMemoryUnit& emu2) const {

    ConflictResult result;

    if (emu1.eventType == emu2.eventType) {
        if (areActionsConflicting(emu1.action.actionType, emu1.action.value,
                                   emu2.action.actionType, emu2.action.value)) {
            result.hasConflict = true;
            result.conflictingSourceIds = {emu1.emuId, emu2.emuId};

            float temporalGap = computeTemporalGapHours(emu1.timestamp, emu2.timestamp);
            result.temporalGapHours = temporalGap;

            // Check if this is a context-dependent conflict
            if (isContextDependentConflict(emu1, emu2)) {
                result.conflictType = ConflictType::CONTEXT_DEPENDENT;
                result.conflictSeverity = 0.2f;
                result.conflictDescription =
                    "Context-dependent " + parsedActionToString(emu1.eventType) +
                    " preference (different situations)";
                result.resolution = "Both valid: context-dependent preference";
            } else if (temporalGap > 24.0f) {
                // More than 24 hours apart: likely a preference update
                result.conflictType = ConflictType::TEMPORAL_OVERRIDE;
                result.conflictSeverity = 0.3f;

                bool emu1Newer = emu1.timestamp > emu2.timestamp;
                result.preferredSourceId = emu1Newer ? emu1.emuId : emu2.emuId;
                result.conflictDescription =
                    "Preference evolution for " + parsedActionToString(emu1.eventType) +
                    " (gap: " + std::to_string(static_cast<int>(temporalGap)) + "h)";
                result.resolution = "Prefer " + result.preferredSourceId + " (more recent)";
            } else {
                result.conflictType = ConflictType::VALUE_DISAGREEMENT;
                result.conflictSeverity = std::abs(emu1.engramStrength - emu2.engramStrength);

                if (emu1.timestamp > emu2.timestamp) {
                    result.preferredSourceId = emu1.emuId;
                    result.resolution = "Prefer " + emu1.emuId + " (more recent)";
                } else if (emu1.engramStrength > emu2.engramStrength) {
                    result.preferredSourceId = emu1.emuId;
                    result.resolution = "Prefer " + emu1.emuId + " (higher strength)";
                } else {
                    result.preferredSourceId = emu2.emuId;
                    result.resolution = "Prefer " + emu2.emuId + " (higher strength/more recent)";
                }
                result.conflictDescription =
                    "Same action type (" + parsedActionToString(emu1.eventType) +
                    ") with different values";
            }
        }
    }

    return result;
}

std::vector<KnowledgeVersion> EvidenceChecker::detectPreferenceEvolution(
    const std::vector<EventMemoryUnit>& emus,
    const std::string& actionCategory) const {

    // Group EMUs by action type, sorted by timestamp
    struct TimedAction {
        Timestamp timestamp;
        ActionValue value;
        float strength;
        std::string emuId;
        ContextSnapshot context;
    };

    std::unordered_map<std::string, std::vector<TimedAction>> actionTimelines;

    for (const auto& emu : emus) {
        std::string category = parsedActionToString(emu.eventType);
        if (!actionCategory.empty() && category != actionCategory) continue;
        if (!emu.action.userInitiated) continue;

        TimedAction ta;
        ta.timestamp = emu.timestamp;
        ta.value = emu.action.value;
        ta.strength = emu.engramStrength;
        ta.emuId = emu.emuId;
        ta.context = emu.contextSnapshot;
        actionTimelines[category].push_back(ta);
    }

    std::vector<KnowledgeVersion> versions;

    for (auto& [category, timeline] : actionTimelines) {
        if (timeline.size() < 2) continue;

        // Sort by timestamp ascending
        std::sort(timeline.begin(), timeline.end(),
                  [](const TimedAction& a, const TimedAction& b) {
                      return a.timestamp < b.timestamp;
                  });

        // Detect value changes over time
        std::string currentValueStr;
        if (std::holds_alternative<float>(timeline[0].value)) {
            currentValueStr = std::to_string(std::get<float>(timeline[0].value));
        } else if (std::holds_alternative<int32_t>(timeline[0].value)) {
            currentValueStr = std::to_string(std::get<int32_t>(timeline[0].value));
        } else if (std::holds_alternative<std::string>(timeline[0].value)) {
            currentValueStr = std::get<std::string>(timeline[0].value);
        } else if (std::holds_alternative<bool>(timeline[0].value)) {
            currentValueStr = std::get<bool>(timeline[0].value) ? "true" : "false";
        }

        KnowledgeVersion initialVersion;
        initialVersion.key = category;
        initialVersion.value = currentValueStr;
        initialVersion.effectiveFrom = timeline[0].timestamp;
        initialVersion.confidence = timeline[0].strength;
        initialVersion.updateReason = "initial_observation";

        for (size_t i = 1; i < timeline.size(); ++i) {
            std::string newValueStr;
            if (std::holds_alternative<float>(timeline[i].value)) {
                newValueStr = std::to_string(std::get<float>(timeline[i].value));
            } else if (std::holds_alternative<int32_t>(timeline[i].value)) {
                newValueStr = std::to_string(std::get<int32_t>(timeline[i].value));
            } else if (std::holds_alternative<std::string>(timeline[i].value)) {
                newValueStr = std::get<std::string>(timeline[i].value);
            } else if (std::holds_alternative<bool>(timeline[i].value)) {
                newValueStr = std::get<bool>(timeline[i].value) ? "true" : "false";
            }

            if (newValueStr != currentValueStr) {
                // Value changed — close current version and start new one
                initialVersion.effectiveUntil = timeline[i].timestamp;
                versions.push_back(initialVersion);

                KnowledgeVersion newVersion;
                newVersion.key = category;
                newVersion.value = newValueStr;
                newVersion.previousValue = currentValueStr;
                newVersion.effectiveFrom = timeline[i].timestamp;
                newVersion.confidence = timeline[i].strength;

                // Determine update reason
                float temporalGap = computeTemporalGapHours(
                    timeline[i - 1].timestamp, timeline[i].timestamp);
                if (temporalGap > 168.0f) {
                    newVersion.updateReason = "long_term_change";
                } else if (temporalGap > 24.0f) {
                    newVersion.updateReason = "temporal_override";
                } else {
                    newVersion.updateReason = "context_change";
                }

                initialVersion = newVersion;
                currentValueStr = newValueStr;
            } else {
                // Same value — reinforce confidence
                initialVersion.confidence = std::min(0.99f,
                    initialVersion.confidence + 0.05f);
            }
        }

        // Add the final (current) version
        initialVersion.effectiveUntil = Timestamp{}; // epoch = still current
        versions.push_back(initialVersion);
    }

    NM_LOG_DEBUG("Preference evolution: detected %zu versions across %zu categories",
                 versions.size(), actionTimelines.size());

    return versions;
}

bool EvidenceChecker::isContextDependentConflict(
    const EventMemoryUnit& emu1, const EventMemoryUnit& emu2) const {

    return areContextsDifferent(emu1.contextSnapshot, emu2.contextSnapshot);
}

std::string EvidenceChecker::resolveConflict(
    const ConflictResult& conflict,
    const std::vector<RetrievalResultItem>& results) const {

    if (conflict.conflictingSourceIds.size() < 2) return "No resolution needed";

    const RetrievalResultItem* item1 = nullptr;
    const RetrievalResultItem* item2 = nullptr;

    for (const auto& result : results) {
        if (result.memoryId == conflict.conflictingSourceIds[0]) item1 = &result;
        if (result.memoryId == conflict.conflictingSourceIds[1]) item2 = &result;
    }

    if (!item1 || !item2) return "Unable to resolve: sources not found";

    // Resolution strategy (priority order):
    // 1. Temporal override wins for TEMPORAL_OVERRIDE conflicts
    if (conflict.conflictType == ConflictType::TEMPORAL_OVERRIDE &&
        !conflict.preferredSourceId.empty()) {
        return "Prefer " + conflict.preferredSourceId + " (temporal override)";
    }

    // 2. Higher source type wins (Skill > SMK > EMU)
    if (item1->sourceType != item2->sourceType) {
        if (item1->sourceType > item2->sourceType) {
            return "Prefer " + item1->memoryId + " (higher source type)";
        } else {
            return "Prefer " + item2->memoryId + " (higher source type)";
        }
    }

    // 3. Higher strength wins
    if (std::abs(item1->engramStrength - item2->engramStrength) > 0.1f) {
        if (item1->engramStrength > item2->engramStrength) {
            return "Prefer " + item1->memoryId + " (higher strength)";
        } else {
            return "Prefer " + item2->memoryId + " (higher strength)";
        }
    }

    // 4. Higher score wins
    if (item1->score > item2->score) {
        return "Prefer " + item1->memoryId + " (higher relevance score)";
    } else {
        return "Prefer " + item2->memoryId + " (higher relevance score)";
    }
}

bool EvidenceChecker::areActionsConflicting(
    const std::string& action1, const ActionValue& value1,
    const std::string& action2, const ActionValue& value2) const {

    if (action1 != action2) return false;
    if (value1.index() != value2.index()) return true;

    if (std::holds_alternative<float>(value1) && std::holds_alternative<float>(value2)) {
        float diff = std::abs(std::get<float>(value1) - std::get<float>(value2));
        return diff > 2.0f;
    }

    if (std::holds_alternative<int32_t>(value1) && std::holds_alternative<int32_t>(value2)) {
        return std::get<int32_t>(value1) != std::get<int32_t>(value2);
    }

    if (std::holds_alternative<std::string>(value1) && std::holds_alternative<std::string>(value2)) {
        return std::get<std::string>(value1) != std::get<std::string>(value2);
    }

    if (std::holds_alternative<bool>(value1) && std::holds_alternative<bool>(value2)) {
        return std::get<bool>(value1) != std::get<bool>(value2);
    }

    return false;
}

float EvidenceChecker::computeConflictSeverity(
    const RetrievalResultItem& item1,
    const RetrievalResultItem& item2) const {

    // Score divergence indicates conflicting evidence: items ranked very differently
    // by the fusion ranker are more likely to represent contradictory information.
    // Similar scores suggest agreement, not conflict.
    float scoreDivergence = std::abs(item1.score - item2.score);
    float strengthDiff = std::abs(item1.engramStrength - item2.engramStrength);

    // Snippet-based conflict detection: check if snippets reference different values
    // for the same action type (e.g., "22度" vs "24度")
    float snippetConflict = 0.0f;
    if (!item1.snippet.empty() && !item2.snippet.empty() &&
        item1.snippet != item2.snippet) {
        snippetConflict = 0.3f;
    }

    float severity = scoreDivergence * 0.4f + strengthDiff * 0.3f + snippetConflict * 0.3f;
    severity *= config_.metaMemory.conflictPenalty / 0.2f;

    return std::min(1.0f, std::max(0.0f, severity));
}

ConflictType EvidenceChecker::classifyConflict(
    const RetrievalResultItem& item1,
    const RetrievalResultItem& item2,
    float temporalGapHours) const {

    // If temporal gap is large (>7 days), likely a preference evolution
    if (temporalGapHours > 168.0f) {
        return ConflictType::TEMPORAL_OVERRIDE;
    }

    // If temporal gap is moderate (>24h), could be temporal override or context-dependent
    if (temporalGapHours > 24.0f) {
        // If both have high strength, it's more likely context-dependent
        if (item1.engramStrength > 0.6f && item2.engramStrength > 0.6f) {
            return ConflictType::CONTEXT_DEPENDENT;
        }
        return ConflictType::TEMPORAL_OVERRIDE;
    }

    // Short temporal gap with high severity = true contradiction
    float severity = computeConflictSeverity(item1, item2);
    if (severity > 0.7f) {
        return ConflictType::CONTRADICTORY;
    }

    return ConflictType::VALUE_DISAGREEMENT;
}

float EvidenceChecker::computeTemporalGapHours(Timestamp ts1, Timestamp ts2) const {
    auto duration = (ts1 > ts2) ?
        std::chrono::duration_cast<std::chrono::hours>(ts1 - ts2) :
        std::chrono::duration_cast<std::chrono::hours>(ts2 - ts1);
    return static_cast<float>(duration.count());
}

bool EvidenceChecker::areContextsDifferent(
    const ContextSnapshot& ctx1, const ContextSnapshot& ctx2) const {

    int32_t differenceCount = 0;

    // Location difference
    if (ctx1.locationCluster != ctx2.locationCluster &&
        !ctx1.locationCluster.empty() && !ctx2.locationCluster.empty()) {
        differenceCount++;
    }

    // Time bin difference
    if (ctx1.timeBin != ctx2.timeBin) {
        differenceCount++;
    }

    // Passenger count difference (different social context)
    if (std::abs(ctx1.passengerCount - ctx2.passengerCount) >= 2) {
        differenceCount++;
    }

    // Mood difference (different emotional context)
    if (ctx1.driverMood != ctx2.driverMood &&
        ctx1.driverMood != DriverMood::NEUTRAL &&
        ctx2.driverMood != DriverMood::NEUTRAL) {
        differenceCount++;
    }

    // Temperature difference (different environmental context)
    if (std::abs(ctx1.cabinTemperatureCelsius - ctx2.cabinTemperatureCelsius) > 8.0f) {
        differenceCount++;
    }

    // Contexts are "different" if at least 2 dimensions differ significantly
    return differenceCount >= 2;
}

} // namespace neuromem
