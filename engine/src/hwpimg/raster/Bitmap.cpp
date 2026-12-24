// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/raster/Bitmap.h"

#include "hwpimg/HwpException.h"

namespace hwpimg {
namespace raster {

// [한글] width x height 크기의 32비트 ARGB 비트맵을 만들고 fillArgb 색으로 채운다 (쪽 그림의 바탕).
Bitmap::Bitmap(int32_t width, int32_t height, int32_t fillArgb) : width_(width), height_(height) {
    if (width <= 0 || height <= 0 || static_cast<int64_t>(width) * height > MAX_PIXELS) {
        throw HwpException(ErrorCode::InvalidArgument, "Bitmap size out of range");
    }
    pixels_.assign(static_cast<size_t>(width) * height, fillArgb);
}

// [한글] 모든 화소의 알파가 255 인지 (PNG 를 알파 없이 저장할지 정할 때 씀).
bool Bitmap::isOpaque() const {
    for (int32_t p : pixels_) {
        if (((p >> 24) & 0xFF) != 0xFF) return false;
    }
    return true;
}

} // namespace raster
} // namespace hwpimg
