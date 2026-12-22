// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.codec.ImageDecoder
//
// [한글] 그림 형식을 내용으로 판별해 알맞은 디코더로 읽는다.
//
// Picks the decoder from the file signature: PNG, JPEG, GIF, TIFF, PCX or BMP/DIB.
#pragma once

#include "hwpimg/raster/Bitmap.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace hwpimg {
namespace codec {

class ImageDecoder {
public:
    /// True when the data looks like a supported raster format.
    static bool canDecode(const std::vector<uint8_t>& data);
    /// Throws HwpException(UnsupportedFormat) for other formats (WMF, EMF, ...).
    static std::unique_ptr<raster::Bitmap> decode(const std::vector<uint8_t>& data);
};

} // namespace codec
} // namespace hwpimg
