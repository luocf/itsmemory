#pragma once

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "common/config.h"
#include "common/types.h"
#include "core/perceptual_cache/attention_gate.h"
#include "core/working_memory/multi_scale_summarizer.h"

namespace neuromem {

// Decision path taken by the central executive
enum class DecisionPath : int32_t {
    SKILL_FAST_PATH = 0,     // Confidence>0.9, bypass retrieval
    PREDICTION_ERROR = 1,    // Error>threshold, trigger full CAR retrieval
    COGNITIVE_OFFLOADING = 2, // Knowledge query, check semantic memory
    NORMAL_RETRIEVAL = 3,    // Standard CAR retrieval
};

// Decision result from central executive
struct ExecutiveDecision {
    DecisionPath path = DecisionPath::NORMAL_RETRIEVAL;
    std::string explanation;

    // For SKILL_FAST_PATH
    std::optional<SuggestedAction> skillAction;

    // For all paths: assembled context for retrieval
    WorkingMemoryContext workingContext;

    // Task type hint for CAR engine
    TaskType taskType = TaskType::PARTICIPATORY_DIALOG;

    // Fingerprint for retrieval
    Fingerprint contextFingerprint;
};

// Skill lookup callback (injected dependency)
using SkillLookupFn = std::function<std::optional<SuggestedAction>(const Fingerprint&)>;

// Central Executive Simulator - decides processing path
// Implements three decision branches:
// 1. Skill Fast Path: confidence>0.9 → direct action
// 2. Prediction Error: error>threshold → full CAR retrieval
// 3. Cognitive Offloading: knowledge queries → semantic memory
class CentralExecutive {
public:
    explicit CentralExecutive(const Config& config);

    // Make executive decision based on current context
    ExecutiveDecision decide(const FilteredUco& currentUco,
                             const WorkingMemoryContext& workingContext,
                             const SkillLookupFn& skillLookup);

    // Generate context fingerprint from UCO
    Fingerprint generateFingerprint(const FilteredUco& uco) const;

    // Compute prediction error between expected and actual
    float computePredictionError(const FilteredUco& currentUco,
                                 const SuggestedAction& lastSuggestion) const;

    // Set last suggestion for prediction error computation
    void setLastSuggestion(const SuggestedAction& suggestion);

    // Reset on trip start
    void reset();

private:
    DecisionPath determineDecisionPath(const FilteredUco& uco,
                                        const Fingerprint& fingerprint,
                                        const SkillLookupFn& skillLookup,
                                        std::optional<SuggestedAction>& outSkillAction);

    TaskType inferTaskType(const FilteredUco& uco) const;
    bool isKnowledgeQuery(const FilteredUco& uco) const;

    const Config& config_;
    std::optional<SuggestedAction> lastSuggestion_;
    float lastPredictionError_ = 0.0f;
};

} // namespace neuromem
