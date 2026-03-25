#include "security/audit_logger.h"

#include <chrono>
#include <ctime>
#include <iomanip>
#include <sstream>

#include "common/error_codes.h"
#include "common/logger.h"

namespace neuromem {

AuditLogger::AuditLogger(const Config& config) : config_(config) {}

AuditLogger::~AuditLogger() {
    flush();
}

ErrorCode AuditLogger::initialize(const std::string& auditDir) {
    std::lock_guard<std::mutex> lock(mutex_);
    auditDir_ = auditDir;

    lifecycleLog_.open(auditDir + "/lifecycle.log", std::ios::app);
    accessLog_.open(auditDir + "/access.log", std::ios::app);
    dtcLog_.open(auditDir + "/dtc.log", std::ios::app);

    if (!lifecycleLog_.is_open() || !accessLog_.is_open() || !dtcLog_.is_open()) {
        NM_LOG_ERROR("Failed to open audit log files in %s", auditDir.c_str());
        return ErrorCode::STORAGE_ERROR;
    }

    NM_LOG_INFO("Audit logger initialized: %s", auditDir.c_str());
    return ErrorCode::OK;
}

void AuditLogger::logLifecycle(const std::string& event, const std::string& details) {
    if (!config_.security.auditLogEnabled) return;

    AuditEntry entry;
    entry.timestamp = std::chrono::system_clock::now();
    entry.eventType = event;
    entry.details = details;
    entry.sourceComponent = "lifecycle_engine";

    std::lock_guard<std::mutex> lock(mutex_);
    if (lifecycleLog_.is_open()) {
        lifecycleLog_ << formatEntry(entry) << "\n";
        lifecycleLog_.flush();
    }
}

void AuditLogger::logAccess(const std::string& event, const std::string& userId,
                              const std::string& details) {
    if (!config_.security.auditLogEnabled) return;

    AuditEntry entry;
    entry.timestamp = std::chrono::system_clock::now();
    entry.eventType = event;
    entry.userId = userId;
    entry.details = details;
    entry.sourceComponent = "access_control";

    std::lock_guard<std::mutex> lock(mutex_);
    if (accessLog_.is_open()) {
        accessLog_ << formatEntry(entry) << "\n";
        accessLog_.flush();
    }
}

void AuditLogger::logDtc(int32_t dtcCode, int32_t severity, const std::string& message) {
    AuditEntry entry;
    entry.timestamp = std::chrono::system_clock::now();
    entry.eventType = "DTC_" + std::to_string(dtcCode);
    entry.details = "severity=" + std::to_string(severity) + " msg=" + message;
    entry.sourceComponent = "diagnostics";

    std::lock_guard<std::mutex> lock(mutex_);
    if (dtcLog_.is_open()) {
        dtcLog_ << formatEntry(entry) << "\n";
        dtcLog_.flush();
    }
}

void AuditLogger::logEvent(const std::string& logFile, const AuditEntry& entry) {
    std::lock_guard<std::mutex> lock(mutex_);

    std::ofstream file(auditDir_ + "/" + logFile, std::ios::app);
    if (file.is_open()) {
        file << formatEntry(entry) << "\n";
        file.flush();
    }
}

void AuditLogger::flush() {
    std::lock_guard<std::mutex> lock(mutex_);
    if (lifecycleLog_.is_open()) lifecycleLog_.flush();
    if (accessLog_.is_open()) accessLog_.flush();
    if (dtcLog_.is_open()) dtcLog_.flush();
}

std::string AuditLogger::getLogPath(const std::string& logName) const {
    return auditDir_ + "/" + logName;
}

void AuditLogger::rotateIfNeeded() {
    std::lock_guard<std::mutex> lock(mutex_);

    auto checkAndRotate = [this](std::ofstream& logStream, const std::string& logName) {
        std::string path = auditDir_ + "/" + logName;
        std::ifstream checkFile(path, std::ios::ate);
        if (checkFile.is_open()) {
            auto fileSize = checkFile.tellg();
            checkFile.close();

            if (fileSize > maxLogSizeBytes_) {
                logStream.close();
                std::string backupPath = path + ".1";
                std::rename(path.c_str(), backupPath.c_str());
                logStream.open(path, std::ios::app);
                NM_LOG_INFO("Audit log rotated: %s", logName.c_str());
            }
        }
    };

    checkAndRotate(lifecycleLog_, "lifecycle.log");
    checkAndRotate(accessLog_, "access.log");
    checkAndRotate(dtcLog_, "dtc.log");
}

std::string AuditLogger::formatTimestamp(Timestamp ts) const {
    auto timeT = std::chrono::system_clock::to_time_t(ts);
    auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(
        ts.time_since_epoch()).count() % 1000;

    struct tm localTime;
    localtime_r(&timeT, &localTime);

    char buf[32];
    strftime(buf, sizeof(buf), "%Y-%m-%dT%H:%M:%S", &localTime);

    std::ostringstream formatted;
    formatted << buf << "." << std::setfill('0') << std::setw(3) << ms;
    return formatted.str();
}

std::string AuditLogger::formatEntry(const AuditEntry& entry) const {
    // TSV format: timestamp\tevent\tuser\tcomponent\tdetails
    std::ostringstream line;
    line << formatTimestamp(entry.timestamp) << "\t"
         << entry.eventType << "\t"
         << (entry.userId.empty() ? "-" : entry.userId) << "\t"
         << (entry.sourceComponent.empty() ? "-" : entry.sourceComponent) << "\t"
         << entry.details;
    return line.str();
}

} // namespace neuromem
