// =============================================================================
// encryption.cpp — AES-256-CBC Encryption Implementation
// =============================================================================
// Uses OpenSSL's EVP (envelope) API — the recommended high-level interface.
//
// Why EVP over raw AES functions?
//   - EVP handles padding (PKCS7) automatically
//   - EVP is algorithm-agnostic — easy to swap cipher later
//   - EVP is the OpenSSL-recommended approach for all new code
//
// Compile with: -lssl -lcrypto
// =============================================================================

#include "encryption.h"

#include <openssl/evp.h>
#include <openssl/sha.h>
#include <openssl/err.h>

#include <memory>       // std::unique_ptr
#include <stdexcept>
#include <cstring>

namespace crypto {

// ---------------------------------------------------------------------------
// Internal helpers
// ---------------------------------------------------------------------------

/**
 * Formats the latest OpenSSL error into a std::string.
 */
static std::string getOpenSSLError() {
    char buf[256];
    ERR_error_string_n(ERR_get_error(), buf, sizeof(buf));
    return std::string(buf);
}

/**
 * RAII wrapper for EVP_CIPHER_CTX to prevent memory leaks.
 * Automatically calls EVP_CIPHER_CTX_free on destruction.
 */
struct CipherCtxDeleter {
    void operator()(EVP_CIPHER_CTX* ctx) const {
        if (ctx) EVP_CIPHER_CTX_free(ctx);
    }
};
using CipherCtxPtr = std::unique_ptr<EVP_CIPHER_CTX, CipherCtxDeleter>;

// ---------------------------------------------------------------------------
// Key Derivation
// ---------------------------------------------------------------------------

std::string deriveKey(const std::string& passphrase) {
    // SHA-256 produces exactly 32 bytes — perfect for AES-256
    unsigned char hash[SHA256_DIGEST_LENGTH]; // 32 bytes
    SHA256(reinterpret_cast<const unsigned char*>(passphrase.c_str()),
           passphrase.size(),
           hash);
    return std::string(reinterpret_cast<char*>(hash), SHA256_DIGEST_LENGTH);
}

std::string deriveIV(const std::string& passphrase) {
    // Use SHA-256 on a salted passphrase then truncate to 16 bytes for the IV.
    // This avoids the deprecated MD5() call in OpenSSL 3.x.
    std::string salted = "IV:" + passphrase;
    unsigned char hash[SHA256_DIGEST_LENGTH]; // 32 bytes
    SHA256(reinterpret_cast<const unsigned char*>(salted.c_str()),
           salted.size(),
           hash);
    // Take first 16 bytes as AES IV
    return std::string(reinterpret_cast<char*>(hash), AES_IV_SIZE);
}

// ---------------------------------------------------------------------------
// Encryption
// ---------------------------------------------------------------------------

std::string encrypt(const std::string& plaintext,
                    const std::string& key,
                    const std::string& iv) {
    if (key.size() != AES_KEY_SIZE)
        throw std::runtime_error("encrypt: key must be exactly 32 bytes");
    if (iv.size() != AES_IV_SIZE)
        throw std::runtime_error("encrypt: IV must be exactly 16 bytes");

    // Allocate a new cipher context (RAII-managed)
    CipherCtxPtr ctx(EVP_CIPHER_CTX_new());
    if (!ctx) throw std::runtime_error("encrypt: EVP_CIPHER_CTX_new failed: " + getOpenSSLError());

    // Initialize encryption:
    //   - Cipher: AES-256-CBC
    //   - Engine: nullptr (use default)
    //   - Key and IV as raw bytes
    if (EVP_EncryptInit_ex(ctx.get(),
                           EVP_aes_256_cbc(),
                           nullptr,
                           reinterpret_cast<const unsigned char*>(key.c_str()),
                           reinterpret_cast<const unsigned char*>(iv.c_str())) != 1) {
        throw std::runtime_error("encrypt: EVP_EncryptInit_ex failed: " + getOpenSSLError());
    }

    // Output buffer: plaintext + one full AES block for PKCS7 padding
    int outLen1 = 0, outLen2 = 0;
    std::string ciphertext(plaintext.size() + AES_IV_SIZE, '\0');

    // Encrypt the plaintext
    if (EVP_EncryptUpdate(ctx.get(),
                          reinterpret_cast<unsigned char*>(&ciphertext[0]),
                          &outLen1,
                          reinterpret_cast<const unsigned char*>(plaintext.c_str()),
                          static_cast<int>(plaintext.size())) != 1) {
        throw std::runtime_error("encrypt: EVP_EncryptUpdate failed: " + getOpenSSLError());
    }

    // Finalize: writes any remaining PKCS7 padding
    if (EVP_EncryptFinal_ex(ctx.get(),
                            reinterpret_cast<unsigned char*>(&ciphertext[outLen1]),
                            &outLen2) != 1) {
        throw std::runtime_error("encrypt: EVP_EncryptFinal_ex failed: " + getOpenSSLError());
    }

    // Trim to actual encrypted length
    ciphertext.resize(outLen1 + outLen2);
    return ciphertext;
}

// ---------------------------------------------------------------------------
// Decryption
// ---------------------------------------------------------------------------

std::string decrypt(const std::string& ciphertext,
                    const std::string& key,
                    const std::string& iv) {
    if (key.size() != AES_KEY_SIZE)
        throw std::runtime_error("decrypt: key must be exactly 32 bytes");
    if (iv.size() != AES_IV_SIZE)
        throw std::runtime_error("decrypt: IV must be exactly 16 bytes");
    if (ciphertext.empty())
        throw std::runtime_error("decrypt: ciphertext is empty");

    CipherCtxPtr ctx(EVP_CIPHER_CTX_new());
    if (!ctx) throw std::runtime_error("decrypt: EVP_CIPHER_CTX_new failed: " + getOpenSSLError());

    // Initialize decryption with same cipher, key, and IV
    if (EVP_DecryptInit_ex(ctx.get(),
                           EVP_aes_256_cbc(),
                           nullptr,
                           reinterpret_cast<const unsigned char*>(key.c_str()),
                           reinterpret_cast<const unsigned char*>(iv.c_str())) != 1) {
        throw std::runtime_error("decrypt: EVP_DecryptInit_ex failed: " + getOpenSSLError());
    }

    int outLen1 = 0, outLen2 = 0;
    std::string plaintext(ciphertext.size(), '\0'); // output is <= ciphertext size

    if (EVP_DecryptUpdate(ctx.get(),
                          reinterpret_cast<unsigned char*>(&plaintext[0]),
                          &outLen1,
                          reinterpret_cast<const unsigned char*>(ciphertext.c_str()),
                          static_cast<int>(ciphertext.size())) != 1) {
        throw std::runtime_error("decrypt: EVP_DecryptUpdate failed: " + getOpenSSLError());
    }

    // Finalize: strips PKCS7 padding and verifies integrity
    if (EVP_DecryptFinal_ex(ctx.get(),
                            reinterpret_cast<unsigned char*>(&plaintext[outLen1]),
                            &outLen2) != 1) {
        throw std::runtime_error("decrypt: EVP_DecryptFinal_ex failed (bad key/padding): "
                                 + getOpenSSLError());
    }

    plaintext.resize(outLen1 + outLen2);
    return plaintext;
}

// ---------------------------------------------------------------------------
// Convenience wrappers
// ---------------------------------------------------------------------------

std::string encryptMessage(const std::string& plaintext) {
    static const std::string key = deriveKey(SHARED_PASSPHRASE);
    static const std::string iv  = deriveIV(SHARED_PASSPHRASE);
    return encrypt(plaintext, key, iv);
}

std::string decryptMessage(const std::string& ciphertext) {
    static const std::string key = deriveKey(SHARED_PASSPHRASE);
    static const std::string iv  = deriveIV(SHARED_PASSPHRASE);
    return decrypt(ciphertext, key, iv);
}

} // namespace crypto
