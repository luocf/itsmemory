#include <gtest/gtest.h>

#include <chrono>
#include <fstream>
#include <thread>

#include "platform/platform_adapter.h"

namespace neuromem {
namespace {

TEST(PlatformAdapterTest, CreateRobotAdapter) {
    auto adapter = PlatformAdapter::create("robot");
    ASSERT_NE(adapter, nullptr);
    Config cfg;
    EXPECT_EQ(adapter->initialize(cfg), ErrorCode::OK);
    EXPECT_EQ(adapter->getPlatformId(), "robot_sim_01");
    auto state = adapter->readState();
    EXPECT_FALSE(state.placeId.empty());
    EXPECT_GE(state.batteryPercent, 0.0f);
}

TEST(PlatformAdapterTest, RobotSessionLifecycle) {
    auto raw = PlatformAdapter::create("robot");
    auto* robot = dynamic_cast<DefaultRobotAdapter*>(raw.get());
    ASSERT_NE(robot, nullptr);
    Config cfg;
    ASSERT_EQ(robot->initialize(cfg), ErrorCode::OK);
    EXPECT_FALSE(robot->isSessionActive());
    robot->startSession("mission_test_01");
    EXPECT_TRUE(robot->isSessionActive());
    EXPECT_EQ(robot->getCurrentSessionId(), "mission_test_01");
    robot->endSession();
    EXPECT_FALSE(robot->isSessionActive());
}

TEST(PlatformAdapterTest, CockpitBridgeStillWorks) {
    auto adapter = PlatformAdapter::create("default");
    ASSERT_NE(adapter, nullptr);
    Config cfg;
    EXPECT_EQ(adapter->initialize(cfg), ErrorCode::OK);
    auto state = adapter->readState();
    // Default OEM maps cabin fields into EmbodimentState
    EXPECT_TRUE(state.humanCount >= 0);
}


TEST(PlatformAdapterTest, InjectedEmbodimentState) {
    auto raw = PlatformAdapter::create("robot");
    auto* robot = dynamic_cast<DefaultRobotAdapter*>(raw.get());
    ASSERT_NE(robot, nullptr);
    Config cfg;
    ASSERT_EQ(robot->initialize(cfg), ErrorCode::OK);

    EmbodimentState s;
    s.placeId = "home_kitchen";
    s.batteryPercent = 42.5f;
    s.humanCount = 2;
    s.interactionMode = "navigating";
    s.homeId = "home_x";
    s.robotId = "robot_unit_99";
    robot->setEmbodimentState(s);
    robot->setCurrentUserId("alice");

    auto got = robot->readState();
    EXPECT_EQ(got.placeId, "home_kitchen");
    EXPECT_FLOAT_EQ(got.batteryPercent, 42.5f);
    EXPECT_EQ(got.humanCount, 2);
    EXPECT_EQ(got.interactionMode, "navigating");
    EXPECT_EQ(robot->getPlatformId(), "robot_unit_99");
    EXPECT_EQ(robot->getCurrentUserId(), "alice");
}

TEST(PlatformAdapterTest, LoadStateFromJsonFile) {
    auto raw = PlatformAdapter::create("robot");
    auto* robot = dynamic_cast<DefaultRobotAdapter*>(raw.get());
    ASSERT_NE(robot, nullptr);
    Config cfg;
    ASSERT_EQ(robot->initialize(cfg), ErrorCode::OK);

    const char* path = "/tmp/neuromem_robot_state_test.json";
    {
        std::ofstream out(path);
        ASSERT_TRUE(out.is_open());
        out << R"({"place_id":"home_study","battery_pct":55,"human_count":1,"mode":"charging","robot_id":"robot_json_01"})";
    }
    ASSERT_TRUE(robot->loadStateFromJsonFile(path));
    auto got = robot->readState();
    EXPECT_EQ(got.placeId, "home_study");
    EXPECT_FLOAT_EQ(got.batteryPercent, 55.0f);
    EXPECT_EQ(got.interactionMode, "charging");
    EXPECT_EQ(robot->getPlatformId(), "robot_json_01");
}

TEST(PlatformAdapterTest, ApplyEmbodimentStateJsonViaBridgeApi) {
    auto raw = PlatformAdapter::create("robot");
    auto* robot = dynamic_cast<DefaultRobotAdapter*>(raw.get());
    ASSERT_NE(robot, nullptr);
    Config cfg;
    ASSERT_EQ(robot->initialize(cfg), ErrorCode::OK);

    ASSERT_TRUE(robot->applyEmbodimentStateJson(
        R"({"place_id":"home_garage","battery_pct":19,"mode":"charging","user_id":"carol"})"));
    auto got = robot->readState();
    EXPECT_EQ(got.placeId, "home_garage");
    EXPECT_FLOAT_EQ(got.batteryPercent, 19.0f);
    EXPECT_EQ(got.interactionMode, "charging");
    EXPECT_EQ(robot->getCurrentUserId(), "carol");
    EXPECT_TRUE(robot->beginSession("session_bridge_01"));
    EXPECT_TRUE(robot->isSessionActive());
    EXPECT_EQ(robot->getCurrentSessionId(), "session_bridge_01");
}

TEST(PlatformAdapterTest, HotReloadsStateFileOnMtimeChange) {
    auto raw = PlatformAdapter::create("robot");
    auto* robot = dynamic_cast<DefaultRobotAdapter*>(raw.get());
    ASSERT_NE(robot, nullptr);
    Config cfg;
    ASSERT_EQ(robot->initialize(cfg), ErrorCode::OK);

    const char* path = "/tmp/neuromem_robot_state_hot.json";
    {
        std::ofstream out(path);
        ASSERT_TRUE(out.is_open());
        out << R"({"place_id":"home_living","battery_pct":80,"mode":"idle"})";
    }
    robot->setStateFilePath(path);
    ASSERT_TRUE(robot->loadStateFromJsonFile(path));
    EXPECT_EQ(robot->readState().placeId, "home_living");

    // Ensure mtime advances on coarse filesystems (1s resolution).
    std::this_thread::sleep_for(std::chrono::seconds(1));
    {
        std::ofstream out(path);
        ASSERT_TRUE(out.is_open());
        out << R"({"place_id":"home_kitchen","battery_pct":41,"mode":"navigating","user_id":"bob","stress_proxy":0.4})";
    }

    auto got = robot->readState();
    EXPECT_EQ(got.placeId, "home_kitchen");
    EXPECT_FLOAT_EQ(got.batteryPercent, 41.0f);
    EXPECT_EQ(got.interactionMode, "navigating");
    EXPECT_FLOAT_EQ(got.stressProxy, 0.4f);
    EXPECT_EQ(robot->getCurrentUserId(), "bob");
}

} // namespace
} // namespace neuromem
