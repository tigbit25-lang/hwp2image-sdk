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
// [한글] 배포용 문서와 암호 HWP 5.0 풀기. 배포용 문서의 ViewText 스트림은 이 태그의 레코드로 시작한다.
const int32_t TAG_DISTRIBUTE_DOC_DATA = 0x10 + 12;
}

// [한글] DISTRIBUTE_DOC_DATA 레코드 256바이트를 푼다: 앞 4바이트를 씨앗으로 MS C rand() 와 같은 선형 합동 생성기를 돌려
// 키 바이트와 반복 길이를 번갈아 얻고, 4번째 바이트부터 XOR 한다. 결과의 일부가 AES 키가 된다.
// 오류: 256바이트보다 짧으면 CorruptFile.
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

// [한글] 배포용 문서의 ViewText/SectionN 스트림을 푼다: 맨 앞 레코드에서 AES-128 키(16바이트, 위치는 첫 바이트의 하위 4비트로 정해짐)를 꺼내
// 레코드 뒤의 나머지를 AES-ECB 로 복호화한다. 결과는 Deflate 압축된 일반 본문 스트림이다.
// 오류: 레코드가 없거나 짧으면 CorruptFile.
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

// [한글] 암호 HWP 5.0 의 키: 암호 글자마다 '앞 글자를 1비트 회전한 값, 글자' 두 바이트를 이어(처음 앞 글자는 0xEC)
// SHA-1 을 구하고 앞 16바이트를 AES-128 키로 쓴다.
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

// [한글] 암호 HWP 5.0 스트림을 푼다: AES 를 1비트 CFB 모드로 쓴다. 비트마다 레지스터를 암호화한 첫 비트와 XOR 하고,
// 레지스터는 1비트 왼쪽으로 밀며 암호문 비트를 넣는다 (느리지만 한컴 방식과 같아야 한다).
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
