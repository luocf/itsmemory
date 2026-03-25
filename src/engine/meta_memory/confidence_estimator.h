#pragma once

#include <string>
#include <vector>

#include "common/config.h"
#include "common/types.h"
#include "engine/meta_memory/evidence_checker.h"
#include "engine/meta_memory/trust_weighter.h"

namespace neuromem {

// Hallucination risk level
enum class HallucinationRisk : int32_t {
    NONE = 0,       // No hallucination risk detected
    LOW = 1,        // Minor risk, proceed with caution
    MEDIUM = 2,     // Moderate risk, reduce confidence
    HIGH = 3,       // High risk, consider rejection
    CRITICAL = 4,   // Critical risk, must reject
};

// Defense line status for anti-hallucination pipeline
struct AntiHallucinationStatus {
    // Defense Line 1: Source verification
    bool sourceVerified = false;
    float sourceVerificationScore = 0.0f;

    // Defense Line 2: Consistency check
    bool consistencyPassed = false;
    float consistencyScore = 0.0f;

    // Evidence quality — carried from the evidence scoring stage so that
    // the confidence gating logic can distinguish weak-evidence queries
    // (e.g. fabricated facts that only match noise) from strong ones.
    float evidenceScore = 0.0f;

    // Fraction of results that passed the hallucination filter in
    // TrustWeighter (range [0,1]).  A low rate means most matched
    // results are noise (low trust + low strength + no corroboration),
    // which is a strong signal of a fabricated / hallucinated query.
    float hallucinationFilterPassRate = 1.0f;

    // Weighted score of the top-ranked result.  For legitimate queries
    // the best match has a high BM25/fusion score; for fabricated
    // queries the matches are noise with very low scores.  This is a
    // strong relevance signal independent of EMU quality.
    float topMatchScore = 0.0f;

    // Defense Line 3: Confidence gating
    bool confidenceGatePassed = false;
    float gatedConfidence = 0.0f;

    // Defense Line 4: Rejection mechanism
    bool shouldReject = false;
    std::string rejectionReason;

    HallucinationRisk riskLevel = HallucinationRisk::NONE;
};

// Confidence estimation result
struct ConfidenceEstimate {
    Confidence confidence = 0.0f;
    std::string explanation;
    bool meetsThreshold = false;
    float uncertaintyLevel = 0.0f;

    // Breakdown
    float evidenceScore = 0.0f;
    float consistencyScore = 0.0f;
    float trustScore = 0.0f;
    float strengthScore = 0.0f;
    float verificationScore = 0.0f;

    // Anti-hallucination status
    AntiHallucinationStatus hallucinationStatus;
};

// Confidence Estimator - estimates confidence of suggested actions
// Enhanced with four-line anti-hallucination defense:
//   Line 1: Source verification (TrustWeighter)
//   Line 2: Consistency check (EvidenceChecker)
//   Line 3: Confidence gating (this class)
//   Line 4: Rejection mechanism (this class)
class ConfidenceEstimator {
public:
    explicit ConfidenceEstimator(const Config& config);

    // Estimate confidence for a suggested action
    ConfidenceEstimate estimate(
        const std::vector<TrustWeightedResult>& weightedResults,
        const ConsistencyResult& consistency) const;

    // Full anti-hallucination pipeline estimation
    ConfidenceEstimate estimateWithHallucinationDefense(
        const std::vector<TrustWeightedResult>& weightedResults,
        const ConsistencyResult& consistency) const;

    // Build suggested action with confidence
    SuggestedAction buildSuggestedAction(
        const std::vector<TrustWeightedResult>& weightedResults,
        const ConfidenceEstimate& confidence,
        const std::vector<EvidenceEntry>& evidenceChain,
        Duration retrievalLatency) const;

    // Check if confidence meets minimum threshold for action
    bool meetsActionThreshold(Confidence confidence) const;

    // Generate human-readable explanation
    std::string generateExplanation(const ConfidenceEstimate& estimate,
                                     const std::vector<TrustWeightedResult>& results) const;

    // Assess hallucination risk level
    HallucinationRisk assessHallucinationRisk(
        const ConfidenceEstimate& estimate) const;

private:
    float computeEvidenceScore(const std::vector<TrustWeightedResult>& results) const;
    float computeUncertainty(const ConfidenceEstimate& estimate) const;
    float computeVerificationScore(const std::vector<TrustWeightedResult>& results) const;

    // Defense Line 3: Confidence gating — apply penalties for risk factors
    float applyConfidenceGating(float rawConfidence,
                                 const AntiHallucinationStatus& status) const;

    // Defense Line 4: Determine if the action should be rejected
    bool shouldRejectAction(const ConfidenceEstimate& estimate) const;
    std::string generateRejectionReason(const ConfidenceEstimate& estimate) const;

    const Config& config_;
};

} // namespace neuromem
