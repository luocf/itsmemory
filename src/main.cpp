#include <csignal>
#include <cstdlib>
#include <iostream>
#include <memory>
#include <string>
#include <sys/stat.h>

#include "common/config.h"
#include "common/logger.h"
#include "common/metrics.h"
#include "platform/platform_adapter.h"
#include "service/grpc_server.h"
#include "service/neuromem_service.h"

#ifdef NEUROMEM_ENABLE_INTROSPECTION
#include "introspection/runtime_introspector.h"
#include "introspection/introspection_http_server.h"
#endif

// Forward declaration of config loader (defined in config.cpp)
namespace neuromem {
Config loadConfig(const std::string& filePath);
}

using namespace neuromem;

// Global shutdown flag
static std::atomic<bool> shutdownRequested{false};

static void signalHandler(int signal) {
    if (signal == SIGINT || signal == SIGTERM) {
        shutdownRequested.store(true);
    }
}

static Config loadConfigFromPath(const std::string& configPath) {
    Config config;

    try {
        config = neuromem::loadConfig(configPath);
        NM_LOG_INFO("Configuration loaded from %s", configPath.c_str());
    } catch (const std::exception& ex) {
        NM_LOG_WARN("Config file not found or invalid: %s (%s), using defaults",
                    configPath.c_str(), ex.what());
    }

    return config;
}

static void printBanner() {
    std::cout << R"(
╔══════════════════════════════════════════════════════════════╗
║                                                              ║
║   ███╗   ██╗███████╗██╗   ██╗██████╗  ██████╗               ║
║   ████╗  ██║██╔════╝██║   ██║██╔══██╗██╔═══██╗              ║
║   ██╔██╗ ██║█████╗  ██║   ██║██████╔╝██║   ██║              ║
║   ██║╚██╗██║██╔══╝  ██║   ██║██╔══██╗██║   ██║              ║
║   ██║ ╚████║███████╗╚██████╔╝██║  ██║╚██████╔╝              ║
║   ╚═╝  ╚═══╝╚══════╝ ╚═════╝ ╚═╝  ╚═╝ ╚═════╝              ║
║                                                              ║
║   NeuroMem-AI Ultimate v1.0                                  ║
║   Cockpit Embodied Memory Operating System                   ║
║   Target: SA8650P | RAM<95MB | Latency<50ms                  ║
║                                                              ║
╚══════════════════════════════════════════════════════════════╝
)" << std::endl;
}

int main(int argc, char* argv[]) {
    printBanner();

    // Parse command line arguments
    std::string configPath = "/etc/neuromem/neuromem.conf";
    std::string adapterName = "default";

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if ((arg == "-c" || arg == "--config") && i + 1 < argc) {
            configPath = argv[++i];
        } else if ((arg == "-a" || arg == "--adapter") && i + 1 < argc) {
            adapterName = argv[++i];
        } else if (arg == "-h" || arg == "--help") {
            std::cout << "Usage: neuromem [options]\n"
                      << "Options:\n"
                      << "  -c, --config <path>    Configuration file path (default: /etc/neuromem/neuromem.conf)\n"
                      << "  -a, --adapter <name>   Platform adapter: default, sa8650p, robot (default: default)\n"
                      << "  -h, --help             Show this help message\n"
                      << std::endl;
            return 0;
        }
    }

    // Install signal handlers
    std::signal(SIGINT, signalHandler);
    std::signal(SIGTERM, signalHandler);

    // Load configuration
    Config config = loadConfigFromPath(configPath);
    config.oemAdapter.adapterName = adapterName;

    // Runtime overrides for ablation / benchmark comparisons
    if (const char* graphEnv = std::getenv("NEUROMEM_ENTITY_GRAPH")) {
        std::string v(graphEnv);
        config.entityGraph.enabled = !(v == "0" || v == "false" || v == "FALSE");
    }
    if (const char* rrfEnv = std::getenv("NEUROMEM_CAR_USE_RRF")) {
        std::string v(rrfEnv);
        config.carRetrieval.useRrfFusion = !(v == "0" || v == "false" || v == "FALSE");
    }
    if (const char* modeEnv = std::getenv("NEUROMEM_RETRIEVAL_MODE")) {
        config.carRetrieval.retrievalMode = parseRetrievalMode(modeEnv);
    }
    if (const char* domainEnv = std::getenv("NEUROMEM_DOMAIN")) {
        config.domain.name = domainEnv;
        if (config.domain.name == "robot" && config.domain.attentionMapPath.empty()) {
            config.domain.attentionMapPath = "config/profiles/robot_task_field_map.json";
        }
    }
    if (const char* attnEnv = std::getenv("NEUROMEM_ATTENTION_MAP")) {
        config.domain.attentionMapPath = attnEnv;
    }

    NM_LOG_INFO("NeuroMem-AI Ultimate starting...");
    NM_LOG_INFO("  Config: %s", configPath.c_str());
    NM_LOG_INFO("  Adapter: %s", adapterName.c_str());
    NM_LOG_INFO("  Port: %d", config.general.servicePort);
    NM_LOG_INFO("  RAM limit: %lld MB", static_cast<long long>(config.resourceLimits.maxRamMb));
    NM_LOG_INFO("  Entity graph: %s", config.entityGraph.enabled ? "enabled" : "disabled");
    NM_LOG_INFO("  CAR fusion: %s", config.carRetrieval.useRrfFusion ? "RRF" : "linear");
    NM_LOG_INFO("  CAR retrieval_mode: %s",
                retrievalModeToString(config.carRetrieval.retrievalMode));

    // Initialize platform adapter (cockpit OEM bridge or robot)
    std::shared_ptr<PlatformAdapter> platformAdapter = PlatformAdapter::create(adapterName);
    auto adapterErr = platformAdapter->initialize(config);
    if (adapterErr != ErrorCode::OK) {
        NM_LOG_ERROR("Failed to initialize platform adapter: %s",
                     errorCodeToString(adapterErr).c_str());
        return 1;
    }

    // Get data directory from adapter
    std::string dataDir = platformAdapter->getDataDirectory();
    NM_LOG_INFO("  Data dir: %s", dataDir.c_str());
    NM_LOG_INFO("  Platform id: %s", platformAdapter->getPlatformId().c_str());

    // Auto-create data directory tree (needed for local dev on macOS etc.)
    const std::string subDirs[] = {"indexes", "audit", "encrypted", "keys"};
    for (const auto& sub : subDirs) {
        std::string fullPath = dataDir + "/" + sub;
        // mkdir -p equivalent: create parent and child
        ::mkdir(dataDir.c_str(), 0755);
        ::mkdir(fullPath.c_str(), 0755);
    }
    NM_LOG_INFO("  Data directories ensured");

    // Initialize NeuroMem service
    auto service = std::make_shared<NeuroMemService>(config);
    auto serviceErr = service->initialize(dataDir);
    if (serviceErr != ErrorCode::OK) {
        NM_LOG_ERROR("Failed to initialize NeuroMem service: %s",
                     errorCodeToString(serviceErr).c_str());
        return 1;
    }
    service->setPlatformAdapter(platformAdapter);

    // Auto-start session/trip when platform reports active power/session
    if (platformAdapter->isSessionActive()) {
        auto sessionId = platformAdapter->getCurrentSessionId();
        auto userId = platformAdapter->getCurrentUserId();
        service->onSessionStart(sessionId, userId);
        NM_LOG_INFO("Auto-started session/trip: %s for user: %s",
                    sessionId.c_str(), userId.c_str());
    }

    // Initialize and start gRPC server
    GrpcServer grpcServer(config);
    grpcServer.setService(service);

    NM_LOG_INFO("Starting gRPC server on port %d...", config.general.servicePort);

    // Start server in background
    auto serverErr = grpcServer.startAsync();
    if (serverErr != ErrorCode::OK) {
        NM_LOG_ERROR("Failed to start gRPC server: %s",
                     errorCodeToString(serverErr).c_str());
        return 1;
    }

    {
        auto bootStatus = service->getSystemStatus();
        NM_LOG_INFO("NeuroMem-AI Ultimate is ready and serving on %s "
                    "(domain=%s adapter_bound=%d healthy=%d ready=%d version=%s)",
                    grpcServer.getAddress().c_str(),
                    bootStatus.domain.c_str(),
                    bootStatus.platformAdapterBound ? 1 : 0,
                    bootStatus.healthy ? 1 : 0,
                    bootStatus.ready ? 1 : 0,
                    bootStatus.buildVersion.c_str());
    }

    // Initialize and start introspection dashboard (if enabled)
#ifdef NEUROMEM_ENABLE_INTROSPECTION
    std::shared_ptr<neuromem::RuntimeIntrospector> introspector;
    std::unique_ptr<neuromem::IntrospectionHttpServer> dashboardServer;

    if (config.introspection.enabled) {
        introspector = std::make_shared<neuromem::RuntimeIntrospector>(service);
        dashboardServer = std::make_unique<neuromem::IntrospectionHttpServer>(
            config.introspection.httpPort, introspector);

        auto dashErr = dashboardServer->startAsync();
        if (dashErr == ErrorCode::OK) {
            NM_LOG_INFO("Introspection Dashboard available at http://%s",
                        dashboardServer->getAddress().c_str());
        } else {
            NM_LOG_WARN("Failed to start Introspection Dashboard on port %d",
                        config.introspection.httpPort);
        }
    }
#endif

    // Main loop - wait for shutdown signal
    int32_t healthCheckCounter = 0;
    constexpr int32_t HEALTH_CHECK_INTERVAL_SECONDS = 30;
    bool lastHealthWarnLogged = false;

    while (!shutdownRequested.load()) {
        std::this_thread::sleep_for(std::chrono::seconds(1));
        healthCheckCounter++;

        // Periodic health check (every 30 seconds instead of every second)
        if (healthCheckCounter >= HEALTH_CHECK_INTERVAL_SECONDS) {
            healthCheckCounter = 0;

            auto status = service->getSystemStatus();
            if (!status.healthy) {
                if (!lastHealthWarnLogged) {
                    NM_LOG_WARN("System health check failed (will suppress repeated warnings)");
                    platformAdapter->reportFault(1004, 2, "Memory pressure detected");
                    lastHealthWarnLogged = true;
                }
            } else {
                if (lastHealthWarnLogged) {
                    NM_LOG_INFO("System health check recovered");
                    lastHealthWarnLogged = false;
                }
            }
        }
    }

    // Graceful shutdown
    NM_LOG_INFO("Shutdown requested, cleaning up...");

    // End current session/trip if active
    if (platformAdapter->isSessionActive()) {
        auto sessionId = platformAdapter->getCurrentSessionId();
        auto userId = platformAdapter->getCurrentUserId();
        auto tripResult = service->onSessionEnd(sessionId, userId);
        NM_LOG_INFO("Session/trip ended: flushed=%d, time=%.1fms",
                    tripResult.emusFlushed, tripResult.flushTimeMs);
    }

    // Stop introspection dashboard
#ifdef NEUROMEM_ENABLE_INTROSPECTION
    if (dashboardServer) {
        dashboardServer->stop();
        NM_LOG_INFO("Introspection Dashboard stopped");
    }
#endif

    grpcServer.stop();
    service->shutdown();

    NM_LOG_INFO("NeuroMem-AI Ultimate shutdown complete");
    return 0;
}
