// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.crypto.Sha
//
// [한글] SHA 해시.
//
// SHA-1 and SHA-256 (FIPS 180-4), HMAC (RFC 2104) and PBKDF2 (RFC 8018),
// written from the specifications for the password key derivations.
#pragma once

#include <cstdint>
#include <vector>

namespace hwpimg {
namespace crypto {

class Sha {
public:
    enum Algorithm { SHA1 = 0, SHA256 = 1 };

    static std::vector<uint8_t> sha1(const std::vector<uint8_t>& data);
    static std::vector<uint8_t> sha256(const std::vector<uint8_t>& data);
    static std::vector<uint8_t> digest(Algorithm alg, const std::vector<uint8_t>& data);
    static std::vector<uint8_t> hmac(Algorithm alg, const std::vector<uint8_t>& key, const std::vector<uint8_t>& data);
    static std::vector<uint8_t> pbkdf2(Algorithm alg, const std::vector<uint8_t>& password,
                                       const std::vector<uint8_t>& salt, int32_t iterations, int32_t keyLength);
};

} // namespace crypto
} // namespace hwpimg
