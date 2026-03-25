#pragma once

#include <string>
#include <vector>

#include "common/config.h"
#include "common/types.h"
#include "engine/engram_lifecycle/emu_generator.h"
#include "engine/engram_lifecycle/state_machine.h"

namespace neuromem {

// Feedback data for strength update
struct FeedbackData {
    EmuId emuId;
    FeedbackType feedbackType = FeedbackType::ACCEPTED;
    std::string modifiedValue;
    Timestamp feedbackTime;
};

// Batch decay result
struct DecayResult {
    int32_t totalProcessed = 0;
    int32_t decayed = 0;
    int32_t forgotten = 0;
    int32_t errors = 0;
};

// Strength Updater - manages EMU strength changes
// Handles reinforcement from feedback and periodic decay
class StrengthUpdater {
public:
    explicit StrengthUpdater(const Config& config, StateMachine& stateMachine);

    // Apply feedback to an EMU
    ErrorCode applyFeedback(EventMemoryUnit& emu, const FeedbackData& feedback);

    // Apply periodic decay to a batch of EMUs
    DecayResult applyBatchDecay(std::vector<EventMemoryUnit>& emus);

    // Apply high-frequency reinforcement (same fingerprint accessed multiple times)
    ErrorCode applyFrequencyReinforcement(EventMemoryUnit& emu, int32_t frequencyCount);

    // Check if EMU should be promoted to skill
    bool shouldPromoteToSkill(const EventMemoryUnit& emu, float successRate,
                               int32_t triggerCount) const;

    // Compute value score for forgetting priority
    float computeValueScore(const EventMemoryUnit& emu) const;

private:
    const Config& config_;
    StateMachine& stateMachine_;
};

} // namespace neuromem
