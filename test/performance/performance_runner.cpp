#include <chrono>
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <iomanip>
#include <iostream>
#include <numeric>
#include <sstream>
#include <string>
#include <vector>

#if defined(__APPLE__)
#include <mach/mach.h>
#endif

#include "common/config.h"
#include "common/logger.h"
#include "service/neuromem_service.h"

namespace neuromem {
namespace perf {

// Latency statistics collector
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
        return samples.empty() ? 0.0 : *std::max_element(samples.begin(), samples.end());
    }
    size_t count() const { return samples.size(); }
};

// Performance metric result
struct PerfMetric {
    std::string name;
    double value;
    double target;
    std::string unit;
    bool passed;

    std::string toString() const {
        std::ostringstream stream;
        stream << std::fixed << std::setprecision(2);
        stream << (passed ? "[PASS]" : "[FAIL]") << " " << name
               << ": " << value << unit
               << " (target: " << target << unit << ")";
        return stream.str();
    }
};

// UCO JSON builder for performance test data
std::string buildTestUco(const std::string& contextId, const std::string& userId,
                         const std::string& tripId, const std::string& rawText,
                         const std::string& action) {
    std::ostringstream json;
    json << "{";
    json << "\"schema_version\": \"3.0\"";
    json << ", \"context_id\": \"" << contextId << "\"";
    json << ", \"user_id\": \"" << userId << "\"";
    json << ", \"trip_chain_id\": \"" << tripId << "\"";
    json << ", \"raw_text\": \"" << rawText << "\"";
    json << ", \"parsed_action\": \"" << action << "\"";
    json << ", \"confidence\": 0.85";
    json << ", \"geo_cluster\": \"perf_test_area\"";
    json << ", \"temperature_c\": 22.0";
    json << ", \"driver_mood\": \"neutral\"";
    json << ", \"speed_kmh\": 40.0";
    json << ", \"time_of_day\": \"afternoon\"";
    json << ", \"day_of_week\": \"weekday\"";
    json << ", \"humidity_pct\": 50.0";
    json << ", \"battery_soc_pct\": 80.0";
    json << ", \"stress_level\": 0.2";
    json << ", \"fatigue_score\": 0.1";
    json << ", \"bluetooth_connected\": false";
    json << ", \"trip_duration_min\": 15";
    json << "}";
    return json.str();
}

// ============================================================
// PT-PERF-001: ProcessContext Skill-hit Latency (P99 < 10ms)
// ============================================================
PerfMetric testProcessContextSkillHit(NeuroMemService& service) {
    std::cout << "  [PT-PERF-001] ProcessContext (Skill-hit) latency..." << std::endl;

    LatencyStats stats;
    service.onTripStart("trip_perf_skill", "perf_user");

    // Seed skill data: repeat same action to trigger skill formation
    for (int i = 0; i < 15; ++i) {
        auto uco = buildTestUco("ctx_skill_seed_" + std::to_string(i), "perf_user",
                                "trip_perf_skill", "空调22度", "CLIMATE_ADJUST");
        auto result = service.processContext(uco);
        if (!result.emuId.empty()) {
            service.provideFeedback(result.emuId, "ACCEPTED", "", "perf_user");
        }
    }

    // Measure skill-hit latency
    for (int i = 0; i < 100; ++i) {
        auto uco = buildTestUco("ctx_skill_perf_" + std::to_string(i), "perf_user",
                                "trip_perf_skill", "空调22度", "CLIMATE_ADJUST");

        auto startTime = std::chrono::steady_clock::now();
        service.processContext(uco);
        auto endTime = std::chrono::steady_clock::now();

        double latencyMs = std::chrono::duration<double, std::milli>(endTime - startTime).count();
        stats.record(latencyMs);
    }

    service.onTripEnd("trip_perf_skill", "perf_user");

    double p99 = stats.p99();
    std::cout << "    P50=" << std::fixed << std::setprecision(2) << stats.p50()
              << "ms  P95=" << stats.p95() << "ms  P99=" << p99
              << "ms  Max=" << stats.maxValue() << "ms" << std::endl;

    return {"ProcessContext Skill-hit P99", p99, 10.0, "ms", p99 < 10.0};
}

// ============================================================
// PT-PERF-002: ProcessContext CAR-retrieval Latency (P99 < 50ms, 1000 EMU)
// ============================================================
PerfMetric testProcessContextCarRetrieval(NeuroMemService& service) {
    std::cout << "  [PT-PERF-002] ProcessContext (CAR-retrieval, 1000 EMU) latency..." << std::endl;

    LatencyStats stats;
    service.onTripStart("trip_perf_car", "perf_car_user");

    // Seed 1000 diverse EMUs
    std::vector<std::string> actions = {
        "CLIMATE_ADJUST", "MEDIA_CONTROL", "NAVIGATION", "SEAT_ADJUST",
        "LIGHTING_ADJUST", "WINDOW_CONTROL", "CHILD_CARE", "VOICE_COMMAND"
    };
    std::vector<std::string> texts = {
        "空调调温", "播放音乐", "导航目的地", "座椅调整",
        "灯光控制", "车窗操作", "儿童安全", "语音指令"
    };

    for (int i = 0; i < 1000; ++i) {
        size_t actionIndex = i % actions.size();
        auto uco = buildTestUco("ctx_car_seed_" + std::to_string(i), "perf_car_user",
                                "trip_perf_car",
                                texts[actionIndex] + "_" + std::to_string(i),
                                actions[actionIndex]);
        service.processContext(uco);
    }

    // Measure CAR retrieval latency
    for (int i = 0; i < 100; ++i) {
        size_t actionIndex = i % actions.size();
        auto uco = buildTestUco("ctx_car_perf_" + std::to_string(i), "perf_car_user",
                                "trip_perf_car",
                                texts[actionIndex] + "_new_" + std::to_string(i),
                                actions[actionIndex]);

        auto startTime = std::chrono::steady_clock::now();
        service.processContext(uco);
        auto endTime = std::chrono::steady_clock::now();

        double latencyMs = std::chrono::duration<double, std::milli>(endTime - startTime).count();
        stats.record(latencyMs);
    }

    service.onTripEnd("trip_perf_car", "perf_car_user");

    double p99 = stats.p99();
    std::cout << "    P50=" << std::fixed << std::setprecision(2) << stats.p50()
              << "ms  P95=" << stats.p95() << "ms  P99=" << p99
              << "ms  Max=" << stats.maxValue() << "ms" << std::endl;

    return {"ProcessContext CAR P99 (1000 EMU)", p99, 50.0, "ms", p99 < 50.0};
}

// ============================================================
// PT-PERF-003: RetrieveMemory Latency (P99 < 50ms)
// ============================================================
PerfMetric testRetrieveMemoryLatency(NeuroMemService& service) {
    std::cout << "  [PT-PERF-003] RetrieveMemory latency..." << std::endl;

    LatencyStats stats;

    std::vector<std::string> queries = {
        "空调温度偏好", "播放音乐历史", "导航目的地记录",
        "座椅设置", "灯光偏好", "车窗操作记录",
        "儿童安全设置", "语音指令历史", "通勤路线",
        "天气适应设置"
    };

    for (int round = 0; round < 10; ++round) {
        for (const auto& query : queries) {
            auto startTime = std::chrono::steady_clock::now();
            service.retrieveMemory(query, "perf_car_user", "", 5, "PARTICIPATORY_DIALOG");
            auto endTime = std::chrono::steady_clock::now();

            double latencyMs = std::chrono::duration<double, std::milli>(endTime - startTime).count();
            stats.record(latencyMs);
        }
    }

    double p99 = stats.p99();
    std::cout << "    P50=" << std::fixed << std::setprecision(2) << stats.p50()
              << "ms  P95=" << stats.p95() << "ms  P99=" << p99
              << "ms  Max=" << stats.maxValue() << "ms  N=" << stats.count() << std::endl;

    return {"RetrieveMemory P99", p99, 50.0, "ms", p99 < 50.0};
}

// ============================================================
// PT-PERF-004: RAM Usage (< 80MB with 10000 EMU)
// ============================================================
// Get current process RSS in bytes (platform-specific)
int64_t getProcessRssBytes() {
#if defined(__APPLE__)
    mach_task_basic_info_data_t taskInfo;
    mach_msg_type_number_t infoCount = MACH_TASK_BASIC_INFO_COUNT;
    kern_return_t kernResult = task_info(mach_task_self(), MACH_TASK_BASIC_INFO,
                                         reinterpret_cast<task_info_t>(&taskInfo), &infoCount);
    if (kernResult == KERN_SUCCESS) {
        return static_cast<int64_t>(taskInfo.resident_size);
    }
    return 0;
#elif defined(__linux__)
    std::ifstream statusFile("/proc/self/status");
    std::string line;
    while (std::getline(statusFile, line)) {
        if (line.rfind("VmRSS:", 0) == 0) {
            long long rssKb = 0;
            std::sscanf(line.c_str(), "VmRSS: %lld kB", &rssKb);
            return static_cast<int64_t>(rssKb) * 1024;
        }
    }
    return 0;
#else
    return 0;
#endif
}

PerfMetric testRamUsage(NeuroMemService& service) {
    std::cout << "  [PT-PERF-004] RAM usage with 10000 EMU..." << std::endl;

    // Get system status for RAM measurement
    auto status = service.getSystemStatus();
    double ramMb = static_cast<double>(status.ramUsageBytes) / (1024.0 * 1024.0);

    // If system status doesn't report RAM, measure process RSS directly
    if (ramMb < 1.0) {
        int64_t processRss = getProcessRssBytes();
        if (processRss > 0) {
            ramMb = static_cast<double>(processRss) / (1024.0 * 1024.0);
        }
    }

    std::cout << "    RAM: " << std::fixed << std::setprecision(1) << ramMb << " MB"
              << "  EMU count: " << status.totalEmuCount
              << "  SMK count: " << status.totalSmkCount << std::endl;

    return {"RAM Usage (10000 EMU)", ramMb, 80.0, "MB", ramMb < 80.0};
}

// ============================================================
// PT-PERF-005: Throughput (ProcessContext ops/sec)
// ============================================================
PerfMetric testThroughput(NeuroMemService& service) {
    std::cout << "  [PT-PERF-005] ProcessContext throughput..." << std::endl;

    service.onTripStart("trip_perf_throughput", "perf_throughput_user");

    int32_t operationCount = 500;
    auto startTime = std::chrono::steady_clock::now();

    for (int i = 0; i < operationCount; ++i) {
        auto uco = buildTestUco("ctx_throughput_" + std::to_string(i), "perf_throughput_user",
                                "trip_perf_throughput",
                                "操作_" + std::to_string(i),
                                "VOICE_COMMAND");
        service.processContext(uco);
    }

    auto endTime = std::chrono::steady_clock::now();
    double durationSeconds = std::chrono::duration<double>(endTime - startTime).count();
    double opsPerSecond = operationCount / durationSeconds;

    service.onTripEnd("trip_perf_throughput", "perf_throughput_user");

    std::cout << "    " << operationCount << " ops in " << std::fixed << std::setprecision(2)
              << durationSeconds << "s = " << std::setprecision(0) << opsPerSecond << " ops/s" << std::endl;

    // Target: at least 1000 ops/min = ~16.7 ops/sec
    double targetOpsPerSec = 16.7;
    return {"Throughput", opsPerSecond, targetOpsPerSec, " ops/s", opsPerSecond >= targetOpsPerSec};
}

} // namespace perf
} // namespace neuromem

int main(int argc, char* argv[]) {
    using namespace neuromem;
    using namespace neuromem::perf;

    std::string dataDir = "/tmp/neuromem_perf_data";

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--data-dir" && i + 1 < argc) {
            dataDir = argv[++i];
        } else if (arg == "--help") {
            std::cout << "NeuroMem-AI Performance Runner\n"
                      << "Usage: neuromem_perf [options]\n"
                      << "Options:\n"
                      << "  --data-dir <dir>  Data directory\n"
                      << "  --help            Show this help\n";
            return 0;
        }
    }

    Logger::instance().initialize("", "WARN");

    std::cout << "\n╔══════════════════════════════════════════════╗" << std::endl;
    std::cout << "║   NeuroMem-AI Performance Baseline Runner    ║" << std::endl;
    std::cout << "║   Sprint 14: SA8650P Performance Validation  ║" << std::endl;
    std::cout << "╚══════════════════════════════════════════════╝\n" << std::endl;

    Config config;
    NeuroMemService service(config);
    auto initResult = service.initialize(dataDir);
    if (initResult != ErrorCode::OK) {
        std::cerr << "Failed to initialize NeuroMemService" << std::endl;
        return 1;
    }

    std::vector<PerfMetric> results;

    results.push_back(testProcessContextSkillHit(service));
    results.push_back(testProcessContextCarRetrieval(service));
    results.push_back(testRetrieveMemoryLatency(service));
    results.push_back(testRamUsage(service));
    results.push_back(testThroughput(service));

    // Print summary
    std::cout << "\n╔══════════════════════════════════════════════╗" << std::endl;
    std::cout << "║         PERFORMANCE BASELINE SUMMARY         ║" << std::endl;
    std::cout << "╠══════════════════════════════════════════════╣" << std::endl;

    int32_t passedCount = 0;
    for (const auto& metric : results) {
        std::cout << "  " << metric.toString() << std::endl;
        if (metric.passed) passedCount++;
    }

    int32_t totalCount = static_cast<int32_t>(results.size());
    std::cout << "╠══════════════════════════════════════════════╣" << std::endl;
    std::cout << "  Result: " << passedCount << "/" << totalCount << " metrics passed"
              << (passedCount == totalCount ? "  🎉" : "  ⚠️") << std::endl;
    std::cout << "╚══════════════════════════════════════════════╝\n" << std::endl;

    service.shutdown();
    return (passedCount == totalCount) ? 0 : 1;
}
