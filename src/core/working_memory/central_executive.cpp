#include "core/working_memory/central_executive.h"

#include <algorithm>
#include <functional>
#include <sstream>

#include "common/logger.h"

namespace neuromem {

CentralExecutive::CentralExecutive(const Config& config) : config_(config) {}

ExecutiveDecision CentralExecutive::decide(const FilteredUco& currentUco,
                                            const WorkingMemoryContext& workingContext,
                                            const SkillLookupFn& skillLookup) {
    ExecutiveDecision decision;
    decision.workingContext = workingContext;

    // Generate context fingerprint
    decision.contextFingerprint = generateFingerprint(currentUco);

    // Determine decision path
    decision.path = determineDecisionPath(currentUco, decision.contextFingerprint,
                                           skillLookup, decision.skillAction);

    // Infer task type
    decision.taskType = inferTaskType(currentUco);

    // Generate explanation
    switch (decision.path) {
        case DecisionPath::SKILL_FAST_PATH:
            decision.explanation = "Skill fast path: high-confidence skill matched, "
                                   "bypassing retrieval";
            NM_LOG_INFO("Executive decision: SKILL_FAST_PATH (fingerprint=%s)",
                        decision.contextFingerprint.c_str());
            break;

        case DecisionPath::PREDICTION_ERROR:
            decision.explanation = "Prediction error detected (error=" +
                                   std::to_string(lastPredictionError_) +
                                   "), triggering full CAR retrieval";
            NM_LOG_INFO("Executive decision: PREDICTION_ERROR (error=%.3f)",
                        lastPredictionError_);
            break;

        case DecisionPath::COGNITIVE_OFFLOADING:
            decision.explanation = "Knowledge query detected, checking semantic memory";
            NM_LOG_INFO("Executive decision: COGNITIVE_OFFLOADING");
            break;

        case DecisionPath::NORMAL_RETRIEVAL:
            decision.explanation = "Normal retrieval path";
            NM_LOG_DEBUG("Executive decision: NORMAL_RETRIEVAL");
            break;
    }

    return decision;
}

Fingerprint CentralExecutive::generateFingerprint(const FilteredUco& uco) const {
    // Context fingerprint = hash of (action_type, time_bin, geo_cluster, passenger_count)
    std::ostringstream fingerprintStream;
    fingerprintStream << parsedActionToString(uco.parsedAction);

    if (uco.timeOfDay.has_value()) {
        fingerprintStream << "|" << static_cast<int>(uco.timeOfDay.value());
    } else {
        fingerprintStream << "|?";
    }

    if (uco.geoCluster.has_value()) {
        fingerprintStream << "|" << uco.geoCluster.value();
    } else {
        fingerprintStream << "|?";
    }

    if (uco.passengerCount.has_value()) {
        fingerprintStream << "|" << uco.passengerCount.value();
    } else {
        fingerprintStream << "|1";
    }

    // Simple hash: use the string itself as fingerprint for now
    // In production, use SHA-256 truncated to 16 bytes
    std::string raw = fingerprintStream.str();

    // FNV-1a hash for compact fingerprint
    uint64_t hash = 14695981039346656037ULL;
    for (char ch : raw) {
        hash ^= static_cast<uint64_t>(ch);
        hash *= 1099511628211ULL;
    }

    // Convert to hex string
    char hexBuf[17];
    snprintf(hexBuf, sizeof(hexBuf), "%016llx", static_cast<unsigned long long>(hash));
    return std::string(hexBuf);
}

float CentralExecutive::computePredictionError(const FilteredUco& currentUco,
                                                const SuggestedAction& lastSuggestion) const {
    // Prediction error = mismatch between what we suggested and what user did
    // High error means our prediction was wrong

    float error = 0.0f;

    // Check if action type matches
    std::string currentAction = parsedActionToString(currentUco.parsedAction);
    if (currentAction != lastSuggestion.actionType) {
        error += 0.5f; // Major mismatch: different action type
    }

    // Check if user explicitly rejected (from recent interactions)
    if (!currentUco.recentInteractions.empty()) {
        const auto& lastInteraction = currentUco.recentInteractions.back();
        if (!lastInteraction.userAccepted) {
            error += 0.3f; // User rejected our suggestion
        }
    }

    // Check mood shift (frustrated after our suggestion = bad)
    if (currentUco.driverMood.has_value() &&
        (currentUco.driverMood.value() == DriverMood::FRUSTRATED ||
         currentUco.driverMood.value() == DriverMood::ANGRY)) {
        error += 0.2f;
    }

    return std::min(1.0f, error);
}

void CentralExecutive::setLastSuggestion(const SuggestedAction& suggestion) {
    lastSuggestion_ = suggestion;
}

void CentralExecutive::reset() {
    lastSuggestion_.reset();
    lastPredictionError_ = 0.0f;
}

DecisionPath CentralExecutive::determineDecisionPath(
    const FilteredUco& uco,
    const Fingerprint& fingerprint,
    const SkillLookupFn& skillLookup,
    std::optional<SuggestedAction>& outSkillAction) {

    // Step 1: Check prediction error from last round
    if (lastSuggestion_.has_value()) {
        lastPredictionError_ = computePredictionError(uco, lastSuggestion_.value());
        if (lastPredictionError_ > config_.workingMemory.predictionErrorThreshold) {
            return DecisionPath::PREDICTION_ERROR;
        }
    }

    // Step 2: Check skill fast path
    if (skillLookup) {
        auto skillResult = skillLookup(fingerprint);
        if (skillResult.has_value() &&
            skillResult->confidence >= config_.workingMemory.skillConfidenceThreshold) {
            outSkillAction = skillResult;
            return DecisionPath::SKILL_FAST_PATH;
        }
    }

    // Step 3: Check cognitive offloading (knowledge queries)
    if (isKnowledgeQuery(uco)) {
        return DecisionPath::COGNITIVE_OFFLOADING;
    }

    // Step 4: Default to normal retrieval
    return DecisionPath::NORMAL_RETRIEVAL;
}

TaskType CentralExecutive::inferTaskType(const FilteredUco& uco) const {
    // Infer task type from action and context
    switch (uco.parsedAction) {
        case ParsedAction::VOICE_COMMAND:
            return TaskType::PARTICIPATORY_DIALOG;

        case ParsedAction::NAVIGATION:
        case ParsedAction::TRIP_PLANNING:
            return TaskType::DOMAIN_ARBITRATION;

        case ParsedAction::SYSTEM_ALERT:
            return TaskType::ANOMALY_RECOVERY;

        case ParsedAction::CLIMATE_ADJUST:
        case ParsedAction::MEDIA_CONTROL:
        case ParsedAction::SEAT_ADJUST:
        case ParsedAction::LIGHTING_ADJUST:
        case ParsedAction::WINDOW_CONTROL:
            return TaskType::PROACTIVE_SERVICE;

        case ParsedAction::BLUETOOTH_EVENT:
        case ParsedAction::CHILD_CARE:
        case ParsedAction::ITEM_PLACEMENT:
            return TaskType::CROSS_SESSION_CONTINUATION;

        default:
            return TaskType::PARTICIPATORY_DIALOG;
    }
}

bool CentralExecutive::isKnowledgeQuery(const FilteredUco& uco) const {
    // Detect knowledge queries that should be offloaded to semantic memory
    const auto& text = uco.rawText;
    if (text.empty()) return false;

    // Check for knowledge-seeking patterns
    static const std::vector<std::string> knowledgePatterns = {
        "怎么", "如何", "什么是", "为什么", "多少",
        "在哪", "哪里", "能不能", "可以吗",
        "how", "what", "where", "why", "can"
    };

    for (const auto& pattern : knowledgePatterns) {
        if (text.find(pattern) != std::string::npos) {
            return true;
        }
    }

    return false;
}

} // namespace neuromem
