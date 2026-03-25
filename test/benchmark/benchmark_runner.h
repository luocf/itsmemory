#pragma once

#include <chrono>
#include <cstdint>
#include <functional>
#include <iomanip>
#include <iostream>
#include <map>
#include <numeric>
#include <sstream>
#include <string>
#include <vector>

#include "service/neuromem_service.h"

namespace neuromem {
namespace benchmark {

// Benchmark metric result
struct MetricResult {
    std::string name;
    double value = 0.0;
    double target = 0.0;
    std::string unit;
    bool passed = false;

    std::string toString() const {
        std::ostringstream stream;
        stream << std::fixed << std::setprecision(2);
        stream << (passed ? "[PASS]" : "[FAIL]") << " " << name
               << ": " << value << unit
               << " (target: " << target << unit << ")";
        return stream.str();
    }
};

// Benchmark suite result
struct BenchmarkReport {
    std::string suiteName;
    std::string timestamp;
    std::vector<MetricResult> metrics;
    double overallScore = 0.0;
    bool allPassed = false;
    double totalDurationSeconds = 0.0;

    void print() const {
        std::cout << "\n========================================" << std::endl;
        std::cout << "  Benchmark: " << suiteName << std::endl;
        std::cout << "  Time: " << timestamp << std::endl;
        std::cout << "  Duration: " << std::fixed << std::setprecision(1)
                  << totalDurationSeconds << "s" << std::endl;
        std::cout << "========================================" << std::endl;

        for (const auto& metric : metrics) {
            std::cout << "  " << metric.toString() << std::endl;
        }

        std::cout << "----------------------------------------" << std::endl;
        std::cout << "  Overall Score: " << std::fixed << std::setprecision(2)
                  << overallScore << "%" << std::endl;
        std::cout << "  Result: " << (allPassed ? "ALL PASSED" : "SOME FAILED") << std::endl;
        std::cout << "========================================\n" << std::endl;
    }

    std::string toJson() const {
        std::ostringstream json;
        json << "{\n";
        json << "  \"suite\": \"" << suiteName << "\",\n";
        json << "  \"timestamp\": \"" << timestamp << "\",\n";
        json << "  \"duration_seconds\": " << std::fixed << std::setprecision(2)
             << totalDurationSeconds << ",\n";
        json << "  \"overall_score\": " << overallScore << ",\n";
        json << "  \"all_passed\": " << (allPassed ? "true" : "false") << ",\n";
        json << "  \"metrics\": [\n";
        for (size_t i = 0; i < metrics.size(); ++i) {
            const auto& metric = metrics[i];
            json << "    {\"name\": \"" << metric.name
                 << "\", \"value\": " << metric.value
                 << ", \"target\": " << metric.target
                 << ", \"unit\": \"" << metric.unit
                 << "\", \"passed\": " << (metric.passed ? "true" : "false")
                 << "}";
            if (i + 1 < metrics.size()) json << ",";
            json << "\n";
        }
        json << "  ]\n";
        json << "}\n";
        return json.str();
    }
};

// Latency statistics helper
struct LatencyStats {
    std::vector<double> samples;

    void record(double valueMs) { samples.push_back(valueMs); }

    double percentile(double pct) const {
        if (samples.empty()) return 0.0;
        auto sorted = samples;
        std::sort(sorted.begin(), sorted.end());
        size_t index = static_cast<size_t>(pct / 100.0 * (sorted.size() - 1));
        return sorted[std::min(index, sorted.size() - 1)];
    }

    double mean() const {
        if (samples.empty()) return 0.0;
        return std::accumulate(samples.begin(), samples.end(), 0.0) /
               static_cast<double>(samples.size());
    }

    double p50() const { return percentile(50.0); }
    double p95() const { return percentile(95.0); }
    double p99() const { return percentile(99.0); }
    double maxValue() const {
        if (samples.empty()) return 0.0;
        return *std::max_element(samples.begin(), samples.end());
    }
    size_t count() const { return samples.size(); }
};

// UCO JSON builder helper for test data generation
class UcoJsonBuilder {
public:
    UcoJsonBuilder& setContextId(const std::string& contextId) {
        contextId_ = contextId;
        return *this;
    }

    UcoJsonBuilder& setUserId(const std::string& userId) {
        userId_ = userId;
        return *this;
    }

    UcoJsonBuilder& setTripChainId(const std::string& tripChainId) {
        tripChainId_ = tripChainId;
        return *this;
    }

    UcoJsonBuilder& setRawText(const std::string& rawText) {
        rawText_ = rawText;
        return *this;
    }

    UcoJsonBuilder& setParsedAction(const std::string& action) {
        parsedAction_ = action;
        return *this;
    }

    UcoJsonBuilder& setConfidence(float confidence) {
        confidence_ = confidence;
        return *this;
    }

    UcoJsonBuilder& setGeoCluster(const std::string& geoCluster) {
        geoCluster_ = geoCluster;
        return *this;
    }

    UcoJsonBuilder& setTemperature(float tempCelsius) {
        temperature_ = tempCelsius;
        return *this;
    }

    UcoJsonBuilder& setDriverMood(const std::string& mood) {
        driverMood_ = mood;
        return *this;
    }

    UcoJsonBuilder& setSpeedKmh(float speed) {
        speedKmh_ = speed;
        return *this;
    }

    UcoJsonBuilder& setTimeOfDay(const std::string& timeOfDay) {
        timeOfDay_ = timeOfDay;
        return *this;
    }

    UcoJsonBuilder& setDayOfWeek(const std::string& dayOfWeek) {
        dayOfWeek_ = dayOfWeek;
        return *this;
    }

    std::string build() const {
        std::ostringstream json;
        json << "{";
        json << "\"schema_version\": \"3.0\"";
        json << ", \"context_id\": \"" << contextId_ << "\"";
        json << ", \"user_id\": \"" << userId_ << "\"";
        json << ", \"trip_chain_id\": \"" << tripChainId_ << "\"";
        json << ", \"raw_text\": \"" << rawText_ << "\"";
        json << ", \"parsed_action\": \"" << parsedAction_ << "\"";
        json << ", \"confidence\": " << std::fixed << std::setprecision(2) << confidence_;
        json << ", \"geo_cluster\": \"" << geoCluster_ << "\"";
        json << ", \"temperature_c\": " << std::setprecision(1) << temperature_;
        json << ", \"driver_mood\": \"" << driverMood_ << "\"";
        json << ", \"speed_kmh\": " << speedKmh_;
        json << ", \"time_of_day\": \"" << timeOfDay_ << "\"";
        json << ", \"day_of_week\": \"" << dayOfWeek_ << "\"";
        json << ", \"humidity_pct\": 50.0";
        json << ", \"battery_soc_pct\": 80.0";
        json << ", \"stress_level\": 0.2";
        json << ", \"fatigue_score\": 0.1";
        json << ", \"bluetooth_connected\": false";
        json << ", \"trip_duration_min\": 15";
        json << "}";
        return json.str();
    }

private:
    std::string contextId_ = "ctx_bench_001";
    std::string userId_ = "bench_user";
    std::string tripChainId_ = "trip_bench_001";
    std::string rawText_ = "test input";
    std::string parsedAction_ = "VOICE_COMMAND";
    float confidence_ = 0.85f;
    std::string geoCluster_ = "test_area";
    float temperature_ = 22.0f;
    std::string driverMood_ = "neutral";
    float speedKmh_ = 40.0f;
    std::string timeOfDay_ = "afternoon";
    std::string dayOfWeek_ = "weekday";
};

// Abstract benchmark adapter interface
class BenchmarkAdapter {
public:
    virtual ~BenchmarkAdapter() = default;
    virtual std::string name() const = 0;
    virtual BenchmarkReport run(NeuroMemService& service) = 0;
};

// Get current timestamp as string
inline std::string currentTimestampString() {
    auto now = std::chrono::system_clock::now();
    auto timeT = std::chrono::system_clock::to_time_t(now);
    std::tm localTime{};
    localtime_r(&timeT, &localTime);
    char buffer[32];
    snprintf(buffer, sizeof(buffer), "%04d-%02d-%02dT%02d:%02d:%02d",
             localTime.tm_year + 1900, localTime.tm_mon + 1, localTime.tm_mday,
             localTime.tm_hour, localTime.tm_min, localTime.tm_sec);
    return std::string(buffer);
}

} // namespace benchmark
} // namespace neuromem
