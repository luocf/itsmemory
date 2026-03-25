#include "common/circuit_breaker.h"

#include <algorithm>
#include <cmath>

#include "common/logger.h"
#include "common/metrics.h"

namespace neuromem {

// ============================================================================
// CircuitBreaker Implementation
// ============================================================================

CircuitBreaker::CircuitBreaker(const Config& config)
    : config_(config)
    , lastFailureTime_(SteadyClock::now())
    , lastStateChangeTime_(SteadyClock::now()) {
    NM_LOG_INFO("CircuitBreaker initialized: timeout=%.0fms, failureThreshold=%d, cooldown=%ds",
                DEFAULT_TIMEOUT_MS, DEFAULT_FAILURE_THRESHOLD, DEFAULT_COOLDOWN_SECONDS);
}

bool CircuitBreaker::shouldAllow() {
    totalRequests_.fetch_add(1, std::memory_order_relaxed);

    CircuitState currentState = state_.load(std::memory_order_acquire);

    switch (currentState) {
        case CircuitState::CLOSED:
            return true;

        case CircuitState::OPEN: {
            if (isInCooldownPeriod()) {
                rejectedRequests_.fetch_add(1, std::memory_order_relaxed);
                return false;
            }
            // Cooldown expired, try half-open
            transitionToHalfOpen();
            return true;
        }

        case CircuitState::HALF_OPEN: {
            // In half-open state, only allow one probe request at a time
            std::lock_guard<std::mutex> lock(mutex_);
            if (state_.load(std::memory_order_acquire) == CircuitState::HALF_OPEN) {
                return true;
            }
            rejectedRequests_.fetch_add(1, std::memory_order_relaxed);
            return false;
        }
    }
    return true;
}

void CircuitBreaker::recordSuccess(float latencyMs) {
    successfulRequests_.fetch_add(1, std::memory_order_relaxed);
    totalLatencyMs_.store(totalLatencyMs_.load(std::memory_order_relaxed) + latencyMs,
                          std::memory_order_relaxed);

    std::lock_guard<std::mutex> lock(mutex_);
    maxLatencyMs_ = std::max(maxLatencyMs_, latencyMs);

    CircuitState currentState = state_.load(std::memory_order_acquire);

    if (currentState == CircuitState::HALF_OPEN) {
        // Probe succeeded, reset to closed
        resetToClosed();
        NM_LOG_INFO("CircuitBreaker: probe succeeded (%.1fms), resetting to CLOSED", latencyMs);
    } else if (currentState == CircuitState::CLOSED) {
        // Reset failure counters on success
        consecutiveFailures_ = 0;
        consecutiveTimeouts_ = 0;
    }

    Metrics::instance().recordLatency("circuit_breaker_latency_ms", latencyMs);
}

void CircuitBreaker::recordFailure(float latencyMs) {
    failedRequests_.fetch_add(1, std::memory_order_relaxed);
    totalLatencyMs_.store(totalLatencyMs_.load(std::memory_order_relaxed) + latencyMs,
                          std::memory_order_relaxed);

    std::lock_guard<std::mutex> lock(mutex_);
    maxLatencyMs_ = std::max(maxLatencyMs_, latencyMs);
    consecutiveFailures_++;
    lastFailureTime_ = SteadyClock::now();

    CircuitState currentState = state_.load(std::memory_order_acquire);

    if (currentState == CircuitState::HALF_OPEN) {
        // Probe failed, go back to open
        tripToOpen("half-open probe failed (latency=" + std::to_string(latencyMs) + "ms)");
    } else if (currentState == CircuitState::CLOSED &&
               consecutiveFailures_ >= DEFAULT_FAILURE_THRESHOLD) {
        tripToOpen("consecutive failures reached threshold (" +
                   std::to_string(consecutiveFailures_) + ")");
    }
}

void CircuitBreaker::recordTimeout(float latencyMs) {
    timeoutRequests_.fetch_add(1, std::memory_order_relaxed);
    totalLatencyMs_.store(totalLatencyMs_.load(std::memory_order_relaxed) + latencyMs,
                          std::memory_order_relaxed);

    std::lock_guard<std::mutex> lock(mutex_);
    maxLatencyMs_ = std::max(maxLatencyMs_, latencyMs);
    consecutiveTimeouts_++;
    consecutiveFailures_++;
    lastFailureTime_ = SteadyClock::now();

    CircuitState currentState = state_.load(std::memory_order_acquire);

    if (currentState == CircuitState::HALF_OPEN) {
        tripToOpen("half-open probe timed out (latency=" + std::to_string(latencyMs) + "ms)");
    } else if (currentState == CircuitState::CLOSED &&
               consecutiveTimeouts_ >= DEFAULT_TIMEOUT_THRESHOLD) {
        tripToOpen("consecutive timeouts reached threshold (" +
                   std::to_string(consecutiveTimeouts_) + "/" +
                   std::to_string(DEFAULT_TIMEOUT_THRESHOLD) + ")");
    }
}

CircuitState CircuitBreaker::getState() const {
    return state_.load(std::memory_order_acquire);
}

CircuitBreakerStats CircuitBreaker::getStats() const {
    CircuitBreakerStats stats;
    stats.totalRequests = totalRequests_.load(std::memory_order_relaxed);
    stats.successfulRequests = successfulRequests_.load(std::memory_order_relaxed);
    stats.failedRequests = failedRequests_.load(std::memory_order_relaxed);
    stats.rejectedRequests = rejectedRequests_.load(std::memory_order_relaxed);
    stats.timeoutRequests = timeoutRequests_.load(std::memory_order_relaxed);
    stats.currentState = state_.load(std::memory_order_acquire);

    if (stats.totalRequests > 0) {
        stats.averageLatencyMs = totalLatencyMs_.load(std::memory_order_relaxed) /
                                 static_cast<float>(stats.totalRequests);
    }

    std::lock_guard<std::mutex> lock(mutex_);
    stats.p99LatencyMs = maxLatencyMs_;

    return stats;
}

void CircuitBreaker::reset() {
    std::lock_guard<std::mutex> lock(mutex_);
    resetToClosed();
    NM_LOG_INFO("CircuitBreaker: manually reset to CLOSED");
}

float CircuitBreaker::getTimeoutThresholdMs() const {
    CircuitState currentState = state_.load(std::memory_order_acquire);
    if (currentState == CircuitState::HALF_OPEN) {
        return HALF_OPEN_TIMEOUT_MS;
    }
    return DEFAULT_TIMEOUT_MS;
}

std::string CircuitBreaker::stateToString(CircuitState state) {
    switch (state) {
        case CircuitState::CLOSED: return "CLOSED";
        case CircuitState::OPEN: return "OPEN";
        case CircuitState::HALF_OPEN: return "HALF_OPEN";
    }
    return "UNKNOWN";
}

void CircuitBreaker::tripToOpen(const std::string& reason) {
    state_.store(CircuitState::OPEN, std::memory_order_release);
    lastStateChangeTime_ = SteadyClock::now();
    NM_LOG_WARN("CircuitBreaker TRIPPED to OPEN: %s", reason.c_str());
    Metrics::instance().incrementCounter("circuit_breaker_trips");
}

void CircuitBreaker::transitionToHalfOpen() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (state_.load(std::memory_order_acquire) == CircuitState::OPEN) {
        state_.store(CircuitState::HALF_OPEN, std::memory_order_release);
        lastStateChangeTime_ = SteadyClock::now();
        NM_LOG_INFO("CircuitBreaker: cooldown expired, transitioning to HALF_OPEN");
    }
}

void CircuitBreaker::resetToClosed() {
    state_.store(CircuitState::CLOSED, std::memory_order_release);
    consecutiveFailures_ = 0;
    consecutiveTimeouts_ = 0;
    lastStateChangeTime_ = SteadyClock::now();
}

bool CircuitBreaker::isInCooldownPeriod() const {
    auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(
        SteadyClock::now() - lastStateChangeTime_).count();
    return elapsed < DEFAULT_COOLDOWN_SECONDS;
}

// ============================================================================
// MemoryWatermarkManager Implementation
// ============================================================================

MemoryWatermarkManager::MemoryWatermarkManager(const Config& config)
    : config_(config) {
    // Calculate thresholds from config
    // WARNING at ~89% of max (default 85MB of 95MB)
    // CRITICAL at ~95% of max (default 90MB of 95MB)
    // EMERGENCY at 100% of max (default 95MB)
    warningBytes_ = config_.resourceLimits.ramWarningMb * 1024 * 1024;

    // Critical is halfway between warning and max
    int64_t maxBytes = config_.resourceLimits.maxRamMb * 1024 * 1024;
    criticalBytes_ = warningBytes_ + (maxBytes - warningBytes_) / 2;
    emergencyBytes_ = maxBytes;

    NM_LOG_INFO("MemoryWatermarkManager initialized: warning=%lldMB, critical=%lldMB, emergency=%lldMB",
                static_cast<long long>(warningBytes_ / (1024 * 1024)),
                static_cast<long long>(criticalBytes_ / (1024 * 1024)),
                static_cast<long long>(emergencyBytes_ / (1024 * 1024)));
}

MemoryWatermarkManager::WaterLevel MemoryWatermarkManager::evaluate(int64_t currentRamBytes) {
    WaterLevel previousLevel = currentLevel_;

    if (currentRamBytes >= emergencyBytes_) {
        currentLevel_ = WaterLevel::EMERGENCY;
        consecutiveCriticals_++;
        NM_LOG_ERROR("MEMORY EMERGENCY: %lldMB >= %lldMB — dropping caches, rejecting writes",
                     static_cast<long long>(currentRamBytes / (1024 * 1024)),
                     static_cast<long long>(emergencyBytes_ / (1024 * 1024)));
    } else if (currentRamBytes >= criticalBytes_) {
        currentLevel_ = WaterLevel::CRITICAL;
        consecutiveCriticals_++;
        consecutiveWarnings_ = 0;
        NM_LOG_WARN("MEMORY CRITICAL: %lldMB >= %lldMB — evicting DECAYING EMUs",
                    static_cast<long long>(currentRamBytes / (1024 * 1024)),
                    static_cast<long long>(criticalBytes_ / (1024 * 1024)));
    } else if (currentRamBytes >= warningBytes_) {
        currentLevel_ = WaterLevel::WARNING;
        consecutiveWarnings_++;
        consecutiveCriticals_ = 0;
        NM_LOG_WARN("MEMORY WARNING: %lldMB >= %lldMB — evicting FORGOTTEN EMUs",
                    static_cast<long long>(currentRamBytes / (1024 * 1024)),
                    static_cast<long long>(warningBytes_ / (1024 * 1024)));
    } else {
        currentLevel_ = WaterLevel::NORMAL;
        if (previousLevel != WaterLevel::NORMAL) {
            NM_LOG_INFO("Memory pressure resolved: %lldMB",
                        static_cast<long long>(currentRamBytes / (1024 * 1024)));
        }
        consecutiveWarnings_ = 0;
        consecutiveCriticals_ = 0;
    }

    // Trigger eviction callback if level is above NORMAL
    if (currentLevel_ != WaterLevel::NORMAL && evictionCallback_) {
        int32_t evicted = evictionCallback_(currentLevel_);
        if (evicted > 0) {
            NM_LOG_INFO("Memory eviction: removed %d items at level %s",
                        evicted, levelToString(currentLevel_).c_str());
            Metrics::instance().incrementCounter("memory_evictions", evicted);
        }
    }

    // Track level transitions
    if (currentLevel_ != previousLevel) {
        Metrics::instance().incrementCounter("memory_level_transitions");
    }

    return currentLevel_;
}

void MemoryWatermarkManager::setEvictionCallback(EvictionCallback callback) {
    evictionCallback_ = std::move(callback);
}

MemoryWatermarkManager::WaterLevel MemoryWatermarkManager::getCurrentLevel() const {
    return currentLevel_;
}

std::string MemoryWatermarkManager::levelToString(WaterLevel level) {
    switch (level) {
        case WaterLevel::NORMAL: return "NORMAL";
        case WaterLevel::WARNING: return "WARNING";
        case WaterLevel::CRITICAL: return "CRITICAL";
        case WaterLevel::EMERGENCY: return "EMERGENCY";
    }
    return "UNKNOWN";
}

int64_t MemoryWatermarkManager::getWarningThresholdBytes() const {
    return warningBytes_;
}

int64_t MemoryWatermarkManager::getCriticalThresholdBytes() const {
    return criticalBytes_;
}

int64_t MemoryWatermarkManager::getEmergencyThresholdBytes() const {
    return emergencyBytes_;
}

} // namespace neuromem
