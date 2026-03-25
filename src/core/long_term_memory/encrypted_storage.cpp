#include "core/long_term_memory/encrypted_storage.h"

#include <algorithm>
#include <cstring>
#include <filesystem>
#include <fstream>
#include <sys/stat.h>

#include "common/logger.h"
#include "common/metrics.h"
#include "common/timer.h"
#include "security/hmac_verifier.h"

namespace neuromem {

EncryptedStorage::EncryptedStorage(const Config& config) : config_(config) {}

EncryptedStorage::~EncryptedStorage() {
    shutdown();
}

ErrorCode EncryptedStorage::initialize(const std::string& dataDir,
                                        HmacVerifier* hmacVerifier) {
    if (!hmacVerifier) {
        NM_LOG_ERROR("%s", "EncryptedStorage requires a valid HmacVerifier");
        return ErrorCode::ENCRYPTION_ERROR;
    }

    dataDir_ = dataDir;
    hmacVerifier_ = hmacVerifier;

    // Create encrypted storage directories
    auto encryptedDir = dataDir_ + "/encrypted";
    auto result = ensureDirectory(encryptedDir);
    if (result != ErrorCode::OK) return result;

    result = ensureDirectory(encryptedDir + "/emus");
    if (result != ErrorCode::OK) return result;

    result = ensureDirectory(encryptedDir + "/smks");
    if (result != ErrorCode::OK) return result;

    result = ensureDirectory(encryptedDir + "/snapshots");
    if (result != ErrorCode::OK) return result;

    initialized_ = true;
    NM_LOG_INFO("EncryptedStorage initialized: dir=%s, algorithm=%s",
                encryptedDir.c_str(), config_.security.encryptionAlgorithm.c_str());
    return ErrorCode::OK;
}

void EncryptedStorage::shutdown() {
    if (initialized_) {
        NM_LOG_INFO("%s", "EncryptedStorage shutdown");
        initialized_ = false;
    }
}

// === EMU Persistence ===

ErrorCode EncryptedStorage::saveEmus(const std::string& userId,
                                      const std::vector<EventMemoryUnit>& emus) {
    ScopedTimer timer("EncryptedStorage::saveEmus", 50);

    if (!initialized_) return ErrorCode::ENCRYPTION_ERROR;
    if (emus.empty()) return ErrorCode::OK;

    // Serialize all EMUs into a single binary buffer
    std::vector<uint8_t> plaintext;
    plaintext.reserve(emus.size() * 512);

    for (const auto& emu : emus) {
        auto serialized = serializeEmu(emu);
        // Write entry length prefix
        int32_t entryLen = static_cast<int32_t>(serialized.size());
        writeInt32(plaintext, entryLen);
        plaintext.insert(plaintext.end(), serialized.begin(), serialized.end());
    }

    std::string filePath = getEmuFilePath(userId);
    auto result = ensureDirectory(getUserDir(userId) + "/emus");
    if (result != ErrorCode::OK) return result;

    result = writeEncryptedFile(filePath, plaintext, static_cast<int32_t>(emus.size()));
    if (result == ErrorCode::OK) {
        NM_LOG_INFO("Saved %zu encrypted EMUs for user %s", emus.size(), userId.c_str());
    }
    return result;
}

std::vector<EventMemoryUnit> EncryptedStorage::loadEmus(const std::string& userId) {
    ScopedTimer timer("EncryptedStorage::loadEmus", 100);

    std::string filePath = getEmuFilePath(userId);
    return loadEmusFromFile(filePath);
}

std::vector<EventMemoryUnit> EncryptedStorage::loadEmusFromFile(const std::string& filePath) {
    std::vector<EventMemoryUnit> emus;

    if (!initialized_) return emus;

    EncryptedFileHeader header;
    auto plaintext = readEncryptedFile(filePath, header);
    if (plaintext.empty()) return emus;

    // Parse EMU entries from plaintext
    const uint8_t* ptr = plaintext.data();
    const uint8_t* end = ptr + plaintext.size();

    while (ptr + sizeof(int32_t) <= end) {
        int32_t entryLen = readInt32(ptr);
        if (entryLen <= 0 || ptr + entryLen > end) {
            NM_LOG_WARN("Invalid EMU entry length: %d", entryLen);
            break;
        }

        auto emu = deserializeEmu(ptr, static_cast<size_t>(entryLen));
        emus.push_back(std::move(emu));
        ptr += entryLen;
    }

    NM_LOG_DEBUG("Loaded %zu EMUs from %s", emus.size(), filePath.c_str());
    return emus;
}

ErrorCode EncryptedStorage::deleteEmuFiles(const std::string& userId) {
    std::string filePath = getEmuFilePath(userId);
    if (std::remove(filePath.c_str()) == 0) {
        NM_LOG_INFO("Deleted encrypted EMU file for user %s", userId.c_str());
        return ErrorCode::OK;
    }
    return ErrorCode::OK; // File may not exist, which is fine
}

// === SMK Persistence ===

ErrorCode EncryptedStorage::saveSmks(const std::string& userId,
                                      const std::vector<SceneMemory>& smks) {
    ScopedTimer timer("EncryptedStorage::saveSmks", 50);

    if (!initialized_) return ErrorCode::ENCRYPTION_ERROR;
    if (smks.empty()) return ErrorCode::OK;

    std::vector<uint8_t> plaintext;
    plaintext.reserve(smks.size() * 256);

    for (const auto& smk : smks) {
        auto serialized = serializeSmk(smk);
        int32_t entryLen = static_cast<int32_t>(serialized.size());
        writeInt32(plaintext, entryLen);
        plaintext.insert(plaintext.end(), serialized.begin(), serialized.end());
    }

    std::string filePath = getSmkFilePath(userId);
    auto result = ensureDirectory(getUserDir(userId) + "/smks");
    if (result != ErrorCode::OK) return result;

    result = writeEncryptedFile(filePath, plaintext, static_cast<int32_t>(smks.size()));
    if (result == ErrorCode::OK) {
        NM_LOG_INFO("Saved %zu encrypted SMKs for user %s", smks.size(), userId.c_str());
    }
    return result;
}

std::vector<SceneMemory> EncryptedStorage::loadSmks(const std::string& userId) {
    ScopedTimer timer("EncryptedStorage::loadSmks", 100);

    std::vector<SceneMemory> smks;
    if (!initialized_) return smks;

    std::string filePath = getSmkFilePath(userId);
    EncryptedFileHeader header;
    auto plaintext = readEncryptedFile(filePath, header);
    if (plaintext.empty()) return smks;

    const uint8_t* ptr = plaintext.data();
    const uint8_t* end = ptr + plaintext.size();

    while (ptr + sizeof(int32_t) <= end) {
        int32_t entryLen = readInt32(ptr);
        if (entryLen <= 0 || ptr + entryLen > end) {
            NM_LOG_WARN("Invalid SMK entry length: %d", entryLen);
            break;
        }

        auto smk = deserializeSmk(ptr, static_cast<size_t>(entryLen));
        smks.push_back(std::move(smk));
        ptr += entryLen;
    }

    NM_LOG_DEBUG("Loaded %zu SMKs from %s", smks.size(), filePath.c_str());
    return smks;
}

ErrorCode EncryptedStorage::deleteSmkFiles(const std::string& userId) {
    std::string filePath = getSmkFilePath(userId);
    if (std::remove(filePath.c_str()) == 0) {
        NM_LOG_INFO("Deleted encrypted SMK file for user %s", userId.c_str());
    }
    return ErrorCode::OK;
}

// === Snapshot Export ===

ErrorCode EncryptedStorage::exportSnapshot(const std::string& userId,
                                            const std::string& outputPath,
                                            bool anonymize) {
    ScopedTimer timer("EncryptedStorage::exportSnapshot", 200);

    if (!initialized_) return ErrorCode::ENCRYPTION_ERROR;

    // Load all user data
    auto emus = loadEmus(userId);
    auto smks = loadSmks(userId);

    // Build combined plaintext
    std::vector<uint8_t> plaintext;

    // Write EMU section
    writeString(plaintext, "EMU_SECTION");
    writeInt32(plaintext, static_cast<int32_t>(emus.size()));
    for (auto& emu : emus) {
        if (anonymize) {
            emu.userId = "anonymized";
            emu.tripChainId = "anonymized";
        }
        auto serialized = serializeEmu(emu);
        writeInt32(plaintext, static_cast<int32_t>(serialized.size()));
        plaintext.insert(plaintext.end(), serialized.begin(), serialized.end());
    }

    // Write SMK section
    writeString(plaintext, "SMK_SECTION");
    writeInt32(plaintext, static_cast<int32_t>(smks.size()));
    for (auto& smk : smks) {
        if (anonymize) {
            smk.userIdHash = "anonymized";
        }
        auto serialized = serializeSmk(smk);
        writeInt32(plaintext, static_cast<int32_t>(serialized.size()));
        plaintext.insert(plaintext.end(), serialized.begin(), serialized.end());
    }

    int32_t totalEntries = static_cast<int32_t>(emus.size() + smks.size());
    auto result = writeEncryptedFile(outputPath, plaintext, totalEntries);
    if (result == ErrorCode::OK) {
        NM_LOG_INFO("Exported snapshot for user %s: %zu EMUs, %zu SMKs (anonymize=%s)",
                    userId.c_str(), emus.size(), smks.size(),
                    anonymize ? "true" : "false");
    }
    return result;
}

ErrorCode EncryptedStorage::importSnapshot(const std::string& inputPath,
                                            const std::string& userId) {
    ScopedTimer timer("EncryptedStorage::importSnapshot", 200);

    if (!initialized_) return ErrorCode::ENCRYPTION_ERROR;

    EncryptedFileHeader header;
    auto plaintext = readEncryptedFile(inputPath, header);
    if (plaintext.empty()) {
        NM_LOG_ERROR("Failed to read snapshot file: %s", inputPath.c_str());
        return ErrorCode::STORAGE_ERROR;
    }

    const uint8_t* ptr = plaintext.data();
    const uint8_t* end = ptr + plaintext.size();

    // Read EMU section
    std::string sectionName = readString(ptr, end);
    if (sectionName != "EMU_SECTION") {
        NM_LOG_ERROR("Invalid snapshot format: expected EMU_SECTION, got %s",
                     sectionName.c_str());
        return ErrorCode::STORAGE_ERROR;
    }

    int32_t emuCount = readInt32(ptr);
    std::vector<EventMemoryUnit> emus;
    emus.reserve(static_cast<size_t>(emuCount));

    for (int32_t i = 0; i < emuCount && ptr + sizeof(int32_t) <= end; ++i) {
        int32_t entryLen = readInt32(ptr);
        if (entryLen <= 0 || ptr + entryLen > end) break;
        emus.push_back(deserializeEmu(ptr, static_cast<size_t>(entryLen)));
        ptr += entryLen;
    }

    // Read SMK section
    sectionName = readString(ptr, end);
    if (sectionName != "SMK_SECTION") {
        NM_LOG_ERROR("Invalid snapshot format: expected SMK_SECTION, got %s",
                     sectionName.c_str());
        return ErrorCode::STORAGE_ERROR;
    }

    int32_t smkCount = readInt32(ptr);
    std::vector<SceneMemory> smks;
    smks.reserve(static_cast<size_t>(smkCount));

    for (int32_t i = 0; i < smkCount && ptr + sizeof(int32_t) <= end; ++i) {
        int32_t entryLen = readInt32(ptr);
        if (entryLen <= 0 || ptr + entryLen > end) break;
        smks.push_back(deserializeSmk(ptr, static_cast<size_t>(entryLen)));
        ptr += entryLen;
    }

    // Save imported data
    auto result = saveEmus(userId, emus);
    if (result != ErrorCode::OK) return result;

    result = saveSmks(userId, smks);
    if (result != ErrorCode::OK) return result;

    NM_LOG_INFO("Imported snapshot for user %s: %zu EMUs, %zu SMKs",
                userId.c_str(), emus.size(), smks.size());
    return ErrorCode::OK;
}

// === Integrity ===

bool EncryptedStorage::verifyIntegrity(const std::string& userId) {
    bool emuOk = verifyFileIntegrity(getEmuFilePath(userId));
    bool smkOk = verifyFileIntegrity(getSmkFilePath(userId));
    return emuOk && smkOk;
}

bool EncryptedStorage::verifyFileIntegrity(const std::string& filePath) {
    if (!initialized_ || !hmacVerifier_) return false;

    std::ifstream file(filePath, std::ios::binary);
    if (!file.is_open()) return true; // File not existing is not a failure

    // Read header
    EncryptedFileHeader header;
    file.read(reinterpret_cast<char*>(&header), sizeof(header));
    if (file.gcount() < static_cast<std::streamsize>(sizeof(header))) return false;

    // Verify magic
    if (header.magic[0] != 'N' || header.magic[1] != 'M' ||
        header.magic[2] != 'E' || header.magic[3] != 'S') {
        NM_LOG_WARN("Invalid file magic in %s", filePath.c_str());
        return false;
    }

    // Read encrypted payload
    std::vector<uint8_t> payload(std::istreambuf_iterator<char>(file), {});
    file.close();

    // Verify HMAC
    std::string storedSignature(header.hmacSignature,
                                 strnlen(header.hmacSignature, sizeof(header.hmacSignature)));
    bool valid = hmacVerifier_->verify(payload, storedSignature);
    if (!valid) {
        NM_LOG_WARN("HMAC verification failed for %s", filePath.c_str());
    }
    return valid;
}

EncryptedStorageStats EncryptedStorage::getStats() const {
    EncryptedStorageStats stats;
    stats.integrityVerified = initialized_;

    if (!initialized_ || dataDir_.empty()) return stats;

    // Scan the encrypted user directories for EMU, SMK, and snapshot files
    namespace fs = std::filesystem;
    std::string encryptedRoot = dataDir_ + "/encrypted";

    std::error_code errorCode;
    if (!fs::exists(encryptedRoot, errorCode) || !fs::is_directory(encryptedRoot, errorCode)) {
        return stats;
    }

    for (const auto& userDirEntry : fs::directory_iterator(encryptedRoot, errorCode)) {
        if (!userDirEntry.is_directory(errorCode)) continue;

        auto userPath = userDirEntry.path();

        // Check for EMU files
        auto emuPath = userPath / "emus" / "emu_data.nmes";
        if (fs::exists(emuPath, errorCode) && fs::is_regular_file(emuPath, errorCode)) {
            stats.emuFileCount++;
            stats.totalFiles++;
            stats.totalSizeBytes += static_cast<int64_t>(fs::file_size(emuPath, errorCode));
        }

        // Check for SMK files
        auto smkPath = userPath / "smks" / "smk_data.nmes";
        if (fs::exists(smkPath, errorCode) && fs::is_regular_file(smkPath, errorCode)) {
            stats.smkFileCount++;
            stats.totalFiles++;
            stats.totalSizeBytes += static_cast<int64_t>(fs::file_size(smkPath, errorCode));
        }

        // Check for snapshot files in snapshots directory
        auto snapshotDir = userPath / "snapshots";
        if (fs::exists(snapshotDir, errorCode) && fs::is_directory(snapshotDir, errorCode)) {
            for (const auto& snapEntry : fs::directory_iterator(snapshotDir, errorCode)) {
                if (snapEntry.is_regular_file(errorCode)) {
                    stats.snapshotFileCount++;
                    stats.totalFiles++;
                    stats.totalSizeBytes += static_cast<int64_t>(
                        fs::file_size(snapEntry.path(), errorCode));
                }
            }
        }
    }

    return stats;
}

std::string EncryptedStorage::getEmuFilePath(const std::string& userId) const {
    return getUserDir(userId) + "/emus/emu_data.nmes";
}

std::string EncryptedStorage::getSmkFilePath(const std::string& userId) const {
    return getUserDir(userId) + "/smks/smk_data.nmes";
}

// === Private: Serialization ===

std::vector<uint8_t> EncryptedStorage::serializeEmu(const EventMemoryUnit& emu) const {
    std::vector<uint8_t> buffer;
    buffer.reserve(512);

    writeString(buffer, emu.emuId);
    writeTimestamp(buffer, emu.timestamp);
    writeString(buffer, emu.tripChainId);
    writeInt32(buffer, static_cast<int32_t>(emu.eventType));
    writeString(buffer, emu.contextFingerprint);

    // Context snapshot
    writeString(buffer, emu.contextSnapshot.locationCluster);
    writeInt32(buffer, static_cast<int32_t>(emu.contextSnapshot.timeBin));
    writeFloat(buffer, emu.contextSnapshot.cabinTemperatureCelsius);
    writeInt32(buffer, emu.contextSnapshot.passengerCount);
    writeInt32(buffer, static_cast<int32_t>(emu.contextSnapshot.driverMood));
    writeFloat(buffer, emu.contextSnapshot.stressLevel);
    writeInt32(buffer, static_cast<int32_t>(emu.contextSnapshot.lightLevel));

    // Action record
    writeString(buffer, emu.action.actionType);
    writeInt32(buffer, emu.action.userInitiated ? 1 : 0);
    writeInt32(buffer, emu.action.userAccepted ? 1 : 0);
    writeTimestamp(buffer, emu.action.timestamp);

    // Action value (serialize as string representation)
    std::string actionValueStr;
    if (std::holds_alternative<int32_t>(emu.action.value)) {
        actionValueStr = "i:" + std::to_string(std::get<int32_t>(emu.action.value));
    } else if (std::holds_alternative<float>(emu.action.value)) {
        actionValueStr = "f:" + std::to_string(std::get<float>(emu.action.value));
    } else if (std::holds_alternative<std::string>(emu.action.value)) {
        actionValueStr = "s:" + std::get<std::string>(emu.action.value);
    } else if (std::holds_alternative<bool>(emu.action.value)) {
        actionValueStr = "b:" + std::string(std::get<bool>(emu.action.value) ? "1" : "0");
    }
    writeString(buffer, actionValueStr);

    // Core fields
    writeFloat(buffer, emu.engramStrength);
    writeInt32(buffer, static_cast<int32_t>(emu.state));
    writeString(buffer, emu.userId);

    // Tracking
    writeInt32(buffer, emu.accessCount);
    writeTimestamp(buffer, emu.lastAccessTime);
    writeTimestamp(buffer, emu.createdTime);

    // Embedding vector
    writeInt32(buffer, static_cast<int32_t>(emu.embedding.size()));
    for (float val : emu.embedding) {
        writeFloat(buffer, val);
    }

    // Raw text
    writeString(buffer, emu.rawText);

    return buffer;
}

EventMemoryUnit EncryptedStorage::deserializeEmu(const uint8_t* data, size_t length) const {
    EventMemoryUnit emu;
    const uint8_t* ptr = data;
    const uint8_t* end = data + length;

    emu.emuId = readString(ptr, end);
    emu.timestamp = readTimestamp(ptr);
    emu.tripChainId = readString(ptr, end);
    emu.eventType = static_cast<ParsedAction>(readInt32(ptr));
    emu.contextFingerprint = readString(ptr, end);

    // Context snapshot
    emu.contextSnapshot.locationCluster = readString(ptr, end);
    emu.contextSnapshot.timeBin = static_cast<TimeBin>(readInt32(ptr));
    emu.contextSnapshot.cabinTemperatureCelsius = readFloat(ptr);
    emu.contextSnapshot.passengerCount = readInt32(ptr);
    emu.contextSnapshot.driverMood = static_cast<DriverMood>(readInt32(ptr));
    emu.contextSnapshot.stressLevel = readFloat(ptr);
    emu.contextSnapshot.lightLevel = static_cast<LightLevel>(readInt32(ptr));

    // Action record
    emu.action.actionType = readString(ptr, end);
    emu.action.userInitiated = (readInt32(ptr) != 0);
    emu.action.userAccepted = (readInt32(ptr) != 0);
    emu.action.timestamp = readTimestamp(ptr);

    // Action value
    std::string actionValueStr = readString(ptr, end);
    if (actionValueStr.size() >= 2 && actionValueStr[1] == ':') {
        std::string payload = actionValueStr.substr(2);
        switch (actionValueStr[0]) {
            case 'i':
                emu.action.value = static_cast<int32_t>(std::stoi(payload));
                break;
            case 'f':
                emu.action.value = std::stof(payload);
                break;
            case 's':
                emu.action.value = payload;
                break;
            case 'b':
                emu.action.value = (payload == "1");
                break;
            default:
                emu.action.value = payload;
                break;
        }
    }

    // Core fields
    emu.engramStrength = readFloat(ptr);
    emu.state = static_cast<MemoryState>(readInt32(ptr));
    emu.userId = readString(ptr, end);

    // Tracking
    emu.accessCount = readInt32(ptr);
    emu.lastAccessTime = readTimestamp(ptr);
    emu.createdTime = readTimestamp(ptr);

    // Embedding vector
    int32_t embeddingSize = readInt32(ptr);
    emu.embedding.resize(static_cast<size_t>(embeddingSize));
    for (int32_t i = 0; i < embeddingSize && ptr + sizeof(float) <= end; ++i) {
        emu.embedding[static_cast<size_t>(i)] = readFloat(ptr);
    }

    // Raw text
    emu.rawText = readString(ptr, end);

    return emu;
}

std::vector<uint8_t> EncryptedStorage::serializeSmk(const SceneMemory& smk) const {
    std::vector<uint8_t> buffer;
    buffer.reserve(256);

    writeString(buffer, smk.smkId);
    writeInt32(buffer, static_cast<int32_t>(smk.sceneType));
    writeString(buffer, smk.summary);

    // Scene pattern (single-value fields)
    writeInt32(buffer, static_cast<int32_t>(smk.pattern.typicalTimeBin));
    writeInt32(buffer, static_cast<int32_t>(smk.pattern.typicalDayType));
    writeString(buffer, smk.pattern.typicalGeoCluster);
    writeInt32(buffer, smk.pattern.typicalPassengerCount);
    writeInt32(buffer, static_cast<int32_t>(smk.pattern.typicalMood));

    // Action sequence
    writeInt32(buffer, static_cast<int32_t>(smk.actionSequence.size()));
    for (const auto& action : smk.actionSequence) {
        writeString(buffer, action.actionType);
        // Serialize action value as string
        std::string valueStr;
        if (std::holds_alternative<int32_t>(action.value)) {
            valueStr = "i:" + std::to_string(std::get<int32_t>(action.value));
        } else if (std::holds_alternative<float>(action.value)) {
            valueStr = "f:" + std::to_string(std::get<float>(action.value));
        } else if (std::holds_alternative<std::string>(action.value)) {
            valueStr = "s:" + std::get<std::string>(action.value);
        } else if (std::holds_alternative<bool>(action.value)) {
            valueStr = "b:" + std::string(std::get<bool>(action.value) ? "1" : "0");
        }
        writeString(buffer, valueStr);
        writeInt32(buffer, action.sequenceOrder);
        writeFloat(buffer, action.frequency);
    }

    // EMU IDs
    writeInt32(buffer, static_cast<int32_t>(smk.emuIds.size()));
    for (const auto& emuId : smk.emuIds) {
        writeString(buffer, emuId);
    }

    // Core fields
    writeFloat(buffer, smk.engramStrength);
    writeFloat(buffer, smk.successRate);
    writeInt32(buffer, smk.triggerCount);
    writeTimestamp(buffer, smk.lastUpdated);
    writeString(buffer, smk.userIdHash);

    return buffer;
}

SceneMemory EncryptedStorage::deserializeSmk(const uint8_t* data, size_t length) const {
    SceneMemory smk;
    const uint8_t* ptr = data;
    const uint8_t* end = data + length;

    smk.smkId = readString(ptr, end);
    smk.sceneType = static_cast<SceneType>(readInt32(ptr));
    smk.summary = readString(ptr, end);

    // Scene pattern (single-value fields)
    smk.pattern.typicalTimeBin = static_cast<TimeBin>(readInt32(ptr));
    smk.pattern.typicalDayType = static_cast<DayType>(readInt32(ptr));
    smk.pattern.typicalGeoCluster = readString(ptr, end);
    smk.pattern.typicalPassengerCount = readInt32(ptr);
    smk.pattern.typicalMood = static_cast<DriverMood>(readInt32(ptr));

    // Action sequence
    int32_t actionCount = readInt32(ptr);
    smk.actionSequence.resize(static_cast<size_t>(actionCount));
    for (int32_t i = 0; i < actionCount && ptr < end; ++i) {
        smk.actionSequence[static_cast<size_t>(i)].actionType = readString(ptr, end);
        std::string valueStr = readString(ptr, end);
        if (valueStr.size() >= 2 && valueStr[1] == ':') {
            std::string payload = valueStr.substr(2);
            switch (valueStr[0]) {
                case 'i':
                    smk.actionSequence[static_cast<size_t>(i)].value =
                        static_cast<int32_t>(std::stoi(payload));
                    break;
                case 'f':
                    smk.actionSequence[static_cast<size_t>(i)].value = std::stof(payload);
                    break;
                case 's':
                    smk.actionSequence[static_cast<size_t>(i)].value = payload;
                    break;
                case 'b':
                    smk.actionSequence[static_cast<size_t>(i)].value = (payload == "1");
                    break;
                default:
                    smk.actionSequence[static_cast<size_t>(i)].value = payload;
                    break;
            }
        }
        smk.actionSequence[static_cast<size_t>(i)].sequenceOrder = readInt32(ptr);
        smk.actionSequence[static_cast<size_t>(i)].frequency = readFloat(ptr);
    }

    // EMU IDs
    int32_t emuIdCount = readInt32(ptr);
    smk.emuIds.reserve(static_cast<size_t>(emuIdCount));
    for (int32_t i = 0; i < emuIdCount && ptr < end; ++i) {
        smk.emuIds.push_back(readString(ptr, end));
    }

    // Core fields
    smk.engramStrength = readFloat(ptr);
    smk.successRate = readFloat(ptr);
    smk.triggerCount = readInt32(ptr);
    smk.lastUpdated = readTimestamp(ptr);
    smk.userIdHash = readString(ptr, end);

    return smk;
}

// === Private: Encrypted File I/O ===

ErrorCode EncryptedStorage::writeEncryptedFile(const std::string& filePath,
                                                const std::vector<uint8_t>& plaintext,
                                                int32_t entryCount) {
    ScopedTimer timer("EncryptedStorage::writeEncryptedFile");

    // Encrypt the plaintext
    auto encrypted = hmacVerifier_->encrypt(plaintext);

    // Build header
    EncryptedFileHeader header;
    header.version = 1;
    header.entryCount = entryCount;
    auto now = std::chrono::system_clock::now();
    header.createdAtEpochMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        now.time_since_epoch()).count();

    // Compute HMAC over encrypted payload for header
    std::vector<uint8_t> allEncrypted;
    allEncrypted.insert(allEncrypted.end(),
                        encrypted.ciphertext.begin(), encrypted.ciphertext.end());
    allEncrypted.insert(allEncrypted.end(), encrypted.iv.begin(), encrypted.iv.end());
    allEncrypted.insert(allEncrypted.end(), encrypted.tag.begin(), encrypted.tag.end());

    auto hmacResult = hmacVerifier_->sign(allEncrypted);
    if (!hmacResult.valid) {
        NM_LOG_ERROR("Failed to compute HMAC for encrypted file");
        return ErrorCode::ENCRYPTION_ERROR;
    }

    // Store HMAC in header
    size_t sigLen = std::min(hmacResult.signature.size(), sizeof(header.hmacSignature) - 1);
    std::memcpy(header.hmacSignature, hmacResult.signature.c_str(), sigLen);
    header.hmacSignature[sigLen] = '\0';

    // Write to file
    std::ofstream outFile(filePath, std::ios::binary | std::ios::trunc);
    if (!outFile.is_open()) {
        NM_LOG_ERROR("Cannot open file for writing: %s", filePath.c_str());
        return ErrorCode::STORAGE_ERROR;
    }

    // Write header
    outFile.write(reinterpret_cast<const char*>(&header), sizeof(header));

    // Write IV length + IV
    int32_t ivLen = static_cast<int32_t>(encrypted.iv.size());
    outFile.write(reinterpret_cast<const char*>(&ivLen), sizeof(ivLen));
    outFile.write(reinterpret_cast<const char*>(encrypted.iv.data()), ivLen);

    // Write tag length + tag
    int32_t tagLen = static_cast<int32_t>(encrypted.tag.size());
    outFile.write(reinterpret_cast<const char*>(&tagLen), sizeof(tagLen));
    outFile.write(reinterpret_cast<const char*>(encrypted.tag.data()), tagLen);

    // Write ciphertext length + ciphertext
    int32_t ctLen = static_cast<int32_t>(encrypted.ciphertext.size());
    outFile.write(reinterpret_cast<const char*>(&ctLen), sizeof(ctLen));
    outFile.write(reinterpret_cast<const char*>(encrypted.ciphertext.data()), ctLen);

    // Write HMAC signature
    int32_t hmacLen = static_cast<int32_t>(encrypted.hmacSignature.size());
    outFile.write(reinterpret_cast<const char*>(&hmacLen), sizeof(hmacLen));
    outFile.write(encrypted.hmacSignature.data(), hmacLen);

    outFile.close();

    Metrics::instance().recordLatency(Metrics::ENCRYPTION_LATENCY, timer.elapsedMs());
    NM_LOG_DEBUG("Wrote encrypted file: %s (%d entries, %zu bytes ciphertext)",
                 filePath.c_str(), entryCount, encrypted.ciphertext.size());
    return ErrorCode::OK;
}

std::vector<uint8_t> EncryptedStorage::readEncryptedFile(const std::string& filePath,
                                                          EncryptedFileHeader& outHeader) {
    std::ifstream inFile(filePath, std::ios::binary);
    if (!inFile.is_open()) {
        NM_LOG_DEBUG("Encrypted file not found: %s", filePath.c_str());
        return {};
    }

    // Read header
    inFile.read(reinterpret_cast<char*>(&outHeader), sizeof(outHeader));
    if (inFile.gcount() < static_cast<std::streamsize>(sizeof(outHeader))) {
        NM_LOG_WARN("Encrypted file too small: %s", filePath.c_str());
        return {};
    }

    // Verify magic
    if (outHeader.magic[0] != 'N' || outHeader.magic[1] != 'M' ||
        outHeader.magic[2] != 'E' || outHeader.magic[3] != 'S') {
        NM_LOG_WARN("Invalid magic in encrypted file: %s", filePath.c_str());
        return {};
    }

    // Read IV
    int32_t ivLen = 0;
    inFile.read(reinterpret_cast<char*>(&ivLen), sizeof(ivLen));
    if (ivLen <= 0 || ivLen > 64) {
        NM_LOG_WARN("Invalid IV length: %d", ivLen);
        return {};
    }
    std::vector<uint8_t> iv(static_cast<size_t>(ivLen));
    inFile.read(reinterpret_cast<char*>(iv.data()), ivLen);

    // Read tag
    int32_t tagLen = 0;
    inFile.read(reinterpret_cast<char*>(&tagLen), sizeof(tagLen));
    if (tagLen <= 0 || tagLen > 64) {
        NM_LOG_WARN("Invalid tag length: %d", tagLen);
        return {};
    }
    std::vector<uint8_t> tag(static_cast<size_t>(tagLen));
    inFile.read(reinterpret_cast<char*>(tag.data()), tagLen);

    // Read ciphertext
    int32_t ctLen = 0;
    inFile.read(reinterpret_cast<char*>(&ctLen), sizeof(ctLen));
    if (ctLen <= 0) {
        NM_LOG_WARN("Invalid ciphertext length: %d", ctLen);
        return {};
    }
    std::vector<uint8_t> ciphertext(static_cast<size_t>(ctLen));
    inFile.read(reinterpret_cast<char*>(ciphertext.data()), ctLen);

    // Read HMAC signature
    int32_t hmacLen = 0;
    inFile.read(reinterpret_cast<char*>(&hmacLen), sizeof(hmacLen));
    std::string hmacSignature;
    if (hmacLen > 0 && hmacLen < 256) {
        hmacSignature.resize(static_cast<size_t>(hmacLen));
        inFile.read(hmacSignature.data(), hmacLen);
    }

    inFile.close();

    // Reconstruct EncryptedData and decrypt
    EncryptedData encrypted;
    encrypted.ciphertext = std::move(ciphertext);
    encrypted.iv = std::move(iv);
    encrypted.tag = std::move(tag);
    encrypted.hmacSignature = std::move(hmacSignature);

    auto plaintext = hmacVerifier_->decryptToBytes(encrypted);
    if (plaintext.empty()) {
        NM_LOG_ERROR("Decryption failed for file: %s", filePath.c_str());
    }

    return plaintext;
}

ErrorCode EncryptedStorage::ensureDirectory(const std::string& dirPath) const {
    struct stat st;
    if (stat(dirPath.c_str(), &st) == 0) {
        if (S_ISDIR(st.st_mode)) return ErrorCode::OK;
        NM_LOG_ERROR("Path exists but is not a directory: %s", dirPath.c_str());
        return ErrorCode::STORAGE_ERROR;
    }

    // Create directory recursively
    std::string path;
    for (size_t i = 0; i < dirPath.size(); ++i) {
        path += dirPath[i];
        if (dirPath[i] == '/' || i == dirPath.size() - 1) {
            if (!path.empty() && path != "/") {
                mkdir(path.c_str(), 0700);
            }
        }
    }

    if (stat(dirPath.c_str(), &st) != 0 || !S_ISDIR(st.st_mode)) {
        NM_LOG_ERROR("Failed to create directory: %s", dirPath.c_str());
        return ErrorCode::STORAGE_ERROR;
    }

    return ErrorCode::OK;
}

std::string EncryptedStorage::getUserDir(const std::string& userId) const {
    return dataDir_ + "/encrypted/" + userId;
}

// === Binary Serialization Helpers ===

void EncryptedStorage::writeString(std::vector<uint8_t>& buffer, const std::string& str) const {
    int32_t len = static_cast<int32_t>(str.size());
    writeInt32(buffer, len);
    buffer.insert(buffer.end(), str.begin(), str.end());
}

std::string EncryptedStorage::readString(const uint8_t*& ptr, const uint8_t* end) const {
    if (ptr + sizeof(int32_t) > end) return "";
    int32_t len = readInt32(ptr);
    if (len < 0 || ptr + len > end) return "";
    std::string result(reinterpret_cast<const char*>(ptr), static_cast<size_t>(len));
    ptr += len;
    return result;
}

void EncryptedStorage::writeFloat(std::vector<uint8_t>& buffer, float value) const {
    auto* bytes = reinterpret_cast<const uint8_t*>(&value);
    buffer.insert(buffer.end(), bytes, bytes + sizeof(float));
}

float EncryptedStorage::readFloat(const uint8_t*& ptr) const {
    float value = 0.0f;
    std::memcpy(&value, ptr, sizeof(float));
    ptr += sizeof(float);
    return value;
}

void EncryptedStorage::writeInt32(std::vector<uint8_t>& buffer, int32_t value) const {
    auto* bytes = reinterpret_cast<const uint8_t*>(&value);
    buffer.insert(buffer.end(), bytes, bytes + sizeof(int32_t));
}

int32_t EncryptedStorage::readInt32(const uint8_t*& ptr) const {
    int32_t value = 0;
    std::memcpy(&value, ptr, sizeof(int32_t));
    ptr += sizeof(int32_t);
    return value;
}

void EncryptedStorage::writeInt64(std::vector<uint8_t>& buffer, int64_t value) const {
    auto* bytes = reinterpret_cast<const uint8_t*>(&value);
    buffer.insert(buffer.end(), bytes, bytes + sizeof(int64_t));
}

int64_t EncryptedStorage::readInt64(const uint8_t*& ptr) const {
    int64_t value = 0;
    std::memcpy(&value, ptr, sizeof(int64_t));
    ptr += sizeof(int64_t);
    return value;
}

void EncryptedStorage::writeTimestamp(std::vector<uint8_t>& buffer, Timestamp ts) const {
    int64_t epochMs = std::chrono::duration_cast<std::chrono::milliseconds>(
        ts.time_since_epoch()).count();
    writeInt64(buffer, epochMs);
}

Timestamp EncryptedStorage::readTimestamp(const uint8_t*& ptr) const {
    int64_t epochMs = readInt64(ptr);
    return Timestamp(std::chrono::milliseconds(epochMs));
}

} // namespace neuromem
