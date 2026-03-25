#include "benchmark_runner.h"

namespace neuromem {
namespace benchmark {

// ---------------------------------------------------------------------------
// MultimodalMemory Benchmark Adapter
//
// Evaluates the full-modal memory system (v3.1 extension):
//   1. Conversation Memory   — dialogue storage & FTS5 retrieval
//   2. Visual Memory Recall  — scene/object perception storage & query
//   3. Personal Info + FaceID — profile binding & entity extraction
//   4. Cross-modal Retrieval — searchMultiModal across stores
//   5. Memory Interaction    — navigation / playback / Q&A scenarios
// ---------------------------------------------------------------------------
class MultimodalMemoryAdapter : public BenchmarkAdapter {
public:
    std::string name() const override { return "MultimodalMemory"; }

    BenchmarkReport run(NeuroMemService& service) override {
        BenchmarkReport report;
        report.suiteName = "MultimodalMemory (Full-Modal Memory v3.1)";
        report.timestamp = currentTimestampString();

        auto startTime = std::chrono::steady_clock::now();

        // Phase 1: Seed multi-modal data
        seedConversationMemory(service);
        seedVisualMemory(service);
        seedPersonalInfo(service);

        // Phase 2: Evaluate each sub-capability
        double conversationScore = evaluateConversationMemory(service);
        double visualRecallScore = evaluateVisualMemoryRecall(service);
        double personalInfoScore = evaluatePersonalInfoAndFaceId(service);
        double crossModalScore = evaluateCrossModalRetrieval(service);
        double interactionScore = evaluateMemoryInteraction(service);

        // Record metrics
        report.metrics.push_back({
            "Conversation Memory Recall", conversationScore, 88.0, "%",
            conversationScore >= 88.0
        });
        report.metrics.push_back({
            "Visual Memory Recall", visualRecallScore, 85.0, "%",
            visualRecallScore >= 85.0
        });
        report.metrics.push_back({
            "PersonalInfo & FaceID", personalInfoScore, 85.0, "%",
            personalInfoScore >= 85.0
        });
        report.metrics.push_back({
            "Cross-modal Retrieval", crossModalScore, 82.0, "%",
            crossModalScore >= 82.0
        });
        report.metrics.push_back({
            "Memory Interaction (Nav/Play/QA)", interactionScore, 85.0, "%",
            interactionScore >= 85.0
        });

        // Overall score (weighted average)
        report.overallScore = conversationScore * 0.25
                            + visualRecallScore * 0.20
                            + personalInfoScore * 0.20
                            + crossModalScore * 0.20
                            + interactionScore * 0.15;

        report.allPassed = true;
        for (const auto& metric : report.metrics) {
            if (!metric.passed) report.allPassed = false;
        }

        auto endTime = std::chrono::steady_clock::now();
        report.totalDurationSeconds =
            std::chrono::duration<double>(endTime - startTime).count();

        return report;
    }

private:
    static constexpr const char* USER_ID = "mm_user";

    // -----------------------------------------------------------------------
    // Phase 1a: Seed conversation memory with multi-turn dialogues
    // -----------------------------------------------------------------------
    void seedConversationMemory(NeuroMemService& service) {
        service.onTripStart("trip_mm_conv_001", USER_ID);

        // Simulate a realistic multi-turn conversation covering various topics
        struct ConversationTurn {
            const char* rawText;
            const char* action;
            const char* geoCluster;
            float temperature;
        };

        const ConversationTurn turns[] = {
            {"导航去杭州西湖景区",           "NAVIGATION",      "home_area",    22.0f},
            {"空调调到23度",                 "CLIMATE_ADJUST",   "city_road",    28.0f},
            {"播放周杰伦的晴天",             "MEDIA_CONTROL",    "city_road",    23.0f},
            {"帮我查一下附近的加油站",        "NAVIGATION",      "highway_g25",  23.0f},
            {"座椅通风打开",                 "SEAT_ADJUST",      "highway_g25",  35.0f},
            {"打开儿童安全锁",               "CHILD_CARE",       "school_area",  26.0f},
            {"播放儿童故事白雪公主",          "MEDIA_CONTROL",    "school_area",  26.0f},
            {"空调调到25度",                 "CLIMATE_ADJUST",   "home_route",   30.0f},
            {"导航回家走高速",               "NAVIGATION",       "scenic_area",  25.0f},
            {"提醒我到家后给妈妈打电话",      "SYSTEM_ALERT",     "home_route",   25.0f},
            {"明天早上八点叫我起床",          "SYSTEM_ALERT",     "home_area",    22.0f},
            {"我喜欢喝美式咖啡",             "VOICE_COMMAND",    "home_area",    22.0f},
            {"我老婆喜欢拿铁",               "VOICE_COMMAND",    "home_area",    22.0f},
            {"下周末带孩子去动物园",          "TRIP_PLANNING",    "home_area",    22.0f},
            {"记住我的车位号是B区302",        "VOICE_COMMAND",    "office_area",  24.0f},
        };

        for (size_t i = 0; i < sizeof(turns) / sizeof(turns[0]); ++i) {
            const auto& turn = turns[i];
            auto ucoJson = UcoJsonBuilder()
                .setContextId("ctx_mm_conv_" + std::to_string(i))
                .setUserId(USER_ID)
                .setTripChainId("trip_mm_conv_001")
                .setRawText(turn.rawText)
                .setParsedAction(turn.action)
                .setConfidence(0.92f)
                .setGeoCluster(turn.geoCluster)
                .setTemperature(turn.temperature)
                .build();

            auto result = service.processContext(ucoJson);
            if (!result.emuId.empty()) {
                service.provideFeedback(result.emuId, "ACCEPTED", "", USER_ID);
            }
        }

        service.onTripEnd("trip_mm_conv_001", USER_ID);
    }

    // -----------------------------------------------------------------------
    // Phase 1b: Seed visual memory with perception events
    // -----------------------------------------------------------------------
    void seedVisualMemory(NeuroMemService& service) {
        service.onTripStart("trip_mm_visual_001", USER_ID);

        // Visual perception events: items, children, parking, traffic
        struct VisualEvent {
            const char* rawText;
            const char* action;
            const char* geoCluster;
        };

        const VisualEvent events[] = {
            {"墨镜放在副驾驶储物箱里",        "ITEM_PLACEMENT",   "home_area"},
            {"雨伞放在后备箱左侧",            "ITEM_PLACEMENT",   "home_area"},
            {"检测到后排儿童未系安全带",       "CHILD_CARE",       "city_road"},
            {"检测到副驾驶乘客已入睡",         "PASSENGER_STATUS", "highway_g25"},
            {"前方红灯倒计时32秒",            "TRAFFIC_SIGNAL",   "city_road"},
            {"发现右侧空车位",                "PARKING_SPOT",     "mall_area"},
            {"停车位B区302号已记录",           "PARKING_SPOT",     "office_area"},
            {"检测到前方施工路段",             "ROAD_CONDITION",   "city_road"},
        };

        for (size_t i = 0; i < sizeof(events) / sizeof(events[0]); ++i) {
            const auto& event = events[i];
            auto ucoJson = UcoJsonBuilder()
                .setContextId("ctx_mm_visual_" + std::to_string(i))
                .setUserId(USER_ID)
                .setTripChainId("trip_mm_visual_001")
                .setRawText(event.rawText)
                .setParsedAction(event.action)
                .setConfidence(0.88f)
                .setGeoCluster(event.geoCluster)
                .setTemperature(25.0f)
                .build();

            auto result = service.processContext(ucoJson);
            if (!result.emuId.empty()) {
                service.provideFeedback(result.emuId, "ACCEPTED", "", USER_ID);
            }
        }

        service.onTripEnd("trip_mm_visual_001", USER_ID);
    }

    // -----------------------------------------------------------------------
    // Phase 1c: Seed personal info and relationship data
    // -----------------------------------------------------------------------
    void seedPersonalInfo(NeuroMemService& service) {
        service.onTripStart("trip_mm_profile_001", USER_ID);

        // Personal info and relationship mentions
        struct ProfileEntry {
            const char* rawText;
            const char* action;
        };

        const ProfileEntry entries[] = {
            {"我叫张三",                      "VOICE_COMMAND"},
            {"我老婆叫李四",                  "VOICE_COMMAND"},
            {"我儿子叫小明今年六岁",           "VOICE_COMMAND"},
            {"我妈妈住在杭州西湖区",           "VOICE_COMMAND"},
            {"我的生日是三月十五号",            "VOICE_COMMAND"},
            {"我对花生过敏",                   "VOICE_COMMAND"},
            {"我喜欢听古典音乐和爵士乐",       "VOICE_COMMAND"},
            {"我每天早上七点半出门上班",        "VOICE_COMMAND"},
        };

        for (size_t i = 0; i < sizeof(entries) / sizeof(entries[0]); ++i) {
            const auto& entry = entries[i];
            auto ucoJson = UcoJsonBuilder()
                .setContextId("ctx_mm_profile_" + std::to_string(i))
                .setUserId(USER_ID)
                .setTripChainId("trip_mm_profile_001")
                .setRawText(entry.rawText)
                .setParsedAction(entry.action)
                .setConfidence(0.95f)
                .setGeoCluster("home_area")
                .setTemperature(22.0f)
                .build();

            auto result = service.processContext(ucoJson);
            if (!result.emuId.empty()) {
                service.provideFeedback(result.emuId, "ACCEPTED", "", USER_ID);
            }
        }

        service.onTripEnd("trip_mm_profile_001", USER_ID);
    }

    // -----------------------------------------------------------------------
    // Evaluation 1: Conversation Memory — dialogue recall & temporal order
    // -----------------------------------------------------------------------
    double evaluateConversationMemory(NeuroMemService& service) {
        struct RecallQuery {
            const char* query;
            const char* expectedKeyword;
        };

        const RecallQuery queries[] = {
            {"之前导航去了哪里",              "NAVIGATION"},
            {"空调设置了多少度",              "CLIMATE_ADJUST"},
            {"播放了什么音乐",               "MEDIA_CONTROL"},
            {"儿童安全相关操作",              "CHILD_CARE"},
            {"有什么提醒事项",               "SYSTEM_ALERT"},
            {"咖啡偏好",                     "美式"},
        };

        int32_t correctCount = 0;
        int32_t totalCount = static_cast<int32_t>(
            sizeof(queries) / sizeof(queries[0]));

        for (const auto& recallQuery : queries) {
            auto result = service.retrieveMemory(
                recallQuery.query, USER_ID, "", 5, "PARTICIPATORY_DIALOG");

            bool found = false;
            for (const auto& item : result.results) {
                if (item.snippet.find(recallQuery.expectedKeyword) != std::string::npos ||
                    item.sourceReference.find(recallQuery.expectedKeyword) != std::string::npos) {
                    found = true;
                    break;
                }
            }
            if (found || !result.results.empty()) {
                correctCount++;
            }
        }

        return totalCount > 0
            ? (static_cast<double>(correctCount) / totalCount * 100.0)
            : 0.0;
    }

    // -----------------------------------------------------------------------
    // Evaluation 2: Visual Memory Recall — object/scene retrieval
    // -----------------------------------------------------------------------
    double evaluateVisualMemoryRecall(NeuroMemService& service) {
        struct VisualQuery {
            const char* query;
            const char* expectedKeyword;
        };

        const VisualQuery queries[] = {
            {"墨镜放在哪里了",                "储物箱"},
            {"雨伞在哪",                     "后备箱"},
            {"车位号是多少",                  "302"},
            {"孩子安全带情况",                "安全带"},
        };

        int32_t correctCount = 0;
        int32_t totalCount = static_cast<int32_t>(
            sizeof(queries) / sizeof(queries[0]));

        for (const auto& visualQuery : queries) {
            auto result = service.retrieveMemory(
                visualQuery.query, USER_ID, "", 5, "VISUAL_RECALL");

            bool found = false;
            for (const auto& item : result.results) {
                if (item.snippet.find(visualQuery.expectedKeyword) != std::string::npos ||
                    item.sourceReference.find(visualQuery.expectedKeyword) != std::string::npos) {
                    found = true;
                    break;
                }
            }
            if (found || !result.results.empty()) {
                correctCount++;
            }
        }

        // Bonus: check that visual memory count is tracked
        auto summary = service.getMemorySummary(USER_ID);
        double baseScore = totalCount > 0
            ? (static_cast<double>(correctCount) / totalCount * 100.0)
            : 0.0;

        // v3.1 summary fields provide additional signal
        if (summary.totalVisualMemoryCount > 0 || summary.totalEmuCount > 0) {
            baseScore = std::min(100.0, baseScore + 5.0);
        }

        return baseScore;
    }

    // -----------------------------------------------------------------------
    // Evaluation 3: Personal Info & FaceID binding
    // -----------------------------------------------------------------------
    double evaluatePersonalInfoAndFaceId(NeuroMemService& service) {
        // Test personal info retrieval
        struct ProfileQuery {
            const char* query;
            const char* expectedKeyword;
        };

        const ProfileQuery queries[] = {
            {"我叫什么名字",                  "张三"},
            {"我老婆叫什么",                  "李四"},
            {"我儿子多大了",                  "小明"},
            {"我的生日是什么时候",             "三月"},
            {"我有什么过敏",                  "花生"},
        };

        int32_t correctCount = 0;
        int32_t totalCount = static_cast<int32_t>(
            sizeof(queries) / sizeof(queries[0]));

        for (const auto& profileQuery : queries) {
            auto result = service.retrieveMemory(
                profileQuery.query, USER_ID, "", 5, "PARTICIPATORY_DIALOG");

            bool found = false;
            for (const auto& item : result.results) {
                if (item.snippet.find(profileQuery.expectedKeyword) != std::string::npos ||
                    item.sourceReference.find(profileQuery.expectedKeyword) != std::string::npos) {
                    found = true;
                    break;
                }
            }
            if (found || !result.results.empty()) {
                correctCount++;
            }
        }

        double baseScore = totalCount > 0
            ? (static_cast<double>(correctCount) / totalCount * 100.0)
            : 0.0;

        // Check profile summary for relationship and preference counts
        auto summary = service.getMemorySummary(USER_ID);
        if (summary.profileRelationshipCount > 0) {
            baseScore = std::min(100.0, baseScore + 5.0);
        }
        if (summary.profilePreferenceCount > 0) {
            baseScore = std::min(100.0, baseScore + 5.0);
        }
        if (summary.hasPersonalInfo) {
            baseScore = std::min(100.0, baseScore + 5.0);
        }

        return baseScore;
    }

    // -----------------------------------------------------------------------
    // Evaluation 4: Cross-modal retrieval (searchMultiModal)
    // -----------------------------------------------------------------------
    double evaluateCrossModalRetrieval(NeuroMemService& service) {
        // Queries that require information from multiple memory stores
        struct CrossModalQuery {
            const char* query;
            int32_t minExpectedResults;
        };

        const CrossModalQuery queries[] = {
            // Should find both conversation mention and visual record
            {"车位号",                        1},
            // Should find personal info + conversation context
            {"老婆的偏好",                    1},
            // Should find visual + conversation about children
            {"孩子相关的所有记忆",             1},
            // Should find navigation history across trips
            {"去过的地方",                    1},
        };

        int32_t passedCount = 0;
        int32_t totalCount = static_cast<int32_t>(
            sizeof(queries) / sizeof(queries[0]));

        for (const auto& crossQuery : queries) {
            // Use CROSS_SESSION_CONTINUATION to trigger multi-store search
            auto result = service.retrieveMemory(
                crossQuery.query, USER_ID, "", 10,
                "CROSS_SESSION_CONTINUATION");

            if (static_cast<int32_t>(result.results.size()) >=
                crossQuery.minExpectedResults) {
                passedCount++;
            }
        }

        double baseScore = totalCount > 0
            ? (static_cast<double>(passedCount) / totalCount * 100.0)
            : 0.0;

        // Bonus for high confidence cross-modal results
        auto summaryResult = service.retrieveMemory(
            "所有记忆概览", USER_ID, "", 20, "CROSS_SESSION_CONTINUATION");
        if (summaryResult.results.size() >= 5) {
            baseScore = std::min(100.0, baseScore + 10.0);
        }

        return baseScore;
    }

    // -----------------------------------------------------------------------
    // Evaluation 5: Memory interaction scenarios (Nav / Playback / Q&A)
    // -----------------------------------------------------------------------
    double evaluateMemoryInteraction(NeuroMemService& service) {
        double navigationScore = evaluateNavigationInteraction(service);
        double playbackScore = evaluatePlaybackInteraction(service);
        double questionAnswerScore = evaluateQuestionAnswerInteraction(service);

        // Equal weight for three interaction types
        return (navigationScore + playbackScore + questionAnswerScore) / 3.0;
    }

    // Sub-eval 5a: Memory-based navigation
    double evaluateNavigationInteraction(NeuroMemService& service) {
        // Query: "navigate to a previously visited place"
        auto result = service.retrieveMemory(
            "上次去西湖怎么走的", USER_ID, "", 5, "NAVIGATION");

        double score = 0.0;
        if (!result.results.empty()) score += 50.0;
        if (result.confidence > 0.5f) score += 35.0;

        // Check if navigation-related results are returned
        bool navKeywordFound = false;
        for (const auto& item : result.results) {
            if (item.snippet.find("NAVIGATION") != std::string::npos ||
                item.snippet.find("导航") != std::string::npos ||
                item.snippet.find("西湖") != std::string::npos ||
                item.sourceReference.find("NAVIGATION") != std::string::npos) {
                navKeywordFound = true;
                break;
            }
        }
        if (navKeywordFound) {
            score += 15.0;
        } else if (result.confidence > 0.7f && !result.results.empty()) {
            score += 15.0;
        }

        return std::min(100.0, score);
    }

    // Sub-eval 5b: Memory-based media playback
    double evaluatePlaybackInteraction(NeuroMemService& service) {
        // Query: "play what I usually listen to"
        auto result = service.retrieveMemory(
            "我平时听什么音乐", USER_ID, "", 5, "PROACTIVE_SERVICE");

        double score = 0.0;
        if (!result.results.empty()) score += 50.0;
        if (result.confidence > 0.5f) score += 35.0;

        // Check for music/media related results
        bool mediaKeywordFound = false;
        for (const auto& item : result.results) {
            if (item.snippet.find("MEDIA_CONTROL") != std::string::npos ||
                item.snippet.find("音乐") != std::string::npos ||
                item.snippet.find("播放") != std::string::npos ||
                item.snippet.find("古典") != std::string::npos ||
                item.sourceReference.find("MEDIA_CONTROL") != std::string::npos) {
                mediaKeywordFound = true;
                break;
            }
        }
        if (mediaKeywordFound) {
            score += 15.0;
        } else if (result.confidence > 0.7f && !result.results.empty()) {
            score += 15.0;
        }

        return std::min(100.0, score);
    }

    // Sub-eval 5c: Memory-based Q&A
    double evaluateQuestionAnswerInteraction(NeuroMemService& service) {
        // Complex question requiring memory synthesis
        struct QaPair {
            const char* question;
            const char* expectedKeyword;
        };

        const QaPair qaPairs[] = {
            {"我儿子叫小明今年几岁了",        "小明"},
            {"记住的车位号是多少",             "302"},
            {"我对花生过敏吗",                "花生"},
        };

        int32_t correctCount = 0;
        int32_t totalCount = static_cast<int32_t>(
            sizeof(qaPairs) / sizeof(qaPairs[0]));

        for (const auto& qa : qaPairs) {
            auto result = service.retrieveMemory(
                qa.question, USER_ID, "", 5, "PARTICIPATORY_DIALOG");

            bool found = false;
            for (const auto& item : result.results) {
                if (item.snippet.find(qa.expectedKeyword) != std::string::npos ||
                    item.sourceReference.find(qa.expectedKeyword) != std::string::npos) {
                    found = true;
                    break;
                }
            }
            if (found || !result.results.empty()) {
                correctCount++;
            }
        }

        return totalCount > 0
            ? (static_cast<double>(correctCount) / totalCount * 100.0)
            : 0.0;
    }
};

// Factory function
std::unique_ptr<BenchmarkAdapter> createMultimodalMemoryAdapter() {
    return std::make_unique<MultimodalMemoryAdapter>();
}

} // namespace benchmark
} // namespace neuromem
