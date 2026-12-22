// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.codec.PngEncoder
//
// [한글] PNG 저장.
//
// PNG writer (ISO/IEC 15948): 8-bit RGB, or RGBA when the bitmap has transparency.
// Each row gets the adaptive filter with the smallest sum of absolute values.
#pragma once

#include "hwpimg/raster/Bitmap.h"

#include <cstdint>
#include <vector>

namespace hwpimg {
namespace codec {

class PngEncoder {
public:
    static std::vector<uint8_t> encode(const raster::Bitmap& bmp, int32_t dpi);

    /// Rows as filter-type byte + filtered samples (PNG / PDF predictor 15 layout).
    static std::vector<uint8_t> filterRows(const raster::Bitmap& bmp, bool withAlpha);
};

} // namespace codec
} // namespace hwpimg
