// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.codec.TiffDecoder
//
// [한글] TIFF 그림 읽기.
//
// TIFF decoder (first image): little/big endian, strips and tiles, no
// compression, LZW, PackBits and Deflate, horizontal predictor, bilevel,
// greyscale, palette, RGB(A) and CMYK, 1 to 16 bits per sample, chunky or
// planar data. CCITT fax and JPEG compression are not supported.
#pragma once

#include "hwpimg/raster/Bitmap.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace hwpimg {
namespace codec {

class TiffDecoder {
public:
    static bool isTiff(const std::vector<uint8_t>& data);
    static std::unique_ptr<raster::Bitmap> decode(const std::vector<uint8_t>& data);
};

} // namespace codec
} // namespace hwpimg
