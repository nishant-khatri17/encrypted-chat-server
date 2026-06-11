#pragma once
// =============================================================================
// encryption.h — AES-256-CBC Encryption Module
// =============================================================================
// Provides encrypt() and decrypt() using OpenSSL's high-level EVP API.
//
// Key design notes:
//  - Uses AES-256-CBC (256-bit key, 128-bit block/IV)
//  - Key and IV are derived from a shared passphrase using SHA-256 / MD5
//  - Output of encrypt() is raw binary (not base64) for efficiency
//  - All functions throw std::runtime_error on failure
//
// Shared secret is defined in encryption.cpp. In production, use TLS or
// Diffie-Hellman for key exchange instead of a hardcoded passphrase.
// =============================================================================

#include <string>
#include <stdexcept>

namespace crypto {

// ---------------------------------------------------------------------------
// Constants
// ---------------------------------------------------------------------------
constexpr int AES_KEY_SIZE = 32;  // 256 bits
constexpr int AES_IV_SIZE  = 16;  // 128 bits (AES block size)

// Shared passphrase — both server and client must use the same value.
// In a real system this would be negotiated via Diffie-Hellman or TLS.
constexpr const char* SHARED_PASSPHRASE = "EncryptedChat_SecretKey_2024_v1!";

// ---------------------------------------------------------------------------
// Key Derivation
// ---------------------------------------------------------------------------

/**
 * Derives a 32-byte AES key from the shared passphrase using SHA-256.
 * @return 32-byte binary string suitable for AES-256
 */
std::string deriveKey(const std::string& passphrase);

/**
 * Derives a 16-byte IV from the shared passphrase using MD5.
 * @return 16-byte binary string suitable for AES IV
 */
std::string deriveIV(const std::string& passphrase);

// ---------------------------------------------------------------------------
// Core Encryption / Decryption
// ---------------------------------------------------------------------------

/**
 * Encrypts plaintext using AES-256-CBC.
 *
 * @param plaintext  The message to encrypt (arbitrary bytes)
 * @param key        32-byte AES key (binary)
 * @param iv         16-byte initialization vector (binary)
 * @return           Encrypted ciphertext (binary, includes PKCS7 padding)
 * @throws std::runtime_error on OpenSSL failure
 */
std::string encrypt(const std::string& plaintext,
                    const std::string& key,
                    const std::string& iv);

/**
 * Decrypts AES-256-CBC ciphertext.
 *
 * @param ciphertext Encrypted data (binary)
 * @param key        32-byte AES key (binary, must match encryption key)
 * @param iv         16-byte IV (binary, must match encryption IV)
 * @return           Decrypted plaintext
 * @throws std::runtime_error on OpenSSL failure or bad padding
 */
std::string decrypt(const std::string& ciphertext,
                    const std::string& key,
                    const std::string& iv);

// ---------------------------------------------------------------------------
// Convenience wrappers using the shared passphrase
// ---------------------------------------------------------------------------

/**
 * Encrypts using the globally shared passphrase.
 * Suitable for demos where all participants share the same secret.
 */
std::string encryptMessage(const std::string& plaintext);

/**
 * Decrypts using the globally shared passphrase.
 */
std::string decryptMessage(const std::string& ciphertext);

} // namespace crypto
