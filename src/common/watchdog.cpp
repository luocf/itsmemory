#include "common/watchdog.h"

#include <algorithm>
#include <fstream>
#include <sstream>

#ifdef __APPLE__
#include <mach/mach.h>
#include <mach/task.h>
#include <sys/sysctl.h>
#include <sys/types.h>
#elif defined(__linux__)
#include <unistd.h>
#endif

#include "common/logger.h"
#include "common/metrics.h"

namespace neuromem {

Watchdog::Watchdog(const Config& config) : config_(config) {}

Watchdog::~Watchdog() {
    stop();
}

ErrorCode Watchdog::start() {
    if (running_.load()) {
        NM_LOG_WARN("Watchdog already running");
        return ErrorCode::OK;
    }

    NM_LOG_INFO("Starting watchdog (interval=%ds, RAM limit=%lldMB)",
                config_.resourceLimits.watchdogIntervalSeconds,
                static_cast<long long>(config_.resourceLimits.maxRamMb));

    running_.store(true);
    watchdogThread_ = std::thread(&Watchdog::watchdogLoop, this);

    return ErrorCode::OK;
}

void Watchdog::stop() {
    if (running_.load()) {
        running_.store(false);
        if (watchdogThread_.joinable()) {
            watchdogThread_.join();
        }
        NM_LOG_INFO("Watchdog stopped");
    }
}

bool Watchdog::isRunning() const {
    return running_.load();
}

ResourceSnapshot Watchdog::getLatestSnapshot() const {
    std::lock_guard<std::mutex> lock(snapshotMutex_);
    return latestSnapshot_;
}

std::vector<DtcReport> Watchdog::getDtcReports() const {
    std::lock_guard<std::mutex> lock(dtcMutex_);
    return dtcReports_;
}

void Watchdog::clearResolvedDtcReports() {
    std::lock_guard<std::mutex> lock(dtcMutex_);
    dtcReports_.erase(
        std::remove_if(dtcReports_.begin(), dtcReports_.end(),
                       [](const DtcReport& report) { return report.autoRecovered; }),
        dtcReports_.end());
}

void Watchdog::setDtcReportCallback(DtcReportCallback callback) {
    dtcReportCallback_ = std::move(callback);
}

void Watchdog::setMemoryPressureCallback(MemoryPressureCallback callback) {
    memoryPressureCallback_ = std::move(callback);
}

void Watchdog::setIndexHealthCallback(IndexHealthCallback callback) {
    indexHealthCallback_ = std::move(callback);
}

ResourceSnapshot Watchdog::performHealthCheck() {
    ResourceSnapshot snapshot;
    snapshot.capturedAt = std::chrono::system_clock::now();
    snapshot.ramLimitBytes = config_.resourceLimits.maxRamMb * 1024 * 1024;

    // Measure RAM
    snapshot.ramUsageBytes = measureRamUsage();
    if (snapshot.ramLimitBytes > 0) {
        snapshot.ramUsagePercent = static_cast<float>(snapshot.ramUsageBytes) /
                                  static_cast<float>(snapshot.ramLimitBytes) * 100.0f;
    }

    // Measure CPU
    snapshot.cpuUsagePercent = measureCpuUsage();

    // Check index health
    checkIndexHealth(snapshot);

    // Update metrics
    Metrics::instance().setGauge(Metrics::RAM_USAGE_BYTES,
                                 static_cast<double>(snapshot.ramUsageBytes));
    Metrics::instance().setGauge(Metrics::CPU_USAGE_PERCENT,
                                 static_cast<double>(snapshot.cpuUsagePercent));

    // Store snapshot
    {
        std::lock_guard<std::mutex> lock(snapshotMutex_);
        latestSnapshot_ = snapshot;
    }

    // Check thresholds and report
    checkRamPressure(snapshot);
    checkCpuUsage(snapshot);

    return snapshot;
}

void Watchdog::triggerMemoryPressureRelief() {
    NM_LOG_WARN("Manual memory pressure relief triggered");
    auto snapshot = getLatestSnapshot();
    if (memoryPressureCallback_) {
        memoryPressureCallback_(snapshot.ramUsageBytes, snapshot.ramLimitBytes);
    }
}

void Watchdog::watchdogLoop() {
    NM_LOG_INFO("Watchdog loop started");

    int32_t intervalSeconds = config_.resourceLimits.watchdogIntervalSeconds;
    if (intervalSeconds <= 0) {
        intervalSeconds = 30;
    }

    while (running_.load()) {
        performHealthCheck();

        // Sleep in small increments to allow quick shutdown
        for (int32_t elapsed = 0; elapsed < intervalSeconds && running_.load(); ++elapsed) {
            std::this_thread::sleep_for(std::chrono::seconds(1));
        }
    }

    NM_LOG_INFO("Watchdog loop exited");
}

int64_t Watchdog::measureRamUsage() const {
#ifdef __APPLE__
    // macOS: use mach task_info to get resident memory
    struct mach_task_basic_info info;
    mach_msg_type_number_t infoCount = MACH_TASK_BASIC_INFO_COUNT;
    kern_return_t result = task_info(mach_task_self(), MACH_TASK_BASIC_INFO,
                                     reinterpret_cast<task_info_t>(&info), &infoCount);
    if (result == KERN_SUCCESS) {
        return static_cast<int64_t>(info.resident_size);
    }
    NM_LOG_WARN("Failed to read mach task_info, errno=%d", result);
    return 0;

#elif defined(__linux__)
    // Linux: read /proc/self/statm for resident set size
    std::ifstream statmFile("/proc/self/statm");
    if (statmFile.is_open()) {
        int64_t totalPages = 0;
        int64_t residentPages = 0;
        statmFile >> totalPages >> residentPages;
        statmFile.close();

        long pageSize = sysconf(_SC_PAGESIZE);
        return residentPages * pageSize;
    }
    NM_LOG_WARN("Failed to read /proc/self/statm");
    return 0;

#else
    // Unsupported platform
    return 0;
#endif
}

float Watchdog::measureCpuUsage() {
#ifdef __APPLE__
    // macOS: use mach thread_info for CPU time
    struct mach_task_basic_info info;
    mach_msg_type_number_t infoCount = MACH_TASK_BASIC_INFO_COUNT;
    kern_return_t result = task_info(mach_task_self(), MACH_TASK_BASIC_INFO,
                                     reinterpret_cast<task_info_t>(&info), &infoCount);
    if (result == KERN_SUCCESS) {
        int64_t currentCpuTime = static_cast<int64_t>(info.user_time.seconds) * 1000000 +
                                 static_cast<int64_t>(info.user_time.microseconds) +
                                 static_cast<int64_t>(info.system_time.seconds) * 1000000 +
                                 static_cast<int64_t>(info.system_time.microseconds);

        if (!cpuMeasurementInitialized_) {
            previousCpuTotal_ = currentCpuTime;
            cpuMeasurementInitialized_ = true;
            return 0.0f;
        }

        int64_t cpuDelta = currentCpuTime - previousCpuTotal_;
        previousCpuTotal_ = currentCpuTime;

        // Convert to percentage over the watchdog interval
        int64_t intervalMicroseconds =
            static_cast<int64_t>(config_.resourceLimits.watchdogIntervalSeconds) * 1000000;
        if (intervalMicroseconds > 0) {
            return static_cast<float>(cpuDelta) / static_cast<float>(intervalMicroseconds) * 100.0f;
        }
    }
    return 0.0f;

#elif defined(__linux__)
    // Linux: read /proc/self/stat for CPU time
    std::ifstream statFile("/proc/self/stat");
    if (statFile.is_open()) {
        std::string line;
        std::getline(statFile, line);
        statFile.close();

        // Parse fields: skip to field 14 (utime) and 15 (stime)
        std::istringstream iss(line);
        std::string token;
        for (int fieldIndex = 0; fieldIndex < 13; ++fieldIndex) {
            iss >> token;
        }

        int64_t utime = 0, stime = 0;
        iss >> utime >> stime;

        int64_t currentCpuTicks = utime + stime;

        if (!cpuMeasurementInitialized_) {
            previousCpuTotal_ = currentCpuTicks;
            cpuMeasurementInitialized_ = true;
            return 0.0f;
        }

        int64_t cpuDelta = currentCpuTicks - previousCpuTotal_;
        previousCpuTotal_ = currentCpuTicks;

        long ticksPerSecond = sysconf(_SC_CLK_TCK);
        int64_t intervalTicks =
            static_cast<int64_t>(config_.resourceLimits.watchdogIntervalSeconds) * ticksPerSecond;
        if (intervalTicks > 0) {
            return static_cast<float>(cpuDelta) / static_cast<float>(intervalTicks) * 100.0f;
        }
    }
    return 0.0f;

#else
    return 0.0f;
#endif
}

void Watchdog::checkRamPressure(const ResourceSnapshot& snapshot) {
    int64_t warningThresholdBytes = config_.resourceLimits.ramWarningMb * 1024 * 1024;
    int64_t criticalThresholdBytes = config_.resourceLimits.maxRamMb * 1024 * 1024;

    if (snapshot.ramUsageBytes >= criticalThresholdBytes) {
        consecutiveRamWarnings_++;
        NM_LOG_ERROR("RAM CRITICAL: %lldMB / %lldMB (%.1f%%)",
                     static_cast<long long>(snapshot.ramUsageBytes / (1024 * 1024)),
                     static_cast<long long>(config_.resourceLimits.maxRamMb),
                     snapshot.ramUsagePercent);

        if (consecutiveRamWarnings_ >= MAX_CONSECUTIVE_WARNINGS_BEFORE_DTC) {
            reportDtc(DiagnosticCode::NM_E004_MEMORY_OVERFLOW,
                      "RAM usage exceeded limit: " +
                      std::to_string(snapshot.ramUsageBytes / (1024 * 1024)) + "MB / " +
                      std::to_string(config_.resourceLimits.maxRamMb) + "MB");
            attemptAutoRecovery(DiagnosticCode::NM_E004_MEMORY_OVERFLOW);
        }

    } else if (snapshot.ramUsageBytes >= warningThresholdBytes) {
        consecutiveRamWarnings_++;
        NM_LOG_WARN("RAM WARNING: %lldMB / %lldMB (%.1f%%)",
                    static_cast<long long>(snapshot.ramUsageBytes / (1024 * 1024)),
                    static_cast<long long>(config_.resourceLimits.maxRamMb),
                    snapshot.ramUsagePercent);

    } else {
        if (consecutiveRamWarnings_ > 0) {
            NM_LOG_INFO("RAM pressure resolved: %lldMB / %lldMB",
                        static_cast<long long>(snapshot.ramUsageBytes / (1024 * 1024)),
                        static_cast<long long>(config_.resourceLimits.maxRamMb));
        }
        consecutiveRamWarnings_ = 0;
    }
}

void Watchdog::checkCpuUsage(const ResourceSnapshot& snapshot) {
    float cpuLimit = static_cast<float>(config_.resourceLimits.maxCpuPeakPercent);
    if (snapshot.cpuUsagePercent > cpuLimit) {
        NM_LOG_WARN("CPU usage high: %.1f%% (limit: %.1f%%)",
                    snapshot.cpuUsagePercent, cpuLimit);
    }
}

void Watchdog::checkIndexHealth(ResourceSnapshot& snapshot) {
    if (indexHealthCallback_) {
        bool healthy = indexHealthCallback_();
        snapshot.indexHealthy = healthy;

        if (!healthy) {
            consecutiveIndexFailures_++;
            NM_LOG_WARN("Index health check failed (consecutive: %d)",
                        consecutiveIndexFailures_);

            if (consecutiveIndexFailures_ >= MAX_CONSECUTIVE_WARNINGS_BEFORE_DTC) {
                reportDtc(DiagnosticCode::NM_E001_INDEX_REBUILD_REQUIRED,
                          "Index health check failed " +
                          std::to_string(consecutiveIndexFailures_) + " consecutive times");
                attemptAutoRecovery(DiagnosticCode::NM_E001_INDEX_REBUILD_REQUIRED);
            }
        } else {
            if (consecutiveIndexFailures_ > 0) {
                NM_LOG_INFO("Index health restored after %d failures",
                            consecutiveIndexFailures_);
            }
            consecutiveIndexFailures_ = 0;
        }
    }
}

void Watchdog::reportDtc(DiagnosticCode code, const std::string& message) {
    DtcReport report;
    report.code = code;
    report.severity = getDiagnosticSeverity(code);
    report.message = message;
    report.timestamp = std::chrono::system_clock::now();
    report.autoRecovered = false;

    NM_LOG_ERROR("DTC REPORT: %s - %s",
                 diagnosticCodeToString(code).c_str(), message.c_str());

    // Store report
    {
        std::lock_guard<std::mutex> lock(dtcMutex_);
        dtcReports_.push_back(report);

        // Trim old reports if exceeding limit
        if (static_cast<int32_t>(dtcReports_.size()) > MAX_DTC_REPORTS_RETAINED) {
            dtcReports_.erase(dtcReports_.begin(),
                              dtcReports_.begin() +
                              (static_cast<int32_t>(dtcReports_.size()) - MAX_DTC_REPORTS_RETAINED));
        }
    }

    // Notify OEM adapter
    if (dtcReportCallback_) {
        dtcReportCallback_(report);
    }

    Metrics::instance().incrementCounter(Metrics::DTC_COUNT);
}

void Watchdog::attemptAutoRecovery(DiagnosticCode code) {
    NM_LOG_INFO("Attempting auto-recovery for %s",
                diagnosticCodeToString(code).c_str());

    switch (code) {
        case DiagnosticCode::NM_E004_MEMORY_OVERFLOW:
            // Trigger memory pressure callback to release caches
            if (memoryPressureCallback_) {
                auto snapshot = getLatestSnapshot();
                memoryPressureCallback_(snapshot.ramUsageBytes, snapshot.ramLimitBytes);
                NM_LOG_INFO("Memory pressure relief callback invoked");
            }
            // Reset counter after recovery attempt
            consecutiveRamWarnings_ = 0;
            break;

        case DiagnosticCode::NM_E001_INDEX_REBUILD_REQUIRED:
            // Index rebuild is handled by IndexHealer, just log the trigger
            NM_LOG_INFO("Index rebuild should be triggered by IndexHealer");
            Metrics::instance().incrementCounter(Metrics::INDEX_REBUILD_COUNT);
            consecutiveIndexFailures_ = 0;
            break;

        case DiagnosticCode::NM_E008_FAISS_INDEX_CORRUPTED:
            NM_LOG_INFO("FAISS index corruption detected, rebuild required");
            Metrics::instance().incrementCounter(Metrics::INDEX_REBUILD_COUNT);
            break;

        default:
            NM_LOG_WARN("No auto-recovery strategy for %s",
                        diagnosticCodeToString(code).c_str());
            break;
    }

    // Mark the latest DTC report as auto-recovered
    {
        std::lock_guard<std::mutex> lock(dtcMutex_);
        if (!dtcReports_.empty()) {
            dtcReports_.back().autoRecovered = true;
        }
    }
}

} // namespace neuromem
