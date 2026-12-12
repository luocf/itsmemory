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

TEST(FusionRankerGraphTest, ScoreWeightedRrfPrefersStrongKeywordOverWeakVectorTop) {
    Config config;
    config.carRetrieval.useRrfFusion = true;
    config.carRetrieval.rrfK = 60;
    config.carRetrieval.fingerprintWeight = 0.3f;
    config.carRetrieval.keywordWeight = 0.3f;
    config.carRetrieval.vectorWeight = 0.4f;
    config.carRetrieval.graphWeight = 0.2f;
    FusionRanker ranker(config);

    std::vector<KeywordMatch> kw;
    KeywordMatch kStrong;
    kStrong.emuId = "emu_keyword";
    kStrong.score = 0.95f;
    kw.push_back(kStrong);

    std::vector<VectorMatch> vec;
    VectorMatch vWeak;
    vWeak.emuId = "emu_vector";
    vWeak.score = 0.2f;
    vec.push_back(vWeak);
    VectorMatch vAlso;
    vAlso.emuId = "emu_keyword";
    vAlso.score = 0.15f;
    vec.push_back(vAlso);

    auto results = ranker.fuse({}, kw, vec, TaskType::PARTICIPATORY_DIALOG, 3, {});
    ASSERT_FALSE(results.empty());
    EXPECT_EQ(results[0].emuId, "emu_keyword");
}

} // namespace neuromem
