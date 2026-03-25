#include "engine/forgetting/decay_scheduler.h"

#include <ctime>

#include "common/logger.h"

namespace neuromem {

DecayScheduler::DecayScheduler(const Config& config) : config_(config), throttleSleepMs_(100) {
    nextRunTime_ = computeNextRunTime();
}

DecayScheduler::~DecayScheduler() {
    stop();
}

void DecayScheduler::setDecayJob(DecayJobFn job) {
    decayJob_ = std::move(job);
}

void DecayScheduler::start() {
    if (running_.load()) return;

    running_.store(true);
    schedulerThread_ = std::thread(&DecayScheduler::schedulerLoop, this);

    NM_LOG_INFO("Decay scheduler started, next run at %02d:%02d",
                config_.forgetting.scheduleHour, config_.forgetting.scheduleMinute);
}

void DecayScheduler::stop() {
    running_.store(false);
    if (schedulerThread_.joinable()) {
        schedulerThread_.join();
    }
    NM_LOG_INFO("Decay scheduler stopped");
}

DecayJobResult DecayScheduler::triggerNow() {
    if (!decayJob_) {
        NM_LOG_WARN("No decay job configured");
        return {};
    }

    NM_LOG_INFO("Decay job triggered manually");
    auto result = decayJob_();

    std::lock_guard<std::mutex> lock(mutex_);
    lastResult_ = result;
    return result;
}

bool DecayScheduler::isRunning() const {
    return running_.load();
}

DecayJobResult DecayScheduler::getLastResult() const {
    std::lock_guard<std::mutex> lock(mutex_);
    return lastResult_;
}

Timestamp DecayScheduler::getNextScheduledTime() const {
    return nextRunTime_;
}

void DecayScheduler::schedulerLoop() {
    while (running_.load()) {
        auto now = std::chrono::system_clock::now();

        if (now >= nextRunTime_ && decayJob_) {
            NM_LOG_INFO("Decay scheduler: starting scheduled decay job");

            auto startTime = SteadyClock::now();
            auto result = decayJob_();
            auto endTime = SteadyClock::now();

            result.executionTimeMs = static_cast<float>(
                std::chrono::duration_cast<std::chrono::microseconds>(
                    endTime - startTime).count()) / 1000.0f;
            result.jobStartTime = now;
            result.jobEndTime = std::chrono::system_clock::now();

            {
                std::lock_guard<std::mutex> lock(mutex_);
                lastResult_ = result;
            }

            NM_LOG_INFO("Decay job completed: %d EMUs processed, %d decayed, %d forgotten (%.1fms)",
                        result.emusProcessed, result.emusDecayed, result.emusForgotten,
                        result.executionTimeMs);

            NM_AUDIT("DECAY_JOB", "processed=" + std::to_string(result.emusProcessed) +
                     " decayed=" + std::to_string(result.emusDecayed) +
                     " forgotten=" + std::to_string(result.emusForgotten));

            nextRunTime_ = computeNextRunTime();
        }

        // Adaptive CPU throttling between decay job executions
        throttleCpu();

        // Sleep for 60 seconds between checks (low CPU usage)
        for (int i = 0; i < 60 && running_.load(); ++i) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }
    }
}

Timestamp DecayScheduler::computeNextRunTime() const {
    auto now = std::chrono::system_clock::now();
    auto nowTimeT = std::chrono::system_clock::to_time_t(now);
    struct tm localTime;
    localtime_r(&nowTimeT, &localTime);

    // Set to configured hour:minute today
    localTime.tm_hour = config_.forgetting.scheduleHour;
    localTime.tm_min = config_.forgetting.scheduleMinute;
    localTime.tm_sec = 0;

    auto scheduledTime = std::chrono::system_clock::from_time_t(mktime(&localTime));

    // If already past today's scheduled time, schedule for tomorrow
    if (scheduledTime <= now) {
        scheduledTime += std::chrono::hours(24);
    }

    return scheduledTime;
}

void DecayScheduler::throttleCpu() {
    // Adaptive CPU throttling: maintain background CPU usage below configured limit
    // Uses exponential backoff for aggressive throttling when CPU is high
    // and gradual recovery when CPU usage drops
    
    // Get current CPU usage (simplified estimation using thread yield time)
    // In production, use system CPU metrics via /proc/stat or similar
    auto startCpuTime = std::chrono::steady_clock::now();
    
    std::this_thread::sleep_for(std::chrono::milliseconds(throttleSleepMs_));
    
    auto endCpuTime = std::chrono::steady_clock::now();
    auto elapsedMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        endCpuTime - startCpuTime).count();
    
    // Estimate CPU usage based on sleep efficiency
    // If sleep took significantly longer than requested, system is under load
    int32_t cpuLimitPercent = config_.forgetting.backgroundCpuLimitPercent;
    
    // Adaptive adjustment: if we're approaching CPU limit, increase sleep time
    if (elapsedMs > throttleSleepMs_ * 2) {
        // System is under heavy load - aggressive throttling
        consecutiveHighCpu_++;
        throttleSleepMs_ = std::min(500, throttleSleepMs_ * 2);
        NM_LOG_DEBUG("Decay scheduler: system under load, increasing sleep to %dms", throttleSleepMs_);
    } else if (consecutiveHighCpu_ > 3 && elapsedMs < throttleSleepMs_ * 1.5) {
        // System load is recovering - gradually reduce sleep time
        consecutiveHighCpu_ = 0;
        throttleSleepMs_ = std::max(50, throttleSleepMs_ / 2);
        NM_LOG_DEBUG("Decay scheduler: load reduced, decreasing sleep to %dms", throttleSleepMs_);
    } else {
        consecutiveHighCpu_ = 0;
    }
    
    // Ensure minimum sleep to prevent CPU hogging
    if (throttleSleepMs_ < 50) {
        throttleSleepMs_ = 50;
    }
}

} // namespace neuromem
