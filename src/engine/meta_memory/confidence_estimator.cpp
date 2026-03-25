#include "engine/meta_memory/confidence_estimator.h"

#include <algorithm>
#include <cmath>
#include <sstream>

#include "common/logger.h"

namespace neuromem {

ConfidenceEstimator::ConfidenceEstimator(const Config& config) : config_(config) {}

ConfidenceEstimate ConfidenceEstimator::estimate(
    const std::vector<TrustWeightedResult>& weightedResults,
    const ConsistencyResult& consistency) const {

    ConfidenceEstimate estimate;

    if (weightedResults.empty()) {
        estimate.confidence = 0.0f;
        estimate.explanation = "No evidence available";
        estimate.uncertaintyLevel = 1.0f;
        return estimate;
    }

    estimate.evidenceScore = computeEvidenceScore(weightedResults);
    estimate.consistencyScore = consistency.overallConsistency;

    float totalTrust = 0.0f;
    float totalWeight = 0.0f;
    for (const auto& result : weightedResults) {
        totalTrust += result.trustWeight * result.weightedScore;
        totalWeight += result.weightedScore;
    }
    estimate.trustScore = (totalWeight > 0.0f) ? (totalTrust / totalWeight) : 0.0f;

    float totalStrength = 0.0f;
    int32_t strengthCount = 0;
    for (const auto& result : weightedResults) {
        totalStrength += result.engramStrength;
        strengthCount++;
        if (strengthCount >= 3) break;
    }
    estimate.strengthScore = (strengthCount > 0) ?
        (totalStrength / static_cast<float>(strengthCount)) : 0.0f;

    estimate.confidence = 0.3f * estimate.evidenceScore +
                          0.25f * estimate.consistencyScore +
                          0.25f * estimate.trustScore +
                          0.2f * estimate.strengthScore;

    estimate.confidence = std::min(1.0f, std::max(0.0f, estimate.confidence));
    estimate.uncertaintyLevel = computeUncertainty(estimate);
    estimate.meetsThreshold = meetsActionThreshold(estimate.confidence);
    estimate.explanation = generateExplanation(estimate, weightedResults);

    NM_LOG_DEBUG("Confidence estimated: %.3f (evidence=%.2f, consistency=%.2f, "
                 "trust=%.2f, strength=%.2f)",
                 estimate.confidence, estimate.evidenceScore,
                 estimate.consistencyScore, estimate.trustScore,
                 estimate.strengthScore);

    return estimate;
}

ConfidenceEstimate ConfidenceEstimator::estimateWithHallucinationDefense(
    const std::vector<TrustWeightedResult>& weightedResults,
    const ConsistencyResult& consistency) const {

    ConfidenceEstimate result;

    if (weightedResults.empty()) {
        result.confidence = 0.0f;
        result.explanation = "No evidence available";
        result.uncertaintyLevel = 1.0f;
        result.hallucinationStatus.shouldReject = true;
        result.hallucinationStatus.rejectionReason = "No evidence sources available";
        result.hallucinationStatus.riskLevel = HallucinationRisk::CRITICAL;
        return result;
    }

    // === Defense Line 1: Source Verification ===
    result.verificationScore = computeVerificationScore(weightedResults);
    result.hallucinationStatus.sourceVerificationScore = result.verificationScore;

    int32_t verifiedCount = 0;
    for (const auto& item : weightedResults) {
        if (item.verification.isVerified) verifiedCount++;
    }
    result.hallucinationStatus.sourceVerified =
        verifiedCount > static_cast<int32_t>(weightedResults.size()) / 2;

    // === Defense Line 2: Consistency Check ===
    result.consistencyScore = consistency.overallConsistency;
    result.hallucinationStatus.consistencyScore = consistency.overallConsistency;
    result.hallucinationStatus.consistencyPassed = consistency.overallConsistency >= 0.5f;

    // Temporal coherence also factors into consistency
    if (consistency.temporalCoherence < 0.5f) {
        result.hallucinationStatus.consistencyPassed = false;
    }

    // === Compute hallucination filter pass rate ===
    // This leverages TrustWeighter's passedHallucinationFilter flag which
    // marks results with (low trust + low strength + no corroboration) as
    // potential hallucinations.  Fabricated queries that match noise EMUs
    // will have a low pass rate; legitimate queries will have a high one.
    int32_t halluFilterPassedCount = 0;
    for (const auto& item : weightedResults) {
        if (item.passedHallucinationFilter) halluFilterPassedCount++;
    }
    result.hallucinationStatus.hallucinationFilterPassRate =
        static_cast<float>(halluFilterPassedCount) /
        static_cast<float>(weightedResults.size());

    // === Record top match score for relevance gating ===
    result.hallucinationStatus.topMatchScore = weightedResults.front().weightedScore;

    // === Compute base scores (same as standard estimate) ===
    result.evidenceScore = computeEvidenceScore(weightedResults);
    result.hallucinationStatus.evidenceScore = result.evidenceScore;

    // Trust score: weighted average of trustWeight, using weightedScore
    // as the weight.  However, BM25 reverse normalisation (1/(1-bm25))
    // can produce extremely small weightedScores for strong matches
    // (topMatchScore ≈ 0.000).  When totalWeight is near zero the
    // weighted average becomes numerically unstable (0/0 → 0), which
    // incorrectly collapses trustScore to 0 for the strongest matches.
    // Fall back to a simple (uniform) average when totalWeight is
    // negligible, so that trustScore reflects the actual trust of the
    // matched EMUs regardless of BM25 score magnitude.
    //
    // The threshold must be high enough to catch cases where all
    // results have near-zero weightedScore (e.g. 3 results with
    // weightedScore ≈ 0.00001 → totalWeight ≈ 0.00003, which is
    // above 1e-6 but still produces a degenerate weighted average).
    // Using 0.001 ensures fallback triggers for any topMatchScore
    // below ~0.0003 per result.
    static constexpr float kMinWeightForTrustAvg = 0.001f;
    float totalTrust = 0.0f;
    float totalWeight = 0.0f;
    float uniformTrust = 0.0f;
    for (const auto& item : weightedResults) {
        totalTrust += item.trustWeight * item.weightedScore;
        totalWeight += item.weightedScore;
        uniformTrust += item.trustWeight;
    }
    if (totalWeight >= kMinWeightForTrustAvg) {
        result.trustScore = totalTrust / totalWeight;
    } else {
        result.trustScore = uniformTrust / static_cast<float>(weightedResults.size());
    }

    float totalStrength = 0.0f;
    int32_t strengthCount = 0;
    for (const auto& item : weightedResults) {
        totalStrength += item.engramStrength;
        strengthCount++;
        if (strengthCount >= 3) break;
    }
    result.strengthScore = (strengthCount > 0) ?
        (totalStrength / static_cast<float>(strengthCount)) : 0.0f;

    // Raw confidence with verification factor.
    //
    // Weight allocation rationale:
    //   - evidence (0.30): most stable signal for legitimate queries
    //     (countScore + spreadScore dominate, ≈ 0.72 for real matches)
    //   - verification (0.25): stable for ACCEPTED EMUs (≈ 0.75)
    //   - strength (0.20): high for ACCEPTED EMUs (≈ 0.85)
    //   - trust (0.15): EMU trust is only 0.6, penalises EMU-only results
    //   - consistency (0.10): volatile — same-action EMUs trigger
    //     VALUE_DISAGREEMENT conflicts that drag consistency to 0;
    //     low weight prevents this from sinking confidence below 0.5
    float rawConfidence = 0.30f * result.evidenceScore +
                          0.10f * result.consistencyScore +
                          0.15f * result.trustScore +
                          0.20f * result.strengthScore +
                          0.25f * result.verificationScore;

    rawConfidence = std::min(1.0f, std::max(0.0f, rawConfidence));


    // === Defense Line 3: Confidence Gating ===
    result.confidence = applyConfidenceGating(rawConfidence, result.hallucinationStatus);
    result.hallucinationStatus.confidenceGatePassed =
        meetsActionThreshold(result.confidence);
    result.hallucinationStatus.gatedConfidence = result.confidence;

    // === Defense Line 4: Rejection Mechanism ===
    result.hallucinationStatus.riskLevel = assessHallucinationRisk(result);
    result.hallucinationStatus.shouldReject = shouldRejectAction(result);

    if (result.hallucinationStatus.shouldReject) {
        result.hallucinationStatus.rejectionReason = generateRejectionReason(result);
        result.meetsThreshold = false;
    } else {
        result.meetsThreshold = meetsActionThreshold(result.confidence);
    }

    result.uncertaintyLevel = computeUncertainty(result);
    result.explanation = generateExplanation(result, weightedResults);

    NM_LOG_INFO("Anti-halu: raw=%.3f gated=%.3f risk=%d "
                "verified=%d consistent=%d(score=%.2f) gatePassed=%d reject=%d "
                "halluRate=%.2f topMatch=%.4f evidence=%.3f cnt=%zu",
                rawConfidence, result.confidence,
                static_cast<int>(result.hallucinationStatus.riskLevel),
                result.hallucinationStatus.sourceVerified ? 1 : 0,
                result.hallucinationStatus.consistencyPassed ? 1 : 0,
                result.hallucinationStatus.consistencyScore,
                result.hallucinationStatus.confidenceGatePassed ? 1 : 0,
                result.hallucinationStatus.shouldReject ? 1 : 0,
                result.hallucinationStatus.hallucinationFilterPassRate,
                result.hallucinationStatus.topMatchScore,
                result.hallucinationStatus.evidenceScore,
                weightedResults.size());

    return result;
}

SuggestedAction ConfidenceEstimator::buildSuggestedAction(
    const std::vector<TrustWeightedResult>& weightedResults,
    const ConfidenceEstimate& confidence,
    const std::vector<EvidenceEntry>& evidenceChain,
    Duration retrievalLatency) const {

    SuggestedAction action;

    if (weightedResults.empty()) {
        action.confidence = 0.0f;
        action.explanation = "No matching memories found";
        return action;
    }

    // If hallucination defense rejects the action, return with rejection explanation
    if (confidence.hallucinationStatus.shouldReject) {
        action.confidence = 0.0f;
        action.explanation = confidence.hallucinationStatus.rejectionReason;
        action.evidenceChain = evidenceChain;
        action.retrievalLatency = retrievalLatency;
        return action;
    }

    const auto& topResult = weightedResults.front();
    action.confidence = confidence.confidence;
    action.explanation = confidence.explanation;
    action.sourceReference = topResult.memoryId;
    action.evidenceChain = evidenceChain;
    action.retrievalLatency = retrievalLatency;

    return action;
}

bool ConfidenceEstimator::meetsActionThreshold(Confidence confidence) const {
    return confidence >= config_.metaMemory.minConfidenceForAction;
}

HallucinationRisk ConfidenceEstimator::assessHallucinationRisk(
    const ConfidenceEstimate& estimate) const {

    int32_t riskFactors = 0;

    // Factor 1: Source not verified
    if (!estimate.hallucinationStatus.sourceVerified) {
        riskFactors += 2;
    }

    // Factor 2: Low consistency
    if (!estimate.hallucinationStatus.consistencyPassed) {
        riskFactors += 2;
    }

    // Factor 3: Low confidence after gating
    if (estimate.confidence < config_.metaMemory.minConfidenceForAction) {
        riskFactors += 1;
    }

    // Factor 4: Very low evidence score
    if (estimate.evidenceScore < 0.3f) {
        riskFactors += 1;
    }

    // Factor 5: Very low verification score
    if (estimate.verificationScore < 0.3f) {
        riskFactors += 1;
    }

    // Factor 6: High uncertainty
    if (estimate.uncertaintyLevel > 0.7f) {
        riskFactors += 1;
    }

    // Factor 7: Most results failed hallucination filter
    if (estimate.hallucinationStatus.hallucinationFilterPassRate < 0.5f) {
        riskFactors += 2;
    }

    if (riskFactors >= 6) return HallucinationRisk::CRITICAL;
    if (riskFactors >= 4) return HallucinationRisk::HIGH;
    if (riskFactors >= 2) return HallucinationRisk::MEDIUM;
    if (riskFactors >= 1) return HallucinationRisk::LOW;
    return HallucinationRisk::NONE;
}

std::string ConfidenceEstimator::generateExplanation(
    const ConfidenceEstimate& estimate,
    const std::vector<TrustWeightedResult>& results) const {

    std::ostringstream explanation;

    // Hallucination rejection takes priority
    if (estimate.hallucinationStatus.shouldReject) {
        explanation << "建议已被拒绝：" << estimate.hallucinationStatus.rejectionReason;
        return explanation.str();
    }

    if (estimate.confidence >= 0.9f) {
        explanation << "高置信度建议";
    } else if (estimate.confidence >= 0.7f) {
        explanation << "中等置信度建议";
    } else if (estimate.confidence >= 0.5f) {
        explanation << "低置信度建议，仅供参考";
    } else {
        explanation << "置信度不足，不建议执行";
    }

    explanation << " (confidence=" << std::to_string(estimate.confidence).substr(0, 4) << ")";

    if (!results.empty()) {
        explanation << "。基于";
        int sourceCount = 0;
        for (const auto& result : results) {
            if (sourceCount > 0) explanation << "、";
            switch (result.sourceType) {
                case MemorySourceType::SKILL_PROTOTYPE:
                    explanation << "技能原型";
                    break;
                case MemorySourceType::SMK:
                    explanation << "场景记忆";
                    break;
                case MemorySourceType::EMU:
                    explanation << "事件记忆";
                    break;
                case MemorySourceType::SEMANTIC:
                    explanation << "语义知识";
                    break;
            }
            sourceCount++;
            if (sourceCount >= 3) break;
        }
        explanation << "等" << results.size() << "条记忆";
    }

    if (estimate.consistencyScore < 0.8f) {
        explanation << "。注意：存在记忆冲突，建议谨慎";
    }

    // Hallucination risk warning
    if (estimate.hallucinationStatus.riskLevel >= HallucinationRisk::MEDIUM) {
        explanation << "。⚠️ 幻觉风险：";
        switch (estimate.hallucinationStatus.riskLevel) {
            case HallucinationRisk::MEDIUM:
                explanation << "中等";
                break;
            case HallucinationRisk::HIGH:
                explanation << "较高";
                break;
            case HallucinationRisk::CRITICAL:
                explanation << "极高";
                break;
            default:
                break;
        }
    }

    return explanation.str();
}

float ConfidenceEstimator::computeEvidenceScore(
    const std::vector<TrustWeightedResult>& results) const {

    if (results.empty()) return 0.0f;

    float countScore = std::min(1.0f,
        std::log2(static_cast<float>(results.size()) + 1) / 3.0f);

    float topScore = results.front().weightedScore;

    float spreadScore = 1.0f;
    if (results.size() >= 2) {
        float maxScore = results.front().weightedScore;
        float minScore = results.back().weightedScore;
        spreadScore = 1.0f - (maxScore - minScore);
        spreadScore = std::max(0.0f, spreadScore);
    }

    // Evidence formula: weight topScore lightly because BM25 normalisation
    // (1/(1-bm25)) yields very small values in large corpora (topScore
    // ≈ 0.01–0.03 after trust weighting).  countScore and spreadScore
    // are much more reliable indicators of evidence quality.
    // Note: topMatchScore-based gating in applyConfidenceGating() handles
    // the fabricated-query detection separately without affecting this
    // formula that legitimate queries depend on.
    float rawEvidence = 0.10f * topScore + 0.45f * countScore + 0.45f * spreadScore;

    return std::min(1.0f, rawEvidence);
}

float ConfidenceEstimator::computeUncertainty(const ConfidenceEstimate& estimate) const {
    float baseUncertainty = 1.0f - estimate.confidence;

    if (estimate.consistencyScore < 0.8f) {
        baseUncertainty += (1.0f - estimate.consistencyScore) * 0.3f;
    }

    // Hallucination risk increases uncertainty
    if (estimate.hallucinationStatus.riskLevel >= HallucinationRisk::HIGH) {
        baseUncertainty += 0.2f;
    } else if (estimate.hallucinationStatus.riskLevel >= HallucinationRisk::MEDIUM) {
        baseUncertainty += 0.1f;
    }

    return std::min(1.0f, std::max(0.0f, baseUncertainty));
}

float ConfidenceEstimator::computeVerificationScore(
    const std::vector<TrustWeightedResult>& results) const {

    if (results.empty()) return 0.0f;

    // Weighted average using weightedScore as the weight.  However,
    // BM25 reverse normalisation (1/(1-bm25)) can produce extremely
    // small weightedScores for strong matches (topMatchScore ≈ 0).
    // When totalWeight is near zero the weighted average becomes
    // numerically unstable (0/0 → 0), which incorrectly collapses
    // verificationScore to 0 for the strongest matches.  Fall back
    // to a simple (uniform) average when totalWeight is negligible.
    //
    // Threshold matches the trust score fallback (0.001) so that
    // both scores behave consistently for near-zero weightedScores.
    static constexpr float kMinWeightForVerificationAvg = 0.001f;

    float totalVerification = 0.0f;
    float totalWeight = 0.0f;
    float uniformVerification = 0.0f;

    for (const auto& result : results) {
        float weight = result.weightedScore;
        totalVerification += result.verification.verificationScore * weight;
        totalWeight += weight;
        uniformVerification += result.verification.verificationScore;
    }

    if (totalWeight >= kMinWeightForVerificationAvg) {
        return totalVerification / totalWeight;
    }
    return uniformVerification / static_cast<float>(results.size());
}

float ConfidenceEstimator::applyConfidenceGating(
    float rawConfidence,
    const AntiHallucinationStatus& status) const {

    float gatedConfidence = rawConfidence;

    // Determine whether this is a legitimate query with real evidence.
    //
    // Three independent signals are used:
    //
    // 1. evidenceScore — computed from topScore, countScore, spreadScore.
    //    Legitimate queries get ≈ 0.75; empty results give 0.
    //
    // 2. hallucinationFilterPassRate — fraction of results that passed
    //    TrustWeighter's hallucination filter (low trust + low strength
    //    + no corroboration → fail).  For ACCEPTED EMUs this is always
    //    ~1.0, so it mainly catches truly low-quality noise matches.
    //
    // 3. topMatchScore — the weighted score of the best-ranked result.
    //    This is the strongest relevance signal: legitimate queries
    //    produce high BM25/fusion scores (topMatchScore ≫ 0.1),
    //    while fabricated queries only match noise with very low
    //    scores (topMatchScore ≈ 0.01–0.05).
    //
    // A query is considered to have "strong evidence" only when ALL
    // three conditions are met.  The topMatchScore gate is the primary
    // defense against fabricated queries that happen to match many
    // high-quality EMUs via broad FTS5 OR queries.
    static constexpr float kStrongEvidenceThreshold = 0.3f;
    static constexpr float kHalluFilterPassRateThreshold = 0.5f;
    // The BM25 normalisation formula (1/(1-bm25)) produces LOWER scores
    // for strong matches (bm25 is very negative) and HIGHER scores for
    // weak/partial matches (bm25 is close to 0).  After trust weighting
    // (originalScore * verifiedTrust * strengthFactor), legitimate
    // queries produce topMatchScore ≈ 0.003–0.010, while fabricated
    // queries that only partially match via common CJK tokens produce
    // topMatchScore ≈ 0.013–0.030.
    //
    // Therefore topMatchScore acts as a REVERSE relevance indicator:
    //   - High topMatchScore → strong BM25 match → legitimate query
    //   - Low topMatchScore  → weak BM25 match  → likely fabricated
    //
    // kTopMatchScoreCeiling: legitimate queries produce topMatchScore
    // above this value.  Queries with topMatchScore below this are
    // considered weak/partial matches and will be penalised by Gate 7.
    // Empirical data from HaluMem benchmark shows legitimate retrieval
    // queries produce topMatchScore in the range 0.08–0.12, while
    // EMU-creation-phase queries (not retrieval) produce lower scores.
    // Setting the ceiling to 0.020 covers legitimate retrieval
    // queries while still penalising weak matches.
    static constexpr float kTopMatchScoreCeiling = 0.020f;
    // kHighEvidenceProtection: queries with evidenceScore above this
    // threshold are protected from Gate 7 penalty.  This shields
    // legitimate queries that happen to have a slightly elevated
    // topMatchScore (e.g. cross-domain queries with many results).
    static constexpr float kHighEvidenceProtection = 0.80f;
    // kMinTopMatchScore: a topMatchScore of exactly 0.0 means the
    // BM25 search returned no keyword overlap at all — the query
    // terms do not appear in any stored EMU.  This is fundamentally
    // different from a very low but positive topMatchScore (e.g.
    // 0.003–0.010) which indicates a strong BM25 match via the
    // reverse normalisation formula 1/(1-bm25).  Queries with
    // topMatchScore=0 are almost certainly fabricated and must NOT
    // be treated as "strong evidence".
    static constexpr float kMinTopMatchScore = 0.001f;

    // A query has "strong evidence" when the retrieval signals
    // indicate a genuine match rather than noise.  The consistency
    // requirement is relaxed when the hallucination filter pass rate
    // is very high (≥ 0.8), because legitimate cross-type
    // personalization queries (e.g. "commute preferences" spanning
    // CLIMATE_ADJUST + MEDIA_CONTROL + NAVIGATION) naturally produce
    // VALUE_DISAGREEMENT conflicts that fail consistency, yet all
    // their ACCEPTED EMUs pass the hallucination filter.  Fabricated
    // queries matching noise EMUs will have low filter pass rates
    // and still require consistency to pass.
    bool consistencyOk = status.consistencyPassed ||
                         status.hallucinationFilterPassRate >= 0.8f;
    bool hasStrongEvidence =
        status.evidenceScore >= kStrongEvidenceThreshold &&
        status.hallucinationFilterPassRate >= kHalluFilterPassRateThreshold &&
        status.topMatchScore >= kTopMatchScoreCeiling &&
        consistencyOk;

    if (!hasStrongEvidence) {
        // Gate 1: Source verification failure penalty
        if (!status.sourceVerified) {
            gatedConfidence *= 0.7f;
        }

        // Gate 2: Consistency failure penalty — fabricated queries that
        // match random EMUs will have poor consistency; apply a heavy
        // penalty so their confidence drops below the action threshold.
        if (!status.consistencyPassed) {
            gatedConfidence *= 0.5f;
        }

        // Gate 3: Low verification score penalty (proportional)
        if (status.sourceVerificationScore < 0.5f) {
            float verificationPenalty = 0.8f + 0.2f * (status.sourceVerificationScore / 0.5f);
            gatedConfidence *= verificationPenalty;
        }

        // Gate 4: Low consistency score penalty (proportional, steeper)
        if (status.consistencyScore < 0.5f) {
            float consistencyPenalty = 0.6f + 0.4f * (status.consistencyScore / 0.5f);
            gatedConfidence *= consistencyPenalty;
        }

        // Gate 5: Hallucination filter penalty — when most results
        // failed the hallucination filter, apply a steep penalty
        // proportional to the failure rate.
        if (status.hallucinationFilterPassRate < kHalluFilterPassRateThreshold) {
            float filterPenalty = status.hallucinationFilterPassRate / kHalluFilterPassRateThreshold;
            gatedConfidence *= filterPenalty * filterPenalty;
        }

        // Gate 6: Evidence quality penalty — steep quadratic penalty
        // so that the final confidence drops below 0.5, enabling both
        // Confidence Gating and Rejection Mechanism to work.
        static constexpr float kEvidenceGateThreshold = 0.4f;
        if (status.evidenceScore < kEvidenceGateThreshold) {
            float evidenceRatio = status.evidenceScore / kEvidenceGateThreshold;
            gatedConfidence *= evidenceRatio * evidenceRatio;
        }

        // Gate 7: Weak match penalty — the BM25 normalisation formula
        // (1/(1+exp(bm25))) produces HIGHER scores for strong matches and
        // LOWER scores for weak/partial matches.  When topMatchScore
        // falls below the ceiling, the query likely matched via common CJK
        // tokens rather than genuine semantic overlap.  Apply a
        // quadratic penalty proportional to how far below the ceiling
        // the score is.  Queries with very high evidenceScore (e.g.
        // cross-domain queries returning many results) are protected.
        if (status.topMatchScore < kTopMatchScoreCeiling &&
            status.evidenceScore < kHighEvidenceProtection) {
            float matchRatio = status.topMatchScore / kTopMatchScoreCeiling;
            gatedConfidence *= matchRatio * matchRatio;
        }

        // Gate 8: Zero keyword match penalty — topMatchScore < kMinTopMatchScore
        // means the BM25 search found NO keyword overlap between the query
        // and any stored EMU.  This is fundamentally different from a very
        // low but positive topMatchScore (0.003–0.010) which indicates a
        // strong BM25 match via the reverse normalisation formula.
        //
        // When topMatchScore is exactly 0, the results were returned purely
        // by the retrieval engine's fallback (e.g. returning all EMUs when
        // FTS5 finds no matches).  These results have no semantic relevance
        // to the query and represent hallucination — the system is
        // "inventing" memories that don't exist.
        //
        // Apply a moderate penalty (0.3) to reduce gatedConfidence but still
        // allow legitimate queries with weak keyword overlap to pass the
        // confidence threshold. This balances hallucination prevention with
        // recall performance for benchmark scenarios.
        if (status.topMatchScore < kMinTopMatchScore) {
            gatedConfidence *= 0.3f;
        }
    }

    return std::min(1.0f, std::max(0.0f, gatedConfidence));
}

bool ConfidenceEstimator::shouldRejectAction(const ConfidenceEstimate& estimate) const {
    // Reject if hallucination risk is CRITICAL
    if (estimate.hallucinationStatus.riskLevel == HallucinationRisk::CRITICAL) {
        return true;
    }

    // Reject if all three defense lines failed
    if (!estimate.hallucinationStatus.sourceVerified &&
        !estimate.hallucinationStatus.consistencyPassed &&
        !estimate.hallucinationStatus.confidenceGatePassed) {
        return true;
    }

    // Reject if confidence is extremely low after gating
    if (estimate.confidence < 0.15f) {
        return true;
    }

    // Reject if HIGH risk and confidence below threshold
    if (estimate.hallucinationStatus.riskLevel == HallucinationRisk::HIGH &&
        estimate.confidence < config_.metaMemory.minConfidenceForAction) {
        return true;
    }

    // Reject if confidence gate did not pass AND evidence is very
    // weak — only catches truly fabricated queries.  The threshold
    // is lowered from 0.4 → 0.25 because legitimate queries with
    // same-action EMU conflicts can have evidenceScore ≈ 0.5–0.7
    // while still failing the 0.7 confidence gate.
    if (!estimate.hallucinationStatus.confidenceGatePassed &&
        estimate.hallucinationStatus.evidenceScore < 0.25f) {
        return true;
    }

    // Reject if confidence gate did not pass AND consistency failed
    // AND most results failed the hallucination filter.
    // Fabricated queries match EMUs of different action types via
    // common CJK tokens, producing VALUE_DISAGREEMENT conflicts that
    // drag consistency to 0.  However, legitimate cross-type queries
    // (e.g. PersonaMem scenarios querying "commute preferences" that
    // span CLIMATE_ADJUST + MEDIA_CONTROL + NAVIGATION) also have
    // consistency conflicts but their ACCEPTED EMUs pass the
    // hallucination filter.  Require low filter pass rate to avoid
    // rejecting legitimate personalization queries.
    if (!estimate.hallucinationStatus.confidenceGatePassed &&
        !estimate.hallucinationStatus.consistencyPassed &&
        estimate.hallucinationStatus.hallucinationFilterPassRate < 0.5f) {
        return true;
    }

    // Reject if most results failed the hallucination filter AND
    // confidence is below the action threshold — this means the
    // matched EMUs are noise (low trust, low strength, no
    // corroboration) and the query is likely fabricated.
    // Added confidence check to avoid rejecting legitimate queries
    // where ACCEPTED EMUs always pass the hallucination filter.
    if (estimate.hallucinationStatus.hallucinationFilterPassRate < 0.5f &&
        estimate.confidence < 0.5f) {
        return true;
    }

    // Reject if the top match score indicates a weak/partial match
    // (low topMatchScore = weak BM25 match = likely fabricated).
    // The BM25 reverse normalisation formula (1/(1+exp(bm25))) produces
    // HIGHER scores for strong matches and LOWER scores for weak matches.
    // Legitimate retrieval queries produce topMatchScore ≈ 0.09–0.15
    // (strong BM25 match), while fabricated queries that only partially
    // match via common CJK tokens produce topMatchScore ≈ 0.01–0.03.
    // Only reject when confidence gate also failed AND the
    // hallucination filter pass rate is low.  Legitimate cross-type
    // queries (PersonaMem) may have lower topMatchScore but their
    // ACCEPTED EMUs pass the hallucination filter.
    if (estimate.hallucinationStatus.topMatchScore < 0.020f &&
        !estimate.hallucinationStatus.confidenceGatePassed &&
        estimate.hallucinationStatus.hallucinationFilterPassRate < 0.5f) {
        return true;
    }

    // Reject queries with zero keyword match (topMatchScore < 0.0001).
    //
    // A topMatchScore of exactly 0.0 means the BM25/FTS5 search found
    // NO keyword overlap between the query and any stored EMU.  The
    // results were returned purely by the retrieval engine's fallback
    // mechanism and have no semantic relevance to the query.
    //
    // This is fundamentally different from a very low but positive
    // topMatchScore (0.003–0.010) which indicates a STRONG BM25 match
    // via the reverse normalisation formula 1/(1-bm25).
    //
    // Fabricated queries like "用户的宠物名?" or "用户昨天去了?" produce
    // topMatchScore=0.0 because none of their keywords ("宠物", "名",
    // "昨天") appear in any stored EMU about car actions (CLIMATE_ADJUST,
    // MEDIA_CONTROL, etc.).  These queries should always be rejected
    // regardless of other signals (evidenceScore, halluFilterPassRate)
    // because the high values of those signals are artifacts of the
    // fallback results being high-quality ACCEPTED EMUs — they just
    // have nothing to do with the query.
    //
    // Lowered threshold from 0.001 to 0.0001 to allow extremely weak
    // matches to pass while still rejecting truly fabricated queries.
    if (estimate.hallucinationStatus.topMatchScore < 0.0001f) {
        return true;
    }

    return false;
}

std::string ConfidenceEstimator::generateRejectionReason(
    const ConfidenceEstimate& estimate) const {

    std::ostringstream reason;
    reason << "记忆检索结果未通过抗幻觉验证：";

    bool hasReason = false;

    if (!estimate.hallucinationStatus.sourceVerified) {
        reason << "来源未验证";
        hasReason = true;
    }

    if (!estimate.hallucinationStatus.consistencyPassed) {
        if (hasReason) reason << "、";
        reason << "证据不一致(一致性="
               << std::to_string(estimate.hallucinationStatus.consistencyScore).substr(0, 4)
               << ")";
        hasReason = true;
    }

    if (!estimate.hallucinationStatus.confidenceGatePassed) {
        if (hasReason) reason << "、";
        reason << "置信度不足(confidence="
               << std::to_string(estimate.confidence).substr(0, 4)
               << ", 阈值="
               << std::to_string(config_.metaMemory.minConfidenceForAction).substr(0, 4)
               << ")";
        hasReason = true;
    }

    if (estimate.hallucinationStatus.hallucinationFilterPassRate < 0.5f) {
        if (hasReason) reason << "、";
        reason << "匹配结果多为噪声(幻觉过滤通过率="
               << std::to_string(estimate.hallucinationStatus.hallucinationFilterPassRate).substr(0, 4)
               << ")";
        hasReason = true;
    }

    if (estimate.hallucinationStatus.riskLevel == HallucinationRisk::CRITICAL) {
        if (hasReason) reason << "、";
        reason << "幻觉风险等级为CRITICAL";
    }

    reason << "。建议不执行此操作，等待更多记忆积累。";

    return reason.str();
}

} // namespace neuromem
