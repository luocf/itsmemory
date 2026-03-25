#include "engine/meta_memory/trust_weighter.h"

#include <algorithm>
#include <cmath>

#include "common/logger.h"

namespace neuromem {

TrustWeighter::TrustWeighter(const Config& config) : config_(config) {}

std::vector<TrustWeightedResult> TrustWeighter::applyWeights(
    const std::vector<RetrievalResultItem>& results) const {

    std::vector<TrustWeightedResult> weighted;
    weighted.reserve(results.size());

    for (const auto& result : results) {
        TrustWeightedResult item;
        item.memoryId = result.memoryId;
        item.sourceType = result.sourceType;
        item.originalScore = result.score;
        item.engramStrength = result.engramStrength;
        item.trustWeight = getTrustWeight(result.sourceType);

        float strengthFactor = 0.5f + 0.5f * result.engramStrength;
        item.weightedScore = item.originalScore * item.trustWeight * strengthFactor;

        weighted.push_back(item);
    }

    rerank(weighted);

    NM_LOG_DEBUG("Trust weighting applied to %zu results", weighted.size());
    return weighted;
}

std::vector<TrustWeightedResult> TrustWeighter::applyWeightsWithVerification(
    const std::vector<RetrievalResultItem>& results) const {

    std::vector<TrustWeightedResult> weighted;
    weighted.reserve(results.size());

    for (const auto& result : results) {
        TrustWeightedResult item;
        item.memoryId = result.memoryId;
        item.sourceType = result.sourceType;
        item.originalScore = result.score;
        item.engramStrength = result.engramStrength;
        item.trustWeight = getTrustWeight(result.sourceType);

        // Defense Line 1: Source verification
        item.verification = verifySource(result, results);

        // Adjust trust weight based on verification
        float verifiedTrust = item.trustWeight;
        if (item.verification.isVerified) {
            // Corroborated sources get a trust boost (up to 15%)
            float corroborationBoost = std::min(0.15f,
                item.verification.corroboratingSourceCount * 0.05f);
            verifiedTrust = std::min(1.0f, verifiedTrust + corroborationBoost);
        } else {
            // Unverified sources get a trust penalty (30% reduction)
            verifiedTrust *= 0.7f;
        }

        float strengthFactor = 0.5f + 0.5f * result.engramStrength;
        item.weightedScore = item.originalScore * verifiedTrust * strengthFactor;

        // Mark items that fail hallucination filter
        // Low trust + low strength + no corroboration = potential hallucination
        item.passedHallucinationFilter =
            !(item.trustWeight < 0.7f &&
              item.engramStrength < 0.3f &&
              item.verification.corroboratingSourceCount == 0);

        weighted.push_back(item);
    }

    rerank(weighted);

    int32_t filteredCount = 0;
    for (const auto& item : weighted) {
        if (!item.passedHallucinationFilter) filteredCount++;
    }

    NM_LOG_DEBUG("Trust weighting with verification: %zu results, %d flagged as potential hallucination",
                 weighted.size(), filteredCount);
    return weighted;
}

SourceVerification TrustWeighter::verifySource(
    const RetrievalResultItem& result,
    const std::vector<RetrievalResultItem>& allResults) const {

    SourceVerification verification;

    // Higher source types are inherently more verified
    float baseVerification = 0.0f;
    switch (result.sourceType) {
        case MemorySourceType::SKILL_PROTOTYPE:
            baseVerification = 0.9f; // Skills are well-established patterns
            break;
        case MemorySourceType::SMK:
            baseVerification = 0.7f; // SMKs are aggregated from multiple EMUs
            break;
        case MemorySourceType::SEMANTIC:
            baseVerification = 0.95f; // Semantic knowledge (manuals) is authoritative
            break;
        case MemorySourceType::EMU:
            baseVerification = 0.65f; // EMUs from direct user interaction with feedback confirmation
            break;
    }

    // Cross-source corroboration
    int32_t corroboratingCount = countCorroboratingSources(result, allResults);
    verification.corroboratingSourceCount = corroboratingCount;

    // Corroboration boost: each corroborating source adds 0.1 to verification score
    float corroborationScore = std::min(0.5f, corroboratingCount * 0.1f);
    verification.verificationScore = std::min(1.0f, baseVerification + corroborationScore);

    // Strength-based verification: strong memories are more reliable
    if (result.engramStrength > 0.7f) {
        verification.verificationScore = std::min(1.0f,
            verification.verificationScore + 0.1f);
    }

    // Verification threshold: score >= 0.5 is considered verified
    verification.isVerified = verification.verificationScore >= 0.5f;

    if (verification.isVerified) {
        if (corroboratingCount > 0) {
            verification.verificationReason = "Corroborated by " +
                std::to_string(corroboratingCount) + " other source(s)";
        } else {
            verification.verificationReason = "Trusted source type";
        }
    } else {
        verification.verificationReason = "Insufficient corroboration for low-trust source";
    }

    return verification;
}

int32_t TrustWeighter::countCorroboratingSources(
    const RetrievalResultItem& result,
    const std::vector<RetrievalResultItem>& allResults) const {

    int32_t count = 0;
    for (const auto& other : allResults) {
        if (other.memoryId == result.memoryId) continue;
        if (areCorroborating(result, other)) {
            count++;
        }
    }
    return count;
}

bool TrustWeighter::areCorroborating(
    const RetrievalResultItem& item1,
    const RetrievalResultItem& item2) const {

    // Two results corroborate each other if they have similar scores
    // and come from different source types (cross-source validation)
    if (item1.sourceType == item2.sourceType &&
        item1.sourceType == MemorySourceType::EMU) {
        // Same-type EMUs corroborate if scores are close
        return std::abs(item1.score - item2.score) < 0.3f;
    }

    // Different source types always provide some corroboration
    if (item1.sourceType != item2.sourceType) {
        return item2.score > 0.3f;
    }

    return false;
}

float TrustWeighter::getTrustWeight(MemorySourceType sourceType) const {
    switch (sourceType) {
        case MemorySourceType::SKILL_PROTOTYPE:
            return config_.metaMemory.skillTrust;
        case MemorySourceType::SMK:
            return config_.metaMemory.smkTrust;
        case MemorySourceType::EMU:
            return config_.metaMemory.emuTrust;
        case MemorySourceType::SEMANTIC:
            return 0.9f;
        default:
            return 0.5f;
    }
}

void TrustWeighter::applyConflictPenalty(
    std::vector<TrustWeightedResult>& results,
    const std::vector<std::string>& conflictingIds) const {

    for (auto& result : results) {
        for (const auto& conflictId : conflictingIds) {
            if (result.memoryId == conflictId) {
                result.weightedScore *= (1.0f - config_.metaMemory.conflictPenalty);
                NM_LOG_DEBUG("Conflict penalty applied to %s: score=%.3f",
                             result.memoryId.c_str(), result.weightedScore);
                break;
            }
        }
    }

    rerank(results);
}

void TrustWeighter::rerank(std::vector<TrustWeightedResult>& results) const {
    std::sort(results.begin(), results.end(),
              [](const TrustWeightedResult& a, const TrustWeightedResult& b) {
                  return a.weightedScore > b.weightedScore;
              });
}

} // namespace neuromem
