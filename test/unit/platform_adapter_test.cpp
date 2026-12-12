#include <gtest/gtest.h>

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

} // namespace
} // namespace neuromem
