#include "core/long_term_memory/profile_updater.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>

#include "common/logger.h"

namespace neuromem {

ProfileUpdater::ProfileUpdater(const Config& config) : config_(config) {}

ProfileUpdateResult ProfileUpdater::updateFromEmu(ProfileStore& store,
                                                    const UserIdHash& userIdHash,
                                                    const EventMemoryUnit& emu) {
    ProfileUpdateResult result;

    // Infer preferences from this single EMU
    std::vector<PreferenceEntry> newPrefs;
    inferClimatePreference(emu, newPrefs);
    inferMediaPreference(emu, newPrefs);
    inferNavigationPreference(emu, newPrefs);
    inferSeatPreference(emu, newPrefs);

    // Update preferences with incremental confidence blending
    for (const auto& pref : newPrefs) {
        auto existing = store.getPreference(userIdHash, pref.actionType);
        if (existing.has_value()) {
            // Blend confidence: weighted average favoring newer observations
            PreferenceEntry updated = existing.value();
            float blendWeight = 0.3f; // New observation weight
            updated.confidence = updated.confidence * (1.0f - blendWeight) +
                                 pref.confidence * blendWeight;

            // Update value if new confidence is higher
            if (pref.confidence > existing->confidence) {
                updated.preferredValue = pref.preferredValue;
            }
            updated.observationCount += pref.observationCount;
            store.updatePreference(userIdHash, updated);
        } else {
            store.updatePreference(userIdHash, pref);
        }
        result.preferencesUpdated++;
    }

    // Infer relationships from passenger context
    if (emu.contextSnapshot.passengerCount > 1) {
        auto relationships = inferRelationships({emu});
        for (const auto& rel : relationships) {
            store.addRelationship(userIdHash, rel);
            result.relationshipsUpdated++;
        }
    }

    result.profileChanged = (result.preferencesUpdated > 0 ||
                              result.relationshipsUpdated > 0);
    return result;
}

ProfileUpdateResult ProfileUpdater::updateFromEmus(ProfileStore& store,
                                                     const UserIdHash& userIdHash,
                                                     const std::vector<EventMemoryUnit>& emus) {
    ProfileUpdateResult result;

    if (emus.empty()) return result;

    // Batch infer preferences
    auto preferences = inferPreferences(emus);
    for (const auto& pref : preferences) {
        auto existing = store.getPreference(userIdHash, pref.actionType);
        if (existing.has_value()) {
            PreferenceEntry updated = existing.value();
            float blendWeight = 0.4f; // Batch has more evidence, higher weight
            updated.confidence = updated.confidence * (1.0f - blendWeight) +
                                 pref.confidence * blendWeight;
            if (pref.confidence > existing->confidence) {
                updated.preferredValue = pref.preferredValue;
            }
            updated.observationCount += pref.observationCount;
            store.updatePreference(userIdHash, updated);
        } else {
            store.updatePreference(userIdHash, pref);
        }
        result.preferencesUpdated++;
    }

    // Detect habits from temporal patterns
    auto habits = detectHabits(emus);
    for (const auto& habit : habits) {
        store.updateHabit(userIdHash, habit);
        result.habitsUpdated++;
    }

    // Infer relationships
    auto relationships = inferRelationships(emus);
    for (const auto& rel : relationships) {
        store.addRelationship(userIdHash, rel);
        result.relationshipsUpdated++;
    }

    result.profileChanged = (result.preferencesUpdated > 0 ||
                              result.habitsUpdated > 0 ||
                              result.relationshipsUpdated > 0);

    NM_LOG_INFO("Profile updated for user %s: %d prefs, %d habits, %d rels",
                userIdHash.c_str(), result.preferencesUpdated,
                result.habitsUpdated, result.relationshipsUpdated);
    return result;
}

std::vector<PreferenceEntry> ProfileUpdater::inferPreferences(
    const std::vector<EventMemoryUnit>& emus) const {

    // Aggregate action values by action type
    struct ActionAggregate {
        ParsedAction actionType = ParsedAction::UNKNOWN;
        std::vector<ActionValue> observedValues;
        int32_t totalCount = 0;
    };

    std::unordered_map<int32_t, ActionAggregate> aggregates;

    for (const auto& emu : emus) {
        std::vector<PreferenceEntry> emuPrefs;
        inferClimatePreference(emu, emuPrefs);
        inferMediaPreference(emu, emuPrefs);
        inferNavigationPreference(emu, emuPrefs);
        inferSeatPreference(emu, emuPrefs);

        for (const auto& pref : emuPrefs) {
            int32_t actionKey = static_cast<int32_t>(pref.actionType);
            auto& agg = aggregates[actionKey];
            agg.actionType = pref.actionType;
            agg.observedValues.push_back(pref.preferredValue);
            agg.totalCount++;
        }
    }

    // Convert aggregates to preferences with confidence
    std::vector<PreferenceEntry> preferences;
    for (const auto& [actionKey, agg] : aggregates) {
        // Use the most recent value as the preferred value
        PreferenceEntry pref;
        pref.actionType = agg.actionType;
        pref.preferredValue = agg.observedValues.back();
        pref.observationCount = agg.totalCount;
        pref.confidence = computePreferenceConfidence(agg.totalCount, agg.totalCount);
        pref.lastUpdated = std::chrono::system_clock::now();
        preferences.push_back(pref);
    }

    return preferences;
}

std::vector<HabitEntry> ProfileUpdater::detectHabits(
    const std::vector<EventMemoryUnit>& emus) const {

    // Group EMUs by action type and time period
    struct HabitCandidate {
        std::string actionType;
        std::unordered_map<std::string, int32_t> timePeriodCounts;
        int32_t totalOccurrences = 0;
        Timestamp earliestTime;
        Timestamp latestTime;
    };

    std::unordered_map<std::string, HabitCandidate> candidates;

    for (const auto& emu : emus) {
        if (!emu.action.userInitiated) continue;

        std::string actionType = parsedActionToString(emu.eventType);
        auto& candidate = candidates[actionType];
        candidate.actionType = actionType;
        candidate.totalOccurrences++;

        std::string timePeriod = classifyTimePeriod(emu.timestamp);
        candidate.timePeriodCounts[timePeriod]++;

        if (candidate.totalOccurrences == 1 ||
            emu.timestamp < candidate.earliestTime) {
            candidate.earliestTime = emu.timestamp;
        }
        if (emu.timestamp > candidate.latestTime) {
            candidate.latestTime = emu.timestamp;
        }
    }

    // Convert candidates with sufficient occurrences to habits
    std::vector<HabitEntry> habits;
    for (const auto& [actionType, candidate] : candidates) {
        if (candidate.totalOccurrences < 3) continue;

        // Find most common time period
        std::string bestTimePeriod;
        int32_t bestCount = 0;
        for (const auto& [period, count] : candidate.timePeriodCounts) {
            if (count > bestCount) {
                bestCount = count;
                bestTimePeriod = period;
            }
        }

        // Calculate span in days
        auto spanMs = std::chrono::duration_cast<std::chrono::hours>(
            candidate.latestTime - candidate.earliestTime).count();
        int32_t spanDays = static_cast<int32_t>(spanMs / 24);
        if (spanDays < 1) spanDays = 1;

        HabitEntry habit;
        habit.habitName = actionType;
        habit.typicalTime = bestTimePeriod;
        habit.typicalDurationMin = 0;
        habit.frequency = classifyFrequency(candidate.totalOccurrences, spanDays);
        habits.push_back(habit);
    }

    return habits;
}

std::vector<RelationshipEntry> ProfileUpdater::inferRelationships(
    const std::vector<EventMemoryUnit>& emus) const {

    std::vector<RelationshipEntry> relationships;

    for (const auto& emu : emus) {
        // Infer child relationship from child care events
        if (emu.eventType == ParsedAction::CHILD_CARE) {
            RelationshipEntry rel;
            rel.passengerIdHash = "child_inferred";
            rel.role = PassengerRole::CHILD;
            rel.coTripCount = 1;
            rel.firstSeen = emu.timestamp;
            rel.lastSeen = emu.timestamp;
            relationships.push_back(rel);
        }

        // Infer family relationship from family outing context
        if (emu.contextSnapshot.passengerCount >= 3) {
            RelationshipEntry rel;
            rel.passengerIdHash = "family_group_inferred";
            rel.role = PassengerRole::FAMILY;
            rel.coTripCount = 1;
            rel.firstSeen = emu.timestamp;
            rel.lastSeen = emu.timestamp;
            relationships.push_back(rel);
        }
    }

    // Deduplicate by passengerIdHash
    std::unordered_map<std::string, RelationshipEntry> uniqueRels;
    for (auto& rel : relationships) {
        auto it = uniqueRels.find(rel.passengerIdHash);
        if (it == uniqueRels.end()) {
            uniqueRels[rel.passengerIdHash] = std::move(rel);
        } else {
            it->second.coTripCount++;
            it->second.lastSeen = rel.lastSeen;
        }
    }

    std::vector<RelationshipEntry> result;
    result.reserve(uniqueRels.size());
    for (auto& [passengerIdHash, rel] : uniqueRels) {
        result.push_back(std::move(rel));
    }
    return result;
}

void ProfileUpdater::inferClimatePreference(const EventMemoryUnit& emu,
                                              std::vector<PreferenceEntry>& preferences) const {
    if (emu.eventType != ParsedAction::CLIMATE_ADJUST) return;
    if (!emu.action.userInitiated) return;

    PreferenceEntry pref;
    pref.actionType = ParsedAction::CLIMATE_ADJUST;
    pref.preferredValue = emu.action.value;
    pref.observationCount = 1;

    if (std::holds_alternative<float>(emu.action.value) ||
        std::holds_alternative<int32_t>(emu.action.value)) {
        pref.confidence = emu.action.userAccepted ? 0.8f : 0.5f;
    } else if (std::holds_alternative<std::string>(emu.action.value)) {
        pref.confidence = 0.6f;
    } else {
        return;
    }

    pref.lastUpdated = emu.timestamp;
    preferences.push_back(pref);
}

void ProfileUpdater::inferMediaPreference(const EventMemoryUnit& emu,
                                            std::vector<PreferenceEntry>& preferences) const {
    if (emu.eventType != ParsedAction::MEDIA_CONTROL) return;
    if (!emu.action.userInitiated) return;

    if (std::holds_alternative<std::string>(emu.action.value)) {
        PreferenceEntry pref;
        pref.actionType = ParsedAction::MEDIA_CONTROL;
        pref.preferredValue = emu.action.value;
        pref.confidence = emu.action.userAccepted ? 0.7f : 0.4f;
        pref.observationCount = 1;
        pref.lastUpdated = emu.timestamp;
        preferences.push_back(pref);
    }
}

void ProfileUpdater::inferNavigationPreference(const EventMemoryUnit& emu,
                                                 std::vector<PreferenceEntry>& preferences) const {
    if (emu.eventType != ParsedAction::NAVIGATION) return;
    if (!emu.action.userInitiated) return;

    if (std::holds_alternative<std::string>(emu.action.value)) {
        PreferenceEntry pref;
        pref.actionType = ParsedAction::NAVIGATION;
        pref.preferredValue = emu.action.value;
        pref.confidence = 0.6f;
        pref.observationCount = 1;
        pref.lastUpdated = emu.timestamp;
        preferences.push_back(pref);
    }
}

void ProfileUpdater::inferSeatPreference(const EventMemoryUnit& emu,
                                           std::vector<PreferenceEntry>& preferences) const {
    if (emu.eventType != ParsedAction::SEAT_ADJUST) return;
    if (!emu.action.userInitiated) return;

    PreferenceEntry pref;
    pref.actionType = ParsedAction::SEAT_ADJUST;
    pref.preferredValue = emu.action.value;
    pref.confidence = emu.action.userAccepted ? 0.85f : 0.5f;
    pref.observationCount = 1;
    pref.lastUpdated = emu.timestamp;
    preferences.push_back(pref);
}

std::string ProfileUpdater::classifyTimePeriod(const Timestamp& ts) const {
    auto timeT = std::chrono::system_clock::to_time_t(ts);
    std::tm localTime{};
    gmtime_r(&timeT, &localTime);
    int hour = localTime.tm_hour;

    if (hour >= 6 && hour < 10) return "morning";
    if (hour >= 10 && hour < 14) return "midday";
    if (hour >= 14 && hour < 18) return "afternoon";
    if (hour >= 18 && hour < 22) return "evening";
    return "night";
}

std::string ProfileUpdater::classifyFrequency(int32_t occurrences, int32_t totalDays) const {
    if (totalDays <= 0) return "once";

    float rate = static_cast<float>(occurrences) / static_cast<float>(totalDays);

    if (rate >= 0.8f) return "daily";
    if (rate >= 0.4f) return "daily_weekday";
    if (rate >= 0.1f) return "weekly";
    if (rate >= 0.03f) return "monthly";
    return "occasional";
}

float ProfileUpdater::computePreferenceConfidence(int32_t occurrences,
                                                    int32_t totalActions) const {
    if (totalActions <= 0) return 0.0f;

    float consistency = static_cast<float>(occurrences) / static_cast<float>(totalActions);

    // Confidence grows with both consistency and volume
    // Using a sigmoid-like curve: confidence = consistency * (1 - e^(-occurrences/5))
    float volumeFactor = 1.0f - std::exp(-static_cast<float>(occurrences) / 5.0f);
    float confidence = consistency * volumeFactor;

    return std::min(confidence, 0.95f);
}

} // namespace neuromem
