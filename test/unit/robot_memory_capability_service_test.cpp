#include <gtest/gtest.h>

#include <algorithm>
#include <cctype>
#include <memory>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#include "common/config.h"
#include "service/neuromem_service.h"

namespace neuromem {
namespace {

std::string toLower(std::string s) {
    std::transform(s.begin(), s.end(), s.begin(),
                   [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
    return s;
}

std::string joinSnippets(const RetrieveMemoryResult& r) {
    std::ostringstream oss;
    for (const auto& item : r.results) {
        if (!item.snippet.empty()) {
            if (oss.tellp() > 0) oss << ' ';
            oss << item.snippet;
        }
    }
    return oss.str();
}

std::string scopedUser(const std::string& logical,
                       const std::string& home = "home_demo",
                       const std::string& role = "host") {
    // Matches applyRobotTenantScope with share_host_across_robots=true → r:*
    return "h:" + home + "|r:*|role:" + role + "|u:" + logical;
}

std::string buildRco(const std::string& ctx,
                     const std::string& session,
                     const std::string& user,
                     const std::string& rawText,
                     const std::string& action,
                     const std::string& place,
                     const std::string& visualHint = "",
                     bool persist = true) {
    std::string enriched = rawText;
    if (!place.empty() && enriched.find(place) == std::string::npos) {
        enriched += "（地点:" + place + "）";
    }
    if (!visualHint.empty() && enriched.find(visualHint) == std::string::npos) {
        enriched += "；视觉：" + visualHint;
    }
    enriched += " [ctx:" + ctx + "]";

    std::ostringstream json;
    json << "{"
         << "\"schema_version\":\"robot-0.1\","
         << "\"context_id\":\"" << ctx << "\","
         << "\"timestamp\":\"2026-12-13T06:00:00Z\","
         << "\"session_id\":\"" << session << "\","
         << "\"home_id\":\"home_demo\","
         << "\"robot_id\":\"robot_sim_01\","
         << "\"persist_memory\":" << (persist ? "true" : "false") << ","
         << "\"memory\":{\"persist\":" << (persist ? "true" : "false") << "},"
         << "\"user\":{\"user_id\":\"" << user << "\",\"role\":\"host\","
         << "\"humans_present\":[\"" << user << "\"]},"
         << "\"intent\":{\"raw_text\":\"" << enriched << "\","
         << "\"parsed_action\":\"" << action << "\",\"confidence\":0.92},"
         << "\"spatial\":{\"place_id\":\"" << place << "\","
         << "\"map_id\":\"home_map_v1\",\"nearby_objects\":[]},"
         << "\"robot_state\":{\"battery_pct\":87.0,\"mode\":\"assisting\","
         << "\"emergency_stop\":false},"
         << "\"environment\":{\"time_of_day\":\"afternoon\",\"day_of_week\":\"weekday\","
         << "\"light_level\":\"normal\"}"
         << "}";
    return json.str();
}

class RobotMemoryCapabilityServiceTest : public ::testing::Test {
protected:
    void SetUp() override {
        dataDir_ = "/tmp/neuromem_robot_memcap_svc_test";
        ::mkdir(dataDir_.c_str(), 0755);
        ::mkdir((dataDir_ + "/indexes").c_str(), 0755);
        ::mkdir((dataDir_ + "/audit").c_str(), 0755);

        // Isolate each test process run with a unique subdir via pid suffix
        dataDir_ += "_" + std::to_string(::getpid());
        ::mkdir(dataDir_.c_str(), 0755);
        ::mkdir((dataDir_ + "/indexes").c_str(), 0755);
        ::mkdir((dataDir_ + "/audit").c_str(), 0755);

        Config cfg;
        cfg.domain.name = "robot";
        cfg.domain.tenantIsolation = true;
        cfg.domain.shareHostAcrossRobots = true;
        cfg.domain.guestTtlHours = 0;
        cfg.general.dataDir = dataDir_;
        cfg.entityGraph.enabled = true;
        cfg.entityGraph.graphWeight = 0.25f;
        cfg.entityGraph.maxHopDepth = 2;
        cfg.carRetrieval.keywordWeight = 0.30f;
        cfg.carRetrieval.vectorWeight = 0.25f;
        cfg.carRetrieval.fingerprintWeight = 0.25f;
        cfg.carRetrieval.graphWeight = 0.20f;
        cfg.carRetrieval.maxResults = 8;

        svc_ = std::make_unique<NeuroMemService>(cfg);
        ASSERT_EQ(svc_->initialize(cfg.general.dataDir), ErrorCode::OK);
    }

    void TearDown() override {
        if (svc_) {
            svc_->shutdown();
            svc_.reset();
        }
    }

    ProcessContextResult remember(const std::string& ctx,
                                  const std::string& session,
                                  const std::string& user,
                                  const std::string& text,
                                  const std::string& action,
                                  const std::string& place,
                                  const std::string& visual = "") {
        return svc_->processContext(
            buildRco(ctx, session, user, text, action, place, visual, true));
    }

    RetrieveMemoryResult recall(const std::string& query, const std::string& user) {
        return svc_->retrieveMemory(query, scopedUser(user), "", 8,
                                    "PARTICIPATORY_DIALOG");
    }

    std::string dataDir_;
    std::unique_ptr<NeuroMemService> svc_;
};

TEST_F(RobotMemoryCapabilityServiceTest, SpatialMultihopRecall) {
    const std::string user = "alice_mh";
    const std::string sess = "sess_spatial_mh";
    ASSERT_EQ(svc_->onSessionStart(sess, scopedUser(user)), ErrorCode::OK);

    auto w1 = remember("mh_glasses", sess, user, "爸爸的眼镜放在书房书桌",
                       "PICK_PLACE", "home_study", "眼镜在书房书桌");
    EXPECT_FALSE(w1.emuId.empty());
    auto w2 = remember("mh_slippers", sess, user, "客人拖鞋放在玄关鞋柜",
                       "PICK_PLACE", "home_entry", "拖鞋在玄关鞋柜");
    EXPECT_FALSE(w2.emuId.empty());
    auto w3 = remember("mh_book", sess, user, "儿童绘本放在客厅书架第二层",
                       "PICK_PLACE", "home_living_room", "绘本在客厅书架第二层");
    EXPECT_FALSE(w3.emuId.empty());
    auto w4 = remember("mh_neighbor", sess, user, "书房隔壁是儿童房",
                       "OBJECT_LOCATE", "home_study");
    EXPECT_FALSE(w4.emuId.empty());

    auto r1 = recall("爸爸的眼镜在哪个房间", user);
    EXPECT_NE(toLower(joinSnippets(r1)).find("书房"), std::string::npos)
        << joinSnippets(r1);

    auto r2 = recall("客人拖鞋在哪", user);
    EXPECT_NE(toLower(joinSnippets(r2)).find("玄关"), std::string::npos)
        << joinSnippets(r2);

    auto r3 = recall("儿童绘本在哪", user);
    EXPECT_NE(toLower(joinSnippets(r3)).find("书架"), std::string::npos)
        << joinSnippets(r3);

    auto r4 = recall("书房隔壁是什么", user);
    EXPECT_NE(toLower(joinSnippets(r4)).find("儿童房"), std::string::npos)
        << joinSnippets(r4);
}

TEST_F(RobotMemoryCapabilityServiceTest, SkillHintReuse) {
    const std::string user = "dave_skill";
    const std::string sess = "sess_skill";
    ASSERT_EQ(svc_->onSessionStart(sess, scopedUser(user)), ErrorCode::OK);

    auto w1 = remember("sk_handover", sess, user,
                       "递水杯时先确认杯把朝向用户右手", "HANDOVER",
                       "home_living_room");
    EXPECT_FALSE(w1.emuId.empty());
    auto w2 = remember("sk_door", sess, user,
                       "开门前先减速并语音提示正在开门", "NAVIGATE_TO",
                       "home_entry");
    EXPECT_FALSE(w2.emuId.empty());

    auto r1 = recall("递水杯要注意什么", user);
    EXPECT_NE(toLower(joinSnippets(r1)).find("右手"), std::string::npos)
        << joinSnippets(r1);

    auto r2 = recall("开门前要做什么", user);
    EXPECT_NE(toLower(joinSnippets(r2)).find("减速"), std::string::npos)
        << joinSnippets(r2);
}

TEST_F(RobotMemoryCapabilityServiceTest, MissionEndSurvive) {
    const std::string user = "carol_mission";
    const std::string sessA = "sess_mission_a";
    const std::string sessB = "sess_mission_b";

    ASSERT_EQ(svc_->onSessionStart(sessA, scopedUser(user)), ErrorCode::OK);
    EXPECT_FALSE(remember("m_task", sessA, user, "本轮任务：清理客厅地毯",
                          "CLEANING", "home_living_room")
                     .emuId.empty());
    EXPECT_FALSE(remember("m_rag", sessA, user,
                          "客厅地毯已清完，抹布放回厨房水槽边", "PICK_PLACE",
                          "home_kitchen", "抹布在厨房水槽边")
                     .emuId.empty());
    EXPECT_FALSE(remember("m_pref", sessA, user,
                          "任务结束前确认：下次优先打扫阳台", "SOCIAL",
                          "home_balcony")
                     .emuId.empty());

    auto endA = svc_->onSessionEnd(sessA, scopedUser(user));
    EXPECT_EQ(endA.errorCode, ErrorCode::OK);

    ASSERT_EQ(svc_->onSessionStart(sessB, scopedUser(user)), ErrorCode::OK);
    EXPECT_FALSE(remember("m_patrol", sessB, user, "开始新一轮巡检",
                          "VOICE_COMMAND", "home_living_room")
                     .emuId.empty());

    auto r1 = recall("抹布放在哪", user);
    EXPECT_NE(toLower(joinSnippets(r1)).find("水槽"), std::string::npos)
        << joinSnippets(r1);

    auto r2 = recall("下次优先打扫哪里", user);
    EXPECT_NE(toLower(joinSnippets(r2)).find("阳台"), std::string::npos)
        << joinSnippets(r2);

    auto r3 = recall("上一轮清理了什么", user);
    EXPECT_NE(toLower(joinSnippets(r3)).find("地毯"), std::string::npos)
        << joinSnippets(r3);
}

TEST_F(RobotMemoryCapabilityServiceTest, SupersedeLatestFactWins) {
    const std::string user = "alice_super";
    const std::string sess = "sess_supersede";
    ASSERT_EQ(svc_->onSessionStart(sess, scopedUser(user)), ErrorCode::OK);

    EXPECT_FALSE(remember("keys_v1", sess, user, "钥匙在玄关托盘", "PICK_PLACE",
                          "home_entry", "钥匙在玄关托盘")
                     .emuId.empty());
    EXPECT_FALSE(remember("keys_v2", sess, user, "钥匙现在在厨房台面",
                          "PICK_PLACE", "home_kitchen", "钥匙在厨房台面")
                     .emuId.empty());
    EXPECT_FALSE(remember("keys_v3", sess, user, "钥匙改到卧室抽屉了",
                          "PICK_PLACE", "home_bedroom", "钥匙在卧室抽屉")
                     .emuId.empty());

    auto r = recall("钥匙在哪", user);
    const std::string hay = toLower(joinSnippets(r));
    EXPECT_NE(hay.find("卧室"), std::string::npos) << hay;

    // Latest should rank above superseded placements when both appear.
    if (hay.find("玄关") != std::string::npos) {
        EXPECT_LT(hay.find("卧室"), hay.find("玄关")) << hay;
    }
    if (hay.find("厨房") != std::string::npos) {
        EXPECT_LT(hay.find("卧室"), hay.find("厨房")) << hay;
    }
}

} // namespace
} // namespace neuromem
