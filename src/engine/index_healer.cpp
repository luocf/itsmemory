#include "engine/index_healer.h"

#include <fstream>
#include <sqlite3.h>

#include "common/error_codes.h"
#include "common/logger.h"
#include "common/timer.h"

namespace neuromem {

IndexHealer::IndexHealer(const Config& config) : config_(config) {
    lastHealthLogTime_ = std::chrono::steady_clock::time_point{};
    healthLoggedOnce_ = false;
}

void IndexHealer::setProgressCallback(RebuildProgressFn callback) {
    progressCallback_ = std::move(callback);
}

IndexHealthReport IndexHealer::checkHealth(const std::string& dataDir) const {
    ScopedTimer timer("IndexHealer::checkHealth");
    IndexHealthReport report;

    std::string ftsPath = dataDir + "/indexes/fts5.db";
    std::string faissBasePath = dataDir + "/indexes/vector_index";

    report.fts5Healthy = checkFts5Health(ftsPath);
    report.faissHealthy = checkFaissHealth(faissBasePath);
    report.fingerprintHealthy = checkFingerprintHealth(dataDir);

    if (!report.fts5Healthy) {
        report.fts5Error = "FTS5 index integrity check failed";
    }
    if (!report.faissHealthy) {
        report.faissError = "FAISS vector index metadata missing or corrupted";
    }
    if (!report.fingerprintHealthy) {
        report.fingerprintError = "Fingerprint index inconsistent";
    }

    // Throttle health check logging: only log at INFO level once per 60 seconds,
    // or at DEBUG level for subsequent checks within the interval
    auto now = std::chrono::steady_clock::now();
    bool shouldLogVerbose = false;
    if (!healthLoggedOnce_) {
        shouldLogVerbose = true;
        healthLoggedOnce_ = true;
        lastHealthLogTime_ = now;
    } else {
        auto elapsed = std::chrono::duration_cast<std::chrono::seconds>(now - lastHealthLogTime_);
        if (elapsed.count() >= 60) {
            shouldLogVerbose = true;
            lastHealthLogTime_ = now;
        }
    }

    if (shouldLogVerbose) {
        NM_LOG_INFO("Index health check: FTS5=%s FAISS=%s Fingerprint=%s",
                    report.fts5Healthy ? "OK" : "FAIL",
                    report.faissHealthy ? "OK" : "FAIL",
                    report.fingerprintHealthy ? "OK" : "FAIL");
    } else {
        NM_LOG_DEBUG("Index health check: FTS5=%s FAISS=%s Fingerprint=%s",
                     report.fts5Healthy ? "OK" : "FAIL",
                     report.faissHealthy ? "OK" : "FAIL",
                     report.fingerprintHealthy ? "OK" : "FAIL");
    }

    return report;
}

bool IndexHealer::checkFts5Health(const std::string& dbPath) const {
    return verifyFts5Integrity(dbPath);
}

bool IndexHealer::checkFaissHealth(const std::string& indexPath) const {
    return verifyFaissFileFormat(indexPath);
}

bool IndexHealer::checkFingerprintHealth(const std::string& dataDir) const {
    // Fingerprint index is in-memory hash map, rebuilt from EMU data on startup
    // Check if the backing data file exists
    std::string fpPath = dataDir + "/indexes/fingerprints.dat";
    std::ifstream file(fpPath, std::ios::binary);
    if (!file.is_open()) {
        NM_LOG_DEBUG("Fingerprint data file not found: %s", fpPath.c_str());
        return false;
    }

    // Verify file header magic bytes
    char magic[4] = {};
    file.read(magic, 4);
    if (file.gcount() < 4) {
        NM_LOG_WARN("Fingerprint data file too small");
        return false;
    }

    // Expected magic: "NMFP" (NeuroMem FingerPrint)
    if (magic[0] != 'N' || magic[1] != 'M' || magic[2] != 'F' || magic[3] != 'P') {
        NM_LOG_WARN("Fingerprint data file has invalid magic header");
        return false;
    }

    return true;
}

bool IndexHealer::verifyFts5Integrity(const std::string& dbPath) const {
    std::ifstream dbFile(dbPath);
    if (!dbFile.is_open()) {
        NM_LOG_DEBUG("FTS5 database not found: %s", dbPath.c_str());
        return false;
    }
    dbFile.close();

#ifndef NEUROMEM_SQLITE_STUB
    sqlite3* db = nullptr;
    int rc = sqlite3_open_v2(dbPath.c_str(), &db, SQLITE_OPEN_READONLY, nullptr);
    if (rc != SQLITE_OK) {
        NM_LOG_WARN("Cannot open FTS5 database: %s", sqlite3_errmsg(db));
        sqlite3_close(db);
        return false;
    }

    // Run integrity check
    sqlite3_stmt* stmt = nullptr;
    rc = sqlite3_prepare_v2(db, "PRAGMA integrity_check", -1, &stmt, nullptr);
    if (rc != SQLITE_OK) {
        sqlite3_close(db);
        return false;
    }

    bool healthy = false;
    if (sqlite3_step(stmt) == SQLITE_ROW) {
        const char* result = reinterpret_cast<const char*>(sqlite3_column_text(stmt, 0));
        healthy = (result && std::string(result) == "ok");
    }

    sqlite3_finalize(stmt);

    // Check FTS5 virtual table exists
    if (healthy) {
        rc = sqlite3_prepare_v2(db,
            "SELECT count(*) FROM sqlite_master WHERE type='table' AND name='emu_fts'",
            -1, &stmt, nullptr);
        if (rc == SQLITE_OK && sqlite3_step(stmt) == SQLITE_ROW) {
            int tableCount = sqlite3_column_int(stmt, 0);
            healthy = (tableCount > 0);
        }
        sqlite3_finalize(stmt);
    }

    // Get entry count
    if (healthy) {
        rc = sqlite3_prepare_v2(db, "SELECT count(*) FROM emu_fts", -1, &stmt, nullptr);
        if (rc == SQLITE_OK && sqlite3_step(stmt) == SQLITE_ROW) {
            NM_LOG_DEBUG("FTS5 index has %d entries", sqlite3_column_int(stmt, 0));
        }
        sqlite3_finalize(stmt);
    }

    sqlite3_close(db);
    return healthy;
#else
    // Without SQLite, just check file exists
    return true;
#endif
}

bool IndexHealer::verifyFaissFileFormat(const std::string& basePath) const {
    // VectorSearcher saves two files:
    //   basePath + ".meta"  — metadata side table (always present)
    //   basePath + ".faiss" — FAISS index (present only after training)
    //
    // The .meta file has magic header "NMVS" (NeuroMem Vector Searcher)

    std::string metaPath = basePath + ".meta";
    std::ifstream metaFile(metaPath, std::ios::binary);
    if (!metaFile.is_open()) {
        // No vector index saved yet — this is normal on first run
        NM_LOG_DEBUG("Vector index metadata not found: %s", metaPath.c_str());
        // Treat as healthy if no index has been created yet
        // (the VectorSearcher starts fresh and works without a saved index)
        return true;
    }

    // Verify magic header
    char magic[4] = {};
    metaFile.read(magic, 4);
    if (metaFile.gcount() < 4) {
        NM_LOG_WARN("Vector index metadata file too small: %s", metaPath.c_str());
        return false;
    }

    if (magic[0] != 'N' || magic[1] != 'M' || magic[2] != 'V' || magic[3] != 'S') {
        NM_LOG_WARN("Vector index metadata has invalid magic header");
        return false;
    }

    // Verify version
    uint32_t version = 0;
    metaFile.read(reinterpret_cast<char*>(&version), sizeof(version));
    if (version != 2) {
        NM_LOG_WARN("Vector index metadata has unsupported version: %u", version);
        return false;
    }

    // If a .faiss file exists, verify it has reasonable size
    std::string faissPath = basePath + ".faiss";
    std::ifstream faissFile(faissPath, std::ios::binary);
    if (faissFile.is_open()) {
        faissFile.seekg(0, std::ios::end);
        auto fileSize = faissFile.tellg();
        if (fileSize < 12) {
            NM_LOG_WARN("FAISS index file too small: %lld bytes",
                        static_cast<long long>(fileSize));
            return false;
        }
    }
    // .faiss file not existing is OK (index not yet trained)

    return true;
}

ErrorCode IndexHealer::rebuildFts5(const std::string& dbPath,
                                    const std::vector<EventMemoryUnit>& emus) {
    ScopedTimer timer("IndexHealer::rebuildFts5");
    NM_LOG_INFO("Rebuilding FTS5 index from %zu EMUs...", emus.size());

#ifndef NEUROMEM_SQLITE_STUB
    // Remove old database
    std::remove(dbPath.c_str());

    sqlite3* db = nullptr;
    int rc = sqlite3_open(dbPath.c_str(), &db);
    if (rc != SQLITE_OK) {
        NM_LOG_ERROR("Cannot create FTS5 database: %s", sqlite3_errmsg(db));
        sqlite3_close(db);
        return ErrorCode::STORAGE_ERROR;
    }

    // Create FTS5 virtual table
    const char* createSql =
        "CREATE VIRTUAL TABLE IF NOT EXISTS emu_fts USING fts5("
        "  emu_id, raw_text, action_type, geo_cluster, strength UNINDEXED"
        ")";
    rc = sqlite3_exec(db, createSql, nullptr, nullptr, nullptr);
    if (rc != SQLITE_OK) {
        NM_LOG_ERROR("Cannot create FTS5 table: %s", sqlite3_errmsg(db));
        sqlite3_close(db);
        return ErrorCode::INDEX_CORRUPTED;
    }

    // Begin transaction for bulk insert
    sqlite3_exec(db, "BEGIN TRANSACTION", nullptr, nullptr, nullptr);

    sqlite3_stmt* insertStmt = nullptr;
    rc = sqlite3_prepare_v2(db,
        "INSERT INTO emu_fts(emu_id, raw_text, action_type, geo_cluster, strength) "
        "VALUES(?, ?, ?, ?, ?)",
        -1, &insertStmt, nullptr);

    if (rc != SQLITE_OK) {
        sqlite3_close(db);
        return ErrorCode::STORAGE_ERROR;
    }

    int32_t inserted = 0;
    for (size_t i = 0; i < emus.size(); ++i) {
        const auto& emu = emus[i];

        // Skip forgotten EMUs
        if (emu.state == MemoryState::FORGOTTEN) continue;

        sqlite3_bind_text(insertStmt, 1, emu.emuId.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(insertStmt, 2, emu.rawText.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(insertStmt, 3,
                          parsedActionToString(emu.eventType).c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_text(insertStmt, 4,
                          emu.contextSnapshot.locationCluster.c_str(), -1, SQLITE_TRANSIENT);
        sqlite3_bind_double(insertStmt, 5, static_cast<double>(emu.engramStrength));

        rc = sqlite3_step(insertStmt);
        if (rc == SQLITE_DONE) {
            inserted++;
        }
        sqlite3_reset(insertStmt);

        if (progressCallback_ && (i % 100 == 0 || i == emus.size() - 1)) {
            progressCallback_("fts5", static_cast<int32_t>(i + 1),
                              static_cast<int32_t>(emus.size()));
        }
    }

    sqlite3_finalize(insertStmt);
    sqlite3_exec(db, "COMMIT", nullptr, nullptr, nullptr);
    sqlite3_close(db);

    NM_LOG_INFO("FTS5 index rebuilt: %d entries indexed", inserted);
    return ErrorCode::OK;
#else
    NM_LOG_WARN("SQLite not available, FTS5 rebuild skipped");
    return ErrorCode::OK;
#endif
}

ErrorCode IndexHealer::rebuildFaiss(const std::string& indexPath,
                                     const std::vector<EventMemoryUnit>& emus) {
    ScopedTimer timer("IndexHealer::rebuildFaiss");
    NM_LOG_INFO("Rebuilding FAISS index from %zu EMUs...", emus.size());

    // Collect embeddings from EMUs
    std::vector<std::pair<EmuId, std::vector<float>>> embeddings;
    embeddings.reserve(emus.size());

    for (const auto& emu : emus) {
        if (emu.state == MemoryState::FORGOTTEN) continue;
        if (emu.embedding.empty()) continue;
        embeddings.emplace_back(emu.emuId, emu.embedding);
    }

    if (embeddings.empty()) {
        NM_LOG_INFO("No embeddings to rebuild FAISS index");
        return ErrorCode::OK;
    }

    // Write embeddings to a flat file format that VectorSearcher can load
    std::ofstream outFile(indexPath, std::ios::binary);
    if (!outFile.is_open()) {
        NM_LOG_ERROR("Cannot create FAISS index file: %s", indexPath.c_str());
        return ErrorCode::STORAGE_ERROR;
    }

    // File format: [count:int32][dim:int32][entries...]
    // Each entry: [id_len:int32][id:chars][embedding:floats][strength:float]
    int32_t count = static_cast<int32_t>(embeddings.size());
    int32_t dimension = embeddings.empty() ? 64 :
                        static_cast<int32_t>(embeddings[0].second.size());

    outFile.write(reinterpret_cast<const char*>(&count), sizeof(count));
    outFile.write(reinterpret_cast<const char*>(&dimension), sizeof(dimension));

    for (size_t i = 0; i < embeddings.size(); ++i) {
        const auto& [emuId, embedding] = embeddings[i];

        int32_t idLen = static_cast<int32_t>(emuId.size());
        outFile.write(reinterpret_cast<const char*>(&idLen), sizeof(idLen));
        outFile.write(emuId.data(), idLen);
        outFile.write(reinterpret_cast<const char*>(embedding.data()),
                      static_cast<std::streamsize>(embedding.size() * sizeof(float)));

        if (progressCallback_ && (i % 100 == 0 || i == embeddings.size() - 1)) {
            progressCallback_("faiss", static_cast<int32_t>(i + 1),
                              static_cast<int32_t>(embeddings.size()));
        }
    }

    outFile.close();
    NM_LOG_INFO("FAISS index rebuilt: %d embeddings (%dD)", count, dimension);
    return ErrorCode::OK;
}

ErrorCode IndexHealer::rebuildFingerprint(const std::string& dataDir,
                                           const std::vector<EventMemoryUnit>& emus) {
    ScopedTimer timer("IndexHealer::rebuildFingerprint");
    NM_LOG_INFO("Rebuilding fingerprint index from %zu EMUs...", emus.size());

    std::string fpPath = dataDir + "/indexes/fingerprints.dat";
    std::ofstream outFile(fpPath, std::ios::binary);
    if (!outFile.is_open()) {
        NM_LOG_ERROR("Cannot create fingerprint file: %s", fpPath.c_str());
        return ErrorCode::STORAGE_ERROR;
    }

    // Write magic header
    outFile.write("NMFP", 4);

    // Write version
    int32_t version = 1;
    outFile.write(reinterpret_cast<const char*>(&version), sizeof(version));

    // Count non-forgotten EMUs with fingerprints
    int32_t count = 0;
    for (const auto& emu : emus) {
        if (emu.state != MemoryState::FORGOTTEN && !emu.contextFingerprint.empty()) {
            count++;
        }
    }
    outFile.write(reinterpret_cast<const char*>(&count), sizeof(count));

    // Write fingerprint entries
    int32_t written = 0;
    for (size_t i = 0; i < emus.size(); ++i) {
        const auto& emu = emus[i];
        if (emu.state == MemoryState::FORGOTTEN || emu.contextFingerprint.empty()) continue;

        // Entry format: [fp_len:int32][fingerprint:chars][id_len:int32][emuId:chars][strength:float]
        int32_t fpLen = static_cast<int32_t>(emu.contextFingerprint.size());
        outFile.write(reinterpret_cast<const char*>(&fpLen), sizeof(fpLen));
        outFile.write(emu.contextFingerprint.data(), fpLen);

        int32_t idLen = static_cast<int32_t>(emu.emuId.size());
        outFile.write(reinterpret_cast<const char*>(&idLen), sizeof(idLen));
        outFile.write(emu.emuId.data(), idLen);

        float strength = emu.engramStrength;
        outFile.write(reinterpret_cast<const char*>(&strength), sizeof(strength));

        written++;

        if (progressCallback_ && (i % 100 == 0 || i == emus.size() - 1)) {
            progressCallback_("fingerprint", static_cast<int32_t>(i + 1),
                              static_cast<int32_t>(emus.size()));
        }
    }

    outFile.close();
    NM_LOG_INFO("Fingerprint index rebuilt: %d entries", written);
    return ErrorCode::OK;
}

ErrorCode IndexHealer::autoHeal(const std::string& dataDir,
                                 const std::vector<EventMemoryUnit>& emus) {
    ScopedTimer timer("IndexHealer::autoHeal");
    NM_LOG_INFO("Starting auto-heal index check...");

    // Lock to prevent concurrent autoHeal/rebuild operations
    std::lock_guard<std::mutex> lock(healMutex_);

    auto report = checkHealth(dataDir);

    if (report.allHealthy()) {
        NM_LOG_INFO("All indexes healthy, no repair needed");
        return ErrorCode::OK;
    }

    int32_t repaired = 0;
    int32_t failed = 0;

    if (!report.fts5Healthy) {
        NM_LOG_WARN("FTS5 index unhealthy, rebuilding...");
        std::string ftsPath = dataDir + "/indexes/fts5.db";
        auto result = rebuildFts5(ftsPath, emus);
        if (result == ErrorCode::OK) {
            repaired++;
        } else {
            failed++;
            NM_LOG_ERROR("FTS5 rebuild failed: %s", errorCodeToString(result).c_str());
        }
    }

    if (!report.faissHealthy) {
        NM_LOG_WARN("FAISS index unhealthy, rebuilding...");
        std::string faissPath = dataDir + "/indexes/faiss.idx";
        auto result = rebuildFaiss(faissPath, emus);
        if (result == ErrorCode::OK) {
            repaired++;
        } else {
            failed++;
            NM_LOG_ERROR("FAISS rebuild failed: %s", errorCodeToString(result).c_str());
        }
    }

    if (!report.fingerprintHealthy) {
        NM_LOG_WARN("Fingerprint index unhealthy, rebuilding...");
        auto result = rebuildFingerprint(dataDir, emus);
        if (result == ErrorCode::OK) {
            repaired++;
        } else {
            failed++;
            NM_LOG_ERROR("Fingerprint rebuild failed: %s",
                         errorCodeToString(result).c_str());
        }
    }

    NM_LOG_INFO("Auto-heal complete: %d repaired, %d failed", repaired, failed);

    if (failed > 0) {
        return ErrorCode::INDEX_CORRUPTED;
    }
    return ErrorCode::OK;
}

} // namespace neuromem
