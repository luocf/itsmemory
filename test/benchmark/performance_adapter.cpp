#include "benchmark_runner.h"

#include <algorithm>
#include <cstdint>
#include <random>
#include <thread>

#ifdef __APPLE__
#include <mach/mach.h>
#endif

namespace neuromem {
namespace benchmark {

// ---------------------------------------------------------------------------
// Performance Benchmark Adapter
//
// Evaluates system-level performance metrics against car-grade requirements:
//   - ProcessContext P99 Latency  : < 80ms
//   - Retrieval P99 Latency      : < 50ms
//   - RAM Usage                   : < 95 MB
//   - Trip Flush Latency          : < 200ms
//   - Throughput (contexts/sec)   : measured, no hard target
// ---------------------------------------------------------------------------

class PerformanceAdapter : public BenchmarkAdapter {
public:
    std::string name() const override { return "Performance"; }

    BenchmarkReport run(NeuroMemService& service) override {
        BenchmarkReport report;
        report.suiteName = "Performance (Latency / RAM / Throughput)";
        report.timestamp = currentTimestampString();

        auto startTime = SteadyClock::now();

        // Phase 1: Warm up — seed enough data for meaningful measurements
        warmUp(service);

        // Phase 2: Measure processContext latency
        LatencyStats processLatency = measureProcessContextLatency(service);

        // Phase 3: Measure retrieval latency
        LatencyStats retrievalLatency = measureRetrievalLatency(service);

        // Phase 4: Measure RAM usage
        double ramUsageMb = measureRamUsage(service);

        // Phase 5: Measure trip flush latency
        LatencyStats flushLatency = measureTripFlushLatency(service);

        // Phase 6: Measure throughput
        double throughput = measureThroughput(service);

        // Build metrics
        report.metrics.push_back({
            "ProcessContext P99", processLatency.p99(), 80.0, "ms",
            processLatency.p99() <= 80.0
        });
        report.metrics.push_back({
            "ProcessContext P50", processLatency.p50(), 40.0, "ms",
            processLatency.p50() <= 40.0
        });
        report.metrics.push_back({
            "Retrieval P99", retrievalLatency.p99(), 50.0, "ms",
            retrievalLatency.p99() <= 50.0
        });
        report.metrics.push_back({
            "Retrieval P50", retrievalLatency.p50(), 20.0, "ms",
            retrievalLatency.p50() <= 20.0
        });
        report.metrics.push_back({
            "RAM Usage", ramUsageMb, 95.0, "MB",
            ramUsageMb <= 95.0
        });
        report.metrics.push_back({
            "Trip Flush P99", flushLatency.p99(), 200.0, "ms",
            flushLatency.p99() <= 200.0
        });
        report.metrics.push_back({
            "Throughput", throughput, 10.0, "ctx/s",
            throughput >= 10.0
        });

        auto endTime = SteadyClock::now();
        report.totalDurationSeconds =
            std::chrono::duration<double>(endTime - startTime).count();

        // Overall score: percentage of metrics that passed
        int passedCount = 0;
        for (const auto& metric : report.metrics) {
            if (metric.passed) ++passedCount;
        }
        report.overallScore =
            static_cast<double>(passedCount) / report.metrics.size() * 100.0;
        report.allPassed = (passedCount == static_cast<int>(report.metrics.size()));

        return report;
    }

private:
    static constexpr int WARMUP_CONTEXTS = 30;
    static constexpr int LATENCY_SAMPLES = 50;
    static constexpr int THROUGHPUT_BURST = 100;

    // Diverse action types for realistic workload
    struct WorkloadEntry {
        const char* rawText;
        const char* action;
        const char* geoCluster;
        float temperature;
        const char* mood;
        const char* timeOfDay;
    };

    static const WorkloadEntry* workloadEntries() {
        static const WorkloadEntry entries[] = {
            {"空调调到22度",       "CLIMATE_ADJUST",  "home_route",   28.0f, "neutral",    "morning"},
            {"播放周杰伦的歌",     "MEDIA_CONTROL",   "highway_a1",   24.0f, "happy",      "morning"},
            {"导航去公司",         "NAVIGATION",      "office_area",  22.0f, "neutral",    "morning"},
            {"座椅调高一点",       "SEAT_ADJUST",     "office_area",  22.0f, "neutral",    "morning"},
            {"打开车窗通风",       "WINDOW_CONTROL",  "home_route",   30.0f, "neutral",    "afternoon"},
            {"打开蓝牙连接手机",   "BLUETOOTH_EVENT", "home_route",   26.0f, "neutral",    "afternoon"},
            {"调暗氛围灯",         "LIGHTING_ADJUST", "home_route",   24.0f, "tired",      "evening"},
            {"打开儿童锁",         "CHILD_CARE",      "school_area",  28.0f, "neutral",    "afternoon"},
            {"播放有声书",         "MEDIA_CONTROL",   "highway_g25",  25.0f, "neutral",    "morning"},
            {"提醒我休息一下",     "SYSTEM_ALERT",    "service_area", 30.0f, "tired",      "afternoon"},
            {"墨镜放在副驾储物箱", "ITEM_PLACEMENT",  "scenic_area",  27.0f, "happy",      "afternoon"},
            {"规划去千岛湖的路线", "TRIP_PLANNING",   "home_area",    20.0f, "happy",      "morning"},
            {"空调除雾模式",       "CLIMATE_ADJUST",  "city_road",    8.0f,  "anxious",    "morning"},
            {"座椅加热打开",       "SEAT_ADJUST",     "city_road",    5.0f,  "neutral",    "morning"},
            {"导航避开积水路段",   "NAVIGATION",      "city_road",    12.0f, "anxious",    "morning"},
            {"播放舒缓音乐",       "MEDIA_CONTROL",   "home_route",   18.0f, "frustrated", "evening"},
        };
        return entries;
    }

    static constexpr int WORKLOAD_SIZE = 16;

    std::string buildUco(int index, const std::string& tripId) {
        const auto& entry = workloadEntries()[index % WORKLOAD_SIZE];
        return UcoJsonBuilder()
            .setContextId("ctx_perf_" + std::to_string(index))
            .setUserId("perf_user")
            .setTripChainId(tripId)
            .setRawText(entry.rawText)
            .setParsedAction(entry.action)
            .setConfidence(0.90f)
            .setGeoCluster(entry.geoCluster)
            .setTemperature(entry.temperature)
            .setDriverMood(entry.mood)
            .setTimeOfDay(entry.timeOfDay)
            .setDayOfWeek("weekday")
            .build();
    }

    void warmUp(NeuroMemService& service) {
        service.onTripStart("trip_perf_warmup", "perf_user");

        for (int i = 0; i < WARMUP_CONTEXTS; ++i) {
            auto ucoJson = buildUco(i, "trip_perf_warmup");
            auto result = service.processContext(ucoJson);
            if (!result.emuId.empty() && i % 2 == 0) {
                service.provideFeedback(result.emuId, "ACCEPTED", "", "perf_user");
            }
        }

        service.onTripEnd("trip_perf_warmup", "perf_user");
    }

    LatencyStats measureProcessContextLatency(NeuroMemService& service) {
        LatencyStats stats;

        service.onTripStart("trip_perf_process", "perf_user");
        service.resetCircuitBreaker();

        for (int i = 0; i < LATENCY_SAMPLES; ++i) {
            auto ucoJson = buildUco(WARMUP_CONTEXTS + i, "trip_perf_process");

            auto start = SteadyClock::now();
            service.processContext(ucoJson);
            auto end = SteadyClock::now();

            double latencyMs =
                std::chrono::duration<double, std::milli>(end - start).count();
            stats.record(latencyMs);
        }

        service.onTripEnd("trip_perf_process", "perf_user");
        return stats;
    }

    LatencyStats measureRetrievalLatency(NeuroMemService& service) {
        LatencyStats stats;

        std::vector<std::string> queries = {
            "空调温度", "播放音乐", "导航目的地", "座椅设置",
            "车窗控制", "蓝牙连接", "氛围灯", "儿童锁",
            "有声书", "休息提醒", "物品位置", "行程规划",
            "除雾模式", "座椅加热", "积水路段", "舒缓音乐",
            "通勤偏好", "家庭出游", "夜间驾驶", "天气适应",
        };

        service.resetCircuitBreaker();

        // Run each query multiple times for statistical significance
        for (int round = 0; round < 3; ++round) {
            for (const auto& query : queries) {
                auto start = SteadyClock::now();
                service.retrieveMemory(query, "perf_user", "", 5, "PARTICIPATORY_DIALOG");
                auto end = SteadyClock::now();

                double latencyMs =
                    std::chrono::duration<double, std::milli>(end - start).count();
                stats.record(latencyMs);
            }
        }

        return stats;
    }

    double measureRamUsage(NeuroMemService& service) {
#ifdef __APPLE__
        // macOS: use mach task_info for accurate resident memory
        struct mach_task_basic_info taskInfo;
        mach_msg_type_number_t infoCount = MACH_TASK_BASIC_INFO_COUNT;
        kern_return_t kernResult = task_info(
            mach_task_self(), MACH_TASK_BASIC_INFO,
            reinterpret_cast<task_info_t>(&taskInfo), &infoCount);

        if (kernResult == KERN_SUCCESS) {
            return static_cast<double>(taskInfo.resident_size) / (1024.0 * 1024.0);
        }
#endif
        // Fallback: use SystemStatus from service
        auto status = service.getSystemStatus();
        return static_cast<double>(status.ramUsageBytes) / (1024.0 * 1024.0);
    }

    LatencyStats measureTripFlushLatency(NeuroMemService& service) {
        LatencyStats stats;

        for (int i = 0; i < 5; ++i) {
            std::string tripId = "trip_perf_flush_" + std::to_string(i);
            service.onTripStart(tripId, "perf_user");

            // Add a few contexts per trip
            for (int j = 0; j < 5; ++j) {
                auto ucoJson = buildUco(200 + i * 5 + j, tripId);
                service.processContext(ucoJson);
            }

            auto start = SteadyClock::now();
            service.onTripEnd(tripId, "perf_user");
            auto end = SteadyClock::now();

            double latencyMs =
                std::chrono::duration<double, std::milli>(end - start).count();
            stats.record(latencyMs);
        }

        return stats;
    }

    double measureThroughput(NeuroMemService& service) {
        service.onTripStart("trip_perf_throughput", "perf_user");
        service.resetCircuitBreaker();

        auto start = SteadyClock::now();

        for (int i = 0; i < THROUGHPUT_BURST; ++i) {
            auto ucoJson = buildUco(300 + i, "trip_perf_throughput");
            service.processContext(ucoJson);
        }

        auto end = SteadyClock::now();
        double elapsedSeconds =
            std::chrono::duration<double>(end - start).count();

        service.onTripEnd("trip_perf_throughput", "perf_user");

        return (elapsedSeconds > 0.0)
            ? static_cast<double>(THROUGHPUT_BURST) / elapsedSeconds
            : 0.0;
    }
};

// Factory function
std::unique_ptr<BenchmarkAdapter> createPerformanceAdapter() {
    return std::make_unique<PerformanceAdapter>();
}

} // namespace benchmark
} // namespace neuromem
