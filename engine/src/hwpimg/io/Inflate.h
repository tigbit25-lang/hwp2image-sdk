// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.io.Inflate
//
// [한글] Deflate 압축 풀기 (손상된 자료도 가능한 만큼).
//
// DEFLATE (RFC 1951) decoder written from the specification, so the engine
// needs no zlib. HWP 5.0 streams and HWPX (ZIP) entries use raw DEFLATE;
// PNG images embedded in documents use the zlib wrapper (RFC 1950).
#pragma once

#include <cstdint>
#include <vector>

namespace hwpimg {
namespace io {

class Inflate {
public:
    /// Decompresses a raw DEFLATE stream. `expectedSize` (if > 0) is a capacity hint.
    static std::vector<uint8_t> inflateRaw(const std::vector<uint8_t>& input, int32_t offset, int32_t length,
                                           int32_t expectedSize);
    static std::vector<uint8_t> inflateRaw(const std::vector<uint8_t>& input);

    /// Decompresses as much of a damaged raw DEFLATE stream as it can: the output up to the first
    /// error. `complete` tells whether the whole stream decoded.
    static std::vector<uint8_t> inflateRawSalvage(const std::vector<uint8_t>& input, bool& complete);
    static std::vector<uint8_t> inflateRawSalvage(const std::vector<uint8_t>& input, int32_t offset, int32_t length,
                                                  bool& complete);

    /// Decompresses a zlib stream (2-byte header + DEFLATE + Adler-32).
    static std::vector<uint8_t> inflateZlib(const std::vector<uint8_t>& input);

    /// Upper bound for decompressed output, protects against zip bombs (256 MiB).
    static const int32_t MAX_OUTPUT = 256 * 1024 * 1024;
};

} // namespace io
} // namespace hwpimg
