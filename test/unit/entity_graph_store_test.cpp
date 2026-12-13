#include <gtest/gtest.h>

#include "engine/engram_lifecycle/emu_generator.h"
#include "engine/entity_graph/entity_graph_store.h"

namespace neuromem {
namespace {

EventMemoryUnit makeTestEmu(const UserId& userId, const EmuId& emuId, const std::string& rawText) {
    EventMemoryUnit emu;
    emu.emuId = emuId;
    emu.userId = userId;
    emu.rawText = rawText;
    emu.eventType = ParsedAction::VOICE_COMMAND;
    emu.engramStrength = 0.8f;
    emu.timestamp = std::chrono::system_clock::now();
    return emu;
}

} // namespace

class EntityGraphStoreTest : public ::testing::Test {
protected:
    void SetUp() override {
        config_.entityGraph.enabled = true;
        store_ = std::make_unique<EntityGraphStore>(config_);
        ASSERT_EQ(store_->initialize("/tmp/neuromem_entity_graph_test.db"), ErrorCode::OK);
        store_->clearAll();
    }

    Config config_;
    std::unique_ptr<EntityGraphStore> store_;
};

TEST_F(EntityGraphStoreTest, IndexesEntityAndReturnsEmuViaGraphSearch) {
    UserId user = "user_graph_test";
    auto emu = makeTestEmu(user, "emu_spouse_1", "我老婆李娜不喜欢吃花生");

    std::vector<ExtractedEntity> entities;
    ExtractedEntity spouse;
    spouse.entityType = "RELATIONSHIP";
    spouse.entityValue = "李娜";
    spouse.entityContext = "我老婆李娜";
    spouse.confidence = 0.9f;
    entities.push_back(spouse);

    store_->indexFromEmu(emu, entities);

    auto matches = store_->search(user, "老婆 李娜 花生", 5);
    ASSERT_FALSE(matches.empty());
    EXPECT_EQ(matches[0].emuId, emu.emuId);
    EXPECT_GT(matches[0].score, 0.0f);
}

TEST_F(EntityGraphStoreTest, MultiHopFindsLinkedEmu) {
    UserId user = "user_graph_hop";
    auto emu1 = makeTestEmu(user, "emu_place_1", "常去西湖边的星巴克");
    auto emu2 = makeTestEmu(user, "emu_place_2", "西湖附近停车方便");

    ExtractedEntity place;
    place.entityType = "POI";
    place.entityValue = "西湖";
    place.entityContext = "西湖";
    place.confidence = 0.85f;

    store_->indexFromEmu(emu1, {place});
    store_->indexFromEmu(emu2, {place});

    auto matches = store_->search(user, "西湖", 10);
    ASSERT_GE(matches.size(), 1u);
}

TEST_F(EntityGraphStoreTest, ConsolidationDetectsConflictingPreferences) {
    UserId user = "user_graph_conflict";

    auto emu1 = makeTestEmu(user, "emu_pref_a", "空调调到22度");
    emu1.eventType = ParsedAction::CLIMATE_ADJUST;
    auto emu2 = makeTestEmu(user, "emu_pref_b", "空调调到26度");
    emu2.eventType = ParsedAction::CLIMATE_ADJUST;

    store_->indexFromEmu(emu1, {});
    store_->indexFromEmu(emu2, {});

    auto result = store_->runConsolidation(user);
    EXPECT_GE(result.contradictionsFound, 1);
    EXPECT_FALSE(result.contradictions.empty());
    EXPECT_EQ(result.contradictions[0].kind, "conflicting_preference");
}

TEST_F(EntityGraphStoreTest, ObjectLocationSupersedesPriorPlacement) {
    UserId user = "user_object_move";
    auto emu1 = makeTestEmu(user, "emu_key_entry", "钥匙放在玄关托盘");
    emu1.eventType = ParsedAction::ITEM_PLACEMENT;
    emu1.contextSnapshot.locationCluster = "home_entry";
    auto emu2 = makeTestEmu(user, "emu_key_bedroom", "钥匙改放到卧室床头柜");
    emu2.eventType = ParsedAction::ITEM_PLACEMENT;
    emu2.contextSnapshot.locationCluster = "home_bedroom";

    auto oldIds = store_->upsertObjectLocation(user, emu1.emuId, "钥匙", "玄关托盘");
    EXPECT_TRUE(oldIds.empty());

    auto superseded = store_->upsertObjectLocation(user, emu2.emuId, "钥匙", "卧室床头柜");
    ASSERT_EQ(superseded.size(), 1u);
    EXPECT_EQ(superseded[0], emu1.emuId);

    auto stale = store_->listSupersededEmuIds(user);
    EXPECT_TRUE(stale.count(emu1.emuId) > 0);
    EXPECT_TRUE(stale.count(emu2.emuId) == 0);

    // Graph search for 钥匙 should still surface the newer EMU via mentions
    store_->indexFromEmu(emu1, {});
    store_->indexFromEmu(emu2, {});
    auto matches = store_->search(user, "钥匙", 5);
    ASSERT_FALSE(matches.empty());
}

TEST_F(EntityGraphStoreTest, ConsolidationRespectsSupersedesChain) {
    UserId user = "user_graph_supersede";

    auto emu1 = makeTestEmu(user, "emu_old_pref", "空调22度");
    emu1.eventType = ParsedAction::CLIMATE_ADJUST;
    auto emu2 = makeTestEmu(user, "emu_new_pref", "空调24度");
    emu2.eventType = ParsedAction::CLIMATE_ADJUST;

    store_->indexFromEmu(emu1, {});
    store_->indexFromEmu(emu2, {});
    store_->addSupersedesEdges(user, "emu_new_pref", {"emu_old_pref"});

    auto result = store_->runConsolidation(user);
    EXPECT_EQ(result.contradictionsFound, 0);
}

TEST_F(EntityGraphStoreTest, ConsolidationDetectsMultipleSpouses) {
    UserId user = "user_graph_spouse";

    auto emu1 = makeTestEmu(user, "emu_spouse_a", "我老婆叫李娜");
    ExtractedEntity spouseA;
    spouseA.entityType = "RELATIONSHIP";
    spouseA.entityValue = "李娜";
    spouseA.entityContext = "我老婆李娜";
    spouseA.confidence = 0.9f;

    auto emu2 = makeTestEmu(user, "emu_spouse_b", "我老婆叫王芳");
    ExtractedEntity spouseB;
    spouseB.entityType = "RELATIONSHIP";
    spouseB.entityValue = "王芳";
    spouseB.entityContext = "我老婆王芳";
    spouseB.confidence = 0.9f;

    store_->indexFromEmu(emu1, {spouseA});
    store_->indexFromEmu(emu2, {spouseB});

    auto result = store_->runConsolidation(user);
    EXPECT_GE(result.contradictionsFound, 1);
    EXPECT_EQ(result.contradictions[0].kind, "multiple_spouses");
}


TEST_F(EntityGraphStoreTest, ObjectOwnershipCreatesOwnedByEdge) {
    config_.domain.name = "robot";
    store_ = std::make_unique<EntityGraphStore>(config_);
    ASSERT_EQ(store_->initialize("/tmp/neuromem_entity_graph_owned_by.db"), ErrorCode::OK);
    store_->clearAll();

    UserId user = "user_owned_by";
    auto emu = makeTestEmu(user, "emu_dad_glasses", "爸爸的眼镜放在书房书桌");
    emu.eventType = ParsedAction::ITEM_PLACEMENT;

    ExtractedEntity person;
    person.entityType = "PERSON";
    person.entityValue = "爸爸";
    person.confidence = 0.9f;
    ExtractedEntity obj;
    obj.entityType = "OBJECT";
    obj.entityValue = "眼镜";
    obj.confidence = 0.9f;
    ExtractedEntity place;
    place.entityType = "PLACE";
    place.entityValue = "书房书桌";
    place.confidence = 0.9f;

    store_->indexFromEmu(emu, {person, obj, place});
    store_->upsertObjectOwnership(user, emu.emuId, "眼镜", "爸爸", 0.95f);

    auto matches = store_->search(user, "爸爸 眼镜", 5);
    ASSERT_FALSE(matches.empty());
    EXPECT_EQ(matches[0].emuId, emu.emuId);
}

} // namespace neuromem
