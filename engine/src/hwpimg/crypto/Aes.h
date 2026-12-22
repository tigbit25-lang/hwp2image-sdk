// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.crypto.Aes
//
// [한글] AES 복호화 (암호 문서용).
//
// AES block cipher (FIPS-197) with 128- and 256-bit keys, written from the
// specification. Used for HWP distribution documents (AES-128 ECB), HWP 5.0
// password documents (AES-128 CFB-1) and HWPX password packages (AES-256 CBC).
#pragma once

#include <cstdint>
#include <vector>

namespace hwpimg {
namespace crypto {

class Aes {
public:
    /// `key` must hold 16 or 32 bytes.
    explicit Aes(const std::vector<uint8_t>& key);

    /// Encrypts or decrypts 16 bytes in place at `block[offset]`.
    void encryptBlock(uint8_t* block) const;
    void decryptBlock(uint8_t* block) const;

    /// ECB decryption; a trailing partial block is zero padded, as Hancom writes it.
    static std::vector<uint8_t> decryptEcb(const std::vector<uint8_t>& key, const std::vector<uint8_t>& data,
                                           size_t offset);
    /// CBC decryption without padding removal. `data.size()` must be a multiple of 16.
    static std::vector<uint8_t> decryptCbc(const std::vector<uint8_t>& key, const std::vector<uint8_t>& iv,
                                           const std::vector<uint8_t>& data);

private:
    int32_t rounds_ = 10;
    uint32_t enc_[60];
    uint32_t dec_[60];
};

} // namespace crypto
} // namespace hwpimg
