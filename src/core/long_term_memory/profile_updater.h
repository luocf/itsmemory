#pragma once

#include <string>
#include <vector>

#include "common/config.h"
#include "common/error_codes.h"
#include "common/types.h"
#include "core/long_term_memory/profile_store.h"
#include "engine/engram_lifecycle/emu_generator.h"

namespace neuromem {

// Result of a profile update operation
struct ProfileUpdateResult {
    int32_t preferencesUpdated = 0;
    int32_t relationshipsUpdated = 0;
    int32_t habitsUpdated = 0;
    bool profileChanged = false;
};

// ProfileUpdater - incrementally updates user profile from EMU data
// Architecture requirement: user preferences, relationships, and habits
// are automatically inferred from accumulated episodic memories
class ProfileUpdater {
public:
    explicit ProfileUpdater(const Config& config);

    // Incrementally update profile from a single new EMU
    ProfileUpdateResult updateFromEmu(ProfileStore& store,
                                       const UserIdHash& userIdHash,
                                       const EventMemoryUnit& emu);

    // Batch update profile from multiple EMUs (e.g., after trip flush)
    ProfileUpdateResult updateFromEmus(ProfileStore& store,
                                        const UserIdHash& userIdHash,
                                        const std::vector<EventMemoryUnit>& emus);

    // Infer preferences from action patterns
    std::vector<PreferenceEntry> inferPreferences(
        const std::vector<EventMemoryUnit>& emus) const;

    // Detect habit patterns from temporal EMU data
    std::vector<HabitEntry> detectHabits(
        const std::vector<EventMemoryUnit>& emus) const;

    // Infer relationships from passenger/context patterns
    std::vector<RelationshipEntry> inferRelationships(
        const std::vector<EventMemoryUnit>& emus) const;

private:
    // Preference inference helpers
    void inferClimatePreference(const EventMemoryUnit& emu,
                                 std::vector<PreferenceEntry>& preferences) const;
    void inferMediaPreference(const EventMemoryUnit& emu,
                               std::vector<PreferenceEntry>& preferences) const;
    void inferNavigationPreference(const EventMemoryUnit& emu,
                                    std::vector<PreferenceEntry>& preferences) const;
    void inferSeatPreference(const EventMemoryUnit& emu,
                              std::vector<PreferenceEntry>& preferences) const;

    // Habit detection helpers
    std::string classifyTimePeriod(const Timestamp& ts) const;
    std::string classifyFrequency(int32_t occurrences, int32_t totalDays) const;

    // Confidence calculation
    float computePreferenceConfidence(int32_t occurrences, int32_t totalActions) const;

    [[maybe_unused]] const Config& config_;
};

} // namespace neuromem
