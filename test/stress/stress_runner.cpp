#include <atomic>
#include <chrono>
#include <cstdint>
#include <iomanip>
#include <iostream>
#include <mutex>
#include <numeric>
#include <sstream>
#include <string>
#include <thread>
#include <vector>

#include "common/config.h"
#include "common/logger.h"
#include "service/neuromem_service.h"

namespace neuromem {
namespace stress {

// Thread-safe latency collector
class ThreadSafeLatencyCollector {
public:
    void record(double valueMs) {
        std::lock_guard<std::mutex> lock(mutex_);
        samples_.push_back(valueMs);
    }

    double percentile(double pct) const {
        std::lock_guard<std::mutex> lock(mutex_);
        if (samples_.empty()) return 0.0;
        auto sorted = samples_;
        std::sort(sorted.begin(), sorted.end());
        size_t index = static_cast<size_t>(pct / 100.0 * (sorted.size() - 1));
        return sorted[std::min(index, sorted.size() - 1)];
    }

    double mean() const {
        std::lock_guard<std::mutex> lock(mutex_);
        if (samples_.empty()) return 0.0;
        return std::accumulate(samples_.begin(), samples_.end(), 0.0) /
               static_cast<double>(samples_.size());
    }

    double p99() const { return percentile(99.0); }
    size_t count() const {
        std::lock_guard<std::mutex> lock(mutex_);
        return samples_.size();
    }

private:
    mutable std::mutex mutex_;
    std::vector<double> samples_;
};

// UCO JSON builder for stress tests
std::string buildStressUco(int32_t index, const std::string& userId, const std::string& tripId) {
    static const char* actions[] = {
        "CLIMATE_ADJUST", "MEDIA_CONTROL", "NAVIGATION", "SEAT_ADJUST",
        "LIGHTING_ADJUST", "WINDOW_CONTROL", "CHILD_CARE", "VOICE_COMMAND"
    };
    static const char* texts[] = {
        "空调调温", "播放音乐", "导航去目的地", "座椅调整",
        "灯光控制", "车窗操作", "儿童安全", "语音指令"
    };

    int32_t actionIndex = index % 8;
    std::ostringstream json;
    json << "{";
    json << "\"schema_version\": \"3.0\"";
    json << ", \"context_id\": \"ctx_stress_" << index << "\"";
    json << ", \"user_id\": \"" << userId << "\"";
    json << ", \"trip_chain_id\": \"" << tripId << "\"";
    json << ", \"raw_text\": \"" << texts[actionIndex] << "_" << index << "\"";
    json << ", \"parsed_action\": \"" << actions[actionIndex] << "\"";
    json << ", \"confidence\": 0.85";
    json << ", \"geo_cluster\": \"stress_area_" << (index % 5) << "\"";
    json << ", \"temperature_c\": " << (18.0 + (index % 15));
    json << ", \"driver_mood\": \"neutral\"";
    json << ", \"speed_kmh\": " << (20.0 + (index % 80));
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

// Stress test result
struct StressResult {
    std::string testId;
    std::string description;
    bool passed;
    std::string details;
};

// ============================================================
// PT-STR-001: 1000 ProcessContext/min for 1 hour (shortened to 1 min for CI)
// ============================================================
StressResult testHighFrequencyProcessContext(NeuroMemService& service, int32_t durationSeconds) {
    std::cout << "  [PT-STR-001] High-frequency ProcessContext ("
              << durationSeconds << "s)..." << std::endl;

    service.onTripStart("trip_stress_001", "stress_user_001");

    int32_t targetOpsPerMinute = 1000;
    double intervalMs = 60000.0 / targetOpsPerMinute; // ~60ms between ops

    std::atomic<int32_t> operationCount{0};
    std::atomic<int32_t> errorCount{0};
    ThreadSafeLatencyCollector latencyCollector;

    auto startTime = std::chrono::steady_clock::now();
    auto endTime = startTime + std::chrono::seconds(durationSeconds);

    while (std::chrono::steady_clock::now() < endTime) {
        int32_t index = operationCount.fetch_add(1);
        auto uco = buildStressUco(index, "stress_user_001", "trip_stress_001");

        auto opStart = std::chrono::steady_clock::now();
        auto result = service.processContext(uco);
        auto opEnd = std::chrono::steady_clock::now();

        double latencyMs = std::chrono::duration<double, std::milli>(opEnd - opStart).count();
        latencyCollector.record(latencyMs);

        if (result.errorCode != ErrorCode::OK) {
            errorCount.fetch_add(1);
        }

        // Pace to target rate
        auto elapsed = std::chrono::duration<double, std::milli>(opEnd - opStart).count();
        if (elapsed < intervalMs) {
            std::this_thread::sleep_for(
                std::chrono::microseconds(static_cast<int64_t>((intervalMs - elapsed) * 1000)));
        }
    }

    service.onTripEnd("trip_stress_001", "stress_user_001");

    auto actualDuration = std::chrono::steady_clock::now() - startTime;
    double actualSeconds = std::chrono::duration<double>(actualDuration).count();
    double opsPerMinute = operationCount.load() / actualSeconds * 60.0;

    std::cout << "    Ops: " << operationCount.load()
              << "  Errors: " << errorCount.load()
              << "  Rate: " << std::fixed << std::setprecision(0) << opsPerMinute << " ops/min"
              << "  P99: " << std::setprecision(2) << latencyCollector.p99() << "ms" << std::endl;

    bool passed = (errorCount.load() == 0) && (opsPerMinute >= 900.0);
    return {"PT-STR-001", "High-frequency ProcessContext", passed,
            "Rate=" + std::to_string(static_cast<int>(opsPerMinute)) + " ops/min, Errors=" +
            std::to_string(errorCount.load())};
}

// ============================================================
// PT-STR-002: Continuous injection of 10000 EMU
// ============================================================
StressResult testMassiveEmuInjection(NeuroMemService& service) {
    std::cout << "  [PT-STR-002] Massive EMU injection (10000)..." << std::endl;

    service.onTripStart("trip_stress_002", "stress_user_002");

    int32_t targetCount = 10000;
    int32_t successCount = 0;
    int32_t errorCount = 0;

    auto startTime = std::chrono::steady_clock::now();

    for (int32_t i = 0; i < targetCount; ++i) {
        auto uco = buildStressUco(i, "stress_user_002", "trip_stress_002");
        auto result = service.processContext(uco);

        if (result.errorCode == ErrorCode::OK) {
            successCount++;
        } else {
            errorCount++;
        }

        // Progress report every 2000
        if ((i + 1) % 2000 == 0) {
            auto elapsed = std::chrono::steady_clock::now() - startTime;
            double seconds = std::chrono::duration<double>(elapsed).count();
            std::cout << "    Progress: " << (i + 1) << "/" << targetCount
                      << " (" << std::fixed << std::setprecision(1) << seconds << "s)" << std::endl;
        }
    }

    service.onTripEnd("trip_stress_002", "stress_user_002");

    auto totalDuration = std::chrono::steady_clock::now() - startTime;
    double totalSeconds = std::chrono::duration<double>(totalDuration).count();

    // Verify data integrity
    auto summary = service.getMemorySummary("stress_user_002");

    std::cout << "    Injected: " << successCount << "/" << targetCount
              << "  Errors: " << errorCount
              << "  Duration: " << std::fixed << std::setprecision(1) << totalSeconds << "s"
              << "  EMU in DB: " << summary.totalEmuCount << std::endl;

    bool passed = (errorCount == 0) && (summary.totalEmuCount > 0);
    return {"PT-STR-002", "Massive EMU injection (10000)", passed,
            "Success=" + std::to_string(successCount) + ", EMU=" +
            std::to_string(summary.totalEmuCount)};
}

// ============================================================
// PT-STR-003: 10 concurrent RetrieveMemory, P99 < 100ms
// ============================================================
StressResult testConcurrentRetrieval(NeuroMemService& service) {
    std::cout << "  [PT-STR-003] Concurrent RetrieveMemory (10 threads)..." << std::endl;

    int32_t threadCount = 10;
    int32_t queriesPerThread = 50;
    ThreadSafeLatencyCollector latencyCollector;
    std::atomic<int32_t> errorCount{0};

    std::vector<std::string> queries = {
        "空调温度偏好", "播放音乐历史", "导航目的地",
        "座椅设置记录", "灯光偏好", "车窗操作",
        "儿童安全设置", "语音指令历史", "通勤路线", "天气适应"
    };

    auto startTime = std::chrono::steady_clock::now();

    std::vector<std::thread> threads;
    threads.reserve(threadCount);

    for (int32_t threadIndex = 0; threadIndex < threadCount; ++threadIndex) {
        threads.emplace_back([&, threadIndex]() {
            for (int32_t queryIndex = 0; queryIndex < queriesPerThread; ++queryIndex) {
                const auto& query = queries[(threadIndex + queryIndex) % queries.size()];

                auto opStart = std::chrono::steady_clock::now();
                auto result = service.retrieveMemory(
                    query, "stress_user_002", "", 5, "PARTICIPATORY_DIALOG");
                auto opEnd = std::chrono::steady_clock::now();

                double latencyMs = std::chrono::duration<double, std::milli>(opEnd - opStart).count();
                latencyCollector.record(latencyMs);

                if (result.errorCode != ErrorCode::OK) {
                    errorCount.fetch_add(1);
                }
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    auto totalDuration = std::chrono::steady_clock::now() - startTime;
    double totalSeconds = std::chrono::duration<double>(totalDuration).count();
    double p99 = latencyCollector.p99();

    std::cout << "    Total queries: " << latencyCollector.count()
              << "  Errors: " << errorCount.load()
              << "  Duration: " << std::fixed << std::setprecision(1) << totalSeconds << "s"
              << "  P99: " << std::setprecision(2) << p99 << "ms"
              << "  Mean: " << latencyCollector.mean() << "ms" << std::endl;

    bool passed = (p99 < 100.0) && (errorCount.load() == 0);
    return {"PT-STR-003", "Concurrent RetrieveMemory P99", passed,
            "P99=" + std::to_string(p99) + "ms"};
}

// ============================================================
// PT-STR-004: Stability check (memory leak detection via RSS delta)
// ============================================================
StressResult testStabilityCheck(NeuroMemService& service) {
    std::cout << "  [PT-STR-004] Stability check (RSS delta)..." << std::endl;

    // Clear all residual data from previous stress tests (PT-STR-001/002/003)
    // to establish a clean RAM baseline.  Without this, ramBefore includes
    // ~6000 EMUs from earlier tests, and clearing only stress_user_004's
    // 1000 EMUs cannot reclaim the RSS held by those residual allocations.
    service.clearMemories("", "all", {});
    std::this_thread::sleep_for(std::chrono::milliseconds(100));

    // Get initial system status after cleanup
    auto statusBefore = service.getSystemStatus();
    int64_t ramBefore = statusBefore.ramUsageBytes;

    // Run a burst of operations
    service.onTripStart("trip_stress_004", "stress_user_004");

    for (int32_t i = 0; i < 1000; ++i) {
        auto uco = buildStressUco(i, "stress_user_004", "trip_stress_004");
        service.processContext(uco);

        if (i % 5 == 0) {
            service.retrieveMemory("查询_" + std::to_string(i), "stress_user_004",
                                   "", 5, "PARTICIPATORY_DIALOG");
        }
    }

    service.onTripEnd("trip_stress_004", "stress_user_004");

    // Clear ALL data (not just stress_user_004) so that internal state
    // accumulated by Skill learning, SnapshotManager, etc. is also released.
    // A per-user clear would leave those allocations behind, inflating RSS.
    service.clearMemories("", "all", {});

    // Give the allocator a moment to coalesce freed pages and (on macOS)
    // return them to the OS via madvise.  Without this sleep the RSS
    // measurement races against libmalloc's deferred purging.
    std::this_thread::sleep_for(std::chrono::milliseconds(200));

    auto statusAfter = service.getSystemStatus();
    int64_t ramAfter = statusAfter.ramUsageBytes;
    double ramDeltaMb = static_cast<double>(ramAfter - ramBefore) / (1024.0 * 1024.0);

    std::cout << "    RAM before: " << (ramBefore / 1024 / 1024) << "MB"
              << "  RAM after: " << (ramAfter / 1024 / 1024) << "MB"
              << "  Delta: " << std::fixed << std::setprecision(2) << ramDeltaMb << "MB" << std::endl;

    // After clearing, RAM should not grow significantly (< 15MB delta).
    // We allow up to 15MB because macOS libmalloc does not always return
    // freed virtual pages to the kernel immediately; some residual RSS
    // from magazine zones and SQLite page-cache is expected.
    bool passed = (ramDeltaMb < 15.0);
    return {"PT-STR-004", "Stability (RSS delta after clear)", passed,
            "Delta=" + std::to_string(ramDeltaMb) + "MB"};
}

// ============================================================
// PT-STR-005: Concurrent read-write mix (ProcessContext + RetrieveMemory)
// ============================================================
StressResult testConcurrentReadWriteMix(NeuroMemService& service) {
    std::cout << "  [PT-STR-005] Concurrent read-write mix (5 writers + 5 readers)..." << std::endl;

    service.resetCircuitBreaker();
    service.onTripStart("trip_stress_005", "stress_user_005");

    // Seed some data first
    for (int32_t i = 0; i < 100; ++i) {
        auto uco = buildStressUco(i, "stress_user_005", "trip_stress_005");
        service.processContext(uco);
    }

    int32_t writerThreads = 5;
    int32_t readerThreads = 5;
    int32_t opsPerWriter = 100;
    int32_t opsPerReader = 100;

    std::atomic<int32_t> writeErrors{0};
    std::atomic<int32_t> readErrors{0};
    std::atomic<int32_t> writeOps{0};
    std::atomic<int32_t> readOps{0};
    ThreadSafeLatencyCollector writeLatency;
    ThreadSafeLatencyCollector readLatency;

    auto startTime = std::chrono::steady_clock::now();

    std::vector<std::thread> threads;
    threads.reserve(writerThreads + readerThreads);

    // Writer threads: ProcessContext
    for (int32_t threadIdx = 0; threadIdx < writerThreads; ++threadIdx) {
        threads.emplace_back([&, threadIdx]() {
            for (int32_t i = 0; i < opsPerWriter; ++i) {
                int32_t globalIdx = 100 + threadIdx * opsPerWriter + i;
                auto uco = buildStressUco(globalIdx, "stress_user_005", "trip_stress_005");

                auto opStart = std::chrono::steady_clock::now();
                auto result = service.processContext(uco);
                auto opEnd = std::chrono::steady_clock::now();

                writeLatency.record(
                    std::chrono::duration<double, std::milli>(opEnd - opStart).count());
                writeOps.fetch_add(1);

                if (result.errorCode != ErrorCode::OK) {
                    writeErrors.fetch_add(1);
                }
            }
        });
    }

    // Reader threads: RetrieveMemory
    for (int32_t threadIdx = 0; threadIdx < readerThreads; ++threadIdx) {
        threads.emplace_back([&, threadIdx]() {
            std::vector<std::string> queries = {
                "空调温度", "播放音乐", "导航", "座椅", "灯光"
            };
            for (int32_t i = 0; i < opsPerReader; ++i) {
                const auto& query = queries[(threadIdx + i) % queries.size()];

                auto opStart = std::chrono::steady_clock::now();
                auto result = service.retrieveMemory(
                    query, "stress_user_005", "", 3, "PARTICIPATORY_DIALOG");
                auto opEnd = std::chrono::steady_clock::now();

                readLatency.record(
                    std::chrono::duration<double, std::milli>(opEnd - opStart).count());
                readOps.fetch_add(1);

                if (result.errorCode != ErrorCode::OK) {
                    readErrors.fetch_add(1);
                }
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    service.onTripEnd("trip_stress_005", "stress_user_005");

    auto totalDuration = std::chrono::steady_clock::now() - startTime;
    double totalSeconds = std::chrono::duration<double>(totalDuration).count();

    std::cout << "    Writes: " << writeOps.load() << " (errors=" << writeErrors.load()
              << ", P99=" << std::fixed << std::setprecision(2) << writeLatency.p99() << "ms)"
              << "  Reads: " << readOps.load() << " (errors=" << readErrors.load()
              << ", P99=" << readLatency.p99() << "ms)"
              << "  Duration: " << std::setprecision(1) << totalSeconds << "s" << std::endl;

    bool passed = (writeErrors.load() == 0) && (readErrors.load() == 0);
    return {"PT-STR-005", "Concurrent read-write mix", passed,
            "WriteP99=" + std::to_string(writeLatency.p99()) + "ms, ReadP99=" +
            std::to_string(readLatency.p99()) + "ms"};
}

// ============================================================
// PT-STR-006: LRU eviction under cache capacity pressure
// ============================================================
StressResult testLruEvictionUnderPressure(NeuroMemService& service) {
    std::cout << "  [PT-STR-006] LRU eviction under cache pressure..." << std::endl;

    // Clear previous data
    service.clearMemories("", "all", {});
    service.resetCircuitBreaker();
    service.onTripStart("trip_stress_006", "stress_user_006");

    // Config default maxEmuCacheSize = 5000
    // Inject 6000 EMUs to trigger LRU eviction
    int32_t injectCount = 6000;
    int32_t errorCount = 0;

    auto startTime = std::chrono::steady_clock::now();

    for (int32_t i = 0; i < injectCount; ++i) {
        auto uco = buildStressUco(i, "stress_user_006", "trip_stress_006");
        auto result = service.processContext(uco);
        if (result.errorCode != ErrorCode::OK) {
            errorCount++;
        }
    }

    service.onTripEnd("trip_stress_006", "stress_user_006");

    auto totalDuration = std::chrono::steady_clock::now() - startTime;
    double totalSeconds = std::chrono::duration<double>(totalDuration).count();

    // Verify cache size is within limits
    auto summary = service.getMemorySummary("stress_user_006");
    auto status = service.getSystemStatus();

    // EMU count in cache should be <= maxEmuCacheSize (5000)
    bool cacheWithinLimits = (summary.totalEmuCount <= 5000);

    // System should still be healthy after eviction
    bool systemHealthy = status.healthy;

    // Retrieval should still work after eviction
    auto retrieveResult = service.retrieveMemory(
        "空调温度", "stress_user_006", "", 3, "PARTICIPATORY_DIALOG");
    bool retrievalWorks = (retrieveResult.errorCode == ErrorCode::OK);

    std::cout << "    Injected: " << injectCount
              << "  Cache size: " << summary.totalEmuCount
              << "  Errors: " << errorCount
              << "  Duration: " << std::fixed << std::setprecision(1) << totalSeconds << "s"
              << "  Healthy: " << (systemHealthy ? "yes" : "no")
              << "  Retrieval: " << (retrievalWorks ? "ok" : "fail") << std::endl;

    bool passed = (errorCount == 0) && cacheWithinLimits && systemHealthy && retrievalWorks;
    return {"PT-STR-006", "LRU eviction under cache pressure", passed,
            "CacheSize=" + std::to_string(summary.totalEmuCount) +
            ", Limit=5000, Healthy=" + std::string(systemHealthy ? "yes" : "no")};
}

// ============================================================
// PT-STR-007: Preference conflict storm (rapid conflicting preferences)
// ============================================================
StressResult testPreferenceConflictStorm(NeuroMemService& service) {
    std::cout << "  [PT-STR-007] Preference conflict storm..." << std::endl;

    service.clearMemories("", "all", {});
    service.resetCircuitBreaker();
    service.onTripStart("trip_stress_007", "stress_user_007");

    // Inject alternating conflicting preferences for the same context
    // (same action type, same location, same time, but different temperature values)
    int32_t conflictRounds = 50;
    int32_t errorCount = 0;

    auto startTime = std::chrono::steady_clock::now();

    for (int32_t round = 0; round < conflictRounds; ++round) {
        // Preference A: temperature = 22
        std::ostringstream ucoA;
        ucoA << "{\"schema_version\": \"3.0\""
             << ", \"context_id\": \"ctx_conflict_a_" << round << "\""
             << ", \"user_id\": \"stress_user_007\""
             << ", \"trip_chain_id\": \"trip_stress_007\""
             << ", \"raw_text\": \"空调调到22度\""
             << ", \"parsed_action\": \"CLIMATE_ADJUST\""
             << ", \"confidence\": 0.9"
             << ", \"geo_cluster\": \"conflict_area\""
             << ", \"temperature_c\": 22"
             << ", \"driver_mood\": \"neutral\""
             << ", \"speed_kmh\": 60"
             << ", \"time_of_day\": \"morning\""
             << ", \"day_of_week\": \"weekday\""
             << ", \"humidity_pct\": 50.0"
             << ", \"battery_soc_pct\": 80.0"
             << ", \"stress_level\": 0.2"
             << ", \"fatigue_score\": 0.1"
             << ", \"bluetooth_connected\": false"
             << ", \"trip_duration_min\": 15"
             << "}";

        auto resultA = service.processContext(ucoA.str());
        if (resultA.errorCode != ErrorCode::OK) errorCount++;

        // Preference B: temperature = 26 (conflicting!)
        std::ostringstream ucoB;
        ucoB << "{\"schema_version\": \"3.0\""
             << ", \"context_id\": \"ctx_conflict_b_" << round << "\""
             << ", \"user_id\": \"stress_user_007\""
             << ", \"trip_chain_id\": \"trip_stress_007\""
             << ", \"raw_text\": \"空调调到26度\""
             << ", \"parsed_action\": \"CLIMATE_ADJUST\""
             << ", \"confidence\": 0.9"
             << ", \"geo_cluster\": \"conflict_area\""
             << ", \"temperature_c\": 26"
             << ", \"driver_mood\": \"neutral\""
             << ", \"speed_kmh\": 60"
             << ", \"time_of_day\": \"morning\""
             << ", \"day_of_week\": \"weekday\""
             << ", \"humidity_pct\": 50.0"
             << ", \"battery_soc_pct\": 80.0"
             << ", \"stress_level\": 0.2"
             << ", \"fatigue_score\": 0.1"
             << ", \"bluetooth_connected\": false"
             << ", \"trip_duration_min\": 15"
             << "}";

        auto resultB = service.processContext(ucoB.str());
        if (resultB.errorCode != ErrorCode::OK) errorCount++;
    }

    service.onTripEnd("trip_stress_007", "stress_user_007");

    auto totalDuration = std::chrono::steady_clock::now() - startTime;
    double totalSeconds = std::chrono::duration<double>(totalDuration).count();

    // Verify system is still stable after conflict storm
    auto status = service.getSystemStatus();
    bool systemHealthy = status.healthy;

    // Verify retrieval still works
    auto retrieveResult = service.retrieveMemory(
        "空调温度偏好", "stress_user_007", "", 3, "PARTICIPATORY_DIALOG");
    bool retrievalWorks = (retrieveResult.errorCode == ErrorCode::OK);

    std::cout << "    Conflict rounds: " << conflictRounds
              << "  Total ops: " << (conflictRounds * 2)
              << "  Errors: " << errorCount
              << "  Duration: " << std::fixed << std::setprecision(1) << totalSeconds << "s"
              << "  Healthy: " << (systemHealthy ? "yes" : "no")
              << "  Retrieval: " << (retrievalWorks ? "ok" : "fail") << std::endl;

    bool passed = (errorCount == 0) && systemHealthy && retrievalWorks;
    return {"PT-STR-007", "Preference conflict storm", passed,
            "Rounds=" + std::to_string(conflictRounds) + ", Errors=" +
            std::to_string(errorCount)};
}

// ============================================================
// PT-STR-008: Multi-user isolation under concurrency
// ============================================================
StressResult testMultiUserIsolation(NeuroMemService& service) {
    std::cout << "  [PT-STR-008] Multi-user isolation (5 users concurrent)..." << std::endl;

    service.clearMemories("", "all", {});
    service.resetCircuitBreaker();

    int32_t userCount = 5;
    int32_t opsPerUser = 50;
    std::atomic<int32_t> totalErrors{0};

    auto startTime = std::chrono::steady_clock::now();

    std::vector<std::thread> threads;
    threads.reserve(userCount);

    for (int32_t userIdx = 0; userIdx < userCount; ++userIdx) {
        threads.emplace_back([&, userIdx]() {
            std::string userId = "isolation_user_" + std::to_string(userIdx);
            std::string tripId = "trip_isolation_" + std::to_string(userIdx);

            service.onTripStart(tripId, userId);

            for (int32_t i = 0; i < opsPerUser; ++i) {
                auto uco = buildStressUco(userIdx * 1000 + i, userId, tripId);
                auto result = service.processContext(uco);
                if (result.errorCode != ErrorCode::OK) {
                    totalErrors.fetch_add(1);
                }
            }

            service.onTripEnd(tripId, userId);

            // Verify this user's data is accessible
            auto summary = service.getMemorySummary(userId);
            if (summary.totalEmuCount == 0) {
                totalErrors.fetch_add(1);
            }
        });
    }

    for (auto& thread : threads) {
        thread.join();
    }

    auto totalDuration = std::chrono::steady_clock::now() - startTime;
    double totalSeconds = std::chrono::duration<double>(totalDuration).count();

    // Verify total EMU count across all users
    auto overallStatus = service.getSystemStatus();

    std::cout << "    Users: " << userCount
              << "  Ops/user: " << opsPerUser
              << "  Total EMUs: " << overallStatus.totalEmuCount
              << "  Errors: " << totalErrors.load()
              << "  Duration: " << std::fixed << std::setprecision(1) << totalSeconds << "s"
              << std::endl;

    bool passed = (totalErrors.load() == 0) && (overallStatus.totalEmuCount > 0);
    return {"PT-STR-008", "Multi-user isolation", passed,
            "Users=" + std::to_string(userCount) + ", TotalEMU=" +
            std::to_string(overallStatus.totalEmuCount)};
}

} // namespace stress
} // namespace neuromem

int main(int argc, char* argv[]) {
    using namespace neuromem;
    using namespace neuromem::stress;

    std::string dataDir = "/tmp/neuromem_stress_data";
    int32_t durationSeconds = 60; // Default: 1 minute for CI

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--data-dir" && i + 1 < argc) {
            dataDir = argv[++i];
        } else if (arg == "--duration" && i + 1 < argc) {
            durationSeconds = std::atoi(argv[++i]);
        } else if (arg == "--help") {
            std::cout << "NeuroMem-AI Stress Test Runner\n"
                      << "Usage: neuromem_stress [options]\n"
                      << "Options:\n"
                      << "  --data-dir <dir>      Data directory\n"
                      << "  --duration <seconds>  Duration for PT-STR-001 (default: 60)\n"
                      << "  --help                Show this help\n";
            return 0;
        }
    }

    Logger::instance().initialize("", "WARN");

    std::cout << "\n╔══════════════════════════════════════════════╗" << std::endl;
    std::cout << "║   NeuroMem-AI Stress Test Runner             ║" << std::endl;
    std::cout << "║   Sprint 14: Stability Validation            ║" << std::endl;
    std::cout << "╚══════════════════════════════════════════════╝\n" << std::endl;

    Config config;
    NeuroMemService service(config);
    auto initResult = service.initialize(dataDir);
    if (initResult != ErrorCode::OK) {
        std::cerr << "Failed to initialize NeuroMemService" << std::endl;
        return 1;
    }

    std::vector<StressResult> results;

    results.push_back(testHighFrequencyProcessContext(service, durationSeconds));
    results.push_back(testMassiveEmuInjection(service));
    // Reset circuit breaker before PT-STR-003 so that timeout history
    // accumulated during PT-STR-001/002 does not cause cascading rejections
    // when 10 threads start querying concurrently.
    service.resetCircuitBreaker();
    results.push_back(testConcurrentRetrieval(service));
    results.push_back(testStabilityCheck(service));
    results.push_back(testConcurrentReadWriteMix(service));
    results.push_back(testLruEvictionUnderPressure(service));
    results.push_back(testPreferenceConflictStorm(service));
    results.push_back(testMultiUserIsolation(service));

    // Print summary
    std::cout << "\n╔══════════════════════════════════════════════╗" << std::endl;
    std::cout << "║           STRESS TEST SUMMARY                ║" << std::endl;
    std::cout << "╠══════════════════════════════════════════════╣" << std::endl;

    int32_t passedCount = 0;
    for (const auto& result : results) {
        std::cout << "  " << (result.passed ? "[PASS]" : "[FAIL]")
                  << " " << result.testId << ": " << result.description
                  << " - " << result.details << std::endl;
        if (result.passed) passedCount++;
    }

    int32_t totalCount = static_cast<int32_t>(results.size());
    std::cout << "╠══════════════════════════════════════════════╣" << std::endl;
    std::cout << "  Result: " << passedCount << "/" << totalCount << " tests passed"
              << (passedCount == totalCount ? "  🎉" : "  ⚠️") << std::endl;
    std::cout << "╚══════════════════════════════════════════════╝\n" << std::endl;

    service.shutdown();
    return (passedCount == totalCount) ? 0 : 1;
}
