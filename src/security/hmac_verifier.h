#pragma once

#include <cstdint>
#include <string>
#include <vector>

#include "common/config.h"
#include "common/error_codes.h"

namespace neuromem {

// HMAC verification result
struct HmacResult {
    bool valid = false;
    std::string signature;
    std::string algorithm;
    ErrorCode errorCode = ErrorCode::OK;
};

// Encrypted data container
struct EncryptedData {
    std::vector<uint8_t> ciphertext;
    std::vector<uint8_t> iv;       // Initialization vector (12 bytes for GCM)
    std::vector<uint8_t> tag;      // Authentication tag (16 bytes for GCM)
    std::string hmacSignature;
    std::string algorithm = "AES-256-GCM";
};

// HMAC Verifier + AES-256-GCM Encryption
// Provides data integrity verification and encryption
class HmacVerifier {
public:
    explicit HmacVerifier(const Config& config);
    ~HmacVerifier();

    // Initialize with encryption key
    ErrorCode initialize(const std::string& keyPath);

    // Generate HMAC signature for data
    HmacResult sign(const std::string& data) const;
    HmacResult sign(const std::vector<uint8_t>& data) const;

    // Verify HMAC signature
    bool verify(const std::string& data, const std::string& signature) const;
    bool verify(const std::vector<uint8_t>& data, const std::string& signature) const;

    // Encrypt data with AES-256-GCM
    EncryptedData encrypt(const std::string& plaintext) const;
    EncryptedData encrypt(const std::vector<uint8_t>& plaintext) const;

    // Decrypt data with AES-256-GCM
    std::string decrypt(const EncryptedData& encrypted) const;
    std::vector<uint8_t> decryptToBytes(const EncryptedData& encrypted) const;

    // Encrypt and sign (combined operation)
    EncryptedData encryptAndSign(const std::string& plaintext) const;

    // Verify and decrypt (combined operation)
    std::string verifyAndDecrypt(const EncryptedData& encrypted) const;

    // Check if initialized
    bool isInitialized() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
    const Config& config_;
};

} // namespace neuromem
