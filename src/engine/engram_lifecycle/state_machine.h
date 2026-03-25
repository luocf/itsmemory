#pragma once

#include <functional>
#include <string>
#include <unordered_map>
#include <vector>

#include "common/config.h"
#include "common/error_codes.h"
#include "common/types.h"
#include "engine/engram_lifecycle/emu_generator.h"

namespace neuromem {

// State transition event
enum class TransitionEvent : int32_t {
    CREATED = 0,                  // EMU just created
    CONSOLIDATION_TRIGGERED = 1,  // DBSCAN clustering triggered
    SMK_FORMED = 2,               // Scene memory formed from cluster
    ACCESSED = 3,                 // EMU accessed during retrieval
    REINFORCED = 4,               // User accepted suggestion
    SKILL_PROMOTED = 5,           // Promoted to skill prototype
    DECAY_TICK = 6,               // Periodic decay
    STRENGTH_BELOW_THRESHOLD = 7, // Strength dropped below forgetting threshold
    USER_CLEAR = 8,               // User requested clear
    COMPLIANCE_EXPIRE = 9,        // Compliance auto-expire
};

// State transition record for audit
struct StateTransition {
    EmuId emuId;
    MemoryState fromState;
    MemoryState toState;
    TransitionEvent event;
    Strength oldStrength;
    Strength newStrength;
    Timestamp timestamp;
    std::string reason;
};

// Audit callback for state transitions
using TransitionAuditFn = std::function<void(const StateTransition&)>;

// 8-State Machine for EMU lifecycle management
// States: EMU_CREATED → CONSOLIDATING → SMK_FORMED → ACTIVE → REINFORCED → SKILL_PROMOTED
//                                                                        ↘ DECAYING → FORGOTTEN
class StateMachine {
public:
    explicit StateMachine(const Config& config);

    // Set audit callback
    void setAuditCallback(TransitionAuditFn callback);

    // Attempt state transition
    ErrorCode transition(EventMemoryUnit& emu, TransitionEvent event,
                          const std::string& reason = "");

    // Check if transition is valid
    bool isValidTransition(MemoryState currentState, TransitionEvent event) const;

    // Get valid next states from current state
    std::vector<MemoryState> getValidNextStates(MemoryState currentState) const;

    // Get transition history for an EMU (from audit log)
    std::string describeTransition(MemoryState from, MemoryState to) const;

private:
    struct TransitionRule {
        MemoryState fromState;
        TransitionEvent event;
        MemoryState toState;
    };

    void initializeTransitionRules();
    MemoryState resolveNextState(MemoryState currentState, TransitionEvent event) const;
    void applyStrengthUpdate(EventMemoryUnit& emu, TransitionEvent event);

    const Config& config_;
    std::vector<TransitionRule> transitionRules_;
    TransitionAuditFn auditCallback_;
};

} // namespace neuromem
