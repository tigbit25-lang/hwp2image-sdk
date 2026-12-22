// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/io/Checksum.h"

namespace hwpimg {
namespace io {

namespace {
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

int64_t Checksum::crc32(const std::vector<uint8_t>& data, int32_t offset, int32_t length, int64_t previous) {
    int64_t c = previous ^ 0xFFFFFFFFLL;
    for (int32_t i = 0; i < length; i++) {
        c = CRC_TABLE.v[(c ^ (data[offset + i] & 0xFF)) & 0xFF] ^ (c >> 8);
    }
    return c ^ 0xFFFFFFFFLL;
}

int64_t Checksum::adler32(const std::vector<uint8_t>& data, int32_t offset, int32_t length) {
    int64_t a = 1;
    int64_t b = 0;
    const int32_t NMAX = 5552; // largest n such that sums fit before the modulo
    int32_t i = 0;
    while (i < length) {
        int32_t end = i + NMAX < length ? i + NMAX : length;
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
