// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.crypto.OdfCrypto
//
// [한글] HWPX 암호 문서 풀기 (ODF 방식).
//
// Password-protected HWPX packages follow the ODF manifest scheme: each protected
// part is raw DEFLATE data encrypted with AES-256-CBC. The key comes from
// PBKDF2 (HMAC-SHA1 or HMAC-SHA256, both seen in Hancom files) over SHA-256 of the
// password; SHA-256 of the first 1 KiB of the plain part verifies the password.
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hwpimg {
namespace crypto {

class OdfCrypto {
public:
    struct Entry {
        std::string path;
        std::vector<uint8_t> checksum;  // SHA-256 of the first 1024 plain bytes
        std::vector<uint8_t> iv;
        std::vector<uint8_t> salt;
        int32_t iterations = 0;
        int32_t keySize = 32;
    };

    /// Reads the encrypted entries from META-INF/manifest.xml. Throws Unsupported for
    /// algorithms other than AES-256-CBC / PBKDF2 / SHA-256.
    static std::vector<Entry> readManifest(const std::vector<uint8_t>& manifest);

    /// Decrypts and inflates one part. Throws WrongPassword when the checksum does not match.
    static std::vector<uint8_t> decrypt(const Entry& entry, const std::string& password,
                                        const std::vector<uint8_t>& ciphertext);

    static std::vector<uint8_t> base64(const std::string& text);
};

} // namespace crypto
} // namespace hwpimg
