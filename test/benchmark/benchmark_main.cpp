#include <cstdlib>
#include <fstream>
#include <iostream>
#include <memory>
#include <string>
#include <vector>

#include "benchmark_runner.h"
#include "common/config.h"
#include "common/logger.h"
#include "service/neuromem_service.h"

namespace neuromem {
namespace benchmark {

// Forward declarations for adapter factories
std::unique_ptr<BenchmarkAdapter> createLoCoMoAdapter();
std::unique_ptr<BenchmarkAdapter> createLongMemEvalAdapter();
std::unique_ptr<BenchmarkAdapter> createHaluMemAdapter();
std::unique_ptr<BenchmarkAdapter> createPersonaMemAdapter();
std::unique_ptr<BenchmarkAdapter> createPerformanceAdapter();
std::unique_ptr<BenchmarkAdapter> createMultimodalMemoryAdapter();

} // namespace benchmark
} // namespace neuromem

int main(int argc, char* argv[]) {
    using namespace neuromem;
    using namespace neuromem::benchmark;

    // Parse command line arguments
    std::string selectedBenchmark = "all";
    std::string outputFile;
    std::string dataDir = "/tmp/neuromem_benchmark_data";

    for (int i = 1; i < argc; ++i) {
        std::string arg = argv[i];
        if (arg == "--benchmark" && i + 1 < argc) {
            selectedBenchmark = argv[++i];
        } else if (arg == "--output" && i + 1 < argc) {
            outputFile = argv[++i];
        } else if (arg == "--data-dir" && i + 1 < argc) {
            dataDir = argv[++i];
        } else if (arg == "--help") {
            std::cout << "NeuroMem-AI Benchmark Runner\n"
                      << "Usage: neuromem_benchmark [options]\n"
                      << "Options:\n"
                      << "  --benchmark <name>  Run specific benchmark (locomo|longmemeval|halumem|personamem|performance|multimodal|all)\n"
                      << "  --output <file>     Write JSON report to file\n"
                      << "  --data-dir <dir>    Data directory for benchmark storage\n"
                      << "  --help              Show this help\n";
            return 0;
        }
    }

    // Initialize logger
    Logger::instance().initialize("", "INFO");

    std::cout << "\n╔══════════════════════════════════════════════╗" << std::endl;
    std::cout << "║   NeuroMem-AI Ultimate Benchmark Runner      ║" << std::endl;
    std::cout << "║   Sprint 14: M4 Milestone Validation         ║" << std::endl;
    std::cout << "╚══════════════════════════════════════════════╝\n" << std::endl;

    // Initialize service
    Config config;
    NeuroMemService service(config);
    auto initResult = service.initialize(dataDir);
    if (initResult != ErrorCode::OK) {
        std::cerr << "Failed to initialize NeuroMemService" << std::endl;
        return 1;
    }

    // Build adapter list
    std::vector<std::unique_ptr<BenchmarkAdapter>> adapters;

    if (selectedBenchmark == "all" || selectedBenchmark == "locomo") {
        adapters.push_back(createLoCoMoAdapter());
    }
    if (selectedBenchmark == "all" || selectedBenchmark == "longmemeval") {
        adapters.push_back(createLongMemEvalAdapter());
    }
    if (selectedBenchmark == "all" || selectedBenchmark == "halumem") {
        adapters.push_back(createHaluMemAdapter());
    }
    if (selectedBenchmark == "all" || selectedBenchmark == "personamem") {
        adapters.push_back(createPersonaMemAdapter());
    }
    if (selectedBenchmark == "all" || selectedBenchmark == "performance") {
        adapters.push_back(createPerformanceAdapter());
    }
    if (selectedBenchmark == "all" || selectedBenchmark == "multimodal") {
        adapters.push_back(createMultimodalMemoryAdapter());
    }

    if (adapters.empty()) {
        std::cerr << "Unknown benchmark: " << selectedBenchmark << std::endl;
        return 1;
    }

    // Run benchmarks
    std::vector<BenchmarkReport> reports;
    int32_t passedCount = 0;
    int32_t totalCount = static_cast<int32_t>(adapters.size());

    for (auto& adapter : adapters) {
        std::cout << "Running " << adapter->name() << " benchmark..." << std::endl;

        // Clear previous data for isolation
        service.clearMemories("", "all", {});

        auto report = adapter->run(service);
        report.print();
        reports.push_back(report);

        if (report.allPassed) passedCount++;
    }

    // Print summary
    std::cout << "\n╔══════════════════════════════════════════════╗" << std::endl;
    std::cout << "║              BENCHMARK SUMMARY               ║" << std::endl;
    std::cout << "╠══════════════════════════════════════════════╣" << std::endl;

    for (const auto& report : reports) {
        std::cout << "║  " << std::left << std::setw(30) << report.suiteName.substr(0, 30)
                  << (report.allPassed ? " ✅ PASS" : " ❌ FAIL")
                  << "  (" << std::fixed << std::setprecision(1) << report.overallScore << "%)"
                  << std::endl;
    }

    std::cout << "╠══════════════════════════════════════════════╣" << std::endl;
    std::cout << "║  Result: " << passedCount << "/" << totalCount << " benchmarks passed"
              << (passedCount == totalCount ? "  🎉" : "  ⚠️") << std::endl;
    std::cout << "╚══════════════════════════════════════════════╝\n" << std::endl;

    // Write JSON report if requested
    if (!outputFile.empty()) {
        std::ofstream outStream(outputFile);
        if (outStream.is_open()) {
            outStream << "{\n  \"benchmarks\": [\n";
            for (size_t i = 0; i < reports.size(); ++i) {
                outStream << reports[i].toJson();
                if (i + 1 < reports.size()) outStream << ",";
                outStream << "\n";
            }
            outStream << "  ],\n";
            outStream << "  \"summary\": {\"passed\": " << passedCount
                      << ", \"total\": " << totalCount << "}\n";
            outStream << "}\n";
            std::cout << "Report written to: " << outputFile << std::endl;
        }
    }

    service.shutdown();
    return (passedCount == totalCount) ? 0 : 1;
}
