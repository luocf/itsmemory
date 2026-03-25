#pragma once

#include <atomic>
#include <chrono>
#include <functional>
#include <mutex>
#include <string>

#include "common/config.h"
#include "common/error_codes.h"
#include "common/types.h"

namespace neuromem {

// Circuit breaker states following the standard pattern
enum class CircuitState {
    CLOSED,       // Normal operation, requests pass through
    OPEN,         // Tripped, requests are rejected immediately
    HALF_OPEN     // Testing recovery, limited requests pass through
};

// Result of a circuit-breaker-protected operation
struct CircuitBreakerResult {
    bool allowed = true;           // Whether the operation was allowed to execute
    bool timedOut = false;         // Whether the operation timed out
    float executionTimeMs = 0.0f;  // Actual execution time
    std::string degradedReason;    // Reason if degraded/rejected
};

// Statistics for monitoring
struct CircuitBreakerStats {
    int64_t totalRequests = 0;
    int64_t successfulRequests = 0;
    int64_t failedRequests = 0;
    int64_t rejectedRequests = 0;
    int64_t timeoutRequests = 0;
    float averageLatencyMs = 0.0f;
    float p99LatencyMs = 0.0f;
    CircuitState currentState = CircuitState::CLOSED;
};

// CircuitBreaker - protects retrieval operations from cascading failures
// Architecture requirement: Sprint 10 - "检索>100ms 自动熔断"
//
// Behavior:
// - CLOSED: All requests pass through. If failure count exceeds threshold, trip to OPEN.
// - OPEN: All requests are immediately rejected with degraded response.
//         After cooldown period, transition to HALF_OPEN.
// - HALF_OPEN: Allow one probe request. If it succeeds, reset to CLOSED.
//              If it fails, return to OPEN.
class CircuitBreaker {
public:
    explicit CircuitBreaker(const Config& config);

    // Check if a request should be allowed
    bool shouldAllow();

    // Record a successful operation
    void recordSuccess(float latencyMs);

    // Record a failed operation (timeout or error)
    void recordFailure(float latencyMs);

    // Record a timeout specifically
    void recordTimeout(float latencyMs);

    // Get current state
    CircuitState getState() const;

    // Get statistics
    CircuitBreakerStats getStats() const;

    // Force reset to CLOSED state
    void reset();

    // Get timeout threshold in milliseconds
    float getTimeoutThresholdMs() const;

    // Convert state to string
    static std::string stateToString(CircuitState state);

private:
    void tripToOpen(const std::string& reason);
    void transitionToHalfOpen();
    void resetToClosed();
    bool isInCooldownPeriod() const;

    [[maybe_unused]] const Config& config_;

    mutable std::mutex mutex_;
    std::atomic<CircuitState> state_{CircuitState::CLOSED};

    // Failure tracking
    int32_t consecutiveFailures_ = 0;
    int32_t consecutiveTimeouts_ = 0;

    // Timing
    SteadyClock::time_point lastFailureTime_;
    SteadyClock::time_point lastStateChangeTime_;

    // Statistics
    std::atomic<int64_t> totalRequests_{0};
    std::atomic<int64_t> successfulRequests_{0};
    std::atomic<int64_t> failedRequests_{0};
    std::atomic<int64_t> rejectedRequests_{0};
    std::atomic<int64_t> timeoutRequests_{0};
    std::atomic<float> totalLatencyMs_{0.0f};
    float maxLatencyMs_ = 0.0f;

    // Configuration constants
    static constexpr int32_t DEFAULT_FAILURE_THRESHOLD = 10;
    static constexpr int32_t DEFAULT_TIMEOUT_THRESHOLD = 10;
    static constexpr int32_t DEFAULT_COOLDOWN_SECONDS = 5;
    static constexpr float DEFAULT_TIMEOUT_MS = 200.0f;
    static constexpr float HALF_OPEN_TIMEOUT_MS = 300.0f;
};

// MemoryWatermarkManager - manages memory pressure levels and cleanup strategies
// Architecture requirement: Sprint 10 - ">90MB 告警, 紧急清理"
//
// Water levels:
// - NORMAL: RAM < warningMb (default 85MB) — no action
// - WARNING: warningMb <= RAM < criticalMb (default 90MB) — log warning, evict FORGOTTEN EMUs
// - CRITICAL: criticalMb <= RAM < maxMb (default 95MB) — evict DECAYING EMUs, compact indexes
// - EMERGENCY: RAM >= maxMb — drop all non-essential caches, reject new writes
class MemoryWatermarkManager {
public:
    enum class WaterLevel {
        NORMAL,
        WARNING,
        CRITICAL,
        EMERGENCY
    };

    using EvictionCallback = std::function<int32_t(WaterLevel level)>;

    explicit MemoryWatermarkManager(const Config& config);

    // Evaluate current memory pressure and take action
    WaterLevel evaluate(int64_t currentRamBytes);

    // Set callback for eviction actions
    void setEvictionCallback(EvictionCallback callback);

    // Get current water level
    WaterLevel getCurrentLevel() const;

    // Get human-readable level name
    static std::string levelToString(WaterLevel level);

    // Get thresholds in bytes
    int64_t getWarningThresholdBytes() const;
    int64_t getCriticalThresholdBytes() const;
    int64_t getEmergencyThresholdBytes() const;

private:
    const Config& config_;
    WaterLevel currentLevel_ = WaterLevel::NORMAL;
    EvictionCallback evictionCallback_;

    int64_t warningBytes_;
    int64_t criticalBytes_;
    int64_t emergencyBytes_;

    int32_t consecutiveWarnings_ = 0;
    int32_t consecutiveCriticals_ = 0;
};

} // namespace neuromem
