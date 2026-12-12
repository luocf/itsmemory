#include <gtest/gtest.h>

#include <memory>
#include <sys/stat.h>

#include "common/config.h"
#include "platform/platform_adapter.h"
#include "service/neuromem_service.h"

namespace neuromem {
namespace {

TEST(EmbodimentServiceTest, UpdateAndGetViaPlatformAdapter) {
    Config cfg;
    cfg.domain.name = "robot";
    cfg.general.dataDir = "/tmp/neuromem_embodiment_svc_test";
    ::mkdir(cfg.general.dataDir.c_str(), 0755);
    ::mkdir((cfg.general.dataDir + "/indexes").c_str(), 0755);
    ::mkdir((cfg.general.dataDir + "/audit").c_str(), 0755);

    NeuroMemService svc(cfg);
    ASSERT_EQ(svc.initialize(cfg.general.dataDir), ErrorCode::OK);

    std::shared_ptr<PlatformAdapter> adapter = PlatformAdapter::create("robot");
    ASSERT_NE(adapter, nullptr);
    ASSERT_EQ(adapter->initialize(cfg), ErrorCode::OK);
    svc.setPlatformAdapter(adapter);

    EmbodimentUpdateRequest req;
    req.placeId = "home_lab";
    req.batteryPercent = 61.0f;
    req.mode = "assisting";
    req.startSession = true;
    req.sessionId = "session_emb_01";
    req.userId = "dave";

    auto updated = svc.updateEmbodimentState(req);
    EXPECT_EQ(updated.errorCode, ErrorCode::OK);
    EXPECT_EQ(updated.placeId, "home_lab");
    EXPECT_FLOAT_EQ(updated.batteryPercent, 61.0f);
    EXPECT_EQ(updated.mode, "assisting");
    EXPECT_TRUE(updated.sessionActive);
    EXPECT_EQ(updated.sessionId, "session_emb_01");

    auto got = svc.getEmbodimentState();
    EXPECT_EQ(got.errorCode, ErrorCode::OK);
    EXPECT_EQ(got.placeId, "home_lab");
    EXPECT_EQ(got.userId, "dave");

    // JSON merge path
    EmbodimentUpdateRequest jsonReq;
    jsonReq.stateJson = R"({"place_id":"home_yard","battery_pct":33})";
    auto viaJson = svc.updateEmbodimentState(jsonReq);
    EXPECT_EQ(viaJson.errorCode, ErrorCode::OK);
    EXPECT_EQ(viaJson.placeId, "home_yard");
    EXPECT_FLOAT_EQ(viaJson.batteryPercent, 33.0f);

    // Production validation: reject out-of-range battery
    EmbodimentUpdateRequest badBatt;
    badBatt.batteryPercent = 140.0f;
    auto rejected = svc.updateEmbodimentState(badBatt);
    EXPECT_EQ(rejected.errorCode, ErrorCode::FIELD_OUT_OF_RANGE);

    auto status = svc.getSystemStatus();
    EXPECT_TRUE(status.platformAdapterBound);
    EXPECT_EQ(status.domain, "robot");
    EXPECT_FALSE(status.buildVersion.empty());
    EXPECT_TRUE(status.ready);

    svc.shutdown();
}

} // namespace
} // namespace neuromem
