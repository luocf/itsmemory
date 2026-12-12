#include <gtest/gtest.h>

#include "common/config.h"

namespace neuromem {
namespace {

TEST(RetrievalModeTest, ParseHybridAliases) {
    EXPECT_EQ(parseRetrievalMode("hybrid"), RetrievalMode::HYBRID);
    EXPECT_EQ(parseRetrievalMode("HYBRID"), RetrievalMode::HYBRID);
    EXPECT_EQ(parseRetrievalMode(""), RetrievalMode::HYBRID);
}

TEST(RetrievalModeTest, ParseExplicitModes) {
    EXPECT_EQ(parseRetrievalMode("fingerprint_fast"), RetrievalMode::FINGERPRINT_FAST);
    EXPECT_EQ(parseRetrievalMode("fast"), RetrievalMode::FINGERPRINT_FAST);
    EXPECT_EQ(parseRetrievalMode("vector_primary"), RetrievalMode::VECTOR_PRIMARY);
    EXPECT_EQ(parseRetrievalMode("vector"), RetrievalMode::VECTOR_PRIMARY);
    EXPECT_EQ(parseRetrievalMode("graph_heavy"), RetrievalMode::GRAPH_HEAVY);
    EXPECT_EQ(parseRetrievalMode("graph"), RetrievalMode::GRAPH_HEAVY);
}

TEST(RetrievalModeTest, ToStringRoundTrip) {
    EXPECT_STREQ(retrievalModeToString(RetrievalMode::HYBRID), "hybrid");
    EXPECT_STREQ(retrievalModeToString(RetrievalMode::FINGERPRINT_FAST), "fingerprint_fast");
    EXPECT_STREQ(retrievalModeToString(RetrievalMode::VECTOR_PRIMARY), "vector_primary");
    EXPECT_STREQ(retrievalModeToString(RetrievalMode::GRAPH_HEAVY), "graph_heavy");
}

} // namespace
} // namespace neuromem
