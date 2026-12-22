// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.codec.JpegEncoder
//
// [한글] JPEG 저장.
//
// Baseline JPEG (ITU-T T.81) with JFIF header, standard Huffman tables (Annex K)
// and IJG-style quality scaling. Chroma is subsampled 2x2 below quality 90 and
// kept at full resolution from 90 up, which keeps small text sharp.
#pragma once

#include "hwpimg/raster/Bitmap.h"

#include <cstdint>
#include <vector>

namespace hwpimg {
namespace codec {

class JpegEncoder {
public:
    /// quality 1..100. Transparent pixels are composited over white.
    static std::vector<uint8_t> encode(const raster::Bitmap& bmp, int32_t quality, int32_t dpi);
};

} // namespace codec
} // namespace hwpimg
