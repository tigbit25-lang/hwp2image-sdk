// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/crypto/HwpCrypto.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/crypto/Aes.h"
#include "hwpimg/crypto/Sha.h"

namespace hwpimg {
namespace crypto {

namespace {
const int32_t TAG_DISTRIBUTE_DOC_DATA = 0x10 + 12;
}

std::vector<uint8_t> HwpCrypto::decodeDistributeData(const std::vector<uint8_t>& data, size_t offset) {
    if (offset + 256 > data.size()) throw HwpException(ErrorCode::CorruptFile, "DISTRIBUTE_DOC_DATA is too short");
    std::vector<uint8_t> out(data.begin() + static_cast<std::ptrdiff_t>(offset),
                             data.begin() + static_cast<std::ptrdiff_t>(offset + 256));
    uint32_t seed = static_cast<uint32_t>(out[0]) | (static_cast<uint32_t>(out[1]) << 8) |
                    (static_cast<uint32_t>(out[2]) << 16) | (static_cast<uint32_t>(out[3]) << 24);
    int32_t remaining = 0;
    uint8_t key = 0;
    for (int32_t i = 0; i < 256; i++) {
        if (remaining == 0) {
            seed = seed * 214013u + 2531011u;
            key = static_cast<uint8_t>((seed >> 16) & 0x7FFF);
            seed = seed * 214013u + 2531011u;
            remaining = static_cast<int32_t>(((seed >> 16) & 0x7FFF) & 0x0F) + 1;
        }
        if (i >= 4) out[i] = static_cast<uint8_t>(out[i] ^ key);
        remaining--;
    }
    return out;
}

std::vector<uint8_t> HwpCrypto::decryptDistributionStream(const std::vector<uint8_t>& raw) {
    if (raw.size() < 4) throw HwpException(ErrorCode::CorruptFile, "ViewText stream is too short");
    uint32_t header = static_cast<uint32_t>(raw[0]) | (static_cast<uint32_t>(raw[1]) << 8) |
                      (static_cast<uint32_t>(raw[2]) << 16) | (static_cast<uint32_t>(raw[3]) << 24);
    size_t pos = 4;
    size_t size = header >> 20;
    if (size == 0xFFF) {
        if (raw.size() < 8) throw HwpException(ErrorCode::CorruptFile, "ViewText stream is too short");
        size = static_cast<uint32_t>(raw[4]) | (static_cast<uint32_t>(raw[5]) << 8) |
               (static_cast<uint32_t>(raw[6]) << 16) | (static_cast<uint32_t>(raw[7]) << 24);
        pos = 8;
    }
    if (static_cast<int32_t>(header & 0x3FF) != TAG_DISTRIBUTE_DOC_DATA || pos + size > raw.size()) {
        throw HwpException(ErrorCode::CorruptFile, "ViewText stream has no DISTRIBUTE_DOC_DATA record");
    }
    std::vector<uint8_t> decoded = decodeDistributeData(raw, pos);
    size_t keyAt = 4 + (decoded[0] & 0x0F);
    std::vector<uint8_t> key(decoded.begin() + static_cast<std::ptrdiff_t>(keyAt),
                             decoded.begin() + static_cast<std::ptrdiff_t>(keyAt + 16));
    return Aes::decryptEcb(key, raw, pos + size);
}

std::vector<uint8_t> HwpCrypto::hwp5PasswordKey(const std::string& password) {
    std::vector<uint8_t> input;
    uint8_t previous = 0xEC;
    for (char ch : password) {
        uint8_t b = static_cast<uint8_t>(ch);
        input.push_back(static_cast<uint8_t>((previous << 1) | (previous >> 7)));
        input.push_back(b);
        previous = b;
    }
    std::vector<uint8_t> digest = Sha::sha1(input);
    digest.resize(16);
    return digest;
}

std::vector<uint8_t> HwpCrypto::decryptHwp5Stream(const std::vector<uint8_t>& raw, const std::vector<uint8_t>& key) {
    Aes aes(key);
    uint8_t reg[16] = {0};
    std::vector<uint8_t> out(raw.size(), 0);
    for (size_t i = 0; i < raw.size(); i++) {
        uint8_t in = raw[i];
        uint8_t result = 0;
        for (int32_t bit = 7; bit >= 0; bit--) {
            uint8_t block[16];
            for (int32_t j = 0; j < 16; j++) block[j] = reg[j];
            aes.encryptBlock(block);
            int32_t inBit = (in >> bit) & 1;
            result = static_cast<uint8_t>(result | (((inBit ^ (block[0] >> 7)) & 1) << bit));
            // Shift the register left by one bit and feed the ciphertext bit in.
            for (int32_t j = 0; j < 15; j++) reg[j] = static_cast<uint8_t>((reg[j] << 1) | (reg[j + 1] >> 7));
            reg[15] = static_cast<uint8_t>((reg[15] << 1) | inBit);
        }
        out[i] = result;
    }
    return out;
}

} // namespace crypto
} // namespace hwpimg
