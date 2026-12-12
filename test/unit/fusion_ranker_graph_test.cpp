#include <gtest/gtest.h>

#include "engine/car_retrieval/fusion_ranker.h"

namespace neuromem {

TEST(FusionRankerGraphTest, GraphChannelContributesToFusedScore) {
    Config config;
    config.entityGraph.enabled = true;
    FusionRanker ranker(config);

    std::vector<FingerprintMatch> fp;
    std::vector<KeywordMatch> kw;
    std::vector<VectorMatch> vec;

    std::vector<GraphMatch> graph;
    GraphMatch gm;
    gm.emuId = "emu_graph_only";
    gm.score = 0.95f;
    graph.push_back(gm);

    auto results = ranker.fuse(fp, kw, vec, TaskType::PARTICIPATORY_DIALOG, 3, graph);
    ASSERT_EQ(results.size(), 1u);
    EXPECT_EQ(results[0].emuId, "emu_graph_only");
    EXPECT_GT(results[0].graphScore, 0.0f);
    EXPECT_GT(results[0].fusedScore, 0.0f);
    EXPECT_EQ(results[0].primaryChannel, RetrievalChannel::GRAPH_BOOST);
}

TEST(FusionRankerGraphTest, RrfFusionRanksGraphOnlyCandidate) {
    Config config;
    config.carRetrieval.useRrfFusion = true;
    config.carRetrieval.rrfK = 60;
    FusionRanker ranker(config);

    std::vector<GraphMatch> graph;
    GraphMatch gm;
    gm.emuId = "emu_rrf";
    gm.score = 0.9f;
    graph.push_back(gm);

    auto results = ranker.fuse({}, {}, {}, TaskType::PARTICIPATORY_DIALOG, 3, graph);
    ASSERT_EQ(results.size(), 1u);
    EXPECT_GT(results[0].fusedScore, 0.0f);
}

TEST(FusionRankerGraphTest, EmptyGraphChannelRedistributesWeight) {
    Config config;
    FusionRanker ranker(config);

    std::vector<FingerprintMatch> fp;
    FingerprintMatch f;
    f.emuId = "emu_fp";
    f.score = 0.8f;
    fp.push_back(f);

    auto results = ranker.fuse(fp, {}, {}, TaskType::PARTICIPATORY_DIALOG, 3, {});
    ASSERT_EQ(results.size(), 1u);
    EXPECT_GT(results[0].fusedScore, 0.0f);
}

} // namespace neuromem
