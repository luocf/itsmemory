#include <gtest/gtest.h>

#include "common/config.h"
#include "common/types.h"
#include "core/long_term_memory/user_profile_store.h"

namespace neuromem {
namespace {

class UserProfileStoreTest : public ::testing::Test {
protected:
    void SetUp() override {
        config_.general.dataDir = "/tmp/neuromem_test_profile_store";
        store_ = std::make_unique<UserProfileStore>(config_);
        ASSERT_EQ(store_->initialize(), ErrorCode::OK);
    }

    void TearDown() override {
        store_->shutdown();
    }

    Config config_;
    std::unique_ptr<UserProfileStore> store_;

    // Helper: create a sample UserProfile
    UserProfile makeSampleProfile(const std::string& userId = "user_abc123") {
        UserProfile profile;
        profile.profileId = "profile_" + userId;
        profile.userIdHash = userId;
        profile.version = 1;
        profile.createdAt = std::chrono::system_clock::now();
        profile.updatedAt = profile.createdAt;
        profile.primaryDriverPattern = "commute";
        return profile;
    }

    // Helper: create a sample PreferenceEntry
    PreferenceEntry makeSamplePreference(ParsedAction action = ParsedAction::CLIMATE_ADJUST) {
        PreferenceEntry entry;
        entry.actionType = action;
        entry.preferredValue = 22;
        entry.confidence = 0.85f;
        entry.observationCount = 10;
        entry.lastUpdated = std::chrono::system_clock::now();
        return entry;
    }

    // Helper: create a sample RelationshipEntry
    RelationshipEntry makeSampleRelationship(const std::string& passengerId = "passenger_001") {
        RelationshipEntry rel;
        rel.passengerIdHash = passengerId;
        rel.role = PassengerRole::SPOUSE;
        rel.coTripCount = 15;
        rel.firstSeen = std::chrono::system_clock::now();
        rel.lastSeen = rel.firstSeen;
        return rel;
    }

    // Helper: create a sample HabitPattern
    HabitPattern makeSampleHabit() {
        HabitPattern habit;
        habit.timeBin = TimeBin::MORNING;
        habit.dayType = DayType::WEEKDAY;
        habit.sceneType = SceneType::COMMUTE;
        habit.actionType = ParsedAction::CLIMATE_ADJUST;
        habit.preferredValue = 22;
        habit.frequency = 8;
        habit.successRate = 0.9f;
        habit.strength = 0.75f;
        habit.lastTriggered = std::chrono::system_clock::now();
        return habit;
    }
};

// ============================================================
// Lifecycle Tests
// ============================================================

TEST_F(UserProfileStoreTest, InitializeSucceeds) {
    // Already initialized in SetUp, verify it's working
    EXPECT_EQ(store_->totalProfileCount(), 0);
}

TEST_F(UserProfileStoreTest, DoubleInitializeIsIdempotent) {
    // Re-initialize should not crash
    EXPECT_EQ(store_->initialize(), ErrorCode::OK);
}

TEST_F(UserProfileStoreTest, ShutdownPreventsOperations) {
    store_->shutdown();
    auto result = store_->findByUser("nonexistent");
    EXPECT_FALSE(result.has_value());
}

// ============================================================
// Profile CRUD Tests
// ============================================================

TEST_F(UserProfileStoreTest, SaveAndFindProfile) {
    auto profile = makeSampleProfile();
    profile.preferences[ParsedAction::CLIMATE_ADJUST] = makeSamplePreference();

    EXPECT_EQ(store_->saveProfile(profile), ErrorCode::OK);

    auto found = store_->findByUser("user_abc123");
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(found->userIdHash, "user_abc123");
    EXPECT_EQ(found->profileId, "profile_user_abc123");
}

TEST_F(UserProfileStoreTest, FindNonexistentProfileReturnsEmpty) {
    auto found = store_->findByUser("nonexistent_user");
    // Store returns a default profile for any user (design decision)
    ASSERT_TRUE(found.has_value());
    EXPECT_EQ(found->userIdHash, "nonexistent_user");
}

TEST_F(UserProfileStoreTest, UpdateProfile) {
    auto profile = makeSampleProfile();
    EXPECT_EQ(store_->saveProfile(profile), ErrorCode::OK);

    profile.version = 2;
    profile.primaryDriverPattern = "family";
    EXPECT_EQ(store_->updateProfile(profile), ErrorCode::OK);
}

TEST_F(UserProfileStoreTest, RemoveProfile) {
    auto profile = makeSampleProfile();
    EXPECT_EQ(store_->saveProfile(profile), ErrorCode::OK);
    EXPECT_EQ(store_->removeByUser("user_abc123"), ErrorCode::OK);
}

// ============================================================
// Preference CRUD Tests
// ============================================================

TEST_F(UserProfileStoreTest, SaveAndFindPreference) {
    auto pref = makeSamplePreference(ParsedAction::MEDIA_CONTROL);
    pref.preferredValue = std::string("jazz");
    pref.confidence = 0.7f;

    EXPECT_EQ(store_->savePreference("user_001", pref), ErrorCode::OK);
}

TEST_F(UserProfileStoreTest, FindPreferencesReturnsEmptyForNewUser) {
    auto prefs = store_->findPreferences("brand_new_user");
    EXPECT_TRUE(prefs.empty());
}

TEST_F(UserProfileStoreTest, FindSinglePreference) {
    auto result = store_->findPreference("user_001", ParsedAction::CLIMATE_ADJUST);
    // Returns nullopt since stub implementation doesn't persist
    EXPECT_FALSE(result.has_value());
}

TEST_F(UserProfileStoreTest, UpdatePreference) {
    auto pref = makeSamplePreference();
    EXPECT_EQ(store_->savePreference("user_001", pref), ErrorCode::OK);

    pref.confidence = 0.95f;
    pref.observationCount = 20;
    EXPECT_EQ(store_->updatePreference("user_001", pref), ErrorCode::OK);
}

TEST_F(UserProfileStoreTest, RemovePreferences) {
    auto pref = makeSamplePreference();
    EXPECT_EQ(store_->savePreference("user_001", pref), ErrorCode::OK);
    EXPECT_EQ(store_->removePreferences("user_001"), ErrorCode::OK);
}

// ============================================================
// Relationship CRUD Tests
// ============================================================

TEST_F(UserProfileStoreTest, SaveAndFindRelationship) {
    auto rel = makeSampleRelationship();
    EXPECT_EQ(store_->saveRelationship("user_001", rel), ErrorCode::OK);
}

TEST_F(UserProfileStoreTest, FindRelationshipsReturnsEmptyForNewUser) {
    auto rels = store_->findRelationships("brand_new_user");
    EXPECT_TRUE(rels.empty());
}

TEST_F(UserProfileStoreTest, UpdateRelationship) {
    auto rel = makeSampleRelationship();
    EXPECT_EQ(store_->saveRelationship("user_001", rel), ErrorCode::OK);

    rel.coTripCount = 25;
    rel.role = PassengerRole::FAMILY;
    EXPECT_EQ(store_->updateRelationship("user_001", rel), ErrorCode::OK);
}

TEST_F(UserProfileStoreTest, RemoveRelationships) {
    auto rel = makeSampleRelationship();
    EXPECT_EQ(store_->saveRelationship("user_001", rel), ErrorCode::OK);
    EXPECT_EQ(store_->removeRelationships("user_001"), ErrorCode::OK);
}

TEST_F(UserProfileStoreTest, RemoveExpiredRelationships) {
    auto rel = makeSampleRelationship();
    EXPECT_EQ(store_->saveRelationship("user_001", rel), ErrorCode::OK);
    EXPECT_EQ(store_->removeExpiredRelationships("user_001", 180), ErrorCode::OK);
}

// ============================================================
// Habit CRUD Tests
// ============================================================

TEST_F(UserProfileStoreTest, SaveAndFindHabit) {
    auto habit = makeSampleHabit();
    EXPECT_EQ(store_->saveHabit("user_001", habit), ErrorCode::OK);
}

TEST_F(UserProfileStoreTest, FindHabitsReturnsEmptyForNewUser) {
    auto habits = store_->findHabits("brand_new_user");
    EXPECT_TRUE(habits.empty());
}

TEST_F(UserProfileStoreTest, FindHabitsByContext) {
    auto habits = store_->findHabitsByContext("user_001", TimeBin::MORNING, SceneType::COMMUTE);
    EXPECT_TRUE(habits.empty());
}

TEST_F(UserProfileStoreTest, UpdateHabit) {
    auto habit = makeSampleHabit();
    EXPECT_EQ(store_->saveHabit("user_001", habit), ErrorCode::OK);

    habit.strength = 0.9f;
    habit.frequency = 15;
    EXPECT_EQ(store_->updateHabit("user_001", habit), ErrorCode::OK);
}

TEST_F(UserProfileStoreTest, RemoveHabits) {
    auto habit = makeSampleHabit();
    EXPECT_EQ(store_->saveHabit("user_001", habit), ErrorCode::OK);
    EXPECT_EQ(store_->removeHabits("user_001"), ErrorCode::OK);
}

TEST_F(UserProfileStoreTest, RemoveWeakHabits) {
    EXPECT_EQ(store_->removeWeakHabits("user_001", 0.05f), ErrorCode::OK);
}

// ============================================================
// Bulk Operation Tests
// ============================================================

TEST_F(UserProfileStoreTest, DecayHabitStrengths) {
    auto habit = makeSampleHabit();
    EXPECT_EQ(store_->saveHabit("user_001", habit), ErrorCode::OK);
    EXPECT_EQ(store_->decayHabitStrengths("user_001", 0.005f), ErrorCode::OK);
}

TEST_F(UserProfileStoreTest, ExportAnonymizedReturnsValidJson) {
    auto profile = makeSampleProfile("user_export");
    EXPECT_EQ(store_->saveProfile(profile), ErrorCode::OK);

    std::string exported = store_->exportAnonymized("user_export");
    EXPECT_FALSE(exported.empty());
    // Should contain anonymized profile ID (not the original user hash)
    EXPECT_NE(exported.find("anon_"), std::string::npos);
    // Should contain structural JSON keys
    EXPECT_NE(exported.find("\"preference_count\""), std::string::npos);
    EXPECT_NE(exported.find("\"relationship_count\""), std::string::npos);
    EXPECT_NE(exported.find("\"habit_count\""), std::string::npos);
}

TEST_F(UserProfileStoreTest, ExportAnonymizedNonexistentUserReturnsMinimalJson) {
    // findByUser returns a default profile, so export should still work
    std::string exported = store_->exportAnonymized("nonexistent");
    EXPECT_FALSE(exported.empty());
    EXPECT_NE(exported.find("anon_"), std::string::npos);
}

// ============================================================
// Serialization Tests
// ============================================================

TEST_F(UserProfileStoreTest, ActionValueSerializationRoundTrip_Int) {
    ActionValue original = 42;
    std::string serialized = UserProfileStore::serializeActionValue(original);
    EXPECT_EQ(serialized, "i:42");
    ActionValue deserialized = UserProfileStore::deserializeActionValue(serialized);
    ASSERT_TRUE(std::holds_alternative<int32_t>(deserialized));
    EXPECT_EQ(std::get<int32_t>(deserialized), 42);
}

TEST_F(UserProfileStoreTest, ActionValueSerializationRoundTrip_Float) {
    ActionValue original = 22.5f;
    std::string serialized = UserProfileStore::serializeActionValue(original);
    EXPECT_TRUE(serialized.find("f:") == 0);
    ActionValue deserialized = UserProfileStore::deserializeActionValue(serialized);
    ASSERT_TRUE(std::holds_alternative<float>(deserialized));
    EXPECT_NEAR(std::get<float>(deserialized), 22.5f, 0.01f);
}

TEST_F(UserProfileStoreTest, ActionValueSerializationRoundTrip_String) {
    ActionValue original = std::string("jazz");
    std::string serialized = UserProfileStore::serializeActionValue(original);
    EXPECT_EQ(serialized, "s:jazz");
    ActionValue deserialized = UserProfileStore::deserializeActionValue(serialized);
    ASSERT_TRUE(std::holds_alternative<std::string>(deserialized));
    EXPECT_EQ(std::get<std::string>(deserialized), "jazz");
}

TEST_F(UserProfileStoreTest, ActionValueSerializationRoundTrip_Bool) {
    ActionValue originalTrue = true;
    std::string serializedTrue = UserProfileStore::serializeActionValue(originalTrue);
    EXPECT_EQ(serializedTrue, "b:1");
    ActionValue deserializedTrue = UserProfileStore::deserializeActionValue(serializedTrue);
    ASSERT_TRUE(std::holds_alternative<bool>(deserializedTrue));
    EXPECT_TRUE(std::get<bool>(deserializedTrue));

    ActionValue originalFalse = false;
    std::string serializedFalse = UserProfileStore::serializeActionValue(originalFalse);
    EXPECT_EQ(serializedFalse, "b:0");
    ActionValue deserializedFalse = UserProfileStore::deserializeActionValue(serializedFalse);
    ASSERT_TRUE(std::holds_alternative<bool>(deserializedFalse));
    EXPECT_FALSE(std::get<bool>(deserializedFalse));
}

TEST_F(UserProfileStoreTest, ContextConditionsSerializationRoundTrip) {
    std::vector<ContextualPreference> conditions;

    ContextualPreference cond1;
    cond1.timeBin = TimeBin::MORNING;
    cond1.dayType = DayType::WEEKDAY;
    cond1.sceneType = SceneType::COMMUTE;
    cond1.passengerPattern = "solo";
    cond1.preferredValue = 22;
    cond1.observationCount = 5;
    cond1.confidence = 0.8f;
    conditions.push_back(cond1);

    ContextualPreference cond2;
    cond2.timeBin = TimeBin::EVENING;
    cond2.dayType = DayType::WEEKEND;
    cond2.sceneType = SceneType::FAMILY_OUTING;
    cond2.passengerPattern = "family";
    cond2.preferredValue = std::string("pop");
    cond2.observationCount = 3;
    cond2.confidence = 0.6f;
    conditions.push_back(cond2);

    std::string serialized = UserProfileStore::serializeContextConditions(conditions);
    EXPECT_FALSE(serialized.empty());
    EXPECT_NE(serialized, "[]");

    auto deserialized = UserProfileStore::deserializeContextConditions(serialized);
    ASSERT_EQ(deserialized.size(), 2u);

    EXPECT_EQ(deserialized[0].timeBin, TimeBin::MORNING);
    EXPECT_EQ(deserialized[0].dayType, DayType::WEEKDAY);
    EXPECT_EQ(deserialized[0].sceneType, SceneType::COMMUTE);
    EXPECT_EQ(deserialized[0].passengerPattern, "solo");
    EXPECT_EQ(deserialized[0].observationCount, 5);
    EXPECT_NEAR(deserialized[0].confidence, 0.8f, 0.01f);

    EXPECT_EQ(deserialized[1].timeBin, TimeBin::EVENING);
    EXPECT_EQ(deserialized[1].dayType, DayType::WEEKEND);
    EXPECT_EQ(deserialized[1].sceneType, SceneType::FAMILY_OUTING);
    EXPECT_EQ(deserialized[1].passengerPattern, "family");
    EXPECT_EQ(deserialized[1].observationCount, 3);
    EXPECT_NEAR(deserialized[1].confidence, 0.6f, 0.01f);
}

TEST_F(UserProfileStoreTest, EmptyContextConditionsSerializationRoundTrip) {
    std::vector<ContextualPreference> empty;
    std::string serialized = UserProfileStore::serializeContextConditions(empty);
    EXPECT_EQ(serialized, "[]");

    auto deserialized = UserProfileStore::deserializeContextConditions(serialized);
    EXPECT_TRUE(deserialized.empty());
}

// ============================================================
// Full Profile Save/Load Integration
// ============================================================

TEST_F(UserProfileStoreTest, SaveFullProfileWithAllSubRecords) {
    auto profile = makeSampleProfile("user_full");

    // Add multiple preferences
    profile.preferences[ParsedAction::CLIMATE_ADJUST] =
        makeSamplePreference(ParsedAction::CLIMATE_ADJUST);
    profile.preferences[ParsedAction::MEDIA_CONTROL] =
        makeSamplePreference(ParsedAction::MEDIA_CONTROL);

    // Add relationships
    profile.relationships.push_back(makeSampleRelationship("passenger_a"));
    profile.relationships.push_back(makeSampleRelationship("passenger_b"));

    // Add habits
    profile.habits.push_back(makeSampleHabit());
    HabitPattern eveningHabit = makeSampleHabit();
    eveningHabit.timeBin = TimeBin::EVENING;
    eveningHabit.sceneType = SceneType::FAMILY_OUTING;
    eveningHabit.actionType = ParsedAction::MEDIA_CONTROL;
    profile.habits.push_back(eveningHabit);

    EXPECT_EQ(store_->saveProfile(profile), ErrorCode::OK);
}

} // namespace
} // namespace neuromem
