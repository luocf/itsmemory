#pragma once

#include <list>
#include <memory>
#include <mutex>
#include <string>
#include <unordered_map>
#include <vector>

#include "common/config.h"
#include "common/error_codes.h"
#include "common/types.h"
#include "core/long_term_memory/user_profile_store.h"
#include "engine/engram_lifecycle/emu_generator.h"
#include "engine/engram_lifecycle/preference_conflict_detector.h"
#include "engine/engram_lifecycle/smk_builder.h"

namespace neuromem {

// User Profile Engine — builds, updates, queries and decays user profiles.
//
// Design doc reference: docs/06-User-Profile-Engine-Detail-Design.md
//
// Responsibilities:
//   1. Extract preferences and habits from SMK consolidation results
//   2. Update preferences on user feedback
//   3. Handle preference conflict resolution in the profile
//   4. Update relationship graph on trip end
//   5. Provide preference context to CAR engine for personalized ranking
//   6. Decay habit strengths daily
//   7. Support GDPR clear and anonymized export
class UserProfileEngine {
public:
    explicit UserProfileEngine(const Config& config);
    ~UserProfileEngine();

    // Initialize with a backing store
    ErrorCode initialize(std::shared_ptr<UserProfileStore> store);
    void shutdown();

    // ── Update triggers (called by other engines) ─────────────────

    // Called when ConsolidationTrigger completes SMK formation/update.
    // Extracts preferences and habits from the SMK and writes to profile.
    ErrorCode updateFromSmk(const UserIdHash& userIdHash,
                             const SceneMemory& smk);

    // Called when PreferenceConflictDetector detects a conflict.
    // Lowers old preference confidence and records the new preference.
    ErrorCode onPreferenceConflict(const UserIdHash& userIdHash,
                                    const PreferenceConflict& conflict);

    // Called when NeuroMemService.provideFeedback() is invoked.
    // Updates the preference for the given action type.
    ErrorCode onUserFeedback(const UserIdHash& userIdHash,
                              ParsedAction actionType,
                              const ActionValue& feedbackValue,
                              FeedbackType feedbackType);

    // P2: Record EMU preference with timeline supersede; returns superseded EMU ids.
    std::vector<EmuId> onEmuPreferenceRecorded(const UserIdHash& userIdHash,
                                                ParsedAction actionType,
                                                const ActionValue& value,
                                                const EmuId& sourceEmuId);

    // Called when a trip ends. Updates relationship graph with
    // passenger co-trip counts and infers roles.
    ErrorCode onTripEnd(const UserIdHash& userIdHash,
                         const TripChainId& tripId,
                         const std::vector<std::string>& passengerIds);

    // ── v3.1: Personal Info & FaceID binding ──────────────────────

    // Update personal info from dialog-extracted entities.
    // Called when NLU extracts personal attributes from conversation.
    ErrorCode updatePersonalInfo(const UserIdHash& userIdHash,
                                  const PersonalInfo& info);

    // Bind a FaceID to a relationship entry (from visual perception).
    // Creates or updates the relationship with the given FaceID.
    ErrorCode bindFaceIdToRelationship(const UserIdHash& userIdHash,
                                        const std::string& passengerIdHash,
                                        const std::string& faceId);

    // Update relationship display name from dialog extraction.
    // e.g., user says "这是我老婆" → bind name + role to FaceID.
    ErrorCode updateRelationshipFromDialog(const UserIdHash& userIdHash,
                                            const std::string& faceId,
                                            const std::string& displayName,
                                            PassengerRole role,
                                            Confidence roleConfidence);

    // Resolve a FaceID to display name (for visual memory annotation).
    std::string resolveFaceIdToName(const UserIdHash& userIdHash,
                                     const std::string& faceId);

    // Resolve a display name to FaceID.
    std::string resolveNameToFaceId(const UserIdHash& userIdHash,
                                     const std::string& displayName);

    // Get personal info for a user.
    std::optional<PersonalInfo> getPersonalInfo(const UserIdHash& userIdHash);

    // ── Query interfaces (called by CAR engine, gRPC service) ─────

    // Get preference context for CAR retrieval personalization.
    // Returns preferred actions and confidence for the current context.
    UserPreferenceContext getPreferenceContext(
        const UserIdHash& userIdHash,
        const ContextSnapshot& currentContext);

    // Get profile summary for gRPC GetMemorySummary.
    ProfileSummary getProfileSummary(const UserIdHash& userIdHash);

    // Get preference history for a specific action type.
    std::vector<PreferenceSnapshot> getPreferenceHistory(
        const UserIdHash& userIdHash,
        ParsedAction actionType,
        int32_t maxEntries = 10);

    // Get the full profile (for internal use / export).
    std::optional<UserProfile> getProfile(const UserIdHash& userIdHash);

    // ── Maintenance ───────────────────────────────────────────────

    // Daily decay: reduce habit strengths, remove weak habits,
    // remove expired relationships.
    ErrorCode runDailyMaintenance(const UserIdHash& userIdHash);

    // GDPR: clear all profile data for a user.
    ErrorCode clearProfile(const UserIdHash& userIdHash);

    // GDPR: export anonymized profile as JSON.
    std::string exportAnonymized(const UserIdHash& userIdHash);

private:
    // Load profile from store into cache (if not already cached)
    UserProfile& ensureCached(const UserIdHash& userIdHash);

    // Flush cached profile to store
    ErrorCode flushToStore(const UserIdHash& userIdHash);

    // Infer passenger role from ID pattern and scene context
    PassengerRole inferPassengerRole(const std::string& passengerId,
                                      SceneType sceneType,
                                      DayType dayType) const;

    // Determine passenger context string from relationship graph
    std::string determinePassengerContext(const UserProfile& profile,
                                           int32_t passengerCount) const;

    // Find best matching habit for a given context
    std::optional<HabitPattern> findMatchingHabit(
        const UserProfile& profile,
        TimeBin timeBin,
        SceneType sceneType,
        ParsedAction actionType) const;

    // Compute frequency weight for confidence calculation
    float computeFrequencyWeight(int32_t observationCount) const;

    // Update dominant scenes list from habit matrix
    void updateDominantScenes(UserProfile& profile);

    // Record a preference change to history
    void recordPreferenceChange(const UserIdHash& userIdHash,
                                 ParsedAction actionType,
                                 const ActionValue& value,
                                 Confidence confidence,
                                 const std::string& reason);

    const Config& config_;
    std::shared_ptr<UserProfileStore> store_;

    // LRU cache: userIdHash → UserProfile (O(1) implementation using list+map)
    mutable std::mutex cacheMutex_;
    std::unordered_map<UserIdHash, std::list<UserIdHash>::iterator> profileCacheIterMap_;
    std::list<UserIdHash> cacheAccessOrder_; // front = most recent, back = least recent
    std::unordered_map<UserIdHash, UserProfile> profileCache_;

    // Preference change history (in-memory, per-session)
    std::unordered_map<std::string, std::vector<PreferenceSnapshot>> preferenceHistory_;

    // Conflict counter for freeze logic
    std::unordered_map<std::string, int32_t> conflictCounters_;
};

} // namespace neuromem
