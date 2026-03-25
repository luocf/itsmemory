#include <gtest/gtest.h>

#include <cstdio>
#include <fstream>
#include <string>

#include "common/config.h"

namespace neuromem {
namespace {

class ConfigUserProfileTest : public ::testing::Test {
protected:
    void SetUp() override {
        tempConfigPath_ = "/tmp/neuromem_test_config_" +
            std::to_string(reinterpret_cast<uintptr_t>(this)) + ".conf";
    }

    void TearDown() override {
        std::remove(tempConfigPath_.c_str());
    }

    // Write a config file with the given content
    void writeConfigFile(const std::string& content) {
        std::ofstream file(tempConfigPath_);
        ASSERT_TRUE(file.is_open());
        file << content;
        file.close();
    }

    std::string tempConfigPath_;
};

// ============================================================
// Default Values Tests
// ============================================================

TEST_F(ConfigUserProfileTest, DefaultValuesAreCorrect) {
    Config config;
    EXPECT_FLOAT_EQ(config.userProfile.preferenceLearnRate, 0.3f);
    EXPECT_FLOAT_EQ(config.userProfile.habitDecayDaily, 0.005f);
    EXPECT_FLOAT_EQ(config.userProfile.habitRemoveThreshold, 0.05f);
    EXPECT_FLOAT_EQ(config.userProfile.habitWeakThreshold, 0.2f);
    EXPECT_EQ(config.userProfile.maxRelationships, 20);
    EXPECT_EQ(config.userProfile.relationshipExpiryDays, 180);
    EXPECT_EQ(config.userProfile.maxHabitsPerUser, 50);
    EXPECT_EQ(config.userProfile.profileCacheSize, 10);
    EXPECT_FLOAT_EQ(config.userProfile.conflictFreezeHours, 24.0f);
    EXPECT_EQ(config.userProfile.maxConflictsBeforeFreeze, 5);
    EXPECT_FLOAT_EQ(config.userProfile.preferenceEvolutionRatio, 0.3f);
    EXPECT_FLOAT_EQ(config.userProfile.initialConfidenceScale, 0.5f);
    EXPECT_FLOAT_EQ(config.userProfile.evolutionConfidenceScale, 0.6f);
    EXPECT_FLOAT_EQ(config.userProfile.carPreferenceBoost, 1.2f);
}

// ============================================================
// Config File Parsing Tests
// ============================================================

TEST_F(ConfigUserProfileTest, ParsesAllUserProfileFields) {
    writeConfigFile(R"(
[general]
service_port = 50051
data_dir = /tmp/neuromem_test

[user_profile]
preference_learn_rate = 0.4
habit_decay_daily = 0.01
habit_remove_threshold = 0.1
habit_weak_threshold = 0.3
max_relationships = 30
relationship_expiry_days = 90
max_habits_per_user = 100
profile_cache_size = 20
conflict_freeze_hours = 48.0
max_conflicts_before_freeze = 10
preference_evolution_ratio = 0.5
initial_confidence_scale = 0.6
evolution_confidence_scale = 0.7
car_preference_boost = 1.5
)");

    Config config = loadConfig(tempConfigPath_);

    EXPECT_FLOAT_EQ(config.userProfile.preferenceLearnRate, 0.4f);
    EXPECT_FLOAT_EQ(config.userProfile.habitDecayDaily, 0.01f);
    EXPECT_FLOAT_EQ(config.userProfile.habitRemoveThreshold, 0.1f);
    EXPECT_FLOAT_EQ(config.userProfile.habitWeakThreshold, 0.3f);
    EXPECT_EQ(config.userProfile.maxRelationships, 30);
    EXPECT_EQ(config.userProfile.relationshipExpiryDays, 90);
    EXPECT_EQ(config.userProfile.maxHabitsPerUser, 100);
    EXPECT_EQ(config.userProfile.profileCacheSize, 20);
    EXPECT_FLOAT_EQ(config.userProfile.conflictFreezeHours, 48.0f);
    EXPECT_EQ(config.userProfile.maxConflictsBeforeFreeze, 10);
    EXPECT_FLOAT_EQ(config.userProfile.preferenceEvolutionRatio, 0.5f);
    EXPECT_FLOAT_EQ(config.userProfile.initialConfidenceScale, 0.6f);
    EXPECT_FLOAT_EQ(config.userProfile.evolutionConfidenceScale, 0.7f);
    EXPECT_FLOAT_EQ(config.userProfile.carPreferenceBoost, 1.5f);
}

TEST_F(ConfigUserProfileTest, MissingUserProfileSectionUsesDefaults) {
    writeConfigFile(R"(
[general]
service_port = 50051
data_dir = /tmp/neuromem_test
)");

    Config config = loadConfig(tempConfigPath_);

    // All user_profile fields should have default values
    EXPECT_FLOAT_EQ(config.userProfile.preferenceLearnRate, 0.3f);
    EXPECT_FLOAT_EQ(config.userProfile.habitDecayDaily, 0.005f);
    EXPECT_EQ(config.userProfile.maxRelationships, 20);
    EXPECT_FLOAT_EQ(config.userProfile.carPreferenceBoost, 1.2f);
}

TEST_F(ConfigUserProfileTest, PartialUserProfileSectionUsesDefaultsForMissing) {
    writeConfigFile(R"(
[general]
service_port = 50051

[user_profile]
preference_learn_rate = 0.5
car_preference_boost = 1.8
)");

    Config config = loadConfig(tempConfigPath_);

    // Specified values should be parsed
    EXPECT_FLOAT_EQ(config.userProfile.preferenceLearnRate, 0.5f);
    EXPECT_FLOAT_EQ(config.userProfile.carPreferenceBoost, 1.8f);

    // Unspecified values should use defaults
    EXPECT_FLOAT_EQ(config.userProfile.habitDecayDaily, 0.005f);
    EXPECT_EQ(config.userProfile.maxRelationships, 20);
    EXPECT_EQ(config.userProfile.profileCacheSize, 10);
}

TEST_F(ConfigUserProfileTest, InvalidValuesUseDefaults) {
    writeConfigFile(R"(
[general]
service_port = 50051

[user_profile]
preference_learn_rate = not_a_number
max_relationships = invalid
)");

    Config config = loadConfig(tempConfigPath_);

    // Invalid values should fall back to defaults
    EXPECT_FLOAT_EQ(config.userProfile.preferenceLearnRate, 0.3f);
    EXPECT_EQ(config.userProfile.maxRelationships, 20);
}

// ============================================================
// loadConfigWithDefaults Tests
// ============================================================

TEST_F(ConfigUserProfileTest, LoadConfigWithDefaultsHasCorrectUserProfile) {
    Config config = loadConfigWithDefaults();

    EXPECT_FLOAT_EQ(config.userProfile.preferenceLearnRate, 0.3f);
    EXPECT_FLOAT_EQ(config.userProfile.carPreferenceBoost, 1.2f);
    EXPECT_EQ(config.userProfile.profileCacheSize, 10);
}

// ============================================================
// Boundary Value Tests
// ============================================================

TEST_F(ConfigUserProfileTest, ZeroValuesAreParsedCorrectly) {
    writeConfigFile(R"(
[general]
service_port = 50051

[user_profile]
preference_learn_rate = 0.0
habit_decay_daily = 0.0
max_relationships = 0
)");

    Config config = loadConfig(tempConfigPath_);

    EXPECT_FLOAT_EQ(config.userProfile.preferenceLearnRate, 0.0f);
    EXPECT_FLOAT_EQ(config.userProfile.habitDecayDaily, 0.0f);
    EXPECT_EQ(config.userProfile.maxRelationships, 0);
}

TEST_F(ConfigUserProfileTest, LargeValuesAreParsedCorrectly) {
    writeConfigFile(R"(
[general]
service_port = 50051

[user_profile]
max_relationships = 1000
max_habits_per_user = 5000
profile_cache_size = 100
)");

    Config config = loadConfig(tempConfigPath_);

    EXPECT_EQ(config.userProfile.maxRelationships, 1000);
    EXPECT_EQ(config.userProfile.maxHabitsPerUser, 5000);
    EXPECT_EQ(config.userProfile.profileCacheSize, 100);
}

// ============================================================
// Integration with Other Sections
// ============================================================

TEST_F(ConfigUserProfileTest, UserProfileDoesNotAffectOtherSections) {
    writeConfigFile(R"(
[general]
service_port = 12345
data_dir = /tmp/test_data

[car_retrieval]
fingerprint_weight = 0.5

[user_profile]
car_preference_boost = 2.0
)");

    Config config = loadConfig(tempConfigPath_);

    // user_profile section should be independent
    EXPECT_EQ(config.general.servicePort, 12345);
    EXPECT_FLOAT_EQ(config.carRetrieval.fingerprintWeight, 0.5f);
    EXPECT_FLOAT_EQ(config.userProfile.carPreferenceBoost, 2.0f);
}

} // namespace
} // namespace neuromem
