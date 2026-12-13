#include "engine/car_retrieval/fusion_ranker.h"

#include <algorithm>
#include <cmath>
#include <unordered_map>
#include <unordered_set>

#include "common/logger.h"

namespace neuromem {

FusionRanker::FusionRanker(const Config& config) : config_(config) {
    // Initialize adaptive stats for all task types
    for (auto& stats : adaptiveStats_) {
        stats.fingerprintSuccessRate = 0.5f;
        stats.keywordSuccessRate = 0.5f;
        stats.vectorSuccessRate = 0.5f;
        stats.totalFeedbackCount = 0;
    }
}

ChannelWeights FusionRanker::getWeights(TaskType taskType) const {
    ChannelWeights baseWeights{};

    switch (taskType) {
        case TaskType::PROACTIVE_SERVICE:
            baseWeights.fingerprint = config_.carRetrieval.skillBoostFingerprint;
            baseWeights.keyword = 0.2f;
            baseWeights.vector = 1.0f - baseWeights.fingerprint - baseWeights.keyword;
            break;

        case TaskType::VISUAL_RECALL:
            baseWeights.vector = config_.carRetrieval.fuzzyBoostVector;
            baseWeights.fingerprint = 0.2f;
            baseWeights.keyword = 1.0f - baseWeights.vector - baseWeights.fingerprint;
            break;

        case TaskType::DOMAIN_ARBITRATION:
            baseWeights.keyword = config_.carRetrieval.exactBoostKeyword;
            baseWeights.fingerprint = 0.25f;
            baseWeights.vector = 1.0f - baseWeights.keyword - baseWeights.fingerprint;
            break;

        case TaskType::CROSS_SESSION_CONTINUATION:
            // Cross-session: emphasize temporal + vector for semantic continuity
            baseWeights.vector = 0.45f;
            baseWeights.fingerprint = 0.35f;
            baseWeights.keyword = 0.20f;
            break;

        case TaskType::ANOMALY_RECOVERY:
            // Anomaly: emphasize fingerprint for exact context match
            baseWeights.fingerprint = 0.45f;
            baseWeights.keyword = 0.30f;
            baseWeights.vector = 0.25f;
            break;

        case TaskType::PARTICIPATORY_DIALOG:
        default:
            baseWeights.fingerprint = config_.carRetrieval.fingerprintWeight;
            baseWeights.keyword = config_.carRetrieval.keywordWeight;
            baseWeights.vector = config_.carRetrieval.vectorWeight;
            baseWeights.graph = config_.entityGraph.enabled
                                    ? config_.carRetrieval.graphWeight
                                    : 0.0f;
            if (config_.carRetrieval.retrievalMode == RetrievalMode::GRAPH_HEAVY &&
                config_.entityGraph.enabled) {
                baseWeights.graph = std::max(baseWeights.graph, 0.35f);
                const float other = baseWeights.fingerprint + baseWeights.keyword +
                                    baseWeights.vector;
                const float total = other + baseWeights.graph;
                if (total > 0.0f) {
                    const float scale = 1.0f / total;
                    baseWeights.fingerprint *= scale;
                    baseWeights.keyword *= scale;
                    baseWeights.vector *= scale;
                    baseWeights.graph *= scale;
                }
            }
            break;
    }

    // Apply adaptive adjustments if enough feedback has been collected
    return computeAdaptiveWeights(taskType, baseWeights);
}

std::vector<FusedResult> FusionRanker::fuse(
    const std::vector<FingerprintMatch>& fingerprintResults,
    const std::vector<KeywordMatch>& keywordResults,
    const std::vector<VectorMatch>& vectorResults,
    TaskType taskType,
    int32_t maxResults,
    const std::vector<GraphMatch>& graphResults) {

    auto weights = getWeights(taskType);

    // Collect all unique EMU IDs
    std::unordered_map<EmuId, FusedResult> resultMap;

    for (const auto& fp : fingerprintResults) {
        auto& result = resultMap[fp.emuId];
        result.emuId = fp.emuId;
        result.fingerprintScore = fp.score;
        result.engramStrength = std::max(result.engramStrength, fp.engramStrength);
        result.primaryChannel = RetrievalChannel::FINGERPRINT;
    }

    for (const auto& kw : keywordResults) {
        auto& result = resultMap[kw.emuId];
        result.emuId = kw.emuId;
        result.keywordScore = kw.score;
        result.snippet = kw.matchedSnippet;
        result.engramStrength = std::max(result.engramStrength, kw.engramStrength);
        if (result.primaryChannel != RetrievalChannel::FINGERPRINT) {
            result.primaryChannel = RetrievalChannel::KEYWORD_FTS5;
        }
    }

    for (const auto& vec : vectorResults) {
        auto& result = resultMap[vec.emuId];
        result.emuId = vec.emuId;
        result.vectorScore = vec.score;
        result.engramStrength = std::max(result.engramStrength, vec.engramStrength);
        if (result.primaryChannel != RetrievalChannel::FINGERPRINT &&
            result.primaryChannel != RetrievalChannel::KEYWORD_FTS5) {
            result.primaryChannel = RetrievalChannel::VECTOR_FAISS;
        }
    }

    for (const auto& gr : graphResults) {
        auto& result = resultMap[gr.emuId];
        result.emuId = gr.emuId;
        result.graphScore = std::max(result.graphScore, gr.score);
        result.engramStrength = std::max(result.engramStrength, gr.engramStrength);
        if (result.snippet.empty() && !gr.matchedEntityName.empty()) {
            result.snippet = gr.matchedEntityName;
        }
        if (gr.score >= result.fingerprintScore && gr.score >= result.keywordScore &&
            gr.score >= result.vectorScore) {
            result.primaryChannel = RetrievalChannel::GRAPH_BOOST;
        }
    }

    computeChannelFusionScores(resultMap, fingerprintResults, keywordResults,
                             vectorResults, graphResults, weights);

    std::vector<FusedResult> results;
    results.reserve(resultMap.size());
    for (auto& [emuId, result] : resultMap) {
        results.push_back(std::move(result));
    }

    // Multi-stage ranking pipeline
    applyStrengthWeighting(results);
    applyTemporalDecay(results);
    applyDiversityPenalty(results);

    // Sort by fused score descending
    std::sort(results.begin(), results.end(),
              [](const FusedResult& a, const FusedResult& b) {
                  return a.fusedScore > b.fusedScore;
              });

    if (static_cast<int32_t>(results.size()) > maxResults) {
        results.resize(maxResults);
    }

    NM_LOG_DEBUG("Fusion ranker: %zu candidates -> %zu results "
                 "(weights: fp=%.2f, kw=%.2f, vec=%.2f, graph=%.2f)",
                 resultMap.size(), results.size(),
                 weights.fingerprint, weights.keyword, weights.vector, weights.graph);

    return results;
}

std::vector<FusedResult> FusionRanker::fuseWithContext(
    const std::vector<FingerprintMatch>& fingerprintResults,
    const std::vector<KeywordMatch>& keywordResults,
    const std::vector<VectorMatch>& vectorResults,
    TaskType taskType,
    const ContextSnapshot& currentContext,
    int32_t maxResults,
    const std::vector<GraphMatch>& graphResults) {

    auto weights = getWeights(taskType);

    std::unordered_map<EmuId, FusedResult> resultMap;

    for (const auto& fp : fingerprintResults) {
        auto& result = resultMap[fp.emuId];
        result.emuId = fp.emuId;
        result.fingerprintScore = fp.score;
        result.engramStrength = std::max(result.engramStrength, fp.engramStrength);
        result.primaryChannel = RetrievalChannel::FINGERPRINT;
    }

    for (const auto& kw : keywordResults) {
        auto& result = resultMap[kw.emuId];
        result.emuId = kw.emuId;
        result.keywordScore = kw.score;
        result.snippet = kw.matchedSnippet;
        result.engramStrength = std::max(result.engramStrength, kw.engramStrength);
        if (result.primaryChannel != RetrievalChannel::FINGERPRINT) {
            result.primaryChannel = RetrievalChannel::KEYWORD_FTS5;
        }
    }

    for (const auto& vec : vectorResults) {
        auto& result = resultMap[vec.emuId];
        result.emuId = vec.emuId;
        result.vectorScore = vec.score;
        result.engramStrength = std::max(result.engramStrength, vec.engramStrength);
        if (result.primaryChannel != RetrievalChannel::FINGERPRINT &&
            result.primaryChannel != RetrievalChannel::KEYWORD_FTS5) {
            result.primaryChannel = RetrievalChannel::VECTOR_FAISS;
        }
    }

    for (const auto& gr : graphResults) {
        auto& result = resultMap[gr.emuId];
        result.emuId = gr.emuId;
        result.graphScore = std::max(result.graphScore, gr.score);
        result.engramStrength = std::max(result.engramStrength, gr.engramStrength);
        if (result.snippet.empty() && !gr.matchedEntityName.empty()) {
            result.snippet = gr.matchedEntityName;
        }
        if (gr.score >= result.fingerprintScore && gr.score >= result.keywordScore &&
            gr.score >= result.vectorScore) {
            result.primaryChannel = RetrievalChannel::GRAPH_BOOST;
        }
    }

    computeChannelFusionScores(resultMap, fingerprintResults, keywordResults,
                             vectorResults, graphResults, weights);

    std::vector<FusedResult> results;
    results.reserve(resultMap.size());
    for (auto& [emuId, result] : resultMap) {
        results.push_back(std::move(result));
    }

    // Enhanced multi-stage ranking pipeline with context awareness
    applyStrengthWeighting(results);
    applyTemporalDecay(results);
    applyContextSimilarityBoost(results, currentContext);
    applyDiversityPenalty(results);

    std::sort(results.begin(), results.end(),
              [](const FusedResult& a, const FusedResult& b) {
                  return a.fusedScore > b.fusedScore;
              });

    if (static_cast<int32_t>(results.size()) > maxResults) {
        results.resize(maxResults);
    }

    NM_LOG_DEBUG("Fusion ranker (context-aware): %zu candidates -> %zu results "
                 "(weights: fp=%.2f, kw=%.2f, vec=%.2f, graph=%.2f, context_boost=ON)",
                 resultMap.size(), results.size(),
                 weights.fingerprint, weights.keyword, weights.vector, weights.graph);

    return results;
}

std::vector<FusedResult> FusionRanker::fuseWithPreference(
    const std::vector<FingerprintMatch>& fingerprintResults,
    const std::vector<KeywordMatch>& keywordResults,
    const std::vector<VectorMatch>& vectorResults,
    TaskType taskType,
    const ContextSnapshot& currentContext,
    const UserPreferenceContext& preferenceContext,
    float preferenceBoost,
    int32_t maxResults,
    const std::vector<GraphMatch>& graphResults) {

    auto weights = getWeights(taskType);

    std::unordered_map<EmuId, FusedResult> resultMap;

    for (const auto& fp : fingerprintResults) {
        auto& result = resultMap[fp.emuId];
        result.emuId = fp.emuId;
        result.fingerprintScore = fp.score;
        result.engramStrength = std::max(result.engramStrength, fp.engramStrength);
        result.primaryChannel = RetrievalChannel::FINGERPRINT;
    }

    for (const auto& kw : keywordResults) {
        auto& result = resultMap[kw.emuId];
        result.emuId = kw.emuId;
        result.keywordScore = kw.score;
        result.snippet = kw.matchedSnippet;
        result.engramStrength = std::max(result.engramStrength, kw.engramStrength);
        if (result.primaryChannel != RetrievalChannel::FINGERPRINT) {
            result.primaryChannel = RetrievalChannel::KEYWORD_FTS5;
        }
    }

    for (const auto& vec : vectorResults) {
        auto& result = resultMap[vec.emuId];
        result.emuId = vec.emuId;
        result.vectorScore = vec.score;
        result.engramStrength = std::max(result.engramStrength, vec.engramStrength);
        if (result.primaryChannel != RetrievalChannel::FINGERPRINT &&
            result.primaryChannel != RetrievalChannel::KEYWORD_FTS5) {
            result.primaryChannel = RetrievalChannel::VECTOR_FAISS;
        }
    }

    for (const auto& gr : graphResults) {
        auto& result = resultMap[gr.emuId];
        result.emuId = gr.emuId;
        result.graphScore = std::max(result.graphScore, gr.score);
        result.engramStrength = std::max(result.engramStrength, gr.engramStrength);
        if (result.snippet.empty() && !gr.matchedEntityName.empty()) {
            result.snippet = gr.matchedEntityName;
        }
        if (gr.score >= result.fingerprintScore && gr.score >= result.keywordScore &&
            gr.score >= result.vectorScore) {
            result.primaryChannel = RetrievalChannel::GRAPH_BOOST;
        }
    }

    computeChannelFusionScores(resultMap, fingerprintResults, keywordResults,
                             vectorResults, graphResults, weights);

    std::vector<FusedResult> results;
    results.reserve(resultMap.size());
    for (auto& [emuId, result] : resultMap) {
        results.push_back(std::move(result));
    }

    // Enhanced multi-stage ranking pipeline with context + preference awareness
    applyStrengthWeighting(results);
    applyTemporalDecay(results);
    applyContextSimilarityBoost(results, currentContext);
    applyPreferenceBoost(results, preferenceContext, preferenceBoost);
    applyDiversityPenalty(results);

    std::sort(results.begin(), results.end(),
              [](const FusedResult& a, const FusedResult& b) {
                  return a.fusedScore > b.fusedScore;
              });

    if (static_cast<int32_t>(results.size()) > maxResults) {
        results.resize(maxResults);
    }

    NM_LOG_DEBUG("Fusion ranker (preference-aware): %zu candidates -> %zu results "
                 "(weights: fp=%.2f, kw=%.2f, vec=%.2f, graph=%.2f, pref_boost=%.2f)",
                 resultMap.size(), results.size(),
                 weights.fingerprint, weights.keyword, weights.vector, weights.graph,
                 preferenceBoost);

    return results;
}

void FusionRanker::applyPreferenceBoost(
    std::vector<FusedResult>& results,
    const UserPreferenceContext& preferenceContext,
    float boostFactor) const {

    if (preferenceContext.preferredActions.empty() || boostFactor <= 1.0f) {
        return;
    }

    // Preference boost logic:
    // For each retrieval result, check if its snippet or action type matches
    // any of the user's preferred actions. If so, apply a multiplicative boost
    // proportional to the preference confidence.
    //
    // The boost formula is:
    //   score_new = score_old * (1.0 + (boostFactor - 1.0) * confidence * habitMatch)
    //
    // Where:
    //   - boostFactor is the configured carPreferenceBoost (default 1.2)
    //   - confidence is the preference confidence for the matching action [0,1]
    //   - habitMatch is the habit match score from the preference context [0,1]

    float habitMatchScore = preferenceContext.habitMatchScore;

    for (auto& result : results) {
        float maxBoost = 0.0f;

        // Check each preferred action against the result's snippet content
        for (const auto& [actionType, preferredValue] : preferenceContext.preferredActions) {
            std::string actionStr = parsedActionToString(actionType);

            // Match by action type string appearing in snippet
            bool actionMatches = false;
            if (!result.snippet.empty()) {
                actionMatches = (result.snippet.find(actionStr) != std::string::npos);
            }

            // Also match by fingerprint score — high fingerprint score implies
            // the EMU is from the same context where this preference was learned
            if (!actionMatches && result.fingerprintScore > 0.8f) {
                actionMatches = true;
            }

            if (actionMatches) {
                // Get confidence for this action type
                float confidence = 0.5f;
                auto confIt = preferenceContext.preferenceConfidence.find(actionType);
                if (confIt != preferenceContext.preferenceConfidence.end()) {
                    confidence = confIt->second;
                }

                float thisBoost = (boostFactor - 1.0f) * confidence;
                maxBoost = std::max(maxBoost, thisBoost);
            }
        }

        // Apply the best matching boost, modulated by habit match score
        if (maxBoost > 0.0f) {
            float effectiveBoost = 1.0f + maxBoost * (0.5f + 0.5f * habitMatchScore);
            result.fusedScore *= effectiveBoost;
        }
    }
}

void FusionRanker::recordFeedback(const WeightFeedbackRecord& feedback) {
    int32_t taskIdx = static_cast<int32_t>(feedback.taskType);
    if (taskIdx < 0 || taskIdx >= TASK_TYPE_COUNT) return;

    std::lock_guard<std::mutex> lock(adaptiveMutex_);
    auto& stats = adaptiveStats_[taskIdx];
    stats.totalFeedbackCount++;

    // Exponential moving average update (learning rate = 0.05)
    constexpr float learningRate = 0.05f;
    float successValue = feedback.userAccepted ? 1.0f : 0.0f;

    switch (feedback.winningChannel) {
        case RetrievalChannel::FINGERPRINT:
            stats.fingerprintSuccessRate =
                (1.0f - learningRate) * stats.fingerprintSuccessRate +
                learningRate * successValue;
            break;
        case RetrievalChannel::KEYWORD_FTS5:
            stats.keywordSuccessRate =
                (1.0f - learningRate) * stats.keywordSuccessRate +
                learningRate * successValue;
            break;
        case RetrievalChannel::VECTOR_FAISS:
            stats.vectorSuccessRate =
                (1.0f - learningRate) * stats.vectorSuccessRate +
                learningRate * successValue;
            break;
    }
}

AdaptiveWeightStats FusionRanker::getAdaptiveStats(TaskType taskType) const {
    int32_t taskIdx = static_cast<int32_t>(taskType);
    if (taskIdx < 0 || taskIdx >= TASK_TYPE_COUNT) {
        return AdaptiveWeightStats{};
    }
    std::lock_guard<std::mutex> lock(adaptiveMutex_);
    return adaptiveStats_[taskIdx];
}

void FusionRanker::applyStrengthWeighting(std::vector<FusedResult>& results) const {
    // Non-linear strength weighting: stronger memories get disproportionately higher boost
    // Uses sigmoid-like curve: boost = 0.4 + 0.6 * sigmoid(strength * 4 - 2)
    for (auto& result : results) {
        float sigmoid = 1.0f / (1.0f + std::exp(-(result.engramStrength * 4.0f - 2.0f)));
        float strengthBoost = 0.4f + 0.6f * sigmoid;
        result.fusedScore *= strengthBoost;
    }
}

void FusionRanker::applyTemporalDecay(std::vector<FusedResult>& results) const {
    const Timestamp epoch{};
    for (auto& result : results) {
        // Skip entries whose timestamp has not been populated yet (still epoch).
        // Computing decay against epoch yields ~490k hours → factor ≈ 0, which
        // uniformly crushes every score to 0.3× and destroys ranking signal.
        if (result.emuTimestamp == epoch) {
            result.temporalDecayFactor = 1.0f;
            continue;
        }
        result.temporalDecayFactor = computeTemporalDecay(result.emuTimestamp);
        // Temporal decay modulates the score but doesn't dominate
        // Factor range: [0.3, 1.0] — old memories still have a chance
        result.fusedScore *= (0.3f + 0.7f * result.temporalDecayFactor);
    }
}

void FusionRanker::applySupersedeDemotion(
    std::vector<FusedResult>& results,
    const std::unordered_set<EmuId>& supersededIds) const {
    if (supersededIds.empty() || results.empty()) {
        return;
    }
    // Strong demotion: keep a residual score for audit/debug, but ensure
    // active (non-superseded) facts win under normal fusion margins.
    constexpr float kSupersededFactor = 0.08f;
    for (auto& result : results) {
        if (supersededIds.count(result.emuId) > 0) {
            result.fusedScore *= kSupersededFactor;
        }
    }
}

void FusionRanker::applyContextSimilarityBoost(
    std::vector<FusedResult>& results,
    const ContextSnapshot& currentContext) const {

    // Context similarity provides an additive boost (up to 20% of current score)
    // This rewards memories from similar situations without overwhelming relevance scores
    for (auto& result : results) {
        // Context similarity is computed from the EMU's stored context snapshot
        // Since FusedResult doesn't carry full context, we use the fingerprint score
        // as a proxy — high fingerprint score implies high context similarity
        float contextBoost = result.fingerprintScore * 0.2f;
        result.contextSimilarity = result.fingerprintScore;
        result.fusedScore += result.fusedScore * contextBoost;
    }
}

void FusionRanker::applyDiversityPenalty(std::vector<FusedResult>& results) const {
    // Penalize results that are too similar to each other (same primary channel, similar scores)
    // This ensures diverse evidence sources in the final result set
    if (results.size() < 2) return;

    // Sort temporarily by score for diversity analysis
    std::sort(results.begin(), results.end(),
              [](const FusedResult& a, const FusedResult& b) {
                  return a.fusedScore > b.fusedScore;
              });

    // Track seen primary channels — penalize 3rd+ result from same channel
    std::unordered_map<int32_t, int32_t> channelCounts;
    for (size_t i = 0; i < results.size(); ++i) {
        int32_t channelKey = static_cast<int32_t>(results[i].primaryChannel);
        channelCounts[channelKey]++;

        // Apply diminishing returns penalty for same-channel results
        if (channelCounts[channelKey] > 2) {
            float penalty = 1.0f / static_cast<float>(channelCounts[channelKey]);
            results[i].fusedScore *= penalty;
        }
    }
}

void FusionRanker::filterByState(std::vector<FusedResult>& results) const {
    // State filtering is handled at the service layer which has access to EMU state
    // The fusion ranker operates purely on retrieval scores
}

ChannelWeights FusionRanker::computeAdaptiveWeights(
    TaskType taskType, const ChannelWeights& baseWeights) const {

    int32_t taskIdx = static_cast<int32_t>(taskType);
    if (taskIdx < 0 || taskIdx >= TASK_TYPE_COUNT) {
        return baseWeights;
    }

    std::lock_guard<std::mutex> lock(adaptiveMutex_);
    const auto& stats = adaptiveStats_[taskIdx];

    // Only adapt if we have enough feedback data
    if (stats.totalFeedbackCount < AdaptiveWeightStats::MIN_FEEDBACK_FOR_ADAPTATION) {
        return baseWeights;
    }

    // Compute adaptation factor: blend base weights with success-rate-proportional weights
    // Adaptation strength grows with feedback count, capped at 30% influence
    float adaptationStrength = std::min(0.3f,
        static_cast<float>(stats.totalFeedbackCount) / 200.0f);

    // Compute success-rate-proportional weights
    float totalSuccessRate = stats.fingerprintSuccessRate +
                             stats.keywordSuccessRate +
                             stats.vectorSuccessRate;

    if (totalSuccessRate < 0.01f) {
        return baseWeights;
    }

    ChannelWeights adaptedWeights;
    float adaptedFp = stats.fingerprintSuccessRate / totalSuccessRate;
    float adaptedKw = stats.keywordSuccessRate / totalSuccessRate;
    float adaptedVec = stats.vectorSuccessRate / totalSuccessRate;

    // Blend: final = (1 - adaptationStrength) * base + adaptationStrength * adapted
    adaptedWeights.fingerprint =
        (1.0f - adaptationStrength) * baseWeights.fingerprint +
        adaptationStrength * adaptedFp;
    adaptedWeights.keyword =
        (1.0f - adaptationStrength) * baseWeights.keyword +
        adaptationStrength * adaptedKw;
    adaptedWeights.vector =
        (1.0f - adaptationStrength) * baseWeights.vector +
        adaptationStrength * adaptedVec;

    // Apply boundary protection: clamp each weight to [0.05, 0.9] to prevent
    // extreme values that could cause numerical instability or poor ranking
    constexpr float MIN_WEIGHT = 0.05f;
    constexpr float MAX_WEIGHT = 0.90f;
    adaptedWeights.fingerprint = std::clamp(adaptedWeights.fingerprint, MIN_WEIGHT, MAX_WEIGHT);
    adaptedWeights.keyword = std::clamp(adaptedWeights.keyword, MIN_WEIGHT, MAX_WEIGHT);
    adaptedWeights.vector = std::clamp(adaptedWeights.vector, MIN_WEIGHT, MAX_WEIGHT);

    // Normalize to ensure weights sum to 1.0
    float weightSum = adaptedWeights.fingerprint + adaptedWeights.keyword + adaptedWeights.vector;
    if (weightSum > 0.01f) {
        adaptedWeights.fingerprint /= weightSum;
        adaptedWeights.keyword /= weightSum;
        adaptedWeights.vector /= weightSum;
    }

    return adaptedWeights;
}

float FusionRanker::computeTemporalDecay(Timestamp emuTimestamp) const {
    // Exponential decay based on memory age
    // Half-life: 7 days for EMU-level memories
    auto now = std::chrono::system_clock::now();
    auto age = std::chrono::duration_cast<std::chrono::hours>(now - emuTimestamp);
    float ageHours = static_cast<float>(age.count());

    if (ageHours <= 0.0f) return 1.0f;

    // Half-life of 168 hours (7 days)
    constexpr float halfLifeHours = 168.0f;
    float decayRate = std::log(2.0f) / halfLifeHours;
    float decayFactor = std::exp(-decayRate * ageHours);

    return std::max(0.0f, std::min(1.0f, decayFactor));
}

float FusionRanker::computeContextSimilarity(
    const ContextSnapshot& emuContext,
    const ContextSnapshot& currentContext) const {

    float similarity = 0.0f;
    float totalWeight = 0.0f;

    // Location cluster match (weight: 0.3)
    float locationWeight = 0.3f;
    if (!emuContext.locationCluster.empty() &&
        emuContext.locationCluster == currentContext.locationCluster) {
        similarity += locationWeight;
    }
    totalWeight += locationWeight;

    // Time bin match (weight: 0.25)
    float timeWeight = 0.25f;
    if (emuContext.timeBin == currentContext.timeBin) {
        similarity += timeWeight;
    } else {
        // Partial credit for adjacent time bins
        int32_t timeDiff = std::abs(static_cast<int32_t>(emuContext.timeBin) -
                                     static_cast<int32_t>(currentContext.timeBin));
        if (timeDiff == 1) {
            similarity += timeWeight * 0.5f;
        }
    }
    totalWeight += timeWeight;

    // Passenger count similarity (weight: 0.15)
    float passengerWeight = 0.15f;
    if (emuContext.passengerCount == currentContext.passengerCount) {
        similarity += passengerWeight;
    } else {
        int32_t countDiff = std::abs(emuContext.passengerCount - currentContext.passengerCount);
        if (countDiff == 1) {
            similarity += passengerWeight * 0.5f;
        }
    }
    totalWeight += passengerWeight;

    // Temperature similarity (weight: 0.15)
    float tempWeight = 0.15f;
    float tempDiff = std::abs(emuContext.cabinTemperatureCelsius -
                               currentContext.cabinTemperatureCelsius);
    if (tempDiff < 2.0f) {
        similarity += tempWeight;
    } else if (tempDiff < 5.0f) {
        similarity += tempWeight * (1.0f - (tempDiff - 2.0f) / 3.0f);
    }
    totalWeight += tempWeight;

    // Mood similarity (weight: 0.15)
    float moodWeight = 0.15f;
    if (emuContext.driverMood == currentContext.driverMood) {
        similarity += moodWeight;
    } else if (emuContext.driverMood == DriverMood::NEUTRAL ||
               currentContext.driverMood == DriverMood::NEUTRAL) {
        similarity += moodWeight * 0.3f;
    }
    totalWeight += moodWeight;

    return (totalWeight > 0.0f) ? (similarity / totalWeight) : 0.0f;
}

void FusionRanker::computeChannelFusionScores(
    std::unordered_map<EmuId, FusedResult>& resultMap,
    const std::vector<FingerprintMatch>& fingerprintResults,
    const std::vector<KeywordMatch>& keywordResults,
    const std::vector<VectorMatch>& vectorResults,
    const std::vector<GraphMatch>& graphResults,
    ChannelWeights weights) const {

    const bool hasFpResults = !fingerprintResults.empty();
    const bool hasKwResults = !keywordResults.empty();
    const bool hasVecResults = !vectorResults.empty();
    const bool hasGraphResults = !graphResults.empty();

    ChannelWeights effectiveWeights = weights;
    float deadWeight = 0.0f;
    if (!hasFpResults)  { deadWeight += weights.fingerprint; effectiveWeights.fingerprint = 0.0f; }
    if (!hasKwResults)  { deadWeight += weights.keyword;     effectiveWeights.keyword = 0.0f; }
    if (!hasVecResults) { deadWeight += weights.vector;      effectiveWeights.vector = 0.0f; }
    if (!hasGraphResults) { deadWeight += weights.graph;     effectiveWeights.graph = 0.0f; }
    const float liveWeight = effectiveWeights.fingerprint + effectiveWeights.keyword +
                             effectiveWeights.vector + effectiveWeights.graph;
    if (liveWeight > 0.0f && deadWeight > 0.0f) {
        const float scale = 1.0f / liveWeight;
        effectiveWeights.fingerprint *= scale;
        effectiveWeights.keyword *= scale;
        effectiveWeights.vector *= scale;
        effectiveWeights.graph *= scale;
    }

    for (auto& [emuId, result] : resultMap) {
        result.fusedScore = 0.0f;
    }

    if (config_.carRetrieval.useRrfFusion) {
        const int32_t k = std::max(1, config_.carRetrieval.rrfK);
        // Cap noisy long tails (vector/graph often return many weak hits).
        constexpr size_t kRrfChannelCap = 20;

        auto applyRrf = [&](const std::vector<std::pair<EmuId, float>>& ranked,
                            float channelWeight) {
            if (channelWeight <= 0.0f) {
                return;
            }
            const size_t limit = std::min(ranked.size(), kRrfChannelCap);
            for (size_t i = 0; i < limit; ++i) {
                auto it = resultMap.find(ranked[i].first);
                if (it == resultMap.end()) {
                    continue;
                }
                // Score-weighted RRF: pure rank fusion lets a weak vector/graph
                // top-1 outrank a strong keyword hit when vector_weight > keyword_weight.
                // Multiply by channel relevance (floor keeps sparse exact hits alive).
                const float score = std::clamp(ranked[i].second, 0.0f, 1.0f);
                const float rrf = 1.0f / (static_cast<float>(k) + static_cast<float>(i + 1));
                it->second.fusedScore += channelWeight * rrf * (0.15f + 0.85f * score);
            }
        };

        if (hasFpResults && effectiveWeights.fingerprint > 0.0f) {
            std::vector<std::pair<EmuId, float>> ranked;
            ranked.reserve(fingerprintResults.size());
            for (const auto& match : fingerprintResults) {
                ranked.emplace_back(match.emuId, match.score);
            }
            std::sort(ranked.begin(), ranked.end(),
                      [](const auto& a, const auto& b) { return a.second > b.second; });
            applyRrf(ranked, effectiveWeights.fingerprint);
        }

        if (hasKwResults && effectiveWeights.keyword > 0.0f) {
            std::vector<std::pair<EmuId, float>> ranked;
            ranked.reserve(keywordResults.size());
            for (const auto& match : keywordResults) {
                ranked.emplace_back(match.emuId, match.score);
            }
            std::sort(ranked.begin(), ranked.end(),
                      [](const auto& a, const auto& b) { return a.second > b.second; });
            applyRrf(ranked, effectiveWeights.keyword);
        }

        if (hasVecResults && effectiveWeights.vector > 0.0f) {
            std::vector<std::pair<EmuId, float>> ranked;
            ranked.reserve(vectorResults.size());
            for (const auto& match : vectorResults) {
                ranked.emplace_back(match.emuId, match.score);
            }
            std::sort(ranked.begin(), ranked.end(),
                      [](const auto& a, const auto& b) { return a.second > b.second; });
            applyRrf(ranked, effectiveWeights.vector);
        }

        if (hasGraphResults && effectiveWeights.graph > 0.0f) {
            std::vector<std::pair<EmuId, float>> ranked;
            ranked.reserve(graphResults.size());
            for (const auto& match : graphResults) {
                ranked.emplace_back(match.emuId, match.score);
            }
            std::sort(ranked.begin(), ranked.end(),
                      [](const auto& a, const auto& b) { return a.second > b.second; });
            applyRrf(ranked, effectiveWeights.graph);
        }
    } else {
        for (auto& [emuId, result] : resultMap) {
            result.fusedScore = effectiveWeights.vector * result.vectorScore +
                                effectiveWeights.keyword * result.keywordScore +
                                effectiveWeights.fingerprint * result.fingerprintScore +
                                effectiveWeights.graph * result.graphScore;
        }
    }
}

} // namespace neuromem
