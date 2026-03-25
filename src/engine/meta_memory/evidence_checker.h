#pragma once

#include <string>
#include <vector>

#include "common/config.h"
#include "common/types.h"
#include "engine/engram_lifecycle/emu_generator.h"

namespace neuromem {

// Conflict type classification
enum class ConflictType : int32_t {
    NONE = 0,
    VALUE_DISAGREEMENT = 1,    // Same action, different values
    TEMPORAL_OVERRIDE = 2,     // Newer preference overrides older
    CONTEXT_DEPENDENT = 3,     // Different values valid in different contexts
    CONTRADICTORY = 4,         // Logically contradictory statements
};

// Conflict detection result
struct ConflictResult {
    bool hasConflict = false;
    ConflictType conflictType = ConflictType::NONE;
    std::string conflictDescription;
    std::vector<std::string> conflictingSourceIds;
    float conflictSeverity = 0.0f; // [0,1]
    std::string resolution;
    std::string preferredSourceId;  // Which source wins the conflict
    float temporalGapHours = 0.0f;  // Time gap between conflicting memories
};

// Evidence consistency check result
struct ConsistencyResult {
    bool isConsistent = true;
    int32_t totalSources = 0;
    int32_t supportingSources = 0;
    int32_t conflictingSources = 0;
    int32_t temporalOverrides = 0;   // Conflicts resolved by temporal ordering
    int32_t contextDependentConflicts = 0; // Conflicts due to different contexts
    std::vector<ConflictResult> conflicts;
    float overallConsistency = 1.0f; // [0,1]
    float temporalCoherence = 1.0f;  // [0,1] how well-ordered the evidence is
};

// Knowledge version entry for tracking preference evolution
struct KnowledgeVersion {
    std::string key;           // e.g., "climate::preferred_temp_c"
    std::string value;         // Current value
    std::string previousValue; // Previous value (if updated)
    Timestamp effectiveFrom;
    Timestamp effectiveUntil;  // epoch = still current
    float confidence = 0.0f;
    std::string updateReason;  // "user_action", "temporal_override", "context_change"
};

// Evidence Consistency Checker - detects multi-source conflicts
// Enhanced with: temporal awareness, preference evolution, context-dependent resolution
class EvidenceChecker {
public:
    explicit EvidenceChecker(const Config& config);

    // Check consistency across multiple retrieval results
    ConsistencyResult checkConsistency(
        const std::vector<RetrievalResultItem>& results) const;

    // Temporal-aware consistency check with EMU timestamps
    ConsistencyResult checkTemporalConsistency(
        const std::vector<RetrievalResultItem>& results,
        const std::vector<Timestamp>& timestamps) const;

    // Check if two EMUs have conflicting actions
    ConflictResult checkPairwiseConflict(
        const EventMemoryUnit& emu1,
        const EventMemoryUnit& emu2) const;

    // Resolve conflict by preferring more recent or higher-strength memory
    std::string resolveConflict(const ConflictResult& conflict,
                                 const std::vector<RetrievalResultItem>& results) const;

    // Detect preference evolution: track how a preference changed over time
    std::vector<KnowledgeVersion> detectPreferenceEvolution(
        const std::vector<EventMemoryUnit>& emus,
        const std::string& actionCategory) const;

    // Check if a conflict is context-dependent (valid in different situations)
    bool isContextDependentConflict(const EventMemoryUnit& emu1,
                                     const EventMemoryUnit& emu2) const;

private:
    bool areActionsConflicting(const std::string& action1, const ActionValue& value1,
                                const std::string& action2, const ActionValue& value2) const;
    float computeConflictSeverity(const RetrievalResultItem& item1,
                                    const RetrievalResultItem& item2) const;

    // Classify the type of conflict between two items
    ConflictType classifyConflict(const RetrievalResultItem& item1,
                                   const RetrievalResultItem& item2,
                                   float temporalGapHours) const;

    // Compute temporal gap between two timestamps in hours
    float computeTemporalGapHours(Timestamp ts1, Timestamp ts2) const;

    // Check if two contexts are sufficiently different to justify different preferences
    bool areContextsDifferent(const ContextSnapshot& ctx1,
                               const ContextSnapshot& ctx2) const;

    const Config& config_;
};

} // namespace neuromem
