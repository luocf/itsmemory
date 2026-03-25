#pragma once

#include <atomic>
#include <chrono>
#include <functional>
#include <memory>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include "common/config.h"
#include "common/error_codes.h"
#include "common/types.h"

namespace neuromem {

// Resource snapshot captured by watchdog
struct ResourceSnapshot {
    int64_t ramUsageBytes = 0;
    int64_t ramLimitBytes = 0;
    float ramUsagePercent = 0.0f;
    float cpuUsagePercent = 0.0f;
    bool indexHealthy = true;
    bool encryptionHealthy = true;
    Timestamp capturedAt;
};

// DTC report entry for OEM diagnostic system
struct DtcReport {
    DiagnosticCode code;
    DiagnosticSeverity severity;
    std::string message;
    Timestamp timestamp;
    bool autoRecovered = false;
};

// Callback types for watchdog events
using DtcReportCallback = std::function<void(const DtcReport& report)>;
using MemoryPressureCallback = std::function<void(int64_t currentBytes, int64_t limitBytes)>;
using IndexHealthCallback = std::function<bool()>;

// Watchdog - periodic health monitor with DTC reporting and auto-recovery
// Architecture requirement: M3 deliverable
// Monitors: RAM usage, CPU usage, index health, encryption health
// Actions: DTC reporting, memory pressure relief, index rebuild trigger
class Watchdog {
public:
    explicit Watchdog(const Config& config);
    ~Watchdog();

    // Start watchdog monitoring thread
    ErrorCode start();

    // Stop watchdog
    void stop();

    // Check if watchdog is running
    bool isRunning() const;

    // Get latest resource snapshot
    ResourceSnapshot getLatestSnapshot() const;

    // Get all DTC reports since last clear
    std::vector<DtcReport> getDtcReports() const;

    // Clear resolved DTC reports
    void clearResolvedDtcReports();

    // Set callback for DTC reporting (to OEM adapter)
    void setDtcReportCallback(DtcReportCallback callback);

    // Set callback for memory pressure events
    void setMemoryPressureCallback(MemoryPressureCallback callback);

    // Set callback to check index health
    void setIndexHealthCallback(IndexHealthCallback callback);

    // Manual health check (can be called outside watchdog cycle)
    ResourceSnapshot performHealthCheck();

    // Force memory pressure relief
    void triggerMemoryPressureRelief();

private:
    void watchdogLoop();
    int64_t measureRamUsage() const;
    float measureCpuUsage();
    void checkRamPressure(const ResourceSnapshot& snapshot);
    void checkCpuUsage(const ResourceSnapshot& snapshot);
    void checkIndexHealth(ResourceSnapshot& snapshot);
    void reportDtc(DiagnosticCode code, const std::string& message);
    void attemptAutoRecovery(DiagnosticCode code);

    const Config& config_;
    std::atomic<bool> running_{false};
    std::thread watchdogThread_;

    mutable std::mutex snapshotMutex_;
    ResourceSnapshot latestSnapshot_;

    mutable std::mutex dtcMutex_;
    std::vector<DtcReport> dtcReports_;

    DtcReportCallback dtcReportCallback_;
    MemoryPressureCallback memoryPressureCallback_;
    IndexHealthCallback indexHealthCallback_;

    // CPU measurement state
    int64_t previousCpuTotal_ = 0;
    [[maybe_unused]] int64_t previousCpuIdle_ = 0;
    bool cpuMeasurementInitialized_ = false;

    // Consecutive failure counters for auto-recovery decisions
    int32_t consecutiveRamWarnings_ = 0;
    int32_t consecutiveIndexFailures_ = 0;

    static constexpr int32_t MAX_CONSECUTIVE_WARNINGS_BEFORE_DTC = 3;
    static constexpr int32_t MAX_DTC_REPORTS_RETAINED = 100;
};

} // namespace neuromem
