// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.codec.BmpDecoder
//
// [한글] BMP 그림 읽기.
//
// Windows bitmap decoder: OS/2 and Windows headers, 1/4/8/16/24/32 bits per
// pixel, RLE4/RLE8 and BITFIELDS, bottom-up and top-down rows. Accepts a file
// with or without the 14-byte BITMAPFILEHEADER (packed DIB).
#pragma once

#include "hwpimg/raster/Bitmap.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace hwpimg {
namespace codec {

class BmpDecoder {
public:
    static bool isBmp(const std::vector<uint8_t>& data);
    static std::unique_ptr<raster::Bitmap> decode(const std::vector<uint8_t>& data);
};

} // namespace codec
} // namespace hwpimg
