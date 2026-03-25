#pragma once

#include <chrono>
#include <cstdarg>
#include <cstdio>
#include <ctime>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <memory>
#include <mutex>
#include <sstream>
#include <string>

namespace neuromem {

enum class LogLevel : int32_t {
    TRACE = 0,
    DEBUG = 1,
    INFO = 2,
    WARN = 3,
    ERROR = 4,
    CRITICAL = 5,
    OFF = 6,
};

class Logger {
public:
    static Logger& instance() {
        static Logger logger;
        return logger;
    }

    void initialize(const std::string& logFile, const std::string& levelStr) {
        std::lock_guard<std::mutex> lock(mutex_);
        level_ = parseLevel(levelStr);
        if (!logFile.empty()) {
            fileStream_ = std::make_unique<std::ofstream>(logFile, std::ios::app);
            if (!fileStream_->is_open()) {
                std::cerr << "[WARN] Cannot open log file: " << logFile << std::endl;
                fileStream_.reset();
            }
        }
        initialized_ = true;
    }

    void setLevel(LogLevel level) {
        std::lock_guard<std::mutex> lock(mutex_);
        level_ = level;
    }

    LogLevel getLevel() const { return level_; }

    template<typename... Args>
    void log(LogLevel level, const char* file, int line, const char* fmt, Args... args) {
        if (level < level_) return;

        char messageBuffer[2048];
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wformat-security"
        snprintf(messageBuffer, sizeof(messageBuffer), fmt, args...);
#pragma GCC diagnostic pop

        std::string timestamp = getCurrentTimestamp();
        std::string levelStr = levelToString(level);

        // Extract filename from path
        std::string fileName(file);
        auto lastSlash = fileName.find_last_of("/\\");
        if (lastSlash != std::string::npos) {
            fileName = fileName.substr(lastSlash + 1);
        }

        char logLine[4096];
        snprintf(logLine, sizeof(logLine), "[%s] [%s] [%s:%d] %s",
                 timestamp.c_str(), levelStr.c_str(), fileName.c_str(), line, messageBuffer);

        std::lock_guard<std::mutex> lock(mutex_);

        // Write to console
        if (level >= LogLevel::WARN) {
            std::cerr << logLine << std::endl;
        } else {
            std::cout << logLine << std::endl;
        }

        // Write to file
        if (fileStream_ && fileStream_->is_open()) {
            *fileStream_ << logLine << std::endl;
            fileStream_->flush();
        }
    }

    // Audit log: separate structured log for compliance
    void audit(const std::string& event, const std::string& details) {
        std::string timestamp = getCurrentTimestamp();
        char auditLine[4096];
        snprintf(auditLine, sizeof(auditLine), "%s\tAUDIT\t%s\t%s",
                 timestamp.c_str(), event.c_str(), details.c_str());

        std::lock_guard<std::mutex> lock(mutex_);
        if (auditStream_ && auditStream_->is_open()) {
            *auditStream_ << auditLine << std::endl;
            auditStream_->flush();
        } else {
            std::cout << auditLine << std::endl;
        }
    }

    void initializeAuditLog(const std::string& auditFile) {
        std::lock_guard<std::mutex> lock(mutex_);
        auditStream_ = std::make_unique<std::ofstream>(auditFile, std::ios::app);
        if (!auditStream_->is_open()) {
            std::cerr << "[WARN] Cannot open audit log: " << auditFile << std::endl;
            auditStream_.reset();
        }
    }

private:
    Logger() = default;
    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;

    std::string getCurrentTimestamp() const {
        auto now = std::chrono::system_clock::now();
        auto timeT = std::chrono::system_clock::to_time_t(now);
        auto milliseconds = std::chrono::duration_cast<std::chrono::milliseconds>(
            now.time_since_epoch()) % 1000;

        std::tm localTime{};
        localtime_r(&timeT, &localTime);

        char buffer[32];
        snprintf(buffer, sizeof(buffer), "%04d-%02d-%02dT%02d:%02d:%02d.%03d",
                 localTime.tm_year + 1900, localTime.tm_mon + 1, localTime.tm_mday,
                 localTime.tm_hour, localTime.tm_min, localTime.tm_sec,
                 static_cast<int>(milliseconds.count()));
        return std::string(buffer);
    }

    static const char* levelToString(LogLevel level) {
        switch (level) {
            case LogLevel::TRACE:    return "TRACE";
            case LogLevel::DEBUG:    return "DEBUG";
            case LogLevel::INFO:     return "INFO ";
            case LogLevel::WARN:     return "WARN ";
            case LogLevel::ERROR:    return "ERROR";
            case LogLevel::CRITICAL: return "CRIT ";
            case LogLevel::OFF:      return "OFF  ";
        }
        return "?????";
    }

    static LogLevel parseLevel(const std::string& levelStr) {
        if (levelStr == "TRACE") return LogLevel::TRACE;
        if (levelStr == "DEBUG") return LogLevel::DEBUG;
        if (levelStr == "INFO")  return LogLevel::INFO;
        if (levelStr == "WARN")  return LogLevel::WARN;
        if (levelStr == "ERROR") return LogLevel::ERROR;
        if (levelStr == "CRITICAL") return LogLevel::CRITICAL;
        if (levelStr == "OFF")   return LogLevel::OFF;
        return LogLevel::INFO;
    }

    std::mutex mutex_;
    LogLevel level_ = LogLevel::INFO;
    bool initialized_ = false;
    std::unique_ptr<std::ofstream> fileStream_;
    std::unique_ptr<std::ofstream> auditStream_;
};

// Convenience macros — use __VA_OPT__ (C++20) to avoid GNU extension ##__VA_ARGS__
#if defined(__cplusplus) && __cplusplus >= 202002L
#define NM_LOG_TRACE(fmt, ...) \
    neuromem::Logger::instance().log(neuromem::LogLevel::TRACE, __FILE__, __LINE__, fmt __VA_OPT__(,) __VA_ARGS__)
#define NM_LOG_DEBUG(fmt, ...) \
    neuromem::Logger::instance().log(neuromem::LogLevel::DEBUG, __FILE__, __LINE__, fmt __VA_OPT__(,) __VA_ARGS__)
#define NM_LOG_INFO(fmt, ...) \
    neuromem::Logger::instance().log(neuromem::LogLevel::INFO, __FILE__, __LINE__, fmt __VA_OPT__(,) __VA_ARGS__)
#define NM_LOG_WARN(fmt, ...) \
    neuromem::Logger::instance().log(neuromem::LogLevel::WARN, __FILE__, __LINE__, fmt __VA_OPT__(,) __VA_ARGS__)
#define NM_LOG_ERROR(fmt, ...) \
    neuromem::Logger::instance().log(neuromem::LogLevel::ERROR, __FILE__, __LINE__, fmt __VA_OPT__(,) __VA_ARGS__)
#define NM_LOG_CRITICAL(fmt, ...) \
    neuromem::Logger::instance().log(neuromem::LogLevel::CRITICAL, __FILE__, __LINE__, fmt __VA_OPT__(,) __VA_ARGS__)
#else
// Fallback for C++17: suppress GNU extension warning
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wgnu-zero-variadic-macro-arguments"
#define NM_LOG_TRACE(fmt, ...) \
    neuromem::Logger::instance().log(neuromem::LogLevel::TRACE, __FILE__, __LINE__, fmt, ##__VA_ARGS__)
#define NM_LOG_DEBUG(fmt, ...) \
    neuromem::Logger::instance().log(neuromem::LogLevel::DEBUG, __FILE__, __LINE__, fmt, ##__VA_ARGS__)
#define NM_LOG_INFO(fmt, ...) \
    neuromem::Logger::instance().log(neuromem::LogLevel::INFO, __FILE__, __LINE__, fmt, ##__VA_ARGS__)
#define NM_LOG_WARN(fmt, ...) \
    neuromem::Logger::instance().log(neuromem::LogLevel::WARN, __FILE__, __LINE__, fmt, ##__VA_ARGS__)
#define NM_LOG_ERROR(fmt, ...) \
    neuromem::Logger::instance().log(neuromem::LogLevel::ERROR, __FILE__, __LINE__, fmt, ##__VA_ARGS__)
#define NM_LOG_CRITICAL(fmt, ...) \
    neuromem::Logger::instance().log(neuromem::LogLevel::CRITICAL, __FILE__, __LINE__, fmt, ##__VA_ARGS__)
#pragma GCC diagnostic pop
#endif

#define NM_AUDIT(event, details) \
    neuromem::Logger::instance().audit(event, details)

} // namespace neuromem
