#pragma once

#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include "common/config.h"
#include "common/error_codes.h"
#include "common/types.h"

namespace neuromem {

// Note: PreferenceEntry, RelationshipEntry, HabitPattern, and UserProfile
// are defined in common/types.h as the canonical data model (doc 06).

// HabitEntry is a lightweight legacy alias used by ProfileStore/ProfileUpdater
// for simple habit tracking (name + time + frequency).
struct HabitEntry {
    std::string habitName;       // e.g., "commute_home"
    std::string typicalTime;     // e.g., "17:30-19:00"
    int32_t typicalDurationMin = 0;
    std::string frequency;       // "daily_weekday", "weekly", etc.
};

// Profile Store - manages user profile persistence
class ProfileStore {
public:
    explicit ProfileStore(const Config& config);
    ~ProfileStore();

    ErrorCode initialize();
    void shutdown();

    // CRUD
    ErrorCode save(const UserProfile& profile);
    std::optional<UserProfile> findByUser(const UserIdHash& userIdHash);
    ErrorCode remove(const UserIdHash& userIdHash);

    // Preference operations
    ErrorCode updatePreference(const UserIdHash& userIdHash, const PreferenceEntry& pref);
    std::optional<PreferenceEntry> getPreference(const UserIdHash& userIdHash,
                                                  ParsedAction actionType);
    std::vector<PreferenceEntry> getPreferences(const UserIdHash& userIdHash);

    // Relationship operations
    ErrorCode addRelationship(const UserIdHash& userIdHash, const RelationshipEntry& rel);
    std::vector<RelationshipEntry> getRelationships(const UserIdHash& userIdHash);

    // Habit operations
    ErrorCode updateHabit(const UserIdHash& userIdHash, const HabitEntry& habit);
    std::vector<HabitEntry> getHabits(const UserIdHash& userIdHash);

    // Export (GDPR data portability)
    std::string exportAsJson(const UserIdHash& userIdHash);

private:
    ErrorCode createTables();
    std::string serializeProfile(const UserProfile& profile);
    UserProfile deserializeProfile(const std::string& json, const UserIdHash& userIdHash);

    [[maybe_unused]] const Config& config_;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace neuromem
