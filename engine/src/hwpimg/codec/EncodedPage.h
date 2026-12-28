// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.codec.EncodedPage
//
// [한글] 압축까지 끝났지만 아직 파일에 붙이지 않은 쪽 하나.
//
// A page compressed for a multi-page file but not yet placed in it. Compressing does not depend
// on the other pages, so several pages can be compressed at once and then appended in order.
#pragma once

#include <cstdint>
#include <vector>

namespace hwpimg {
namespace codec {

struct EncodedPage {
    int32_t width = 0;
    int32_t height = 0;
    int32_t rowsPerPart = 0;                   // TIFF: rows in each strip
    std::vector<std::vector<uint8_t>> parts;   // TIFF: the strips; PDF: one image stream
};

} // namespace codec
} // namespace hwpimg
