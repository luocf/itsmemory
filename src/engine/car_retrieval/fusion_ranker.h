#pragma once

#include <array>
#include <mutex>
#include <string>
#include <unordered_set>
#include <vector>

#include "common/config.h"
#include "common/types.h"
#include "engine/car_retrieval/fingerprint_matcher.h"
#include "engine/car_retrieval/keyword_searcher.h"
#include "engine/car_retrieval/vector_searcher.h"
#include "engine/entity_graph/entity_graph_types.h"

namespace neuromem {

// Fused retrieval result with multi-channel scores
struct FusedResult {
    EmuId emuId;
    float fingerprintScore = 0.0f;
    float keywordScore = 0.0f;
    float vectorScore = 0.0f;
    float graphScore = 0.0f;
    float fusedScore = 0.0f;
    Strength engramStrength = 0.0f;
    float temporalDecayFactor = 1.0f;
    float contextSimilarity = 0.0f;
    std::string snippet;
    RetrievalChannel primaryChannel = RetrievalChannel::FINGERPRINT;
    Timestamp emuTimestamp;
};

// Channel weight configuration
struct ChannelWeights {
    float fingerprint = 0.25f;
    float keyword = 0.25f;
    float vector = 0.30f;
    float graph = 0.20f;
};

// Feedback record for adaptive weight learning
struct WeightFeedbackRecord {
    TaskType taskType = TaskType::PARTICIPATORY_DIALOG;
    RetrievalChannel winningChannel = RetrievalChannel::FINGERPRINT;
    bool userAccepted = false;
    Timestamp timestamp;
};

// Per-task-type adaptive weight statistics
struct AdaptiveWeightStats {
    float fingerprintSuccessRate = 0.5f;
    float keywordSuccessRate = 0.5f;
    float vectorSuccessRate = 0.5f;
    int32_t totalFeedbackCount = 0;
    static constexpr int32_t MIN_FEEDBACK_FOR_ADAPTATION = 20;
};

// Dynamic Fusion Ranker - combines results from four retrieval channels (P0 + GraphBoost)
// Score = α·vec + β·kw + γ·fp + δ·graph, weighted by task type
// Enhanced with: temporal decay, context similarity, adaptive weight learning
class FusionRanker {
public:
    explicit FusionRanker(const Config& config);

    // Fuse results from three channels with context-aware ranking
    std::vector<FusedResult> fuse(
        const std::vector<FingerprintMatch>& fingerprintResults,
        const std::vector<KeywordMatch>& keywordResults,
        const std::vector<VectorMatch>& vectorResults,
        TaskType taskType,
        int32_t maxResults = 3,
        const std::vector<GraphMatch>& graphResults = {});

    // Enhanced fuse with current context for similarity scoring
    std::vector<FusedResult> fuseWithContext(
        const std::vector<FingerprintMatch>& fingerprintResults,
        const std::vector<KeywordMatch>& keywordResults,
        const std::vector<VectorMatch>& vectorResults,
        TaskType taskType,
        const ContextSnapshot& currentContext,
        int32_t maxResults = 3,
        const std::vector<GraphMatch>& graphResults = {});

    // Enhanced fuse with context and user preference for personalized ranking
    std::vector<FusedResult> fuseWithPreference(
        const std::vector<FingerprintMatch>& fingerprintResults,
        const std::vector<KeywordMatch>& keywordResults,
        const std::vector<VectorMatch>& vectorResults,
        TaskType taskType,
        const ContextSnapshot& currentContext,
        const UserPreferenceContext& preferenceContext,
        float preferenceBoost,
        int32_t maxResults = 3,
        const std::vector<GraphMatch>& graphResults = {});

    // Get dynamic weights for a task type (may include adaptive adjustments)
    ChannelWeights getWeights(TaskType taskType) const;

    // Record user feedback for adaptive weight learning
    void recordFeedback(const WeightFeedbackRecord& feedback);

    // Get current adaptive stats for a task type
    AdaptiveWeightStats getAdaptiveStats(TaskType taskType) const;

    // Re-apply temporal decay after emuTimestamp has been populated
    // (called by NeuroMemService after filling timestamps from EMU cache)
    void applyTemporalDecay(std::vector<FusedResult>& results) const;

    // Graphiti-style: demote EMUs that have been SUPERSEDES targets so latest
    // location/preference facts outrank stale ones even when keyword scores tie.
    void applySupersedeDemotion(
        std::vector<FusedResult>& results,
        const std::unordered_set<EmuId>& supersededIds) const;

private:
    void computeChannelFusionScores(
        std::unordered_map<EmuId, FusedResult>& resultMap,
        const std::vector<FingerprintMatch>& fingerprintResults,
        const std::vector<KeywordMatch>& keywordResults,
        const std::vector<VectorMatch>& vectorResults,
        const std::vector<GraphMatch>& graphResults,
        ChannelWeights weights) const;

    void applyStrengthWeighting(std::vector<FusedResult>& results) const;
    void applyContextSimilarityBoost(std::vector<FusedResult>& results,
                                      const ContextSnapshot& currentContext) const;
    void applyDiversityPenalty(std::vector<FusedResult>& results) const;
    void applyPreferenceBoost(std::vector<FusedResult>& results,
                               const UserPreferenceContext& preferenceContext,
                               float boostFactor) const;
    void filterByState(std::vector<FusedResult>& results) const;

    // Adaptive weight computation
    ChannelWeights computeAdaptiveWeights(TaskType taskType,
                                           const ChannelWeights& baseWeights) const;

    // Temporal decay: exponential decay based on memory age
    float computeTemporalDecay(Timestamp emuTimestamp) const;

    // Context similarity between EMU context and current context
    float computeContextSimilarity(const ContextSnapshot& emuContext,
                                    const ContextSnapshot& currentContext) const;

    const Config& config_;

    // Adaptive weight learning state (per task type)
    static constexpr int32_t TASK_TYPE_COUNT = 6;
    mutable std::mutex adaptiveMutex_;
    std::array<AdaptiveWeightStats, TASK_TYPE_COUNT> adaptiveStats_;
};

} // namespace neuromem
