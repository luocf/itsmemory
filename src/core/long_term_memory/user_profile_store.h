#pragma once

#include <memory>
#include <optional>
#include <string>
#include <vector>

#include "common/config.h"
#include "common/error_codes.h"
#include "common/types.h"

namespace neuromem {

// User Profile Store — SQLite-backed persistence for user profiles.
// Manages four tables: user_profiles, user_preferences,
// user_relationships, user_habits.
//
// Design doc reference: docs/06-User-Profile-Engine-Detail-Design.md §5
class UserProfileStore {
public:
    explicit UserProfileStore(const Config& config);
    ~UserProfileStore();

    ErrorCode initialize();
    void shutdown();

    // ── Profile CRUD ──────────────────────────────────────────────

    ErrorCode saveProfile(const UserProfile& profile);
    std::optional<UserProfile> findByUser(const UserIdHash& userIdHash);
    ErrorCode updateProfile(const UserProfile& profile);
    ErrorCode removeByUser(const UserIdHash& userIdHash);
    int64_t totalProfileCount();

    // ── Preference CRUD ───────────────────────────────────────────

    ErrorCode savePreference(const UserIdHash& userIdHash,
                              const PreferenceEntry& entry);
    std::vector<PreferenceEntry> findPreferences(const UserIdHash& userIdHash);
    std::optional<PreferenceEntry> findPreference(const UserIdHash& userIdHash,
                                                    ParsedAction actionType);
    ErrorCode updatePreference(const UserIdHash& userIdHash,
                                const PreferenceEntry& entry);
    ErrorCode removePreferences(const UserIdHash& userIdHash);

    // ── Relationship CRUD ─────────────────────────────────────────

    ErrorCode saveRelationship(const UserIdHash& userIdHash,
                                const RelationshipEntry& entry);
    std::vector<RelationshipEntry> findRelationships(const UserIdHash& userIdHash);
    ErrorCode updateRelationship(const UserIdHash& userIdHash,
                                  const RelationshipEntry& entry);
    ErrorCode removeRelationships(const UserIdHash& userIdHash);
    ErrorCode removeExpiredRelationships(const UserIdHash& userIdHash,
                                          int32_t expiryDays);

    // ── Habit CRUD ────────────────────────────────────────────────

    ErrorCode saveHabit(const UserIdHash& userIdHash,
                         const HabitPattern& habit);
    std::vector<HabitPattern> findHabits(const UserIdHash& userIdHash);
    std::vector<HabitPattern> findHabitsByContext(const UserIdHash& userIdHash,
                                                   TimeBin timeBin,
                                                   SceneType sceneType);
    ErrorCode updateHabit(const UserIdHash& userIdHash,
                           const HabitPattern& habit);
    ErrorCode removeHabits(const UserIdHash& userIdHash);
    ErrorCode removeWeakHabits(const UserIdHash& userIdHash,
                                float strengthThreshold);

    // ── Personal Info CRUD (v3.1) ─────────────────────────────────

    ErrorCode savePersonalInfo(const UserIdHash& userIdHash,
                                const PersonalInfo& info);
    std::optional<PersonalInfo> findPersonalInfo(const UserIdHash& userIdHash);
    ErrorCode updatePersonalInfo(const UserIdHash& userIdHash,
                                  const PersonalInfo& info);
    ErrorCode removePersonalInfo(const UserIdHash& userIdHash);

    // ── Relationship FaceID queries (v3.1) ────────────────────────

    // Find a relationship entry by FaceID
    std::optional<RelationshipEntry> findRelationshipByFaceId(
        const UserIdHash& userIdHash, const std::string& faceId);

    // Find a relationship entry by display name
    std::optional<RelationshipEntry> findRelationshipByName(
        const UserIdHash& userIdHash, const std::string& displayName);

    // ── Bulk operations ───────────────────────────────────────────

    // Decay all habit strengths for a user by a daily delta
    ErrorCode decayHabitStrengths(const UserIdHash& userIdHash,
                                   float decayDelta);

    // Export anonymized profile as JSON string
    std::string exportAnonymized(const UserIdHash& userIdHash);

private:
    ErrorCode createTables();

    // Serialization helpers for ActionValue ↔ TEXT
    static std::string serializeActionValue(const ActionValue& value);
    static ActionValue deserializeActionValue(const std::string& text);

    // Serialization helpers for ContextualPreference vector ↔ JSON TEXT
    static std::string serializeContextConditions(
        const std::vector<ContextualPreference>& conditions);
    static std::vector<ContextualPreference> deserializeContextConditions(
        const std::string& json);

    const Config& config_;
    struct Impl;
    std::unique_ptr<Impl> impl_;
};

} // namespace neuromem
