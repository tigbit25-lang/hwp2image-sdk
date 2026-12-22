// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/raster/Bitmap.h"

#include "hwpimg/HwpException.h"

namespace hwpimg {
namespace raster {

Bitmap::Bitmap(int32_t width, int32_t height, int32_t fillArgb) : width_(width), height_(height) {
    if (width <= 0 || height <= 0 || static_cast<int64_t>(width) * height > MAX_PIXELS) {
        throw HwpException(ErrorCode::InvalidArgument, "Bitmap size out of range");
    }
    pixels_.assign(static_cast<size_t>(width) * height, fillArgb);
}

bool Bitmap::isOpaque() const {
    for (int32_t p : pixels_) {
        if (((p >> 24) & 0xFF) != 0xFF) return false;
    }
    return true;
}

} // namespace raster
} // namespace hwpimg
