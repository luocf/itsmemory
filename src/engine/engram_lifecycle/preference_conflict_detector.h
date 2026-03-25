#pragma once

#include <string>
#include <unordered_map>
#include <vector>

#include "common/config.h"
#include "common/types.h"
#include "engine/car_retrieval/fingerprint_matcher.h"
#include "engine/engram_lifecycle/emu_generator.h"
#include "engine/engram_lifecycle/smk_builder.h"

namespace neuromem {

// Preference conflict detection result
struct PreferenceConflict {
    bool detected = false;
    EmuId newEmuId;
    SmkId conflictingSmkId;
    std::string actionType;
    ActionValue oldValue;
    ActionValue newValue;
    Fingerprint matchingFingerprint;
    float temporalGapHours = 0.0f;
    Timestamp oldTimestamp;
    Timestamp newTimestamp;
};

// Preference conflict resolution action
struct ConflictResolution {
    SmkId affectedSmkId;
    Strength resetStrength = 0.5f;
    bool demoteFromSkill = false;
    SkillId demotedSkillId;
    std::string resolutionDescription;
};

// Preference Conflict Detector — detects when a new EMU contradicts
// an existing SMK or Skill Prototype in the same context fingerprint.
//
// Design doc reference: §4.4 Preference Conflict Detection (doc 02)
//   - Same fingerprint + same action type + different action value → conflict
//   - Resolution: reset SMK strength to 0.5, demote Skill → ACTIVE
class PreferenceConflictDetector {
public:
    explicit PreferenceConflictDetector(const Config& config);

    // Detect if a new EMU conflicts with any existing SMK
    PreferenceConflict detect(const EventMemoryUnit& newEmu,
                               const std::vector<SceneMemory>& existingSmks) const;

    // Detect conflicts against a single SMK
    PreferenceConflict detectAgainstSmk(const EventMemoryUnit& newEmu,
                                         const SceneMemory& smk) const;

    // Resolve a detected conflict: reset strength, update action, demote skill
    ConflictResolution resolve(const PreferenceConflict& conflict,
                                SceneMemory& smk) const;

    // Check if two action values are meaningfully different
    bool areValuesDifferent(const ActionValue& value1,
                             const ActionValue& value2) const;

    // Track preference history for a given action type + fingerprint
    void recordPreference(const Fingerprint& fingerprint,
                           const std::string& actionType,
                           const ActionValue& value,
                           Timestamp timestamp);

    // Get preference evolution timeline for an action
    struct PreferenceEntry {
        ActionValue value;
        Timestamp timestamp;
        Fingerprint fingerprint;
    };
    std::vector<PreferenceEntry> getPreferenceHistory(
        const std::string& actionType,
        const Fingerprint& fingerprint) const;

private:
    // Check if fingerprints match (considering partial segment matching)
    bool fingerprintsMatch(const Fingerprint& fp1, const Fingerprint& fp2) const;

    // Compute temporal gap between two timestamps
    float computeTemporalGapHours(Timestamp ts1, Timestamp ts2) const;

    const Config& config_;

    // Preference history: key = "actionType|fingerprint"
    std::unordered_map<std::string, std::vector<PreferenceEntry>> preferenceHistory_;
};

} // namespace neuromem
