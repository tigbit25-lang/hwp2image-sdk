// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/io/Checksum.h"

#include <cstring>

namespace hwpimg {
namespace io {

namespace {
// [한글] CRC-32 (다항식 0xEDB88320) 바이트별 표. 처음 쓸 때 한 번 만든다.
struct CrcTable {
    int64_t v[256];
    CrcTable() {
        for (int32_t n = 0; n < 256; n++) {
            int64_t c = n;
            for (int32_t k = 0; k < 8; k++) {
                c = (c & 1) != 0 ? (0xEDB88320LL ^ (c >> 1)) : (c >> 1);
            }
            v[n] = c;
        }
    }
};
const CrcTable CRC_TABLE;
} // namespace

// [한글] data[offset, offset+length) 의 CRC-32 (ZIP, PNG 청크에서 씀).
// previous 에 앞 구간의 결과를 넘기면 이어서 계산한다 (처음은 0). 결과는 0..2^32-1 을 int64 로.
int64_t Checksum::crc32(const std::vector<uint8_t>& data, int32_t offset, int32_t length, int64_t previous) {
    int64_t c = previous ^ 0xFFFFFFFFLL;
    for (int32_t i = 0; i < length; i++) {
        c = CRC_TABLE.v[(c ^ (data[offset + i] & 0xFF)) & 0xFF] ^ (c >> 8);
    }
    return c ^ 0xFFFFFFFFLL;
}

// [한글] zlib 스트림 끝에 붙는 Adler-32 검사값 (PNG 의 zlib 압축, PDF Flate 에서 씀).
int64_t Checksum::adler32(const std::vector<uint8_t>& data, int32_t offset, int32_t length) {
    int64_t a = 1;
    int64_t b = 0;
    const int32_t NMAX = 5552; // largest n such that sums fit before the modulo
    int32_t i = 0;
    while (i < length) {
        int32_t end = i + NMAX < length ? i + NMAX : length;
        // [한글] 16바이트씩 묶어 더한다: b 는 a 의 누적합이므로 묶음 안의 바이트마다 남은 개수만큼 곱해 더하면 같다.
        // 모두 0인 묶음(빈 종이)은 a 가 그대로이므로 b 만 늘린다.
        static const uint8_t ZEROS[16] = {0};
        const uint8_t* bytes = data.data() + offset;
        for (; i + 16 <= end; i += 16) {
            if (std::memcmp(bytes + i, ZEROS, 16) == 0) {
                b += 16 * a;
                continue;
            }
            int32_t sum = 0;
            int32_t weighted = 0;
            for (int32_t j = 0; j < 16; j++) {
                int32_t v = bytes[i + j] & 0xFF;
                sum += v;
                weighted += (16 - j) * v;
            }
            b += 16 * a + weighted;
            a += sum;
        }
        for (; i < end; i++) {
            a += data[offset + i] & 0xFF;
            b += a;
        }
        a %= 65521;
        b %= 65521;
    }
    return (b << 16) | a;
}

} // namespace io
} // namespace hwpimg
