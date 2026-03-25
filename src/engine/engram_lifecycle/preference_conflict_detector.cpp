#include "engine/engram_lifecycle/preference_conflict_detector.h"

#include <algorithm>
#include <cmath>

#include "common/logger.h"
#include "engine/car_retrieval/fingerprint_matcher.h"

namespace neuromem {

PreferenceConflictDetector::PreferenceConflictDetector(const Config& config)
    : config_(config) {}

PreferenceConflict PreferenceConflictDetector::detect(
    const EventMemoryUnit& newEmu,
    const std::vector<SceneMemory>& existingSmks) const {

    for (const auto& smk : existingSmks) {
        auto conflict = detectAgainstSmk(newEmu, smk);
        if (conflict.detected) {
            return conflict;
        }
    }

    return PreferenceConflict{};
}

PreferenceConflict PreferenceConflictDetector::detectAgainstSmk(
    const EventMemoryUnit& newEmu,
    const SceneMemory& smk) const {

    PreferenceConflict result;

    // Condition 1: Check if the EMU's action type matches any action in the SMK
    std::string emuActionType = parsedActionToString(newEmu.eventType);
    bool actionTypeMatches = false;
    ActionValue existingValue;

    for (const auto& action : smk.actionSequence) {
        if (action.actionType == emuActionType) {
            actionTypeMatches = true;
            existingValue = action.value;
            break;
        }
    }

    if (!actionTypeMatches) {
        return result;
    }

    // Condition 2: Check if the context fingerprint matches the SMK pattern
    // Build a fingerprint from the SMK pattern for comparison
    ContextSnapshot smkContext;
    smkContext.timeBin = smk.pattern.typicalTimeBin;
    smkContext.locationCluster = smk.pattern.typicalGeoCluster;
    smkContext.passengerCount = smk.pattern.typicalPassengerCount;
    smkContext.driverMood = smk.pattern.typicalMood;

    Fingerprint smkFingerprint = FingerprintMatcher::generateEnhancedFingerprint(
        newEmu.eventType, smkContext);

    Fingerprint emuFingerprint = FingerprintMatcher::generateEnhancedFingerprint(
        newEmu.eventType, newEmu.contextSnapshot);

    if (!fingerprintsMatch(emuFingerprint, smkFingerprint)) {
        return result;
    }

    // Condition 3: Check if the action values are different
    if (!areValuesDifferent(newEmu.action.value, existingValue)) {
        return result;
    }

    // Conflict detected!
    result.detected = true;
    result.newEmuId = newEmu.emuId;
    result.conflictingSmkId = smk.smkId;
    result.actionType = emuActionType;
    result.oldValue = existingValue;
    result.newValue = newEmu.action.value;
    result.matchingFingerprint = emuFingerprint;
    result.newTimestamp = newEmu.timestamp;
    result.oldTimestamp = smk.lastUpdatedTime;
    result.temporalGapHours = computeTemporalGapHours(smk.lastUpdatedTime, newEmu.timestamp);

    NM_LOG_INFO("Preference conflict detected: EMU %s vs SMK %s, action=%s, gap=%.1fh",
                newEmu.emuId.c_str(), smk.smkId.c_str(),
                emuActionType.c_str(), result.temporalGapHours);

    NM_AUDIT("PREFERENCE_CONFLICT",
             "emu=" + newEmu.emuId + " smk=" + smk.smkId +
             " action=" + emuActionType);

    return result;
}

ConflictResolution PreferenceConflictDetector::resolve(
    const PreferenceConflict& conflict,
    SceneMemory& smk) const {

    ConflictResolution resolution;
    resolution.affectedSmkId = conflict.conflictingSmkId;

    // Step 1: Reset SMK strength to 0.5
    resolution.resetStrength = 0.5f;
    smk.engramStrength = resolution.resetStrength;

    // Step 2: Update the action sequence with the new preference
    for (auto& action : smk.actionSequence) {
        if (action.actionType == conflict.actionType) {
            action.value = conflict.newValue;
            action.frequency = 0.5f; // Reset frequency since preference changed
            break;
        }
    }

    smk.lastUpdatedTime = std::chrono::system_clock::now();

    resolution.resolutionDescription =
        "Preference updated for " + conflict.actionType +
        " in SMK " + conflict.conflictingSmkId +
        " (strength reset to 0.5)";

    NM_LOG_INFO("Conflict resolved: %s", resolution.resolutionDescription.c_str());

    NM_AUDIT("CONFLICT_RESOLVED",
             "smk=" + conflict.conflictingSmkId +
             " action=" + conflict.actionType +
             " strength_reset=0.5");

    return resolution;
}

bool PreferenceConflictDetector::areValuesDifferent(
    const ActionValue& value1, const ActionValue& value2) const {

    // Compare based on variant type
    if (value1.index() != value2.index()) {
        return true; // Different types are always different
    }

    if (std::holds_alternative<int32_t>(value1)) {
        return std::get<int32_t>(value1) != std::get<int32_t>(value2);
    }
    if (std::holds_alternative<float>(value1)) {
        // Allow small tolerance for float comparison (±1.0)
        float diff = std::abs(std::get<float>(value1) - std::get<float>(value2));
        return diff > 1.0f;
    }
    if (std::holds_alternative<std::string>(value1)) {
        return std::get<std::string>(value1) != std::get<std::string>(value2);
    }
    if (std::holds_alternative<bool>(value1)) {
        return std::get<bool>(value1) != std::get<bool>(value2);
    }

    return false;
}

void PreferenceConflictDetector::recordPreference(
    const Fingerprint& fingerprint,
    const std::string& actionType,
    const ActionValue& value,
    Timestamp timestamp) {

    std::string key = actionType + "|" + fingerprint;
    PreferenceEntry entry;
    entry.value = value;
    entry.timestamp = timestamp;
    entry.fingerprint = fingerprint;
    preferenceHistory_[key].push_back(entry);

    // Keep only the last 20 entries per key
    auto& history = preferenceHistory_[key];
    if (history.size() > 20) {
        history.erase(history.begin(), history.begin() + static_cast<long>(history.size() - 20));
    }
}

std::vector<PreferenceConflictDetector::PreferenceEntry>
PreferenceConflictDetector::getPreferenceHistory(
    const std::string& actionType,
    const Fingerprint& fingerprint) const {

    std::string key = actionType + "|" + fingerprint;
    auto it = preferenceHistory_.find(key);
    if (it != preferenceHistory_.end()) {
        return it->second;
    }
    return {};
}

bool PreferenceConflictDetector::fingerprintsMatch(
    const Fingerprint& fp1, const Fingerprint& fp2) const {

    if (fp1 == fp2) return true;

    // Partial segment matching: parse segments and compare
    auto segments1 = FingerprintSegments::fromFingerprint(fp1);
    auto segments2 = FingerprintSegments::fromFingerprint(fp2);

    int32_t matchingSegments = segments1.countMatchingSegments(segments2);

    // Require at least 4 out of 6 segments to match for conflict detection
    return matchingSegments >= 4;
}

float PreferenceConflictDetector::computeTemporalGapHours(
    Timestamp ts1, Timestamp ts2) const {

    auto duration = std::chrono::duration_cast<std::chrono::minutes>(
        ts2 > ts1 ? ts2 - ts1 : ts1 - ts2);
    return static_cast<float>(duration.count()) / 60.0f;
}

} // namespace neuromem
