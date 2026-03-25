#include "engine/engram_lifecycle/state_machine.h"

#include <algorithm>
#include <cmath>

#include "common/error_codes.h"
#include "common/logger.h"

namespace neuromem {

StateMachine::StateMachine(const Config& config) : config_(config) {
    initializeTransitionRules();
}

void StateMachine::setAuditCallback(TransitionAuditFn callback) {
    auditCallback_ = std::move(callback);
}

void StateMachine::initializeTransitionRules() {
    // Define all valid state transitions (15 rules)
    transitionRules_ = {
        // EMU_CREATED transitions
        {MemoryState::EMU_CREATED, TransitionEvent::CONSOLIDATION_TRIGGERED, MemoryState::CONSOLIDATING},
        {MemoryState::EMU_CREATED, TransitionEvent::ACCESSED, MemoryState::ACTIVE},
        {MemoryState::EMU_CREATED, TransitionEvent::DECAY_TICK, MemoryState::DECAYING},
        {MemoryState::EMU_CREATED, TransitionEvent::USER_CLEAR, MemoryState::FORGOTTEN},
        {MemoryState::EMU_CREATED, TransitionEvent::COMPLIANCE_EXPIRE, MemoryState::FORGOTTEN},

        // CONSOLIDATING transitions
        {MemoryState::CONSOLIDATING, TransitionEvent::SMK_FORMED, MemoryState::SMK_FORMED},
        {MemoryState::CONSOLIDATING, TransitionEvent::DECAY_TICK, MemoryState::DECAYING},

        // SMK_FORMED transitions
        {MemoryState::SMK_FORMED, TransitionEvent::ACCESSED, MemoryState::ACTIVE},
        {MemoryState::SMK_FORMED, TransitionEvent::DECAY_TICK, MemoryState::DECAYING},

        // ACTIVE transitions
        {MemoryState::ACTIVE, TransitionEvent::REINFORCED, MemoryState::REINFORCED},
        {MemoryState::ACTIVE, TransitionEvent::DECAY_TICK, MemoryState::DECAYING},

        // REINFORCED transitions
        {MemoryState::REINFORCED, TransitionEvent::SKILL_PROMOTED, MemoryState::SKILL_PROMOTED},
        {MemoryState::REINFORCED, TransitionEvent::REINFORCED, MemoryState::REINFORCED},
        {MemoryState::REINFORCED, TransitionEvent::DECAY_TICK, MemoryState::DECAYING},

        // DECAYING transitions
        {MemoryState::DECAYING, TransitionEvent::STRENGTH_BELOW_THRESHOLD, MemoryState::FORGOTTEN},
        {MemoryState::DECAYING, TransitionEvent::ACCESSED, MemoryState::ACTIVE},
        {MemoryState::DECAYING, TransitionEvent::REINFORCED, MemoryState::REINFORCED},
        {MemoryState::DECAYING, TransitionEvent::USER_CLEAR, MemoryState::FORGOTTEN},
        {MemoryState::DECAYING, TransitionEvent::COMPLIANCE_EXPIRE, MemoryState::FORGOTTEN},
    };
}

ErrorCode StateMachine::transition(EventMemoryUnit& emu, TransitionEvent event,
                                    const std::string& reason) {
    MemoryState currentState = emu.state;
    MemoryState nextState = resolveNextState(currentState, event);

    if (nextState == currentState && event != TransitionEvent::REINFORCED) {
        // No valid transition found (except self-reinforcement)
        NM_LOG_WARN("Invalid state transition: %s + event=%d",
                    memoryStateToString(currentState).c_str(), static_cast<int>(event));
        return ErrorCode::INVALID_STATE_TRANSITION;
    }

    // Record old values
    Strength oldStrength = emu.engramStrength;
    MemoryState oldState = emu.state;

    // Apply strength update based on event
    applyStrengthUpdate(emu, event);

    // Check if strength dropped below forgotten threshold after decay
    if (event == TransitionEvent::DECAY_TICK &&
        emu.engramStrength < config_.engramLifecycle.forgottenThreshold) {
        nextState = MemoryState::FORGOTTEN;
    }

    // Apply state change
    emu.state = nextState;

    // Create transition record
    StateTransition transitionRecord;
    transitionRecord.emuId = emu.emuId;
    transitionRecord.fromState = oldState;
    transitionRecord.toState = nextState;
    transitionRecord.event = event;
    transitionRecord.oldStrength = oldStrength;
    transitionRecord.newStrength = emu.engramStrength;
    transitionRecord.timestamp = std::chrono::system_clock::now();
    transitionRecord.reason = reason;

    // Audit log
    if (auditCallback_) {
        auditCallback_(transitionRecord);
    }

    NM_LOG_INFO("State transition: %s [%s → %s] strength: %.3f → %.3f (%s)",
                emu.emuId.c_str(),
                memoryStateToString(oldState).c_str(),
                memoryStateToString(nextState).c_str(),
                oldStrength, emu.engramStrength,
                reason.c_str());

    return ErrorCode::OK;
}

bool StateMachine::isValidTransition(MemoryState currentState, TransitionEvent event) const {
    for (const auto& rule : transitionRules_) {
        if (rule.fromState == currentState && rule.event == event) {
            return true;
        }
    }
    return false;
}

std::vector<MemoryState> StateMachine::getValidNextStates(MemoryState currentState) const {
    std::vector<MemoryState> nextStates;
    for (const auto& rule : transitionRules_) {
        if (rule.fromState == currentState) {
            nextStates.push_back(rule.toState);
        }
    }
    return nextStates;
}

std::string StateMachine::describeTransition(MemoryState from, MemoryState to) const {
    return memoryStateToString(from) + " → " + memoryStateToString(to);
}

MemoryState StateMachine::resolveNextState(MemoryState currentState,
                                            TransitionEvent event) const {
    for (const auto& rule : transitionRules_) {
        if (rule.fromState == currentState && rule.event == event) {
            return rule.toState;
        }
    }
    return currentState; // No valid transition, stay in current state
}

void StateMachine::applyStrengthUpdate(EventMemoryUnit& emu, TransitionEvent event) {
    switch (event) {
        case TransitionEvent::REINFORCED: {
            // S' = min(1.0, S + Δ_reinforce)
            float reinforceAmount = config_.engramLifecycle.reinforceAccepted;
            emu.engramStrength = std::min(1.0f, emu.engramStrength + reinforceAmount);
            emu.accessCount++;
            emu.lastAccessTime = std::chrono::system_clock::now();
            break;
        }

        case TransitionEvent::ACCESSED: {
            // Access boosts strength slightly
            float accessBoost = config_.engramLifecycle.reinforceHighFrequency;
            emu.engramStrength = std::min(1.0f, emu.engramStrength + accessBoost);
            emu.accessCount++;
            emu.lastAccessTime = std::chrono::system_clock::now();
            break;
        }

        case TransitionEvent::DECAY_TICK: {
            // S' = S × exp(-λ × Δt)
            // Δt in days since last access
            auto now = std::chrono::system_clock::now();
            auto elapsed = std::chrono::duration_cast<std::chrono::hours>(
                now - emu.lastAccessTime).count();
            float daysSinceAccess = static_cast<float>(elapsed) / 24.0f;

            float lambda = config_.engramLifecycle.decayDaily;

            // Accelerate decay for idle memories (>30 days)
            if (daysSinceAccess > static_cast<float>(config_.engramLifecycle.idleDaysThreshold)) {
                lambda = config_.engramLifecycle.decayIdle30d;
            }

            emu.engramStrength *= std::exp(-lambda * daysSinceAccess);

            // Clamp to [0, 1]
            emu.engramStrength = std::max(0.0f, std::min(1.0f, emu.engramStrength));
            break;
        }

        case TransitionEvent::STRENGTH_BELOW_THRESHOLD:
        case TransitionEvent::USER_CLEAR:
        case TransitionEvent::COMPLIANCE_EXPIRE: {
            // Set strength to 0 for forgotten/cleared
            emu.engramStrength = 0.0f;
            break;
        }

        case TransitionEvent::SKILL_PROMOTED: {
            // Strength stays high for promoted skills
            emu.engramStrength = std::max(emu.engramStrength, 0.95f);
            break;
        }

        default:
            // No strength change for other events
            break;
    }
}

} // namespace neuromem
