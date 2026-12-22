// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.codec.JpegDecoder
//
// [한글] JPEG 그림 읽기 (기본/점진, CMYK 포함).
//
// JPEG decoder written from ITU-T T.81: baseline and extended sequential
// (8-bit) and progressive Huffman coding, any sampling factors, restart
// intervals, greyscale, YCbCr, and Adobe CMYK/YCCK. Arithmetic coding and
// 12-bit lossless modes are not supported.
#pragma once

#include "hwpimg/raster/Bitmap.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace hwpimg {
namespace codec {

class JpegDecoder {
public:
    static bool isJpeg(const std::vector<uint8_t>& data);
    static std::unique_ptr<raster::Bitmap> decode(const std::vector<uint8_t>& data);

    /// PDF colour space ("/DeviceGray" or "/DeviceRGB") under which a PDF reader's DCTDecode
    /// filter shows this file exactly as decode() does, or an empty string when the file
    /// must be re-encoded instead (CMYK, 12-bit, or colour-transform flags a reader reads
    /// differently).
    static std::string pdfColorSpace(const std::vector<uint8_t>& data);
};

} // namespace codec
} // namespace hwpimg
