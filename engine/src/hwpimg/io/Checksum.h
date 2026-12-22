// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.io.Checksum
//
// [한글] CRC32/Adler32.
#pragma once

#include <cstdint>
#include <vector>

namespace hwpimg {
namespace io {

class Checksum {
public:
    /// CRC-32 (ISO-HDLC, as used by PNG and ZIP). Pass the previous value to continue a running CRC.
    static int64_t crc32(const std::vector<uint8_t>& data, int32_t offset, int32_t length, int64_t previous);
    /// Adler-32 (zlib).
    static int64_t adler32(const std::vector<uint8_t>& data, int32_t offset, int32_t length);
};

} // namespace io
} // namespace hwpimg
