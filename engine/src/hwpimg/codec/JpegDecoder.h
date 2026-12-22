// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.codec.JpegDecoder
//
// JPEG decoder written from ITU-T T.81: baseline and extended sequential
// (8-bit) and progressive Huffman coding, any sampling factors, restart
// intervals, greyscale, YCbCr, and Adobe CMYK/YCCK. Arithmetic coding and
// 12-bit lossless modes are not supported.
#pragma once

#include "hwpimg/raster/Bitmap.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace hwpimg {
namespace codec {

class JpegDecoder {
public:
    static bool isJpeg(const std::vector<uint8_t>& data);
    static std::unique_ptr<raster::Bitmap> decode(const std::vector<uint8_t>& data);
};

} // namespace codec
} // namespace hwpimg
