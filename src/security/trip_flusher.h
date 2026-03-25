#pragma once

#include <atomic>
#include <functional>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "common/config.h"
#include "common/error_codes.h"
#include "common/types.h"
#include "engine/engram_lifecycle/emu_generator.h"

namespace neuromem {

// Trip flush result
struct TripFlushResult {
    int32_t emusFlushed = 0;
    int32_t emusSkipped = 0;
    float executionTimeMs = 0.0f;
    bool success = false;
    std::string errorMessage;
};

// Trip state
enum class TripState : int32_t {
    IDLE = 0,
    ACTIVE = 1,
    FLUSHING = 2,
};

// Flush callback: persist EMUs to encrypted storage
using FlushCallback = std::function<ErrorCode(const std::vector<EventMemoryUnit>&)>;

// Trip Flusher - consolidates working memory to LTM on trip end
// Triggered by ignition-off signal, must complete within 200ms
class TripFlusher {
public:
    explicit TripFlusher(const Config& config);
    ~TripFlusher();

    // Set flush callback
    void setFlushCallback(FlushCallback callback);

    // Trip lifecycle events
    ErrorCode onTripStart(const TripChainId& tripId);
    TripFlushResult onTripEnd(const TripChainId& tripId);

    // Add EMU to pending flush buffer
    void addPendingEmu(const EventMemoryUnit& emu);

    // Get current trip state
    TripState getTripState() const;

    // Get current trip ID
    TripChainId getCurrentTripId() const;

    // Get pending EMU count
    int32_t getPendingCount() const;

    // Force flush (for testing/emergency)
    TripFlushResult forceFlush();

private:
    bool shouldFlushEmu(const EventMemoryUnit& emu) const;

    const Config& config_;
    FlushCallback flushCallback_;
    mutable std::mutex mutex_;
    std::atomic<TripState> tripState_{TripState::IDLE};
    TripChainId currentTripId_;
    std::vector<EventMemoryUnit> pendingEmus_;
    Timestamp tripStartTime_;
};

} // namespace neuromem
