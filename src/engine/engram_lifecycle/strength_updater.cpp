#include "engine/engram_lifecycle/strength_updater.h"

#include <algorithm>
#include <cmath>

#include "common/error_codes.h"
#include "common/logger.h"

namespace neuromem {

StrengthUpdater::StrengthUpdater(const Config& config, StateMachine& stateMachine)
    : config_(config), stateMachine_(stateMachine) {}

ErrorCode StrengthUpdater::applyFeedback(EventMemoryUnit& emu,
                                          const FeedbackData& feedback) {
    switch (feedback.feedbackType) {
        case FeedbackType::ACCEPTED: {
            // User accepted → reinforce.
            // EMU_CREATED and SMK_FORMED have no direct REINFORCED
            // transition, so we first move them to ACTIVE (via ACCESSED)
            // before reinforcing.
            if (emu.state == MemoryState::EMU_CREATED ||
                emu.state == MemoryState::SMK_FORMED) {
                auto activateResult = stateMachine_.transition(
                    emu, TransitionEvent::ACCESSED, "Activated by user feedback");
                if (activateResult != ErrorCode::OK) {
                    NM_LOG_WARN("Failed to activate EMU %s before reinforcement: %s",
                                emu.emuId.c_str(), errorCodeToString(activateResult).c_str());
                    return activateResult;
                }
            }
            auto result = stateMachine_.transition(emu, TransitionEvent::REINFORCED,
                                                    "User accepted suggestion");
            if (result != ErrorCode::OK) {
                NM_LOG_WARN("Failed to reinforce EMU %s: %s",
                            emu.emuId.c_str(), errorCodeToString(result).c_str());
            }
            return result;
        }

        case FeedbackType::MODIFIED: {
            // User modified → partial reinforce (half strength)
            float partialReinforce = config_.engramLifecycle.reinforceAccepted * 0.5f;
            emu.engramStrength = std::min(1.0f, emu.engramStrength + partialReinforce);
            emu.accessCount++;
            emu.lastAccessTime = feedback.feedbackTime;

            NM_LOG_INFO("EMU %s partially reinforced (modified): strength=%.3f",
                        emu.emuId.c_str(), emu.engramStrength);
            return ErrorCode::OK;
        }

        case FeedbackType::REJECTED: {
            // User rejected → weaken
            float penalty = config_.engramLifecycle.reinforceAccepted * 0.5f;
            emu.engramStrength = std::max(0.0f, emu.engramStrength - penalty);

            NM_LOG_INFO("EMU %s weakened (rejected): strength=%.3f",
                        emu.emuId.c_str(), emu.engramStrength);

            // Check if should transition to decaying
            if (emu.engramStrength < config_.engramLifecycle.consolidationStrengthThreshold &&
                emu.state == MemoryState::ACTIVE) {
                stateMachine_.transition(emu, TransitionEvent::DECAY_TICK,
                                          "Weakened by rejection");
            }
            return ErrorCode::OK;
        }

        case FeedbackType::IGNORED: {
            // User ignored → slight decay
            float ignorePenalty = config_.engramLifecycle.reinforceAccepted * 0.1f;
            emu.engramStrength = std::max(0.0f, emu.engramStrength - ignorePenalty);

            NM_LOG_DEBUG("EMU %s slightly decayed (ignored): strength=%.3f",
                         emu.emuId.c_str(), emu.engramStrength);
            return ErrorCode::OK;
        }
    }

    return ErrorCode::INVALID_FEEDBACK;
}

DecayResult StrengthUpdater::applyBatchDecay(std::vector<EventMemoryUnit>& emus) {
    DecayResult result;

    for (auto& emu : emus) {
        result.totalProcessed++;

        // Skip already forgotten EMUs
        if (emu.state == MemoryState::FORGOTTEN) continue;

        // Skip skill-promoted EMUs (they don't decay)
        if (emu.state == MemoryState::SKILL_PROMOTED) continue;

        // Apply decay
        auto err = stateMachine_.transition(emu, TransitionEvent::DECAY_TICK,
                                             "Periodic decay");
        if (err == ErrorCode::OK) {
            result.decayed++;

            // Check if should be forgotten
            if (emu.engramStrength < config_.engramLifecycle.forgottenThreshold) {
                auto forgetErr = stateMachine_.transition(
                    emu, TransitionEvent::STRENGTH_BELOW_THRESHOLD,
                    "Strength below threshold");
                if (forgetErr == ErrorCode::OK) {
                    result.forgotten++;
                }
            }
        } else {
            result.errors++;
        }
    }

    NM_LOG_INFO("Batch decay: processed=%d, decayed=%d, forgotten=%d, errors=%d",
                result.totalProcessed, result.decayed, result.forgotten, result.errors);

    return result;
}

ErrorCode StrengthUpdater::applyFrequencyReinforcement(EventMemoryUnit& emu,
                                                        int32_t frequencyCount) {
    if (frequencyCount <= 1) return ErrorCode::OK;

    // Apply diminishing returns for frequency reinforcement
    // Boost = base_boost × log2(frequency_count)
    float boost = config_.engramLifecycle.reinforceHighFrequency *
                  std::log2(static_cast<float>(frequencyCount));
    boost = std::min(boost, 0.2f); // Cap at 0.2

    emu.engramStrength = std::min(1.0f, emu.engramStrength + boost);

    NM_LOG_DEBUG("EMU %s frequency reinforced: count=%d, boost=%.3f, strength=%.3f",
                 emu.emuId.c_str(), frequencyCount, boost, emu.engramStrength);

    return ErrorCode::OK;
}

bool StrengthUpdater::shouldPromoteToSkill(const EventMemoryUnit& emu,
                                            float successRate,
                                            int32_t triggerCount) const {
    // Promotion criteria:
    // 1. Success rate >= threshold (default 0.9)
    // 2. Trigger count >= minimum (default 10)
    // 3. EMU is in REINFORCED state
    // 4. Strength is high enough

    if (emu.state != MemoryState::REINFORCED) return false;
    if (successRate < config_.skillPromotion.minSuccessRate) return false;
    if (triggerCount < config_.skillPromotion.minTriggerCount) return false;
    if (emu.engramStrength < 0.8f) return false;

    return true;
}

float StrengthUpdater::computeValueScore(const EventMemoryUnit& emu) const {
    // Value score combines multiple factors:
    // - Strength (weight: 0.3)
    // - Access frequency (weight: 0.3)
    // - Recency (weight: 0.2)
    // - User-initiated bonus (weight: 0.2)

    float strengthScore = emu.engramStrength;

    // Frequency score: log-scaled access count
    float frequencyScore = std::min(1.0f,
        std::log2(static_cast<float>(emu.accessCount + 1)) / 5.0f);

    // Recency score: exponential decay from last access
    auto now = std::chrono::system_clock::now();
    auto hoursSinceAccess = std::chrono::duration_cast<std::chrono::hours>(
        now - emu.lastAccessTime).count();
    float recencyScore = std::exp(-0.01f * static_cast<float>(hoursSinceAccess));

    // User-initiated bonus
    float userBonus = emu.action.userInitiated ? 1.0f : 0.5f;

    float valueScore = 0.3f * strengthScore +
                       0.3f * frequencyScore +
                       0.2f * recencyScore +
                       0.2f * userBonus;

    return std::min(1.0f, std::max(0.0f, valueScore));
}

} // namespace neuromem
