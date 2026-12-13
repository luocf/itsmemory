#include <gtest/gtest.h>

#include <chrono>
#include <cmath>
#include <fstream>
#include <memory>
#include <sstream>
#include <string>
#include <sys/stat.h>
#include <unistd.h>
#include <vector>

#include "common/config.h"
#include "service/neuromem_service.h"

namespace neuromem {
namespace {

std::string scopedUser(const std::string& logical) {
    return "h:home_demo|r:*|role:host|u:" + logical;
}

std::string buildRco(const std::string& ctx, const std::string& session,
                     const std::string& user, const std::string& text,
                     const std::string& place) {
    std::ostringstream json;
    json << "{"
         << "\"schema_version\":\"robot-0.1\","
         << "\"context_id\":\"" << ctx << "\","
         << "\"timestamp\":\"2026-12-13T08:00:00Z\","
         << "\"session_id\":\"" << session << "\","
         << "\"home_id\":\"home_demo\","
         << "\"robot_id\":\"robot_sim_01\","
         << "\"persist_memory\":true,"
         << "\"user\":{\"user_id\":\"" << user << "\",\"role\":\"host\","
         << "\"humans_present\":[\"" << user << "\"]},"
         << "\"intent\":{\"raw_text\":\"" << text << " [ctx:" << ctx << "]\","
         << "\"parsed_action\":\"VOICE_COMMAND\",\"confidence\":0.92},"
         << "\"spatial\":{\"place_id\":\"" << place << "\",\"map_id\":\"home_map_v1\"},"
         << "\"robot_state\":{\"battery_pct\":80.0,\"mode\":\"assisting\","
         << "\"emergency_stop\":false},"
         << "\"environment\":{\"time_of_day\":\"afternoon\",\"day_of_week\":\"weekday\"}"
         << "}";
    return json.str();
}

TEST(RobotResourceProbeTest, ReportRamCpuUnderLoad) {
    const std::string dataDir =
        "/tmp/neuromem_robot_resource_probe_" + std::to_string(::getpid());
    ::mkdir(dataDir.c_str(), 0755);
    ::mkdir((dataDir + "/indexes").c_str(), 0755);
    ::mkdir((dataDir + "/audit").c_str(), 0755);

    Config cfg;
    cfg.domain.name = "robot";
    cfg.domain.tenantIsolation = true;
    cfg.domain.shareHostAcrossRobots = true;
    cfg.general.dataDir = dataDir;
    cfg.entityGraph.enabled = true;
    cfg.resourceLimits.maxRamMb = 256;  // match neuromem_robot.conf
    cfg.resourceLimits.ramWarningMb = 230;
    cfg.resourceLimits.maxEmuCacheSize = 5000;
    cfg.carRetrieval.maxResults = 8;

    NeuroMemService svc(cfg);
    ASSERT_EQ(svc.initialize(cfg.general.dataDir), ErrorCode::OK);

    auto status0 = svc.getSystemStatus();
    const double ram0Mb =
        static_cast<double>(status0.ramUsageBytes) / (1024.0 * 1024.0);
    const float cpu0 = status0.cpuUsagePercent;

    const std::string user = "res_probe";
    const std::string sess = "sess_res_probe";
    ASSERT_EQ(svc.onSessionStart(sess, scopedUser(user)), ErrorCode::OK);

    constexpr int kWrites = 80;
    auto tWrite0 = std::chrono::steady_clock::now();
    for (int i = 0; i < kWrites; ++i) {
        auto r = svc.processContext(buildRco(
            "ctx_" + std::to_string(i), sess, user,
            "资源探针写入事实编号" + std::to_string(i) + "放在客厅",
            "home_living_room"));
        EXPECT_EQ(r.errorCode, ErrorCode::OK);
    }
    auto tWrite1 = std::chrono::steady_clock::now();
    const double writeMs = std::chrono::duration<double, std::milli>(tWrite1 - tWrite0).count();

    constexpr int kReads = 40;
    auto tRead0 = std::chrono::steady_clock::now();
    for (int i = 0; i < kReads; ++i) {
        auto r = svc.retrieveMemory("客厅事实", scopedUser(user), "", 8,
                                    "PARTICIPATORY_DIALOG");
        EXPECT_EQ(r.errorCode, ErrorCode::OK);
    }
    auto tRead1 = std::chrono::steady_clock::now();
    const double readMs = std::chrono::duration<double, std::milli>(tRead1 - tRead0).count();

    auto status1 = svc.getSystemStatus();
    const double ram1Mb =
        static_cast<double>(status1.ramUsageBytes) / (1024.0 * 1024.0);
    const float cpu1 = status1.cpuUsagePercent;

    const double writeAvgMs = writeMs / kWrites;
    const double readAvgMs = readMs / kReads;
    const double limitMb = static_cast<double>(cfg.resourceLimits.maxRamMb);
    const double headroomPct = limitMb > 0 ? (1.0 - ram1Mb / limitMb) * 100.0 : 0.0;

    // Machine-readable artifact for canvas / docs
    const char* outEnv = std::getenv("NEUROMEM_RESOURCE_PROBE_OUT");
    std::string outPath = outEnv && *outEnv
                              ? outEnv
                              : "benchmarks/benchmark_results/robot/resource_probe/"
                                "LATEST/RESOURCE_PROBE.json";
    {
        // ensure dirs
        std::string dir = outPath;
        auto slash = dir.find_last_of('/');
        if (slash != std::string::npos) {
            std::string d = dir.substr(0, slash);
            std::string cmd = "mkdir -p \"" + d + "\"";
            (void)::system(cmd.c_str());
        }
        std::ofstream ofs(outPath);
        ofs << "{\n"
            << "  \"platform\": \"in_process_probe\",\n"
            << "  \"domain\": \"robot\",\n"
            << "  \"max_ram_mb_config\": " << cfg.resourceLimits.maxRamMb << ",\n"
            << "  \"max_emu_cache\": " << cfg.resourceLimits.maxEmuCacheSize << ",\n"
            << "  \"ram_mb_after_init\": " << ram0Mb << ",\n"
            << "  \"ram_mb_after_load\": " << ram1Mb << ",\n"
            << "  \"cpu_pct_after_init\": " << cpu0 << ",\n"
            << "  \"cpu_pct_after_load\": " << cpu1 << ",\n"
            << "  \"writes\": " << kWrites << ",\n"
            << "  \"write_total_ms\": " << writeMs << ",\n"
            << "  \"write_avg_ms\": " << writeAvgMs << ",\n"
            << "  \"reads\": " << kReads << ",\n"
            << "  \"read_total_ms\": " << readMs << ",\n"
            << "  \"read_avg_ms\": " << readAvgMs << ",\n"
            << "  \"ram_headroom_pct_vs_config\": " << headroomPct << ",\n"
            << "  \"ready\": " << (status1.ready ? "true" : "false") << "\n"
            << "}\n";
    }

    std::cout << "\n==== RESOURCE_PROBE ====\n"
              << "ram_init_mb=" << ram0Mb << " ram_load_mb=" << ram1Mb
              << " limit_mb=" << limitMb << " headroom%=" << headroomPct << "\n"
              << "cpu_init%=" << cpu0 << " cpu_load%=" << cpu1 << "\n"
              << "write_avg_ms=" << writeAvgMs << " read_avg_ms=" << readAvgMs << "\n"
              << "wrote " << outPath << "\n";

    // Soft expectations for Mac/dev robot profile (256MB budget)
    EXPECT_LT(ram1Mb, limitMb) << "RAM should stay under configured max_ram_mb";
    EXPECT_LT(writeAvgMs, 200.0) << "avg ProcessContext should be interactive";
    EXPECT_LT(readAvgMs, 100.0) << "avg RetrieveMemory should stay under fuse budget";

    svc.shutdown();
}

} // namespace
} // namespace neuromem
