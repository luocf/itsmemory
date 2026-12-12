#include <gtest/gtest.h>

#include <fstream>

#include "common/config.h"
#include "core/perceptual_cache/attention_gate.h"

namespace neuromem {
namespace {

TEST(AttentionGateOverlayTest, LoadsRobotTaskFieldMap) {
    Config config;
    config.domain.name = "robot";
    config.domain.attentionMapPath = "config/profiles/robot_task_field_map.json";

    AttentionGate gate(config);
    ASSERT_TRUE(gate.hasExternalOverlay());

    auto fields = gate.getRelevantFields(ParsedAction::ITEM_PLACEMENT);
    ASSERT_FALSE(fields.empty());
    bool hasGeo = false;
    for (const auto& f : fields) {
        if (f == "geo_cluster") hasGeo = true;
    }
    EXPECT_TRUE(hasGeo);
}

TEST(AttentionGateOverlayTest, MissingFileKeepsDefaults) {
    Config config;
    config.domain.attentionMapPath = "config/profiles/does_not_exist.json";
    AttentionGate gate(config);
    EXPECT_FALSE(gate.hasExternalOverlay());
    auto fields = gate.getRelevantFields(ParsedAction::NAVIGATION);
    EXPECT_FALSE(fields.empty());
}

} // namespace
} // namespace neuromem
