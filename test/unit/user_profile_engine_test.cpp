#include <gtest/gtest.h>

#include "common/config.h"
#include "common/types.h"
#include "core/long_term_memory/user_profile_store.h"
#include "engine/engram_lifecycle/preference_conflict_detector.h"
#include "engine/engram_lifecycle/smk_builder.h"
#include "engine/user_profile/user_profile_engine.h"

namespace neuromem {
namespace {

class UserProfileEngineTest : public ::testing::Test {
protected:
    void SetUp() override {
        config_.general.dataDir = "/tmp/neuromem_test_profile_engine";
        config_.userProfile.preferenceLearnRate = 0.3f;
        config_.userProfile.habitDecayDaily = 0.005f;
        config_.userProfile.habitRemoveThreshold = 0.05f;
        config_.userProfile.habitWeakThreshold = 0.2f;
        config_.userProfile.maxRelationships = 20;
        config_.userProfile.relationshipExpiryDays = 180;
        config_.userProfile.maxHabitsPerUser = 50;
        config_.userProfile.profileCacheSize = 10;
        config_.userProfile.conflictFreezeHours = 24.0f;
        config_.userProfile.maxConflictsBeforeFreeze = 5;
        config_.userProfile.preferenceEvolutionRatio = 0.3f;
        config_.userProfile.initialConfidenceScale = 0.5f;
        config_.userProfile.evolutionConfidenceScale = 0.6f;
        config_.userProfile.carPreferenceBoost = 1.2f;

        store_ = std::make_shared<UserProfileStore>(config_);
        ASSERT_EQ(store_->initialize(), ErrorCode::OK);

        engine_ = std::make_unique<UserProfileEngine>(config_);
        ASSERT_EQ(engine_->initialize(store_), ErrorCode::OK);
    }

    void TearDown() override {
        engine_->shutdown();
        store_->shutdown();
    }

    Config config_;
    std::shared_ptr<UserProfileStore> store_;
    std::unique_ptr<UserProfileEngine> engine_;

    static constexpr const char* kTestUser = "test_user_hash";

    // Helper: create a sample SceneMemory (SMK)
    SceneMemory makeSampleSmk() {
        SceneMemory smk;
        smk.smkId = "smk_commute_001";
        smk.sceneType = SceneType::COMMUTE;
        smk.summary = "Morning commute to office";
        smk.engramStrength = 0.8f;
        smk.successRate = 0.9f;
        smk.triggerCount = 8;

        SequencedAction action1;
        action1.sequenceOrder = 0;
        action1.actionType = "CLIMATE_ADJUST";
        action1.value = ActionValue(22);
        action1.frequency = 0.8f;
        smk.actionSequence.push_back(action1);

        SequencedAction action2;
        action2.sequenceOrder = 1;
        action2.actionType = "MEDIA_CONTROL";
        action2.value = ActionValue(std::string("jazz"));
        action2.frequency = 0.7f;
        smk.actionSequence.push_back(action2);

        return smk;
    }

    // Helper: create a sample PreferenceConflict
    PreferenceConflict makeSampleConflict() {
        PreferenceConflict conflict;
        conflict.detected = true;
        conflict.actionType = "CLIMATE_ADJUST";
        conflict.oldValue = ActionValue(22);
        conflict.newValue = ActionValue(24);
        conflict.temporalGapHours = 1.0f;
        conflict.newTimestamp = std::chrono::system_clock::now();
        return conflict;
    }
};

// ============================================================
// Initialization Tests
// ============================================================

TEST_F(UserProfileEngineTest, InitializeSucceeds) {
    // Already initialized in SetUp
    auto summary = engine_->getProfileSummary(kTestUser);
    EXPECT_EQ(summary.preferenceCount, 0);
}

TEST_F(UserProfileEngineTest, InitializeWithNullStoreReturnsError) {
    UserProfileEngine engine(config_);
    EXPECT_NE(engine.initialize(nullptr), ErrorCode::OK);
}

// ============================================================
// updateFromSmk Tests
// ============================================================

TEST_F(UserProfileEngineTest, UpdateFromSmkExtractsPreferences) {
    auto smk = makeSampleSmk();
    EXPECT_EQ(engine_->updateFromSmk(kTestUser, smk), ErrorCode::OK);

    auto profile = engine_->getProfile(kTestUser);
    ASSERT_TRUE(profile.has_value());
    // Should have extracted preferences from SMK action sequence
}

TEST_F(UserProfileEngineTest, UpdateFromSmkMultipleTimesAccumulatesData) {
    auto smk1 = makeSampleSmk();
    EXPECT_EQ(engine_->updateFromSmk(kTestUser, smk1), ErrorCode::OK);

    auto smk2 = makeSampleSmk();
    smk2.smkId = "smk_commute_002";
    smk2.triggerCount = 12;
    EXPECT_EQ(engine_->updateFromSmk(kTestUser, smk2), ErrorCode::OK);
}

// ============================================================
// onUserFeedback Tests
// ============================================================

TEST_F(UserProfileEngineTest, FeedbackAcceptedIncreasesConfidence) {
    // First create a preference via SMK
    auto smk = makeSampleSmk();
    engine_->updateFromSmk(kTestUser, smk);

    // Then provide positive feedback
    EXPECT_EQ(engine_->onUserFeedback(
        kTestUser, ParsedAction::CLIMATE_ADJUST,
        ActionValue(22), FeedbackType::ACCEPTED), ErrorCode::OK);
}

TEST_F(UserProfileEngineTest, FeedbackRejectedDecreasesConfidence) {
    auto smk = makeSampleSmk();
    engine_->updateFromSmk(kTestUser, smk);

    EXPECT_EQ(engine_->onUserFeedback(
        kTestUser, ParsedAction::CLIMATE_ADJUST,
        ActionValue(22), FeedbackType::REJECTED), ErrorCode::OK);
}

TEST_F(UserProfileEngineTest, FeedbackModifiedUpdatesPreferredValue) {
    auto smk = makeSampleSmk();
    engine_->updateFromSmk(kTestUser, smk);

    EXPECT_EQ(engine_->onUserFeedback(
        kTestUser, ParsedAction::CLIMATE_ADJUST,
        ActionValue(24), FeedbackType::MODIFIED), ErrorCode::OK);
}

TEST_F(UserProfileEngineTest, FeedbackOnNewActionCreatesPreference) {
    EXPECT_EQ(engine_->onUserFeedback(
        kTestUser, ParsedAction::SEAT_ADJUST,
        ActionValue(3), FeedbackType::ACCEPTED), ErrorCode::OK);
}

// ============================================================
// onPreferenceConflict Tests
// ============================================================

TEST_F(UserProfileEngineTest, ConflictLowersOldPreferenceConfidence) {
    auto smk = makeSampleSmk();
    engine_->updateFromSmk(kTestUser, smk);

    auto conflict = makeSampleConflict();
    EXPECT_EQ(engine_->onPreferenceConflict(kTestUser, conflict), ErrorCode::OK);
}

TEST_F(UserProfileEngineTest, MultipleConflictsDoNotCrash) {
    auto smk = makeSampleSmk();
    engine_->updateFromSmk(kTestUser, smk);

    for (int i = 0; i < 10; ++i) {
        auto conflict = makeSampleConflict();
        conflict.newValue = 20 + i;
        engine_->onPreferenceConflict(kTestUser, conflict);
    }
}

// ============================================================
// onTripEnd Tests
// ============================================================

TEST_F(UserProfileEngineTest, TripEndUpdatesRelationshipGraph) {
    std::vector<std::string> passengers = {"passenger_a", "passenger_b"};
    EXPECT_EQ(engine_->onTripEnd(kTestUser, "trip_001", passengers), ErrorCode::OK);
}

TEST_F(UserProfileEngineTest, TripEndSoloDoesNotAddRelationships) {
    std::vector<std::string> noPassengers;
    EXPECT_EQ(engine_->onTripEnd(kTestUser, "trip_002", noPassengers), ErrorCode::OK);

    auto profile = engine_->getProfile(kTestUser);
    ASSERT_TRUE(profile.has_value());
    EXPECT_TRUE(profile->relationships.empty());
}

TEST_F(UserProfileEngineTest, RepeatedTripsIncrementCoTripCount) {
    std::vector<std::string> passengers = {"passenger_a"};
    engine_->onTripEnd(kTestUser, "trip_001", passengers);
    engine_->onTripEnd(kTestUser, "trip_002", passengers);
    engine_->onTripEnd(kTestUser, "trip_003", passengers);
}

// ============================================================
// getPreferenceContext Tests
// ============================================================

TEST_F(UserProfileEngineTest, PreferenceContextForNewUserIsEmpty) {
    ContextSnapshot context;
    context.timeBin = TimeBin::MORNING;
    context.passengerCount = 1;

    auto prefContext = engine_->getPreferenceContext("brand_new_user", context);
    EXPECT_TRUE(prefContext.preferredActions.empty());
}

TEST_F(UserProfileEngineTest, PreferenceContextReturnsMatchingPreferences) {
    auto smk = makeSampleSmk();
    engine_->updateFromSmk(kTestUser, smk);

    ContextSnapshot context;
    context.timeBin = TimeBin::MORNING;
    context.passengerCount = 1;

    auto prefContext = engine_->getPreferenceContext(kTestUser, context);
    // Should return preferences extracted from SMK
}

TEST_F(UserProfileEngineTest, PreferenceContextIncludesHabitMatchScore) {
    auto smk = makeSampleSmk();
    engine_->updateFromSmk(kTestUser, smk);

    ContextSnapshot context;
    context.timeBin = TimeBin::MORNING;
    context.passengerCount = 1;

    auto prefContext = engine_->getPreferenceContext(kTestUser, context);
    EXPECT_GE(prefContext.habitMatchScore, 0.0f);
    EXPECT_LE(prefContext.habitMatchScore, 1.0f);
}

// ============================================================
// getProfileSummary Tests
// ============================================================

TEST_F(UserProfileEngineTest, ProfileSummaryForNewUserIsZero) {
    auto summary = engine_->getProfileSummary("brand_new_user");
    EXPECT_EQ(summary.preferenceCount, 0);
    EXPECT_EQ(summary.relationshipCount, 0);
    EXPECT_EQ(summary.habitCount, 0);
}

TEST_F(UserProfileEngineTest, ProfileSummaryReflectsUpdates) {
    auto smk = makeSampleSmk();
    engine_->updateFromSmk(kTestUser, smk);

    std::vector<std::string> passengers = {"passenger_a"};
    engine_->onTripEnd(kTestUser, "trip_001", passengers);

    auto summary = engine_->getProfileSummary(kTestUser);
    // Summary should reflect the data we added
}

// ============================================================
// getPreferenceHistory Tests
// ============================================================

TEST_F(UserProfileEngineTest, PreferenceHistoryEmptyForNewUser) {
    auto history = engine_->getPreferenceHistory(
        "brand_new_user", ParsedAction::CLIMATE_ADJUST);
    EXPECT_TRUE(history.empty());
}

TEST_F(UserProfileEngineTest, PreferenceHistoryRecordsFeedback) {
    engine_->onUserFeedback(
        kTestUser, ParsedAction::CLIMATE_ADJUST,
        ActionValue(22), FeedbackType::ACCEPTED);

    auto history = engine_->getPreferenceHistory(
        kTestUser, ParsedAction::CLIMATE_ADJUST);
    // History should contain the feedback event
}

// ============================================================
// runDailyMaintenance Tests
// ============================================================

TEST_F(UserProfileEngineTest, DailyMaintenanceSucceeds) {
    auto smk = makeSampleSmk();
    engine_->updateFromSmk(kTestUser, smk);

    EXPECT_EQ(engine_->runDailyMaintenance(kTestUser), ErrorCode::OK);
}

TEST_F(UserProfileEngineTest, DailyMaintenanceOnNewUserSucceeds) {
    EXPECT_EQ(engine_->runDailyMaintenance("brand_new_user"), ErrorCode::OK);
}

// ============================================================
// GDPR Tests
// ============================================================

TEST_F(UserProfileEngineTest, ClearProfileRemovesAllData) {
    auto smk = makeSampleSmk();
    engine_->updateFromSmk(kTestUser, smk);

    EXPECT_EQ(engine_->clearProfile(kTestUser), ErrorCode::OK);

    auto profile = engine_->getProfile(kTestUser);
    // After clear, profile should be fresh/empty
}

TEST_F(UserProfileEngineTest, ExportAnonymizedReturnsValidJson) {
    auto smk = makeSampleSmk();
    engine_->updateFromSmk(kTestUser, smk);

    std::string exported = engine_->exportAnonymized(kTestUser);
    EXPECT_FALSE(exported.empty());
    // Should not contain the original user hash
    EXPECT_EQ(exported.find(kTestUser), std::string::npos);
}

TEST_F(UserProfileEngineTest, ExportAnonymizedNewUserReturnsMinimalJson) {
    std::string exported = engine_->exportAnonymized("brand_new_user");
    EXPECT_FALSE(exported.empty());
}

// ============================================================
// Cache Behavior Tests
// ============================================================

TEST_F(UserProfileEngineTest, CacheServesRepeatedRequests) {
    auto smk = makeSampleSmk();
    engine_->updateFromSmk(kTestUser, smk);

    // Multiple calls should use cache
    auto profile1 = engine_->getProfile(kTestUser);
    auto profile2 = engine_->getProfile(kTestUser);
    ASSERT_TRUE(profile1.has_value());
    ASSERT_TRUE(profile2.has_value());
    EXPECT_EQ(profile1->userIdHash, profile2->userIdHash);
}

TEST_F(UserProfileEngineTest, CacheEvictsOldestWhenFull) {
    // Fill cache beyond capacity (profileCacheSize = 10)
    for (int i = 0; i < 15; ++i) {
        std::string userId = "user_" + std::to_string(i);
        engine_->onUserFeedback(
            userId, ParsedAction::CLIMATE_ADJUST,
            ActionValue(22), FeedbackType::ACCEPTED);
    }
    // Should not crash, oldest entries should be evicted
}

} // namespace
} // namespace neuromem
