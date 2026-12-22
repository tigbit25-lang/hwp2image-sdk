// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.crypto.Des
//
// [한글] DES 복호화 (옛 암호 문서용).
//
// DES block cipher (FIPS 46-3), written from the specification. Used for HWP 3.x password
// documents, which encrypt the compressed body with DES in ECB mode.
#pragma once

#include <cstdint>
#include <vector>

namespace hwpimg {
namespace crypto {

class Des {
public:
    /// `key` holds 8 bytes; the low bit of each byte (parity) is ignored.
    explicit Des(const uint8_t* key);

    /// Encrypts or decrypts 8 bytes in place.
    void encryptBlock(uint8_t* block) const;
    void decryptBlock(uint8_t* block) const;

    /// ECB decryption in place of every whole 8-byte block from `offset`.
    void decryptEcb(std::vector<uint8_t>& data, size_t offset) const;

private:
    void crypt(uint8_t* block, bool decrypt) const;

    uint64_t subkeys_[16];
};

} // namespace crypto
} // namespace hwpimg
