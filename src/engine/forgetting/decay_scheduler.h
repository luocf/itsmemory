#pragma once

#include <atomic>
#include <chrono>
#include <functional>
#include <mutex>
#include <thread>

#include "common/config.h"
#include "common/types.h"

namespace neuromem {

// Decay job result
struct DecayJobResult {
    int32_t emusProcessed = 0;
    int32_t emusDecayed = 0;
    int32_t emusForgotten = 0;
    int32_t smksProcessed = 0;
    int32_t smksDecayed = 0;
    float executionTimeMs = 0.0f;
    Timestamp jobStartTime;
    Timestamp jobEndTime;
};

// Decay job callback
using DecayJobFn = std::function<DecayJobResult()>;

// Decay Scheduler - schedules periodic decay operations
// Runs daily at 02:00 (configurable), background low-priority thread
// CPU usage target: <5%
class DecayScheduler {
public:
    explicit DecayScheduler(const Config& config);
    ~DecayScheduler();

    // Set the decay job function
    void setDecayJob(DecayJobFn job);

    // Start the scheduler
    void start();

    // Stop the scheduler
    void stop();

    // Trigger immediate decay (for testing/manual)
    DecayJobResult triggerNow();

    // Check if scheduler is running
    bool isRunning() const;

    // Get last job result
    DecayJobResult getLastResult() const;

    // Get next scheduled time
    Timestamp getNextScheduledTime() const;

private:
    void schedulerLoop();
    Timestamp computeNextRunTime() const;
    void throttleCpu();

    const Config& config_;
    DecayJobFn decayJob_;
    std::thread schedulerThread_;
    std::atomic<bool> running_{false};
    mutable std::mutex mutex_;
    DecayJobResult lastResult_;
    Timestamp nextRunTime_;

    // Adaptive throttling state
    int32_t throttleSleepMs_ = 100;  // Current sleep interval in milliseconds
    int32_t consecutiveHighCpu_ = 0; // Counter for consecutive high CPU usage
};

} // namespace neuromem
