#pragma once

#include <fstream>
#include <mutex>
#include <string>

#include "common/config.h"
#include "common/error_codes.h"
#include "common/types.h"

namespace neuromem {

// Audit log entry
struct AuditEntry {
    Timestamp timestamp;
    std::string eventType;
    std::string details;
    std::string userId;
    std::string sourceComponent;
};

// Audit Logger - append-only audit log with HMAC integrity
// Supports lifecycle.log, access.log, dtc.log
class AuditLogger {
public:
    explicit AuditLogger(const Config& config);
    ~AuditLogger();

    // Initialize audit log files
    ErrorCode initialize(const std::string& auditDir);

    // Log lifecycle event (state transitions)
    void logLifecycle(const std::string& event, const std::string& details);

    // Log access event (data read/write)
    void logAccess(const std::string& event, const std::string& userId,
                    const std::string& details);

    // Log DTC (diagnostic trouble code)
    void logDtc(int32_t dtcCode, int32_t severity, const std::string& message);

    // Log generic audit event
    void logEvent(const std::string& logFile, const AuditEntry& entry);

    // Flush all log files
    void flush();

    // Get log file path
    std::string getLogPath(const std::string& logName) const;

    // Rotate logs if size exceeds limit
    void rotateIfNeeded();

private:
    std::string formatTimestamp(Timestamp ts) const;
    std::string formatEntry(const AuditEntry& entry) const;

    const Config& config_;
    std::string auditDir_;
    std::mutex mutex_;
    std::ofstream lifecycleLog_;
    std::ofstream accessLog_;
    std::ofstream dtcLog_;
    int64_t maxLogSizeBytes_ = 10 * 1024 * 1024; // 10MB per log file
};

} // namespace neuromem
