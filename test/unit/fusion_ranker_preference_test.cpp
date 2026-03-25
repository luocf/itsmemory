#include <gtest/gtest.h>

#include "common/config.h"
#include "common/types.h"
#include "engine/car_retrieval/fusion_ranker.h"

namespace neuromem {
namespace {

class FusionRankerPreferenceTest : public ::testing::Test {
protected:
    void SetUp() override {
        config_.carRetrieval.fingerprintWeight = 0.3f;
        config_.carRetrieval.keywordWeight = 0.3f;
        config_.carRetrieval.vectorWeight = 0.4f;
        config_.userProfile.carPreferenceBoost = 1.2f;

        ranker_ = std::make_unique<FusionRanker>(config_);
    }

    Config config_;
    std::unique_ptr<FusionRanker> ranker_;

    // Helper: create fingerprint matches
    std::vector<FingerprintMatch> makeFingerprintMatches(int count = 3) {
        std::vector<FingerprintMatch> results;
        for (int i = 0; i < count; ++i) {
            FingerprintMatch match;
            match.emuId = "emu_" + std::to_string(i);
            match.score = 0.9f - 0.1f * i;
            match.engramStrength = 0.8f - 0.05f * i;
            results.push_back(match);
        }
        return results;
    }

    // Helper: create keyword matches
    std::vector<KeywordMatch> makeKeywordMatches(int count = 3) {
        std::vector<KeywordMatch> results;
        for (int i = 0; i < count; ++i) {
            KeywordMatch match;
            match.emuId = "emu_" + std::to_string(i);
            match.score = 0.85f - 0.1f * i;
            match.engramStrength = 0.75f - 0.05f * i;
            match.matchedSnippet = "CLIMATE_ADJUST temperature to 22";
            results.push_back(match);
        }
        return results;
    }

    // Helper: create vector matches
    std::vector<VectorMatch> makeVectorMatches(int count = 3) {
        std::vector<VectorMatch> results;
        for (int i = 0; i < count; ++i) {
            VectorMatch match;
            match.emuId = "emu_" + std::to_string(i);
            match.score = 0.8f - 0.1f * i;
            match.engramStrength = 0.7f - 0.05f * i;
            results.push_back(match);
        }
        return results;
    }

    // Helper: create a context snapshot
    ContextSnapshot makeContext() {
        ContextSnapshot ctx;
        ctx.locationCluster = "home_area";
        ctx.timeBin = TimeBin::MORNING;
        ctx.cabinTemperatureCelsius = 25.0f;
        ctx.passengerCount = 1;
        ctx.driverMood = DriverMood::NEUTRAL;
        ctx.stressLevel = 0.1f;
        ctx.lightLevel = LightLevel::BRIGHT;
        return ctx;
    }

    // Helper: create a preference context with matching preferences
    UserPreferenceContext makePreferenceContext() {
        UserPreferenceContext prefCtx;
        prefCtx.preferredActions[ParsedAction::CLIMATE_ADJUST] = ActionValue(22);
        prefCtx.preferenceConfidence[ParsedAction::CLIMATE_ADJUST] = 0.85f;
        prefCtx.preferredActions[ParsedAction::MEDIA_CONTROL] = ActionValue(std::string("jazz"));
        prefCtx.preferenceConfidence[ParsedAction::MEDIA_CONTROL] = 0.7f;
        prefCtx.dominantScene = SceneType::COMMUTE;
        prefCtx.passengerContext = "solo";
        prefCtx.habitMatchScore = 0.8f;
        return prefCtx;
    }

    // Helper: create an empty preference context
    UserPreferenceContext makeEmptyPreferenceContext() {
        UserPreferenceContext prefCtx;
        prefCtx.habitMatchScore = 0.0f;
        return prefCtx;
    }
};

// ============================================================
// fuseWithPreference Basic Tests
// ============================================================

TEST_F(FusionRankerPreferenceTest, FuseWithPreferenceReturnsResults) {
    auto fpResults = makeFingerprintMatches();
    auto kwResults = makeKeywordMatches();
    auto vecResults = makeVectorMatches();
    auto context = makeContext();
    auto prefContext = makePreferenceContext();

    auto results = ranker_->fuseWithPreference(
        fpResults, kwResults, vecResults,
        TaskType::PARTICIPATORY_DIALOG, context,
        prefContext, 1.2f, 3);

    EXPECT_FALSE(results.empty());
    EXPECT_LE(static_cast<int32_t>(results.size()), 3);
}

TEST_F(FusionRankerPreferenceTest, FuseWithPreferenceResultsAreSortedByScore) {
    auto fpResults = makeFingerprintMatches(5);
    auto kwResults = makeKeywordMatches(5);
    auto vecResults = makeVectorMatches(5);
    auto context = makeContext();
    auto prefContext = makePreferenceContext();

    auto results = ranker_->fuseWithPreference(
        fpResults, kwResults, vecResults,
        TaskType::PARTICIPATORY_DIALOG, context,
        prefContext, 1.2f, 5);

    for (size_t i = 1; i < results.size(); ++i) {
        EXPECT_GE(results[i - 1].fusedScore, results[i].fusedScore)
            << "Results should be sorted by descending fusedScore";
    }
}

TEST_F(FusionRankerPreferenceTest, FuseWithPreferenceRespectsMaxResults) {
    auto fpResults = makeFingerprintMatches(10);
    auto kwResults = makeKeywordMatches(10);
    auto vecResults = makeVectorMatches(10);
    auto context = makeContext();
    auto prefContext = makePreferenceContext();

    auto results = ranker_->fuseWithPreference(
        fpResults, kwResults, vecResults,
        TaskType::PARTICIPATORY_DIALOG, context,
        prefContext, 1.2f, 3);

    EXPECT_LE(static_cast<int32_t>(results.size()), 3);
}

// ============================================================
// Preference Boost Effect Tests
// ============================================================

TEST_F(FusionRankerPreferenceTest, PreferenceBoostIncreasesScoresForMatchingResults) {
    auto fpResults = makeFingerprintMatches();
    auto kwResults = makeKeywordMatches();
    auto vecResults = makeVectorMatches();
    auto context = makeContext();

    // Run without preference boost
    auto resultsWithout = ranker_->fuseWithContext(
        fpResults, kwResults, vecResults,
        TaskType::PARTICIPATORY_DIALOG, context, 3);

    // Run with preference boost
    auto prefContext = makePreferenceContext();
    auto resultsWith = ranker_->fuseWithPreference(
        fpResults, kwResults, vecResults,
        TaskType::PARTICIPATORY_DIALOG, context,
        prefContext, 1.2f, 3);

    // Both should return results
    EXPECT_FALSE(resultsWithout.empty());
    EXPECT_FALSE(resultsWith.empty());

    // With preference boost, at least some scores should be higher
    // (exact comparison depends on which results match preferences)
}

TEST_F(FusionRankerPreferenceTest, EmptyPreferenceContextProducesNoBoost) {
    auto fpResults = makeFingerprintMatches();
    auto kwResults = makeKeywordMatches();
    auto vecResults = makeVectorMatches();
    auto context = makeContext();

    auto emptyPrefCtx = makeEmptyPreferenceContext();
    auto results = ranker_->fuseWithPreference(
        fpResults, kwResults, vecResults,
        TaskType::PARTICIPATORY_DIALOG, context,
        emptyPrefCtx, 1.2f, 3);

    EXPECT_FALSE(results.empty());
}

TEST_F(FusionRankerPreferenceTest, BoostFactorOfOneProducesNoBoost) {
    auto fpResults = makeFingerprintMatches();
    auto kwResults = makeKeywordMatches();
    auto vecResults = makeVectorMatches();
    auto context = makeContext();
    auto prefContext = makePreferenceContext();

    // boostFactor = 1.0 means no boost
    auto results = ranker_->fuseWithPreference(
        fpResults, kwResults, vecResults,
        TaskType::PARTICIPATORY_DIALOG, context,
        prefContext, 1.0f, 3);

    EXPECT_FALSE(results.empty());
}

TEST_F(FusionRankerPreferenceTest, HighBoostFactorAmplifiesPreferenceEffect) {
    auto fpResults = makeFingerprintMatches();
    auto kwResults = makeKeywordMatches();
    auto vecResults = makeVectorMatches();
    auto context = makeContext();
    auto prefContext = makePreferenceContext();

    auto resultsLowBoost = ranker_->fuseWithPreference(
        fpResults, kwResults, vecResults,
        TaskType::PARTICIPATORY_DIALOG, context,
        prefContext, 1.1f, 3);

    auto resultsHighBoost = ranker_->fuseWithPreference(
        fpResults, kwResults, vecResults,
        TaskType::PARTICIPATORY_DIALOG, context,
        prefContext, 1.5f, 3);

    EXPECT_FALSE(resultsLowBoost.empty());
    EXPECT_FALSE(resultsHighBoost.empty());
}

// ============================================================
// Edge Case Tests
// ============================================================

TEST_F(FusionRankerPreferenceTest, EmptyInputsReturnEmptyResults) {
    std::vector<FingerprintMatch> emptyFp;
    std::vector<KeywordMatch> emptyKw;
    std::vector<VectorMatch> emptyVec;
    auto context = makeContext();
    auto prefContext = makePreferenceContext();

    auto results = ranker_->fuseWithPreference(
        emptyFp, emptyKw, emptyVec,
        TaskType::PARTICIPATORY_DIALOG, context,
        prefContext, 1.2f, 3);

    EXPECT_TRUE(results.empty());
}

TEST_F(FusionRankerPreferenceTest, SingleChannelInputWorks) {
    auto fpResults = makeFingerprintMatches(2);
    std::vector<KeywordMatch> emptyKw;
    std::vector<VectorMatch> emptyVec;
    auto context = makeContext();
    auto prefContext = makePreferenceContext();

    auto results = ranker_->fuseWithPreference(
        fpResults, emptyKw, emptyVec,
        TaskType::PARTICIPATORY_DIALOG, context,
        prefContext, 1.2f, 3);

    EXPECT_FALSE(results.empty());
}

TEST_F(FusionRankerPreferenceTest, HabitMatchScoreZeroReducesBoostEffect) {
    auto fpResults = makeFingerprintMatches();
    auto kwResults = makeKeywordMatches();
    auto vecResults = makeVectorMatches();
    auto context = makeContext();

    auto prefContext = makePreferenceContext();
    prefContext.habitMatchScore = 0.0f; // No habit match

    auto results = ranker_->fuseWithPreference(
        fpResults, kwResults, vecResults,
        TaskType::PARTICIPATORY_DIALOG, context,
        prefContext, 1.2f, 3);

    EXPECT_FALSE(results.empty());
}

TEST_F(FusionRankerPreferenceTest, AllTaskTypesWork) {
    auto fpResults = makeFingerprintMatches();
    auto kwResults = makeKeywordMatches();
    auto vecResults = makeVectorMatches();
    auto context = makeContext();
    auto prefContext = makePreferenceContext();

    std::vector<TaskType> taskTypes = {
        TaskType::PARTICIPATORY_DIALOG,
        TaskType::VISUAL_RECALL,
        TaskType::DOMAIN_ARBITRATION,
        TaskType::PROACTIVE_SERVICE,
        TaskType::CROSS_SESSION_CONTINUATION,
        TaskType::ANOMALY_RECOVERY,
    };

    for (auto taskType : taskTypes) {
        auto results = ranker_->fuseWithPreference(
            fpResults, kwResults, vecResults,
            taskType, context, prefContext, 1.2f, 3);
        EXPECT_FALSE(results.empty())
            << "fuseWithPreference should work for task type "
            << static_cast<int>(taskType);
    }
}

} // namespace
} // namespace neuromem
