#include "engine/user_profile/user_profile_engine.h"

#include <algorithm>
#include <cmath>

#include "common/logger.h"
#include "introspection/introspection_macros.h"

namespace neuromem {

// ============================================================
// Helper: Parse action type string to enum (used in multiple places)
// ============================================================
namespace {
ParsedAction parseActionType(const std::string& actionTypeStr) {
    static const std::unordered_map<std::string, ParsedAction> actionMap = {
        {"CLIMATE_ADJUST", ParsedAction::CLIMATE_ADJUST},
        {"MEDIA_CONTROL", ParsedAction::MEDIA_CONTROL},
        {"NAVIGATION", ParsedAction::NAVIGATION},
        {"SEAT_ADJUST", ParsedAction::SEAT_ADJUST},
        {"LIGHTING_ADJUST", ParsedAction::LIGHTING_ADJUST},
        {"WINDOW_CONTROL", ParsedAction::WINDOW_CONTROL},
        {"BLUETOOTH_EVENT", ParsedAction::BLUETOOTH_EVENT},
        {"CHILD_CARE", ParsedAction::CHILD_CARE},
        {"VOICE_COMMAND", ParsedAction::VOICE_COMMAND},
        {"SYSTEM_ALERT", ParsedAction::SYSTEM_ALERT},
        {"ITEM_PLACEMENT", ParsedAction::ITEM_PLACEMENT},
        {"TRIP_PLANNING", ParsedAction::TRIP_PLANNING},
        {"set_ac_temp", ParsedAction::CLIMATE_ADJUST},
        {"navigate_to", ParsedAction::NAVIGATION},
        {"play_media", ParsedAction::MEDIA_CONTROL},
    };
    auto it = actionMap.find(actionTypeStr);
    return (it != actionMap.end()) ? it->second : ParsedAction::UNKNOWN;
}
} // anonymous namespace

// ============================================================
// Lifecycle
// ============================================================

UserProfileEngine::UserProfileEngine(const Config& config)
    : config_(config) {}

UserProfileEngine::~UserProfileEngine() {
    shutdown();
}

ErrorCode UserProfileEngine::initialize(std::shared_ptr<UserProfileStore> store) {
    store_ = std::move(store);
    NM_LOG_INFO("UserProfileEngine initialized (cache_size=%d, learn_rate=%.2f)",
                config_.userProfile.profileCacheSize,
                config_.userProfile.preferenceLearnRate);
    return ErrorCode::OK;
}

void UserProfileEngine::shutdown() {
    std::lock_guard<std::mutex> lock(cacheMutex_);
    // Flush all cached profiles to store before shutdown
    for (const auto& [userIdHash, profile] : profileCache_) {
        if (store_) {
            store_->updateProfile(profile);
        }
    }
    profileCache_.clear();
    profileCacheIterMap_.clear();
    cacheAccessOrder_.clear();
    NM_LOG_INFO("UserProfileEngine shut down, all cached profiles flushed");
}

// ============================================================
// Cache management
// ============================================================

UserProfile& UserProfileEngine::ensureCached(const UserIdHash& userIdHash) {
    std::lock_guard<std::mutex> lock(cacheMutex_);

    auto cacheIt = profileCache_.find(userIdHash);
    if (cacheIt != profileCache_.end()) {
        // Move to front of access order (LRU) - O(1) using iterator map
        auto iterIt = profileCacheIterMap_.find(userIdHash);
        if (iterIt != profileCacheIterMap_.end()) {
            cacheAccessOrder_.erase(iterIt->second);
            cacheAccessOrder_.push_front(userIdHash);
            iterIt->second = cacheAccessOrder_.begin();
        }
        return cacheIt->second;
    }

    // Load from store
    UserProfile profile;
    if (store_) {
        auto loaded = store_->findByUser(userIdHash);
        if (loaded.has_value()) {
            profile = std::move(loaded.value());
        }
    }

    // If not found in store, create a new empty profile
    if (profile.profileId.empty()) {
        profile.profileId = "profile_" + userIdHash;
        profile.userIdHash = userIdHash;
        profile.version = 1;
        profile.createdAt = std::chrono::system_clock::now();
        profile.updatedAt = profile.createdAt;
    }

    // Evict LRU if cache is full (O(1) using list back)
    int32_t maxCacheSize = config_.userProfile.profileCacheSize;
    while (static_cast<int32_t>(profileCache_.size()) >= maxCacheSize
           && !cacheAccessOrder_.empty()) {
        const auto& evictKey = cacheAccessOrder_.back();
        auto evictIt = profileCache_.find(evictKey);
        if (evictIt != profileCache_.end()) {
            if (store_) {
                store_->updateProfile(evictIt->second);
            }
            profileCache_.erase(evictIt);
            profileCacheIterMap_.erase(evictKey);
        }
        cacheAccessOrder_.pop_back();
    }

    // Insert into cache (O(1) using list push_front)
    cacheAccessOrder_.push_front(userIdHash);
    auto [insertIt, inserted] = profileCache_.emplace(userIdHash, std::move(profile));
    profileCacheIterMap_[userIdHash] = cacheAccessOrder_.begin();
    return insertIt->second;
}

ErrorCode UserProfileEngine::flushToStore(const UserIdHash& userIdHash) {
    std::lock_guard<std::mutex> lock(cacheMutex_);
    auto cacheIt = profileCache_.find(userIdHash);
    if (cacheIt == profileCache_.end() || !store_) {
        return ErrorCode::OK;
    }
    return store_->updateProfile(cacheIt->second);
}

// ============================================================
// Update from SMK consolidation (design doc §3.2)
// ============================================================

ErrorCode UserProfileEngine::updateFromSmk(const UserIdHash& userIdHash,
                                            const SceneMemory& smk) {
    NM_SPAN(ModuleName::PREFERENCE_MANAGER, LayerName::LTM_PROFILE,
            "updateFromSmk user=" + userIdHash + " smk=" + smk.smkId);

    auto& profile = ensureCached(userIdHash);
    auto now = std::chrono::system_clock::now();
    bool profileChanged = false;

    // Step 1: Extract preferences from SMK action sequence
    for (const auto& seqAction : smk.actionSequence) {
        ParsedAction actionType = parseActionType(seqAction.actionType);
        if (actionType == ParsedAction::UNKNOWN) continue;

        auto prefIt = profile.preferences.find(actionType);
        if (prefIt == profile.preferences.end()) {
            // New preference: create entry
            PreferenceEntry newEntry;
            newEntry.actionType = actionType;
            newEntry.preferredValue = seqAction.value;
            newEntry.confidence = smk.successRate
                                  * config_.userProfile.initialConfidenceScale;
            newEntry.observationCount = smk.triggerCount;
            newEntry.lastUpdated = now;
            profile.preferences[actionType] = std::move(newEntry);
            profileChanged = true;

            recordPreferenceChange(userIdHash, actionType, seqAction.value,
                                    profile.preferences[actionType].confidence,
                                    "smk_consolidation_new");
        } else {
            auto& existing = prefIt->second;
            // Check if value matches existing preference
            bool valuesMatch = false;
            if (existing.preferredValue.index() == seqAction.value.index()) {
                valuesMatch = (existing.preferredValue == seqAction.value);
            }

            if (valuesMatch) {
                // Reinforce: increase confidence via EMA
                float evidenceConfidence = smk.successRate
                    * computeFrequencyWeight(existing.observationCount);
                float alpha = config_.userProfile.preferenceLearnRate;
                existing.confidence = clampStrength(
                    alpha * evidenceConfidence + (1.0f - alpha) * existing.confidence);
                existing.observationCount += smk.triggerCount;
            } else {
                // Preference evolution check
                float evolutionRatio = config_.userProfile.preferenceEvolutionRatio;
                if (smk.triggerCount >
                    static_cast<int32_t>(existing.observationCount * evolutionRatio)) {
                    // Preference has evolved: update to new value
                    recordPreferenceChange(userIdHash, actionType,
                                            existing.preferredValue,
                                            existing.confidence,
                                            "preference_evolved_old");

                    existing.preferredValue = seqAction.value;
                    existing.confidence = smk.successRate
                        * config_.userProfile.evolutionConfidenceScale;

                    recordPreferenceChange(userIdHash, actionType,
                                            seqAction.value,
                                            existing.confidence,
                                            "preference_evolved_new");
                } else {
                    // Not enough evidence to evolve: record as contextual preference
                    ContextualPreference contextPref;
                    contextPref.timeBin = smk.pattern.typicalTimeBin;
                    contextPref.dayType = smk.pattern.typicalDayType;
                    contextPref.sceneType = smk.sceneType;
                    contextPref.preferredValue = seqAction.value;
                    contextPref.observationCount = smk.triggerCount;
                    contextPref.confidence = smk.successRate * 0.5f;

                    // Check if this contextual preference already exists
                    bool contextExists = false;
                    for (auto& existingCtx : existing.contextConditions) {
                        if (existingCtx.timeBin == contextPref.timeBin &&
                            existingCtx.sceneType == contextPref.sceneType) {
                            existingCtx.preferredValue = contextPref.preferredValue;
                            existingCtx.observationCount += contextPref.observationCount;
                            existingCtx.confidence = clampStrength(
                                0.3f * contextPref.confidence
                                + 0.7f * existingCtx.confidence);
                            contextExists = true;
                            break;
                        }
                    }
                    if (!contextExists) {
                        existing.contextConditions.push_back(std::move(contextPref));
                    }
                }
            }
            existing.lastUpdated = now;
            profileChanged = true;
        }
    }

    // Step 2: Extract habit patterns from SMK
    for (const auto& seqAction : smk.actionSequence) {
        ParsedAction actionType = parseActionType(seqAction.actionType);
        if (actionType == ParsedAction::UNKNOWN) continue;

        // Find or create matching habit pattern
        bool habitFound = false;
        for (auto& habit : profile.habits) {
            if (habit.timeBin == smk.pattern.typicalTimeBin &&
                habit.sceneType == smk.sceneType &&
                habit.actionType == actionType) {
                // Update existing habit via EMA
                habit.frequency += smk.triggerCount;
                habit.successRate = 0.3f * smk.successRate
                                   + 0.7f * habit.successRate;
                habit.strength = clampStrength(
                    0.2f * smk.engramStrength + 0.8f * habit.strength);
                // Update preferred value if new success rate is higher
                if (smk.successRate > habit.successRate) {
                    habit.preferredValue = seqAction.value;
                }
                habit.lastTriggered = now;
                habitFound = true;
                break;
            }
        }

        if (!habitFound) {
            int32_t maxHabits = config_.userProfile.maxHabitsPerUser;
            if (static_cast<int32_t>(profile.habits.size()) < maxHabits) {
                HabitPattern newHabit;
                newHabit.timeBin = smk.pattern.typicalTimeBin;
                newHabit.dayType = smk.pattern.typicalDayType;
                newHabit.sceneType = smk.sceneType;
                newHabit.actionType = actionType;
                newHabit.preferredValue = seqAction.value;
                newHabit.frequency = smk.triggerCount;
                newHabit.successRate = smk.successRate;
                newHabit.strength = smk.engramStrength * 0.8f;
                newHabit.lastTriggered = now;
                profile.habits.push_back(std::move(newHabit));
            }
        }
        profileChanged = true;
    }

    if (profileChanged) {
        updateDominantScenes(profile);
        profile.version += 1;
        profile.updatedAt = now;
        flushToStore(userIdHash);
    }

    NM_LOG_INFO("Profile updated from SMK %s: %zu prefs, %zu habits (v%d)",
                smk.smkId.c_str(),
                profile.preferences.size(),
                profile.habits.size(),
                profile.version);

    return ErrorCode::OK;
}

// ============================================================
// Preference conflict handling (design doc §3.1)
// ============================================================

ErrorCode UserProfileEngine::onPreferenceConflict(
    const UserIdHash& userIdHash,
    const PreferenceConflict& conflict) {
    NM_SPAN(ModuleName::PREFERENCE_MANAGER, LayerName::LTM_PROFILE,
            "onPreferenceConflict user=" + userIdHash + " action=" + conflict.actionType);

    if (!conflict.detected) return ErrorCode::OK;

    // Check freeze logic: if too many conflicts on this action, freeze
    std::string conflictKey = userIdHash + "|" + conflict.actionType;
    conflictCounters_[conflictKey] += 1;

    int32_t maxConflicts = config_.userProfile.maxConflictsBeforeFreeze;
    if (conflictCounters_[conflictKey] > maxConflicts) {
        NM_LOG_WARN("Preference %s frozen for user %s: %d conflicts exceeded threshold %d",
                    conflict.actionType.c_str(), userIdHash.c_str(),
                    conflictCounters_[conflictKey], maxConflicts);
        return ErrorCode::OK; // Silently skip update during freeze
    }

    auto& profile = ensureCached(userIdHash);

    // Map action type string to ParsedAction
    ParsedAction actionType = ParsedAction::UNKNOWN;
    for (int i = 0; i <= 12; ++i) {
        auto candidate = static_cast<ParsedAction>(i);
        if (parsedActionToString(candidate) == conflict.actionType) {
            actionType = candidate;
            break;
        }
    }
    if (actionType == ParsedAction::UNKNOWN) return ErrorCode::OK;

    auto prefIt = profile.preferences.find(actionType);
    if (prefIt != profile.preferences.end()) {
        // Record old preference to history
        recordPreferenceChange(userIdHash, actionType,
                                prefIt->second.preferredValue,
                                prefIt->second.confidence,
                                "conflict_old");

        // Lower old preference confidence
        prefIt->second.confidence *= 0.5f;

        // Update to new value with moderate confidence
        prefIt->second.preferredValue = conflict.newValue;
        prefIt->second.lastUpdated = std::chrono::system_clock::now();

        recordPreferenceChange(userIdHash, actionType,
                                conflict.newValue,
                                prefIt->second.confidence,
                                "conflict_resolution");
    } else {
        // Create new preference from conflict
        PreferenceEntry newEntry;
        newEntry.actionType = actionType;
        newEntry.preferredValue = conflict.newValue;
        newEntry.confidence = 0.4f;
        newEntry.observationCount = 1;
        newEntry.lastUpdated = std::chrono::system_clock::now();
        profile.preferences[actionType] = std::move(newEntry);

        recordPreferenceChange(userIdHash, actionType,
                                conflict.newValue, 0.4f,
                                "conflict_new_preference");
    }

    profile.version += 1;
    profile.updatedAt = std::chrono::system_clock::now();
    flushToStore(userIdHash);

    NM_LOG_INFO("Profile updated from conflict: %s action=%s (v%d)",
                userIdHash.c_str(), conflict.actionType.c_str(),
                profile.version);

    return ErrorCode::OK;
}

// ============================================================
// User feedback handling (design doc §3.1)
// ============================================================

ErrorCode UserProfileEngine::onUserFeedback(
    const UserIdHash& userIdHash,
    ParsedAction actionType,
    const ActionValue& feedbackValue,
    FeedbackType feedbackType) {
    NM_SPAN(ModuleName::PREFERENCE_MANAGER, LayerName::LTM_PROFILE,
            "onUserFeedback user=" + userIdHash + " action=" + parsedActionToString(actionType));

    auto& profile = ensureCached(userIdHash);
    auto now = std::chrono::system_clock::now();

    auto prefIt = profile.preferences.find(actionType);

    switch (feedbackType) {
        case FeedbackType::ACCEPTED: {
            if (prefIt != profile.preferences.end()) {
                // Reinforce existing preference
                float alpha = config_.userProfile.preferenceLearnRate;
                float evidenceConf = computeFrequencyWeight(
                    prefIt->second.observationCount);
                prefIt->second.confidence = clampStrength(
                    alpha * evidenceConf + (1.0f - alpha) * prefIt->second.confidence);
                prefIt->second.observationCount += 1;
                prefIt->second.lastUpdated = now;
            } else {
                // Create new preference from accepted feedback
                PreferenceEntry newEntry;
                newEntry.actionType = actionType;
                newEntry.preferredValue = feedbackValue;
                newEntry.confidence = 0.5f;
                newEntry.observationCount = 1;
                newEntry.lastUpdated = now;
                profile.preferences[actionType] = std::move(newEntry);
            }
            break;
        }
        case FeedbackType::REJECTED: {
            if (prefIt != profile.preferences.end()) {
                // Penalize: lower confidence
                prefIt->second.confidence *= 0.8f;
                prefIt->second.lastUpdated = now;
            }
            break;
        }
        case FeedbackType::MODIFIED: {
            if (prefIt != profile.preferences.end()) {
                recordPreferenceChange(userIdHash, actionType,
                                        prefIt->second.preferredValue,
                                        prefIt->second.confidence,
                                        "user_modified_old");

                prefIt->second.preferredValue = feedbackValue;
                prefIt->second.confidence = 0.6f; // Moderate confidence for user-modified
                prefIt->second.observationCount += 1;
                prefIt->second.lastUpdated = now;

                recordPreferenceChange(userIdHash, actionType,
                                        feedbackValue, 0.6f,
                                        "user_modified_new");
            } else {
                PreferenceEntry newEntry;
                newEntry.actionType = actionType;
                newEntry.preferredValue = feedbackValue;
                newEntry.confidence = 0.6f;
                newEntry.observationCount = 1;
                newEntry.lastUpdated = now;
                profile.preferences[actionType] = std::move(newEntry);
            }
            break;
        }
        case FeedbackType::IGNORED: {
            // No profile update for ignored feedback
            return ErrorCode::OK;
        }
    }

    profile.version += 1;
    profile.updatedAt = now;
    flushToStore(userIdHash);

    return ErrorCode::OK;
}

// ============================================================
// Trip end: update relationship graph (design doc §3.2 step 3)
// ============================================================

ErrorCode UserProfileEngine::onTripEnd(
    const UserIdHash& userIdHash,
    const TripChainId& tripId,
    const std::vector<std::string>& passengerIds) {
    NM_SPAN(ModuleName::RELATIONSHIP_GRAPH, LayerName::LTM_PROFILE,
            "onTripEnd user=" + userIdHash + " trip=" + tripId
            + " passengers=" + std::to_string(passengerIds.size()));

    if (passengerIds.empty()) return ErrorCode::OK;

    auto& profile = ensureCached(userIdHash);
    auto now = std::chrono::system_clock::now();
    bool changed = false;

    for (const auto& passengerId : passengerIds) {
        // Skip the driver themselves
        if (passengerId == userIdHash) continue;

        // Hash the passenger ID for privacy
        std::string passengerHash = passengerId; // In production: SHA-256 hash

        // Find existing relationship
        bool found = false;
        for (auto& rel : profile.relationships) {
            if (rel.passengerIdHash == passengerHash) {
                rel.coTripCount += 1;
                rel.lastSeen = now;
                // Refine role based on accumulated evidence
                if (rel.coTripCount >= 10 && rel.role == PassengerRole::UNKNOWN) {
                    rel.role = inferPassengerRole(passengerId,
                                                   SceneType::UNKNOWN,
                                                   DayType::WEEKDAY);
                }
                found = true;
                break;
            }
        }

        if (!found) {
            int32_t maxRels = config_.userProfile.maxRelationships;
            if (static_cast<int32_t>(profile.relationships.size()) >= maxRels) {
                // Evict the relationship with lowest co_trip_count
                auto minIt = std::min_element(
                    profile.relationships.begin(), profile.relationships.end(),
                    [](const RelationshipEntry& lhs, const RelationshipEntry& rhs) {
                        return lhs.coTripCount < rhs.coTripCount;
                    });
                if (minIt != profile.relationships.end()) {
                    profile.relationships.erase(minIt);
                }
            }

            RelationshipEntry newRel;
            newRel.passengerIdHash = passengerHash;
            newRel.role = inferPassengerRole(passengerId,
                                              SceneType::UNKNOWN,
                                              DayType::WEEKDAY);
            newRel.coTripCount = 1;
            newRel.firstSeen = now;
            newRel.lastSeen = now;
            profile.relationships.push_back(std::move(newRel));
        }
        changed = true;
    }

    // Determine primary driver pattern
    if (profile.relationships.empty()) {
        profile.primaryDriverPattern = "solo";
    } else {
        bool hasChild = false;
        bool hasSpouse = false;
        for (const auto& rel : profile.relationships) {
            if (rel.role == PassengerRole::CHILD) hasChild = true;
            if (rel.role == PassengerRole::SPOUSE) hasSpouse = true;
        }
        if (hasChild || hasSpouse) {
            profile.primaryDriverPattern = "family";
        } else {
            profile.primaryDriverPattern = "commute";
        }
    }

    if (changed) {
        profile.version += 1;
        profile.updatedAt = now;
        flushToStore(userIdHash);
    }

    NM_LOG_INFO("Profile relationships updated for trip %s: %zu relationships",
                tripId.c_str(), profile.relationships.size());

    return ErrorCode::OK;
}

// ============================================================
// Query: preference context for CAR engine (design doc §4.1)
// ============================================================

UserPreferenceContext UserProfileEngine::getPreferenceContext(
    const UserIdHash& userIdHash,
    const ContextSnapshot& currentContext) {
    NM_SPAN(ModuleName::PREFERENCE_INJECTOR, LayerName::LTM_PROFILE,
            "getPreferenceContext user=" + userIdHash);

    UserPreferenceContext result;

    auto profileOpt = getProfile(userIdHash);
    if (!profileOpt.has_value()) return result;

    const auto& profile = profileOpt.value();

    // For each preference, check if there's a contextual match first
    for (const auto& [actionType, entry] : profile.preferences) {
        ActionValue bestValue = entry.preferredValue;
        float bestConfidence = entry.confidence;

        // Check contextual preferences for a better match
        for (const auto& ctx : entry.contextConditions) {
            if (ctx.timeBin == currentContext.timeBin &&
                ctx.confidence > bestConfidence) {
                bestValue = ctx.preferredValue;
                bestConfidence = ctx.confidence;
            }
        }

        result.preferredActions[actionType] = bestValue;
        result.preferenceConfidence[actionType] = bestConfidence;
    }

    // Determine dominant scene from habits matching current context
    float bestHabitScore = 0.0f;
    for (const auto& habit : profile.habits) {
        if (habit.timeBin == currentContext.timeBin) {
            float score = habit.strength * habit.successRate;
            if (score > bestHabitScore) {
                bestHabitScore = score;
                result.dominantScene = habit.sceneType;
            }
        }
    }
    result.habitMatchScore = bestHabitScore;

    // Determine passenger context
    result.passengerContext = determinePassengerContext(
        profile, currentContext.passengerCount);

    return result;
}

// ============================================================
// Query: profile summary for gRPC (design doc §4.2)
// ============================================================

ProfileSummary UserProfileEngine::getProfileSummary(const UserIdHash& userIdHash) {
    ProfileSummary summary;

    auto profileOpt = getProfile(userIdHash);
    if (!profileOpt.has_value()) return summary;

    const auto& profile = profileOpt.value();
    summary.preferenceCount = static_cast<int32_t>(profile.preferences.size());
    summary.relationshipCount = static_cast<int32_t>(profile.relationships.size());
    summary.habitCount = static_cast<int32_t>(profile.habits.size());
    summary.primaryDriverPattern = profile.primaryDriverPattern;

    // Generate human-readable top preference summaries
    for (const auto& [actionType, entry] : profile.preferences) {
        if (entry.confidence >= 0.5f) {
            std::string valueStr;
            if (std::holds_alternative<int32_t>(entry.preferredValue)) {
                valueStr = std::to_string(std::get<int32_t>(entry.preferredValue));
            } else if (std::holds_alternative<float>(entry.preferredValue)) {
                valueStr = std::to_string(
                    static_cast<int>(std::get<float>(entry.preferredValue)));
            } else if (std::holds_alternative<std::string>(entry.preferredValue)) {
                valueStr = std::get<std::string>(entry.preferredValue);
            } else if (std::holds_alternative<bool>(entry.preferredValue)) {
                valueStr = std::get<bool>(entry.preferredValue) ? "on" : "off";
            }

            summary.topPreferences.push_back(
                parsedActionToString(actionType) + "=" + valueStr
                + " (conf=" + std::to_string(static_cast<int>(entry.confidence * 100))
                + "%)");
        }
    }

    return summary;
}

// ============================================================
// Query: preference history (design doc §4.3)
// ============================================================

std::vector<PreferenceSnapshot> UserProfileEngine::getPreferenceHistory(
    const UserIdHash& userIdHash,
    ParsedAction actionType,
    int32_t maxEntries) {

    std::string historyKey = userIdHash + "|" + parsedActionToString(actionType);
    auto it = preferenceHistory_.find(historyKey);
    if (it == preferenceHistory_.end()) return {};

    const auto& history = it->second;
    int32_t count = std::min(maxEntries, static_cast<int32_t>(history.size()));
    return std::vector<PreferenceSnapshot>(
        history.end() - count, history.end());
}

std::optional<UserProfile> UserProfileEngine::getProfile(
    const UserIdHash& userIdHash) {
    auto& profile = ensureCached(userIdHash);
    if (profile.profileId.empty()) return std::nullopt;
    return profile;
}

// ============================================================
// Maintenance (design doc §3.4)
// ============================================================

ErrorCode UserProfileEngine::runDailyMaintenance(const UserIdHash& userIdHash) {
    NM_SPAN(ModuleName::HABIT_PROFILER, LayerName::LTM_PROFILE,
            "runDailyMaintenance user=" + userIdHash);

    auto& profile = ensureCached(userIdHash);
    auto now = std::chrono::system_clock::now();
    bool changed = false;

    // 1. Decay habit strengths
    float decayDelta = config_.userProfile.habitDecayDaily;
    for (auto& habit : profile.habits) {
        auto daysSinceTriggered = std::chrono::duration_cast<std::chrono::hours>(
            now - habit.lastTriggered).count() / 24.0f;
        if (daysSinceTriggered > 1.0f) {
            habit.strength = std::max(0.0f,
                habit.strength - decayDelta * daysSinceTriggered);
            changed = true;
        }
    }

    // 2. Remove weak habits (strength < threshold)
    float removeThreshold = config_.userProfile.habitRemoveThreshold;
    auto habitEnd = std::remove_if(profile.habits.begin(), profile.habits.end(),
        [removeThreshold](const HabitPattern& habit) {
            return habit.strength < removeThreshold;
        });
    if (habitEnd != profile.habits.end()) {
        int32_t removedCount = static_cast<int32_t>(
            std::distance(habitEnd, profile.habits.end()));
        profile.habits.erase(habitEnd, profile.habits.end());
        NM_LOG_INFO("Removed %d weak habits for user %s",
                    removedCount, userIdHash.c_str());
        changed = true;
    }

    // 3. Remove expired relationships
    int32_t expiryDays = config_.userProfile.relationshipExpiryDays;
    auto relEnd = std::remove_if(
        profile.relationships.begin(), profile.relationships.end(),
        [now, expiryDays](const RelationshipEntry& rel) {
            auto daysSinceSeen = std::chrono::duration_cast<std::chrono::hours>(
                now - rel.lastSeen).count() / 24.0f;
            return daysSinceSeen > static_cast<float>(expiryDays);
        });
    if (relEnd != profile.relationships.end()) {
        int32_t removedCount = static_cast<int32_t>(
            std::distance(relEnd, profile.relationships.end()));
        profile.relationships.erase(relEnd, profile.relationships.end());
        NM_LOG_INFO("Removed %d expired relationships for user %s",
                    removedCount, userIdHash.c_str());
        changed = true;
    }

    // 4. Reset conflict counters daily
    for (auto it = conflictCounters_.begin(); it != conflictCounters_.end();) {
        if (it->first.find(userIdHash) == 0) {
            it = conflictCounters_.erase(it);
        } else {
            ++it;
        }
    }

    if (changed) {
        updateDominantScenes(profile);
        profile.version += 1;
        profile.updatedAt = now;
        flushToStore(userIdHash);
    }

    // Also run store-level maintenance
    if (store_) {
        store_->decayHabitStrengths(userIdHash, decayDelta);
        store_->removeWeakHabits(userIdHash, removeThreshold);
        store_->removeExpiredRelationships(userIdHash, expiryDays);
    }

    return ErrorCode::OK;
}

// ============================================================
// GDPR compliance
// ============================================================

ErrorCode UserProfileEngine::clearProfile(const UserIdHash& userIdHash) {
    NM_SPAN(ModuleName::PREFERENCE_MANAGER, LayerName::LTM_PROFILE,
            "clearProfile (GDPR) user=" + userIdHash);

    NM_LOG_INFO("GDPR clear: removing all profile data for user %s",
                userIdHash.c_str());

    // Remove from cache (O(1) using iterator map)
    {
        std::lock_guard<std::mutex> lock(cacheMutex_);
        profileCache_.erase(userIdHash);
        auto iterIt = profileCacheIterMap_.find(userIdHash);
        if (iterIt != profileCacheIterMap_.end()) {
            cacheAccessOrder_.erase(iterIt->second);
            profileCacheIterMap_.erase(iterIt);
        }
    }

    // Remove preference history
    for (auto it = preferenceHistory_.begin(); it != preferenceHistory_.end();) {
        if (it->first.find(userIdHash) == 0) {
            it = preferenceHistory_.erase(it);
        } else {
            ++it;
        }
    }

    // Remove conflict counters
    for (auto it = conflictCounters_.begin(); it != conflictCounters_.end();) {
        if (it->first.find(userIdHash) == 0) {
            it = conflictCounters_.erase(it);
        } else {
            ++it;
        }
    }

    // Remove from store
    if (store_) {
        return store_->removeByUser(userIdHash);
    }

    return ErrorCode::OK;
}

std::string UserProfileEngine::exportAnonymized(const UserIdHash& userIdHash) {
    if (store_) {
        return store_->exportAnonymized(userIdHash);
    }
    return "{}";
}

// ============================================================
// Private helpers
// ============================================================

PassengerRole UserProfileEngine::inferPassengerRole(
    const std::string& passengerId,
    SceneType sceneType,
    DayType dayType) const {

    // Rule-based inference from passenger ID patterns
    if (passengerId.find("child") != std::string::npos ||
        passengerId.find("kid") != std::string::npos) {
        return PassengerRole::CHILD;
    }
    if (passengerId.find("spouse") != std::string::npos ||
        passengerId.find("wife") != std::string::npos ||
        passengerId.find("husband") != std::string::npos) {
        return PassengerRole::SPOUSE;
    }
    if (passengerId.find("parent") != std::string::npos ||
        passengerId.find("mom") != std::string::npos ||
        passengerId.find("dad") != std::string::npos) {
        return PassengerRole::PARENT;
    }

    // Scene-based inference
    if (sceneType == SceneType::CHILD_PICKUP) {
        return PassengerRole::CHILD;
    }
    if (sceneType == SceneType::FAMILY_OUTING) {
        return PassengerRole::FAMILY;
    }
    if (dayType == DayType::WEEKDAY &&
        (sceneType == SceneType::COMMUTE || sceneType == SceneType::UNKNOWN)) {
        return PassengerRole::COLLEAGUE;
    }

    return PassengerRole::UNKNOWN;
}

std::string UserProfileEngine::determinePassengerContext(
    const UserProfile& profile,
    int32_t passengerCount) const {

    if (passengerCount <= 1) return "solo";

    // Check if any known child relationships exist
    for (const auto& rel : profile.relationships) {
        if (rel.role == PassengerRole::CHILD) {
            return "with_child";
        }
    }

    // Check for family pattern
    if (profile.primaryDriverPattern == "family") {
        return "family";
    }

    return "with_others";
}

std::optional<HabitPattern> UserProfileEngine::findMatchingHabit(
    const UserProfile& profile,
    TimeBin timeBin,
    SceneType sceneType,
    ParsedAction actionType) const {

    for (const auto& habit : profile.habits) {
        if (habit.timeBin == timeBin &&
            habit.sceneType == sceneType &&
            habit.actionType == actionType) {
            return habit;
        }
    }
    return std::nullopt;
}

float UserProfileEngine::computeFrequencyWeight(int32_t observationCount) const {
    if (observationCount < 5) return 0.5f;
    if (observationCount < 20) return 0.8f;
    return 1.0f;
}

void UserProfileEngine::updateDominantScenes(UserProfile& profile) {
    std::unordered_map<SceneType, int32_t> sceneFrequency;
    for (const auto& habit : profile.habits) {
        sceneFrequency[habit.sceneType] += habit.frequency;
    }

    std::vector<std::pair<SceneType, int32_t>> sortedScenes(
        sceneFrequency.begin(), sceneFrequency.end());
    std::sort(sortedScenes.begin(), sortedScenes.end(),
              [](const auto& lhs, const auto& rhs) {
                  return lhs.second > rhs.second;
              });

    profile.dominantScenes.clear();
    for (size_t i = 0; i < std::min<size_t>(3, sortedScenes.size()); ++i) {
        profile.dominantScenes.push_back(sortedScenes[i].first);
    }
}

namespace {

bool preferenceValuesEqual(const ActionValue& a, const ActionValue& b) {
    if (a.index() != b.index()) {
        return false;
    }
    return a == b;
}

} // namespace

std::vector<EmuId> UserProfileEngine::onEmuPreferenceRecorded(
    const UserIdHash& userIdHash,
    ParsedAction actionType,
    const ActionValue& value,
    const EmuId& sourceEmuId) {

    std::vector<EmuId> supersededEmuIds;
    if (actionType == ParsedAction::UNKNOWN || sourceEmuId.empty()) {
        return supersededEmuIds;
    }

    auto& profile = ensureCached(userIdHash);
    const auto now = std::chrono::system_clock::now();

    auto prefIt = profile.preferences.find(actionType);
    if (prefIt == profile.preferences.end()) {
        PreferenceEntry entry;
        entry.actionType = actionType;
        entry.preferredValue = value;
        entry.confidence = 0.6f;
        entry.observationCount = 1;
        entry.lastUpdated = now;
        entry.validSince = now;
        entry.validUntil.reset();
        entry.sourceEmuIds.push_back(sourceEmuId);
        profile.preferences[actionType] = std::move(entry);
        profile.version += 1;
        profile.updatedAt = now;
        flushToStore(userIdHash);
        return supersededEmuIds;
    }

    auto& entry = prefIt->second;
    if (preferenceValuesEqual(entry.preferredValue, value)) {
        if (std::find(entry.sourceEmuIds.begin(), entry.sourceEmuIds.end(), sourceEmuId) ==
            entry.sourceEmuIds.end()) {
            entry.sourceEmuIds.push_back(sourceEmuId);
        }
        entry.observationCount += 1;
        entry.lastUpdated = now;
        return supersededEmuIds;
    }

    PreferenceSnapshot archived;
    archived.actionType = actionType;
    archived.value = entry.preferredValue;
    archived.confidence = entry.confidence;
    archived.timestamp = entry.lastUpdated;
    archived.reason = "superseded";
    entry.versionHistory.push_back(archived);

    supersededEmuIds = entry.sourceEmuIds;
    entry.validUntil = now;
    entry.preferredValue = value;
    entry.validSince = now;
    entry.validUntil.reset();
    entry.sourceEmuIds = {sourceEmuId};
    entry.lastUpdated = now;
    entry.observationCount += 1;
    entry.confidence = clampStrength(entry.confidence + 0.05f);

    recordPreferenceChange(userIdHash, actionType, value, entry.confidence, "timeline_supersede");

    profile.version += 1;
    profile.updatedAt = now;
    flushToStore(userIdHash);
    return supersededEmuIds;
}

void UserProfileEngine::recordPreferenceChange(
    const UserIdHash& userIdHash,
    ParsedAction actionType,
    const ActionValue& value,
    Confidence confidence,
    const std::string& reason) {

    std::string historyKey = userIdHash + "|" + parsedActionToString(actionType);

    PreferenceSnapshot snapshot;
    snapshot.actionType = actionType;
    snapshot.value = value;
    snapshot.confidence = confidence;
    snapshot.timestamp = std::chrono::system_clock::now();
    snapshot.reason = reason;

    preferenceHistory_[historyKey].push_back(std::move(snapshot));

    // Keep at most 50 entries per action type
    auto& history = preferenceHistory_[historyKey];
    if (history.size() > 50) {
        history.erase(history.begin(),
                      history.begin() + static_cast<int64_t>(history.size() - 50));
    }
}

// ============================================================
// v3.1: Personal Info & FaceID binding
// ============================================================

ErrorCode UserProfileEngine::updatePersonalInfo(
    const UserIdHash& userIdHash,
    const PersonalInfo& info) {
    NM_SPAN(ModuleName::PREFERENCE_MANAGER, LayerName::LTM_PROFILE,
            "updatePersonalInfo user=" + userIdHash);

    auto& profile = ensureCached(userIdHash);
    auto now = std::chrono::system_clock::now();

    if (profile.personalInfo.has_value()) {
        auto& existing = profile.personalInfo.value();

        // Merge: only overwrite non-empty fields with higher confidence
        if (!info.displayName.empty() && info.confidence >= existing.confidence) {
            existing.displayName = info.displayName;
        }
        if (!info.ageRange.empty() && info.confidence >= existing.confidence) {
            existing.ageRange = info.ageRange;
        }
        if (!info.occupation.empty() && info.confidence >= existing.confidence) {
            existing.occupation = info.occupation;
        }
        // Merge hobbies: add new ones without duplicating
        for (const auto& hobby : info.hobbies) {
            bool alreadyExists = false;
            for (const auto& existingHobby : existing.hobbies) {
                if (existingHobby == hobby) {
                    alreadyExists = true;
                    break;
                }
            }
            if (!alreadyExists) {
                existing.hobbies.push_back(hobby);
            }
        }
        if (info.confidence > existing.confidence) {
            existing.confidence = info.confidence;
        }
        if (!info.extractionSource.empty()) {
            existing.extractionSource = info.extractionSource;
        }
        existing.lastUpdated = now;
    } else {
        PersonalInfo newInfo = info;
        newInfo.lastUpdated = now;
        profile.personalInfo = std::move(newInfo);
    }

    profile.version += 1;
    profile.updatedAt = now;
    flushToStore(userIdHash);

    NM_LOG_INFO("Personal info updated for user %s (name=%s, conf=%.2f)",
                userIdHash.c_str(),
                profile.personalInfo.value().displayName.c_str(),
                profile.personalInfo.value().confidence);

    return ErrorCode::OK;
}

ErrorCode UserProfileEngine::bindFaceIdToRelationship(
    const UserIdHash& userIdHash,
    const std::string& passengerIdHash,
    const std::string& faceId) {
    NM_SPAN(ModuleName::RELATIONSHIP_GRAPH, LayerName::LTM_PROFILE,
            "bindFaceId user=" + userIdHash + " passenger=" + passengerIdHash);

    if (faceId.empty()) return ErrorCode::OK;

    auto& profile = ensureCached(userIdHash);
    auto now = std::chrono::system_clock::now();

    // Find existing relationship by passenger ID hash
    for (auto& rel : profile.relationships) {
        if (rel.passengerIdHash == passengerIdHash) {
            rel.faceId = faceId;
            rel.lastSeen = now;
            profile.version += 1;
            profile.updatedAt = now;
            flushToStore(userIdHash);

            NM_LOG_INFO("FaceID %s bound to passenger %s for user %s",
                        faceId.c_str(), passengerIdHash.c_str(),
                        userIdHash.c_str());
            return ErrorCode::OK;
        }
    }

    // If no existing relationship found, check if FaceID already exists
    for (auto& rel : profile.relationships) {
        if (rel.faceId == faceId) {
            // FaceID already bound to a different passenger — update passenger hash
            rel.passengerIdHash = passengerIdHash;
            rel.lastSeen = now;
            profile.version += 1;
            profile.updatedAt = now;
            flushToStore(userIdHash);
            return ErrorCode::OK;
        }
    }

    // Create new relationship entry with FaceID
    int32_t maxRels = config_.userProfile.maxRelationships;
    if (static_cast<int32_t>(profile.relationships.size()) >= maxRels) {
        auto minIt = std::min_element(
            profile.relationships.begin(), profile.relationships.end(),
            [](const RelationshipEntry& lhs, const RelationshipEntry& rhs) {
                return lhs.coTripCount < rhs.coTripCount;
            });
        if (minIt != profile.relationships.end()) {
            profile.relationships.erase(minIt);
        }
    }

    RelationshipEntry newRel;
    newRel.passengerIdHash = passengerIdHash;
    newRel.faceId = faceId;
    newRel.role = PassengerRole::UNKNOWN;
    newRel.roleSource = "rule_inferred";
    newRel.coTripCount = 1;
    newRel.firstSeen = now;
    newRel.lastSeen = now;
    profile.relationships.push_back(std::move(newRel));

    profile.version += 1;
    profile.updatedAt = now;
    flushToStore(userIdHash);

    return ErrorCode::OK;
}

ErrorCode UserProfileEngine::updateRelationshipFromDialog(
    const UserIdHash& userIdHash,
    const std::string& faceId,
    const std::string& displayName,
    PassengerRole role,
    Confidence roleConfidence) {
    NM_SPAN(ModuleName::RELATIONSHIP_GRAPH, LayerName::LTM_PROFILE,
            "updateRelationshipFromDialog user=" + userIdHash + " faceId=" + faceId);

    auto& profile = ensureCached(userIdHash);
    auto now = std::chrono::system_clock::now();

    // Find relationship by FaceID
    for (auto& rel : profile.relationships) {
        if (rel.faceId == faceId) {
            if (!displayName.empty()) {
                rel.displayName = displayName;
            }
            // Only update role if new confidence is higher
            if (roleConfidence > rel.roleConfidence) {
                rel.role = role;
                rel.roleConfidence = roleConfidence;
                rel.roleSource = "dialog_extracted";
            }
            rel.lastSeen = now;

            profile.version += 1;
            profile.updatedAt = now;
            flushToStore(userIdHash);

            NM_LOG_INFO("Relationship updated from dialog: faceId=%s name=%s role=%s",
                        faceId.c_str(), displayName.c_str(),
                        passengerRoleToString(role).c_str());
            return ErrorCode::OK;
        }
    }

    // FaceID not found — create new relationship from dialog info
    int32_t maxRels = config_.userProfile.maxRelationships;
    if (static_cast<int32_t>(profile.relationships.size()) >= maxRels) {
        auto minIt = std::min_element(
            profile.relationships.begin(), profile.relationships.end(),
            [](const RelationshipEntry& lhs, const RelationshipEntry& rhs) {
                return lhs.coTripCount < rhs.coTripCount;
            });
        if (minIt != profile.relationships.end()) {
            profile.relationships.erase(minIt);
        }
    }

    RelationshipEntry newRel;
    newRel.faceId = faceId;
    newRel.displayName = displayName;
    newRel.role = role;
    newRel.roleConfidence = roleConfidence;
    newRel.roleSource = "dialog_extracted";
    newRel.coTripCount = 1;
    newRel.firstSeen = now;
    newRel.lastSeen = now;
    profile.relationships.push_back(std::move(newRel));

    profile.version += 1;
    profile.updatedAt = now;
    flushToStore(userIdHash);

    return ErrorCode::OK;
}

std::string UserProfileEngine::resolveFaceIdToName(
    const UserIdHash& userIdHash,
    const std::string& faceId) {

    if (faceId.empty()) return "";

    auto profileOpt = getProfile(userIdHash);
    if (!profileOpt.has_value()) return "";

    for (const auto& rel : profileOpt.value().relationships) {
        if (rel.faceId == faceId && !rel.displayName.empty()) {
            return rel.displayName;
        }
    }
    return "";
}

std::string UserProfileEngine::resolveNameToFaceId(
    const UserIdHash& userIdHash,
    const std::string& displayName) {

    if (displayName.empty()) return "";

    auto profileOpt = getProfile(userIdHash);
    if (!profileOpt.has_value()) return "";

    for (const auto& rel : profileOpt.value().relationships) {
        if (rel.displayName == displayName && !rel.faceId.empty()) {
            return rel.faceId;
        }
    }
    return "";
}

std::optional<PersonalInfo> UserProfileEngine::getPersonalInfo(
    const UserIdHash& userIdHash) {

    auto profileOpt = getProfile(userIdHash);
    if (!profileOpt.has_value()) return std::nullopt;
    return profileOpt.value().personalInfo;
}

} // namespace neuromem
