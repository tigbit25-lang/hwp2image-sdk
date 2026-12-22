// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.io.Deflate
//
// [한글] Deflate 압축.
//
// DEFLATE (RFC 1951) compressor written from the specification: LZ77 with hash
// chains and per-block dynamic Huffman codes (stored blocks when that is smaller).
// Used by the PNG, TIFF-free paths and PDF FlateDecode streams.
#pragma once

#include <cstdint>
#include <vector>

namespace hwpimg {
namespace io {

class Deflate {
public:
    /// level 1 (fast) .. 9 (best). 6 is a good default.
    static std::vector<uint8_t> deflateRaw(const std::vector<uint8_t>& input, int32_t level);

    /// zlib stream (RFC 1950): header + DEFLATE + Adler-32.
    static std::vector<uint8_t> deflateZlib(const std::vector<uint8_t>& input, int32_t level);
};

} // namespace io
} // namespace hwpimg
