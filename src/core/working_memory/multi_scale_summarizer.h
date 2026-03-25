#pragma once

#include <deque>
#include <mutex>
#include <string>
#include <vector>

#include "common/config.h"
#include "common/types.h"
#include "core/perceptual_cache/attention_gate.h"
#include "core/perceptual_cache/snapshot_manager.h"

namespace neuromem {

// Round summary for working memory
struct RoundSummary {
    int32_t roundNumber = 0;
    Timestamp timestamp;
    ParsedAction action = ParsedAction::UNKNOWN;
    std::string rawText;
    DriverMood mood = DriverMood::NEUTRAL;
    bool userAccepted = false;
    std::string keyEvent; // e.g., "用户调了空调到24°C"
};

// Working memory context assembled from multi-scale summaries
struct WorkingMemoryContext {
    // L1: Current round (full detail)
    std::optional<FilteredUco> currentRound;

    // L2: Recent key events (up to 5 rounds)
    std::vector<RoundSummary> recentRounds;

    // L3: Session topic summary
    std::string topicSummary;
    std::string predictedIntent;

    // Assembled context string for retrieval/decision
    std::string assembledContext;

    // Token budget tracking
    TokenCount totalTokensUsed = 0;
    TokenCount maxTokenBudget = 200;
};

// Multi-Scale Summarizer - assembles working memory context
// from perceptual cache snapshots at three temporal scales
class MultiScaleSummarizer {
public:
    explicit MultiScaleSummarizer(const Config& config);

    // Build working memory context from current perceptual state
    WorkingMemoryContext buildContext(const FilteredUco& currentUco,
                                      const SnapshotManager& snapshotManager);

    // Add a round summary
    void addRound(const FilteredUco& uco, bool userAccepted);

    // Get current round count
    int32_t getRoundCount() const;

    // Reset on trip start
    void reset();

private:
    RoundSummary createRoundSummary(const FilteredUco& uco, bool userAccepted) const;
    std::string assembleContextString(const WorkingMemoryContext& context) const;
    std::string summarizeAction(const FilteredUco& uco) const;
    TokenCount estimateTokenCount(const std::string& text) const;

    const Config& config_;
    mutable std::mutex mutex_;
    std::deque<RoundSummary> roundHistory_;
    int32_t roundCounter_ = 0;
};

} // namespace neuromem
