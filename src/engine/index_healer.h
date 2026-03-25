#pragma once

#include <chrono>
#include <functional>
#include <mutex>
#include <string>
#include <vector>

#include "common/config.h"
#include "common/error_codes.h"
#include "common/types.h"
#include "engine/engram_lifecycle/emu_generator.h"

namespace neuromem {

// Index health status for each index type
struct IndexHealthReport {
    bool fts5Healthy = false;
    bool faissHealthy = false;
    bool fingerprintHealthy = false;

    int64_t fts5EntryCount = 0;
    int64_t faissEntryCount = 0;
    int64_t fingerprintEntryCount = 0;

    std::string fts5Error;
    std::string faissError;
    std::string fingerprintError;

    bool allHealthy() const {
        return fts5Healthy && faissHealthy && fingerprintHealthy;
    }
};

// Rebuild progress callback
using RebuildProgressFn = std::function<void(const std::string& indexType,
                                              int32_t current, int32_t total)>;

// Index Healer - detects and repairs corrupted indexes on startup
// Architecture requirement: M3 deliverable - "启动时自动检测+重建"
class IndexHealer {
public:
    explicit IndexHealer(const Config& config);

    // Run full health check on all indexes
    IndexHealthReport checkHealth(const std::string& dataDir) const;

    // Check individual index health
    bool checkFts5Health(const std::string& dbPath) const;
    bool checkFaissHealth(const std::string& indexPath) const;
    bool checkFingerprintHealth(const std::string& dataDir) const;

    // Rebuild corrupted indexes from source EMU data
    ErrorCode rebuildFts5(const std::string& dbPath,
                          const std::vector<EventMemoryUnit>& emus);
    ErrorCode rebuildFaiss(const std::string& indexPath,
                           const std::vector<EventMemoryUnit>& emus);
    ErrorCode rebuildFingerprint(const std::string& dataDir,
                                 const std::vector<EventMemoryUnit>& emus);

    // Auto-heal: check and rebuild any corrupted indexes
    ErrorCode autoHeal(const std::string& dataDir,
                       const std::vector<EventMemoryUnit>& emus);

    // Set progress callback
    void setProgressCallback(RebuildProgressFn callback);

private:
    bool verifyFts5Integrity(const std::string& dbPath) const;
    bool verifyFaissFileFormat(const std::string& indexPath) const;

    [[maybe_unused]] const Config& config_;
    RebuildProgressFn progressCallback_;

    // Mutex for thread-safe autoHeal and rebuild operations
    mutable std::mutex healMutex_;

    // Throttle repeated health check log output
    mutable std::chrono::steady_clock::time_point lastHealthLogTime_;
    mutable bool healthLoggedOnce_ = false;
};

} // namespace neuromem
