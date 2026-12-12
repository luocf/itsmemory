#pragma once

#include <string>

#include "common/config.h"
#include "common/error_codes.h"
#include "common/types.h"
#include "core/perceptual_cache/attention_gate.h"
#include "core/perceptual_cache/uco_validator.h"

namespace neuromem {

// EMU data structure (Event Memory Unit)
struct EventMemoryUnit {
    EmuId emuId;
    Timestamp timestamp;
    TripChainId tripChainId;  // robot: SessionId (compat column name)
    UserId userId;
    ParsedAction eventType = ParsedAction::UNKNOWN;
    Fingerprint contextFingerprint;
    ContextSnapshot contextSnapshot;
    ActionRecord action;
    Strength engramStrength = 0.5f;
    MemoryState state = MemoryState::EMU_CREATED;
    std::string rawText;
    int32_t accessCount = 0;
    Timestamp lastAccessTime;
    Timestamp createdTime;

    // Embedding vector for FAISS (64-dimensional)
    std::vector<float> embedding;
};

// EMU Generator - converts UCO into Event Memory Units
class EmuGenerator {
public:
    explicit EmuGenerator(const Config& config);

    // Generate EMU from filtered UCO and fingerprint
    EventMemoryUnit generate(const FilteredUco& uco,
                              const Fingerprint& fingerprint,
                              const UnifiedContextObject& fullUco);

    // Generate a unique EMU ID
    static EmuId generateEmuId();

private:
    Strength computeInitialStrength(const FilteredUco& uco,
                                     const UnifiedContextObject& fullUco) const;
    ContextSnapshot buildContextSnapshot(const UnifiedContextObject& fullUco) const;
    ActionRecord buildActionRecord(const FilteredUco& uco,
                                    const UnifiedContextObject& fullUco) const;
    std::vector<float> computeEmbedding(const FilteredUco& uco,
                                         const UnifiedContextObject& fullUco) const;

    const Config& config_;
    [[maybe_unused]] uint64_t sequenceCounter_ = 0;
};

} // namespace neuromem
