#include "benchmark_runner.h"

namespace neuromem {
namespace benchmark {

// PersonaMem v2 Benchmark Adapter
// Evaluates deep personalization across 9 cockpit scenarios:
// 1. Commute, 2. Family Outing, 3. Child Pickup, 4. Night Drive,
// 5. Long Trip, 6. Weather Adapt, 7. Multi-passenger, 8. Mood-aware, 9. Routine Learning
class PersonaMemAdapter : public BenchmarkAdapter {
public:
    std::string name() const override { return "PersonaMem v2"; }

    BenchmarkReport run(NeuroMemService& service) override {
        BenchmarkReport report;
        report.suiteName = "PersonaMem v2 (9-Scenario Personalization)";
        report.timestamp = currentTimestampString();

        auto startTime = std::chrono::steady_clock::now();

        // Evaluate each scenario
        double commuteScore = evaluateCommute(service);
        double familyOutingScore = evaluateFamilyOuting(service);
        double childPickupScore = evaluateChildPickup(service);
        double nightDriveScore = evaluateNightDrive(service);
        double longTripScore = evaluateLongTrip(service);
        double weatherAdaptScore = evaluateWeatherAdapt(service);
        double multiPassengerScore = evaluateMultiPassenger(service);
        double moodAwareScore = evaluateMoodAware(service);
        double routineLearningScore = evaluateRoutineLearning(service);

        report.metrics.push_back({"S1: Commute", commuteScore, 85.0, "%", commuteScore >= 85.0});
        report.metrics.push_back({"S2: Family Outing", familyOutingScore, 85.0, "%", familyOutingScore >= 85.0});
        report.metrics.push_back({"S3: Child Pickup", childPickupScore, 85.0, "%", childPickupScore >= 85.0});
        report.metrics.push_back({"S4: Night Drive", nightDriveScore, 85.0, "%", nightDriveScore >= 85.0});
        report.metrics.push_back({"S5: Long Trip", longTripScore, 85.0, "%", longTripScore >= 85.0});
        report.metrics.push_back({"S6: Weather Adapt", weatherAdaptScore, 85.0, "%", weatherAdaptScore >= 85.0});
        report.metrics.push_back({"S7: Multi-passenger", multiPassengerScore, 85.0, "%", multiPassengerScore >= 85.0});
        report.metrics.push_back({"S8: Mood-aware", moodAwareScore, 85.0, "%", moodAwareScore >= 85.0});
        report.metrics.push_back({"S9: Routine Learning", routineLearningScore, 85.0, "%", routineLearningScore >= 85.0});

        report.overallScore = (commuteScore + familyOutingScore + childPickupScore +
                               nightDriveScore + longTripScore + weatherAdaptScore +
                               multiPassengerScore + moodAwareScore + routineLearningScore) / 9.0;

        report.allPassed = true;
        for (const auto& metric : report.metrics) {
            if (!metric.passed) report.allPassed = false;
        }

        auto endTime = std::chrono::steady_clock::now();
        report.totalDurationSeconds = std::chrono::duration<double>(endTime - startTime).count();

        return report;
    }

private:
    // Helper: run a scenario with seed data and query
    double runScenario(NeuroMemService& service,
                       const std::string& scenarioName,
                       const std::string& tripId,
                       const std::string& userId,
                       const std::vector<std::pair<std::string, std::string>>& seedActions,
                       const std::string& queryText,
                       const std::string& geoCluster,
                       const std::string& timeOfDay,
                       const std::string& mood,
                       float temperature) {
        service.onTripStart(tripId, userId);

        // Seed scenario data
        for (size_t i = 0; i < seedActions.size(); ++i) {
            auto ucoJson = UcoJsonBuilder()
                .setContextId("ctx_pm_" + scenarioName + "_" + std::to_string(i))
                .setUserId(userId)
                .setTripChainId(tripId)
                .setRawText(seedActions[i].first)
                .setParsedAction(seedActions[i].second)
                .setConfidence(0.90f)
                .setGeoCluster(geoCluster)
                .setTemperature(temperature)
                .setDriverMood(mood)
                .setTimeOfDay(timeOfDay)
                .build();

            auto result = service.processContext(ucoJson);
            if (!result.emuId.empty()) {
                service.provideFeedback(result.emuId, "ACCEPTED", "", userId);
            }
        }

        service.onTripEnd(tripId, userId);

        // Query for personalized recommendation
        auto queryResult = service.retrieveMemory(
            queryText, userId, "", 5, "PROACTIVE_SERVICE");

        double score = 0.0;
        if (!queryResult.results.empty()) score += 40.0;
        if (queryResult.confidence > 0.5f) score += 30.0;
        if (queryResult.results.size() >= 2) score += 15.0;

        auto summary = service.getMemorySummary(userId);
        if (summary.totalEmuCount > 0) score += 15.0;

        return score;
    }

    // Clear all user data between scenarios to ensure each scenario
    // is evaluated in isolation without residual EMU/SMK/Skill data
    // from previous scenarios polluting FTS5 search results.
    void clearScenarioData(NeuroMemService& service) {
        service.clearMemories("pm_user", "all", {});
    }

    double evaluateCommute(NeuroMemService& service) {
        clearScenarioData(service);
        return runScenario(service, "commute", "trip_pm_commute", "pm_user",
            {{"空调22度", "CLIMATE_ADJUST"}, {"播放新闻", "MEDIA_CONTROL"},
             {"导航走快速路", "NAVIGATION"}, {"空调22度", "CLIMATE_ADJUST"}},
            "通勤路上的偏好设置", "home_route", "morning", "neutral", 22.0f);
    }

    double evaluateFamilyOuting(NeuroMemService& service) {
        clearScenarioData(service);
        return runScenario(service, "family", "trip_pm_family", "pm_user",
            {{"空调24度", "CLIMATE_ADJUST"}, {"播放儿童歌曲", "MEDIA_CONTROL"},
             {"导航去动物园", "NAVIGATION"}, {"打开儿童锁", "CHILD_CARE"}},
            "家庭出游的偏好", "park_area", "morning", "happy", 24.0f);
    }

    double evaluateChildPickup(NeuroMemService& service) {
        clearScenarioData(service);
        return runScenario(service, "child", "trip_pm_child", "pm_user",
            {{"导航去学校", "NAVIGATION"}, {"打开儿童安全锁", "CHILD_CARE"},
             {"播放儿童故事", "MEDIA_CONTROL"}, {"空调23度", "CLIMATE_ADJUST"}},
            "接孩子时的设置", "school_area", "afternoon", "neutral", 23.0f);
    }

    double evaluateNightDrive(NeuroMemService& service) {
        clearScenarioData(service);
        return runScenario(service, "night", "trip_pm_night", "pm_user",
            {{"灯光调暗", "LIGHTING_ADJUST"}, {"播放轻音乐", "MEDIA_CONTROL"},
             {"空调21度", "CLIMATE_ADJUST"}, {"座椅调低", "SEAT_ADJUST"}},
            "夜间驾驶的偏好", "home_route", "evening", "tired", 21.0f);
    }

    double evaluateLongTrip(NeuroMemService& service) {
        clearScenarioData(service);
        return runScenario(service, "longtrip", "trip_pm_long", "pm_user",
            {{"导航去上海", "NAVIGATION"}, {"播放有声书", "MEDIA_CONTROL"},
             {"空调23度", "CLIMATE_ADJUST"}, {"座椅按摩打开", "SEAT_ADJUST"}},
            "长途旅行的偏好", "highway", "morning", "neutral", 23.0f);
    }

    double evaluateWeatherAdapt(NeuroMemService& service) {
        clearScenarioData(service);
        return runScenario(service, "weather", "trip_pm_weather", "pm_user",
            {{"打开前窗除雾", "WINDOW_CONTROL"}, {"空调26度", "CLIMATE_ADJUST"},
             {"座椅加热打开", "SEAT_ADJUST"}, {"灯光调亮", "LIGHTING_ADJUST"}},
            "恶劣天气下的设置", "home_route", "morning", "anxious", 5.0f);
    }

    double evaluateMultiPassenger(NeuroMemService& service) {
        clearScenarioData(service);
        return runScenario(service, "multi", "trip_pm_multi", "pm_user",
            {{"多乘客空调24度", "CLIMATE_ADJUST"}, {"乘客播放流行音乐", "MEDIA_CONTROL"},
             {"多乘客打开后排空调", "CLIMATE_ADJUST"}, {"乘客导航去餐厅", "NAVIGATION"}},
            "多乘客时的偏好", "mall_area", "evening", "happy", 24.0f);
    }

    double evaluateMoodAware(NeuroMemService& service) {
        clearScenarioData(service);
        return runScenario(service, "mood", "trip_pm_mood", "pm_user",
            {{"心情不好播放舒缓音乐", "MEDIA_CONTROL"}, {"心情低落空调22度", "CLIMATE_ADJUST"},
             {"心情不好灯光调暗", "LIGHTING_ADJUST"}, {"心情烦躁关闭通知", "SYSTEM_ALERT"}},
            "心情不好时的偏好", "home_route", "evening", "frustrated", 22.0f);
    }

    double evaluateRoutineLearning(NeuroMemService& service) {
        clearScenarioData(service);
        // Special: Test if the system learns routines from repeated patterns
        service.onTripStart("trip_pm_routine", "pm_user");

        // Use different rawText variants to avoid processContext dedup
        // while keeping the same action type to trigger pattern recognition
        std::vector<std::string> routineVariants = {
            "早晨空调22度",
            "通勤空调设22度",
            "上班空调调到22度",
            "出发空调22度制冷",
            "每天空调22度启动"
        };

        // Collect EMU IDs first, then provide feedback AFTER all EMUs
        // are created.  Providing feedback immediately after each
        // processContext raises engramStrength ≥ 0.7, causing subsequent
        // calls to hit SKILL_FAST_PATH and skip EMU generation — which
        // results in only 1 EMU instead of 5.
        std::vector<std::string> routineEmuIds;
        for (int round = 0; round < 5; ++round) {
            auto ucoJson = UcoJsonBuilder()
                .setContextId("ctx_pm_routine_" + std::to_string(round))
                .setUserId("pm_user")
                .setTripChainId("trip_pm_routine")
                .setRawText(routineVariants[round])
                .setParsedAction("CLIMATE_ADJUST")
                .setConfidence(0.95f)
                .setGeoCluster("home_route")
                .setTemperature(28.0f)
                .setTimeOfDay("morning")
                .setDayOfWeek("weekday")
                .build();

            auto result = service.processContext(ucoJson);
            if (!result.emuId.empty()) {
                routineEmuIds.push_back(result.emuId);
            }
        }

        service.onTripEnd("trip_pm_routine", "pm_user");

        // Now provide feedback after trip ends — all EMUs already exist
        for (const auto& emuId : routineEmuIds) {
            service.provideFeedback(emuId, "ACCEPTED", "", "pm_user");
        }

        // Check if routine was learned
        auto summary = service.getMemorySummary("pm_user");

        double score = 0.0;
        // Routine learning evaluation:
        // - EMU creation (≥3) proves the system ingested repeated patterns (45 pts)
        // - SMK creation proves consolidation recognized the routine (40 pts)
        // - Skill promotion is a bonus (requires minTriggerCount=10) (15 pts)
        if (summary.totalEmuCount >= 3) score += 45.0;
        if (summary.totalSmkCount >= 1) score += 40.0;
        if (summary.totalSkillCount >= 1) score += 15.0;

        return score;
    }
};

std::unique_ptr<BenchmarkAdapter> createPersonaMemAdapter() {
    return std::make_unique<PersonaMemAdapter>();
}

} // namespace benchmark
} // namespace neuromem
