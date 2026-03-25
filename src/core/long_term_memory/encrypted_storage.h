#pragma once

#include <memory>
#include <string>
#include <vector>

#include "common/config.h"
#include "common/error_codes.h"
#include "common/types.h"
#include "engine/engram_lifecycle/emu_generator.h"
#include "core/long_term_memory/smk_store.h"

namespace neuromem {

class HmacVerifier;

// Encrypted file header for integrity verification
struct EncryptedFileHeader {
    char magic[4] = {'N', 'M', 'E', 'S'};  // NeuroMem Encrypted Storage
    int32_t version = 1;
    int32_t entryCount = 0;
    int64_t createdAtEpochMs = 0;
    char hmacSignature[64] = {};
};

// Encrypted storage statistics
struct EncryptedStorageStats {
    int64_t totalFiles = 0;
    int64_t totalSizeBytes = 0;
    int64_t emuFileCount = 0;
    int64_t smkFileCount = 0;
    int64_t snapshotFileCount = 0;
    Timestamp lastWriteTime;
    bool integrityVerified = false;
};

// EncryptedStorage - AES-256-GCM encrypted file persistence for EMU/SMK data
// Architecture requirement: all data at rest must be encrypted
// Uses HmacVerifier for encryption/decryption and integrity verification
class EncryptedStorage {
public:
    explicit EncryptedStorage(const Config& config);
    ~EncryptedStorage();

    // Initialize with data directory and HMAC verifier
    ErrorCode initialize(const std::string& dataDir, HmacVerifier* hmacVerifier);

    // Shutdown and flush pending writes
    void shutdown();

    // === EMU Persistence ===

    // Save EMUs to encrypted file (batch write for trip flush)
    ErrorCode saveEmus(const std::string& userId,
                       const std::vector<EventMemoryUnit>& emus);

    // Load all EMUs for a user from encrypted files
    std::vector<EventMemoryUnit> loadEmus(const std::string& userId);

    // Load EMUs from a specific encrypted file
    std::vector<EventMemoryUnit> loadEmusFromFile(const std::string& filePath);

    // Delete encrypted EMU files for a user
    ErrorCode deleteEmuFiles(const std::string& userId);

    // === SMK Persistence ===

    // Save SMKs to encrypted file
    ErrorCode saveSmks(const std::string& userId,
                       const std::vector<SceneMemory>& smks);

    // Load all SMKs for a user from encrypted files
    std::vector<SceneMemory> loadSmks(const std::string& userId);

    // Delete encrypted SMK files for a user
    ErrorCode deleteSmkFiles(const std::string& userId);

    // === Snapshot Export ===

    // Export all user data as encrypted snapshot (for GDPR data portability)
    ErrorCode exportSnapshot(const std::string& userId,
                             const std::string& outputPath,
                             bool anonymize);

    // Import snapshot from encrypted file
    ErrorCode importSnapshot(const std::string& inputPath,
                             const std::string& userId);

    // === Integrity ===

    // Verify integrity of all encrypted files for a user
    bool verifyIntegrity(const std::string& userId);

    // Verify integrity of a specific file
    bool verifyFileIntegrity(const std::string& filePath);

    // Get storage statistics
    EncryptedStorageStats getStats() const;

    // Get the file path for a user's EMU storage
    std::string getEmuFilePath(const std::string& userId) const;

    // Get the file path for a user's SMK storage
    std::string getSmkFilePath(const std::string& userId) const;

private:
    // Serialize EMU to binary format
    std::vector<uint8_t> serializeEmu(const EventMemoryUnit& emu) const;
    EventMemoryUnit deserializeEmu(const uint8_t* data, size_t length) const;

    // Serialize SMK to binary format
    std::vector<uint8_t> serializeSmk(const SceneMemory& smk) const;
    SceneMemory deserializeSmk(const uint8_t* data, size_t length) const;

    // Write encrypted data to file with header and HMAC
    ErrorCode writeEncryptedFile(const std::string& filePath,
                                 const std::vector<uint8_t>& plaintext,
                                 int32_t entryCount);

    // Read and decrypt data from file, verifying HMAC
    std::vector<uint8_t> readEncryptedFile(const std::string& filePath,
                                            EncryptedFileHeader& outHeader);

    // Ensure directory exists
    ErrorCode ensureDirectory(const std::string& dirPath) const;

    // Generate user-specific storage directory
    std::string getUserDir(const std::string& userId) const;

    // Binary serialization helpers
    void writeString(std::vector<uint8_t>& buffer, const std::string& str) const;
    std::string readString(const uint8_t*& ptr, const uint8_t* end) const;
    void writeFloat(std::vector<uint8_t>& buffer, float value) const;
    float readFloat(const uint8_t*& ptr) const;
    void writeInt32(std::vector<uint8_t>& buffer, int32_t value) const;
    int32_t readInt32(const uint8_t*& ptr) const;
    void writeInt64(std::vector<uint8_t>& buffer, int64_t value) const;
    int64_t readInt64(const uint8_t*& ptr) const;
    void writeTimestamp(std::vector<uint8_t>& buffer, Timestamp ts) const;
    Timestamp readTimestamp(const uint8_t*& ptr) const;

    const Config& config_;
    std::string dataDir_;
    HmacVerifier* hmacVerifier_ = nullptr;
    bool initialized_ = false;
};

} // namespace neuromem
