#include <gtest/gtest.h>

#include <memory>

#include "common/config.h"
#include "platform/platform_adapter.h"
#include "service/rco_platform_enrich.h"

namespace neuromem {
namespace {

TEST(RcoPlatformEnrichTest, FillsMissingFieldsFromAdapter) {
    auto raw = PlatformAdapter::create("robot");
    auto* robot = dynamic_cast<DefaultRobotAdapter*>(raw.get());
    ASSERT_NE(robot, nullptr);
    Config cfg;
    ASSERT_EQ(robot->initialize(cfg), ErrorCode::OK);

    EmbodimentState st;
    st.placeId = "home_kitchen";
    st.batteryPercent = 37.0f;
    st.humanCount = 2;
    st.interactionMode = "navigating";
    st.homeId = "home_enrich";
    st.robotId = "robot_enrich_01";
    st.emergencyStop = true;
    st.ambientTemperatureC = 24.5f;
    robot->setEmbodimentState(st);
    robot->startSession("session_enrich_01");
    robot->setCurrentUserId("alice");

    UnifiedContextObject uco;
    uco.schemaVersion = "robot-0.1";
    // leave trip/user/place/battery empty/default

    enrichRcoFromPlatform(uco, robot, "robot");

    EXPECT_EQ(uco.tripChainId, "session_enrich_01");
    EXPECT_EQ(uco.userId, "alice");
    EXPECT_EQ(uco.geoCluster, "home_kitchen");
    EXPECT_FLOAT_EQ(uco.batterySocPercent, 37.0f);
    EXPECT_FLOAT_EQ(uco.cabinTemperatureCelsius, 24.5f);
    EXPECT_EQ(uco.passengers.size(), 2u);
    EXPECT_EQ(uco.currentApp, "navigating");
    EXPECT_FLOAT_EQ(uco.stressLevel, 1.0f);
    EXPECT_NE(uco.oemExtensions.find("home_enrich"), std::string::npos);
    EXPECT_NE(uco.oemExtensions.find("robot_enrich_01"), std::string::npos);
    EXPECT_NE(uco.oemExtensions.find("\"domain\":\"robot\""), std::string::npos);
}

TEST(RcoPlatformEnrichTest, DoesNotOverwriteClientValues) {
    auto raw = PlatformAdapter::create("robot");
    auto* robot = dynamic_cast<DefaultRobotAdapter*>(raw.get());
    ASSERT_NE(robot, nullptr);
    Config cfg;
    ASSERT_EQ(robot->initialize(cfg), ErrorCode::OK);

    EmbodimentState st;
    st.placeId = "home_kitchen";
    st.batteryPercent = 10.0f;
    robot->setEmbodimentState(st);
    robot->startSession("session_adapter");

    UnifiedContextObject uco;
    uco.schemaVersion = "robot-0.1";
    uco.tripChainId = "session_client";
    uco.geoCluster = "home_living";
    uco.batterySocPercent = 88.0f;
    uco.oemExtensions = R"({"domain":"robot","home_id":"home_client","robot_id":"robot_client"})";

    enrichRcoFromPlatform(uco, robot, "robot");

    EXPECT_EQ(uco.tripChainId, "session_client");
    EXPECT_EQ(uco.geoCluster, "home_living");
    EXPECT_FLOAT_EQ(uco.batterySocPercent, 88.0f);
    EXPECT_NE(uco.oemExtensions.find("home_client"), std::string::npos);
    EXPECT_EQ(uco.oemExtensions.find("home_kitchen"), std::string::npos);
}

TEST(RcoPlatformEnrichTest, SkipsNonRobotDomain) {
    auto raw = PlatformAdapter::create("robot");
    auto* robot = dynamic_cast<DefaultRobotAdapter*>(raw.get());
    ASSERT_NE(robot, nullptr);
    Config cfg;
    ASSERT_EQ(robot->initialize(cfg), ErrorCode::OK);
    EmbodimentState st;
    st.placeId = "home_kitchen";
    robot->setEmbodimentState(st);

    UnifiedContextObject uco;
    uco.schemaVersion = "3.0";
    enrichRcoFromPlatform(uco, robot, "cabin");
    EXPECT_TRUE(uco.geoCluster.empty());
}

TEST(SessionIdAliasTest, SessionIdIsTripChainIdAlias) {
    SessionId sid = "session_x";
    TripChainId tid = sid;
    EXPECT_EQ(tid, "session_x");
}

} // namespace
} // namespace neuromem
