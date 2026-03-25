#pragma once

#include <string>
#include <vector>

#include "common/config.h"
#include "common/types.h"
#include "engine/engram_lifecycle/emu_generator.h"
#include "engine/engram_lifecycle/smk_builder.h"

namespace neuromem {

// Value assessment result
struct ValueAssessment {
    std::string memoryId;
    MemorySourceType sourceType = MemorySourceType::EMU;
    float valueScore = 0.0f;
    bool isHighValue = false;
    bool shouldProtect = false;
    std::string reason;
};

// Value Assessor - evaluates memory value for forgetting priority
// High-value memories are protected from decay
// Low-value memories are prioritized for cleanup
class ValueAssessor {
public:
    explicit ValueAssessor(const Config& config);

    // Assess value of an EMU
    ValueAssessment assessEmu(const EventMemoryUnit& emu) const;

    // Assess value of an SMK
    ValueAssessment assessSmk(const SceneMemory& smk) const;

    // Sort memories by value (ascending = lowest value first for cleanup)
    std::vector<ValueAssessment> rankForCleanup(
        const std::vector<EventMemoryUnit>& emus) const;

    // Check if memory should be protected from forgetting
    bool shouldProtect(const EventMemoryUnit& emu) const;

    // Compute TTL-based expiry check
    bool isExpired(const EventMemoryUnit& emu) const;
    bool isExpired(const SceneMemory& smk) const;

private:
    float computeRecencyScore(Timestamp lastAccess) const;
    float computeFrequencyScore(int32_t accessCount) const;
    float computeUserImportanceScore(const EventMemoryUnit& emu) const;

    const Config& config_;
};

} // namespace neuromem
