#include "security/hmac_verifier.h"

#include <cstring>
#include <fstream>
#include <random>

#include "common/logger.h"

namespace neuromem {

struct HmacVerifier::Impl {
    std::vector<uint8_t> encryptionKey; // 32 bytes for AES-256
    std::vector<uint8_t> hmacKey;       // 32 bytes for HMAC-SHA256
    bool initialized = false;

    // Simple XOR-based encryption for development
    // Production: use OpenSSL EVP_aes_256_gcm
    std::vector<uint8_t> xorEncrypt(const std::vector<uint8_t>& data,
                                     const std::vector<uint8_t>& iv) const {
        std::vector<uint8_t> result(data.size());
        for (size_t i = 0; i < data.size(); ++i) {
            result[i] = data[i] ^ encryptionKey[i % encryptionKey.size()] ^
                        iv[i % iv.size()];
        }
        return result;
    }

    // FNV-1a based HMAC (development placeholder)
    // Production: use OpenSSL HMAC(EVP_sha256(), ...)
    std::string computeHmac(const std::vector<uint8_t>& data) const {
        uint64_t hash1 = 14695981039346656037ULL;
        uint64_t hash2 = 14695981039346656037ULL;

        // Mix data with HMAC key
        for (size_t i = 0; i < data.size(); ++i) {
            uint8_t keyByte = hmacKey[i % hmacKey.size()];
            hash1 ^= static_cast<uint64_t>(data[i] ^ keyByte);
            hash1 *= 1099511628211ULL;
            hash2 ^= static_cast<uint64_t>(data[i] + keyByte);
            hash2 *= 1099511628211ULL;
        }

        // Additional mixing rounds
        for (size_t i = 0; i < 16; ++i) {
            hash1 ^= hash2;
            hash1 *= 1099511628211ULL;
            hash2 ^= hash1;
            hash2 *= 1099511628211ULL;
        }

        char hmacBuf[33];
        snprintf(hmacBuf, sizeof(hmacBuf), "%016llx%016llx",
                 static_cast<unsigned long long>(hash1),
                 static_cast<unsigned long long>(hash2));
        return std::string(hmacBuf);
    }

    std::vector<uint8_t> generateIv() const {
        std::vector<uint8_t> iv(12); // 12 bytes for GCM
        std::random_device rd;
        std::mt19937 gen(rd());
        std::uniform_int_distribution<uint8_t> dist(0, 255);
        for (auto& byte : iv) {
            byte = dist(gen);
        }
        return iv;
    }

    std::vector<uint8_t> computeTag(const std::vector<uint8_t>& ciphertext,
                                     const std::vector<uint8_t>& iv) const {
        // Simplified authentication tag (16 bytes)
        // Production: GCM mode provides this automatically
        std::vector<uint8_t> tagInput;
        tagInput.insert(tagInput.end(), ciphertext.begin(), ciphertext.end());
        tagInput.insert(tagInput.end(), iv.begin(), iv.end());

        std::string hmac = computeHmac(tagInput);
        std::vector<uint8_t> tag(16);
        for (size_t i = 0; i < 16 && i * 2 < hmac.size(); ++i) {
            tag[i] = static_cast<uint8_t>(
                std::stoul(hmac.substr(i * 2, 2), nullptr, 16));
        }
        return tag;
    }
};

HmacVerifier::HmacVerifier(const Config& config)
    : impl_(std::make_unique<Impl>()), config_(config) {}

HmacVerifier::~HmacVerifier() = default;

ErrorCode HmacVerifier::initialize(const std::string& keyPath) {
    // Try to load key from file
    std::ifstream keyFile(keyPath, std::ios::binary);
    if (keyFile.is_open()) {
        impl_->encryptionKey.resize(32);
        keyFile.read(reinterpret_cast<char*>(impl_->encryptionKey.data()), 32);
        impl_->hmacKey.resize(32);
        keyFile.read(reinterpret_cast<char*>(impl_->hmacKey.data()), 32);
        keyFile.close();
        NM_LOG_INFO("Encryption keys loaded from %s", keyPath.c_str());
    } else {
        // Generate random keys for development
        NM_LOG_WARN("Key file not found, generating random keys (development mode)");
        std::random_device rd;
        std::mt19937 gen(rd());
        std::uniform_int_distribution<uint8_t> dist(0, 255);

        impl_->encryptionKey.resize(32);
        for (auto& byte : impl_->encryptionKey) byte = dist(gen);

        impl_->hmacKey.resize(32);
        for (auto& byte : impl_->hmacKey) byte = dist(gen);

        // Save generated keys
        std::ofstream outFile(keyPath, std::ios::binary);
        if (outFile.is_open()) {
            outFile.write(reinterpret_cast<const char*>(impl_->encryptionKey.data()), 32);
            outFile.write(reinterpret_cast<const char*>(impl_->hmacKey.data()), 32);
            outFile.close();
        }
    }

    impl_->initialized = true;
    NM_LOG_INFO("HMAC verifier initialized (algorithm=%s)",
                config_.security.encryptionAlgorithm.c_str());
    return ErrorCode::OK;
}

HmacResult HmacVerifier::sign(const std::string& data) const {
    return sign(std::vector<uint8_t>(data.begin(), data.end()));
}

HmacResult HmacVerifier::sign(const std::vector<uint8_t>& data) const {
    HmacResult result;
    if (!impl_->initialized) {
        result.errorCode = ErrorCode::ENCRYPTION_ERROR;
        return result;
    }

    result.signature = impl_->computeHmac(data);
    result.algorithm = config_.security.hmacAlgorithm;
    result.valid = true;
    result.errorCode = ErrorCode::OK;
    return result;
}

bool HmacVerifier::verify(const std::string& data, const std::string& signature) const {
    return verify(std::vector<uint8_t>(data.begin(), data.end()), signature);
}

bool HmacVerifier::verify(const std::vector<uint8_t>& data,
                            const std::string& signature) const {
    if (!impl_->initialized) return false;

    std::string computed = impl_->computeHmac(data);
    // Constant-time comparison to prevent timing attacks
    if (computed.size() != signature.size()) return false;

    uint8_t diff = 0;
    for (size_t i = 0; i < computed.size(); ++i) {
        diff |= static_cast<uint8_t>(computed[i] ^ signature[i]);
    }
    return diff == 0;
}

EncryptedData HmacVerifier::encrypt(const std::string& plaintext) const {
    return encrypt(std::vector<uint8_t>(plaintext.begin(), plaintext.end()));
}

EncryptedData HmacVerifier::encrypt(const std::vector<uint8_t>& plaintext) const {
    EncryptedData result;
    if (!impl_->initialized) return result;

    result.algorithm = config_.security.encryptionAlgorithm;
    result.iv = impl_->generateIv();
    result.ciphertext = impl_->xorEncrypt(plaintext, result.iv);
    result.tag = impl_->computeTag(result.ciphertext, result.iv);

    // HMAC over ciphertext + IV + tag
    std::vector<uint8_t> toSign;
    toSign.insert(toSign.end(), result.ciphertext.begin(), result.ciphertext.end());
    toSign.insert(toSign.end(), result.iv.begin(), result.iv.end());
    toSign.insert(toSign.end(), result.tag.begin(), result.tag.end());
    result.hmacSignature = impl_->computeHmac(toSign);

    return result;
}

std::string HmacVerifier::decrypt(const EncryptedData& encrypted) const {
    auto bytes = decryptToBytes(encrypted);
    return std::string(bytes.begin(), bytes.end());
}

std::vector<uint8_t> HmacVerifier::decryptToBytes(const EncryptedData& encrypted) const {
    if (!impl_->initialized) return {};

    // Verify HMAC first
    std::vector<uint8_t> toVerify;
    toVerify.insert(toVerify.end(), encrypted.ciphertext.begin(), encrypted.ciphertext.end());
    toVerify.insert(toVerify.end(), encrypted.iv.begin(), encrypted.iv.end());
    toVerify.insert(toVerify.end(), encrypted.tag.begin(), encrypted.tag.end());

    if (!verify(toVerify, encrypted.hmacSignature)) {
        NM_LOG_ERROR("HMAC verification failed during decryption");
        return {};
    }

    // Verify authentication tag
    auto expectedTag = impl_->computeTag(encrypted.ciphertext, encrypted.iv);
    if (expectedTag != encrypted.tag) {
        NM_LOG_ERROR("Authentication tag verification failed");
        return {};
    }

    // Decrypt
    return impl_->xorEncrypt(encrypted.ciphertext, encrypted.iv);
}

EncryptedData HmacVerifier::encryptAndSign(const std::string& plaintext) const {
    return encrypt(plaintext);
}

std::string HmacVerifier::verifyAndDecrypt(const EncryptedData& encrypted) const {
    return decrypt(encrypted);
}

bool HmacVerifier::isInitialized() const {
    return impl_->initialized;
}

} // namespace neuromem
