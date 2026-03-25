#pragma once

#include <chrono>
#include <functional>
#include <string>

#include "common/logger.h"

namespace neuromem {

// High-resolution timer for performance measurement
class ScopedTimer {
public:
    explicit ScopedTimer(const std::string& operationName, int32_t warningThresholdMs = 0)
        : operationName_(operationName)
        , warningThresholdMs_(warningThresholdMs)
        , startTime_(std::chrono::steady_clock::now()) {}

    ~ScopedTimer() {
        auto endTime = std::chrono::steady_clock::now();
        auto durationMs = std::chrono::duration_cast<std::chrono::microseconds>(
            endTime - startTime_).count() / 1000.0;

        if (warningThresholdMs_ > 0 && durationMs > warningThresholdMs_) {
            NM_LOG_WARN("[PERF] %s took %.2fms (threshold: %dms)",
                        operationName_.c_str(), durationMs, warningThresholdMs_);
        } else {
            NM_LOG_DEBUG("[PERF] %s took %.2fms", operationName_.c_str(), durationMs);
        }
    }

    // Get elapsed time without stopping
    double elapsedMs() const {
        auto now = std::chrono::steady_clock::now();
        return std::chrono::duration_cast<std::chrono::microseconds>(
            now - startTime_).count() / 1000.0;
    }

    // Check if timeout exceeded
    bool isTimedOut(int32_t timeoutMs) const {
        return elapsedMs() > static_cast<double>(timeoutMs);
    }

private:
    std::string operationName_;
    int32_t warningThresholdMs_;
    std::chrono::steady_clock::time_point startTime_;
};

// Standalone timer for manual start/stop
class ManualTimer {
public:
    void start() {
        startTime_ = std::chrono::steady_clock::now();
        running_ = true;
    }

    double stopMs() {
        if (!running_) return 0.0;
        auto endTime = std::chrono::steady_clock::now();
        running_ = false;
        elapsedMs_ = std::chrono::duration_cast<std::chrono::microseconds>(
            endTime - startTime_).count() / 1000.0;
        return elapsedMs_;
    }

    double elapsedMs() const {
        if (running_) {
            auto now = std::chrono::steady_clock::now();
            return std::chrono::duration_cast<std::chrono::microseconds>(
                now - startTime_).count() / 1000.0;
        }
        return elapsedMs_;
    }

    bool isRunning() const { return running_; }

private:
    std::chrono::steady_clock::time_point startTime_;
    double elapsedMs_ = 0.0;
    bool running_ = false;
};

// Timeout guard: executes callback if operation exceeds timeout
class TimeoutGuard {
public:
    TimeoutGuard(int32_t timeoutMs, std::function<void()> onTimeout)
        : timeoutMs_(timeoutMs)
        , onTimeout_(std::move(onTimeout))
        , startTime_(std::chrono::steady_clock::now()) {}

    bool checkTimeout() {
        if (triggered_) return true;
        auto elapsed = std::chrono::duration_cast<std::chrono::milliseconds>(
            std::chrono::steady_clock::now() - startTime_).count();
        if (elapsed > timeoutMs_) {
            triggered_ = true;
            if (onTimeout_) {
                onTimeout_();
            }
            return true;
        }
        return false;
    }

    double elapsedMs() const {
        return std::chrono::duration_cast<std::chrono::microseconds>(
            std::chrono::steady_clock::now() - startTime_).count() / 1000.0;
    }

private:
    int32_t timeoutMs_;
    std::function<void()> onTimeout_;
    std::chrono::steady_clock::time_point startTime_;
    bool triggered_ = false;
};

} // namespace neuromem
