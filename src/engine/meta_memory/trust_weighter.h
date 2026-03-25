#pragma once

#include <string>
#include <vector>

#include "common/config.h"
#include "common/types.h"

namespace neuromem {

// Source verification result (Defense Line 1)
struct SourceVerification {
    bool isVerified = false;
    float verificationScore = 0.0f; // [0,1]
    std::string verificationReason;
    int32_t corroboratingSourceCount = 0;
};

// Trust-weighted result
struct TrustWeightedResult {
    std::string memoryId;
    MemorySourceType sourceType = MemorySourceType::EMU;
    float originalScore = 0.0f;
    float trustWeight = 0.0f;
    float weightedScore = 0.0f;
    Strength engramStrength = 0.0f;
    SourceVerification verification;
    bool passedHallucinationFilter = true;
};

// Source Trust Weighter - applies hierarchical trust weights
// Enhanced with: source verification (Defense Line 1), cross-source corroboration
class TrustWeighter {
public:
    explicit TrustWeighter(const Config& config);

    // Apply trust weights to retrieval results
    std::vector<TrustWeightedResult> applyWeights(
        const std::vector<RetrievalResultItem>& results) const;

    // Defense Line 1: Verify source authenticity and cross-corroboration
    SourceVerification verifySource(
        const RetrievalResultItem& result,
        const std::vector<RetrievalResultItem>& allResults) const;

    // Apply trust weights with source verification
    std::vector<TrustWeightedResult> applyWeightsWithVerification(
        const std::vector<RetrievalResultItem>& results) const;

    // Get trust weight for a source type
    float getTrustWeight(MemorySourceType sourceType) const;

    // Apply conflict penalty to conflicting results
    void applyConflictPenalty(std::vector<TrustWeightedResult>& results,
                               const std::vector<std::string>& conflictingIds) const;

    // Re-rank results after trust weighting
    void rerank(std::vector<TrustWeightedResult>& results) const;

private:
    // Count how many other sources corroborate this result
    int32_t countCorroboratingSources(
        const RetrievalResultItem& result,
        const std::vector<RetrievalResultItem>& allResults) const;

    // Check if two results are corroborating (similar action/value)
    bool areCorroborating(const RetrievalResultItem& item1,
                           const RetrievalResultItem& item2) const;

    const Config& config_;
};

} // namespace neuromem
