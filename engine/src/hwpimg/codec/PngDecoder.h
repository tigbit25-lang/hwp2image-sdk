// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.codec.PngDecoder
//
// [한글] PNG 그림 읽기.
//
// PNG decoder written from the PNG specification: all colour types and bit
// depths, palettes, tRNS transparency and Adam7 interlacing. 16-bit samples
// are reduced to 8 bits. Ancillary chunks (gamma, colour profiles) are ignored.
#pragma once

#include "hwpimg/raster/Bitmap.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace hwpimg {
namespace codec {

class PngDecoder {
public:
    static bool isPng(const std::vector<uint8_t>& data);
    static std::unique_ptr<raster::Bitmap> decode(const std::vector<uint8_t>& data);
};

} // namespace codec
} // namespace hwpimg
