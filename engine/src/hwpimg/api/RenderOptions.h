// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.api.RenderOptions, hwpimg.api.ImageFormat
//
// [한글] 변환 옵션(형식, DPI, JPEG 품질, TIFF 압축, 배경색, 벡터 PDF 여부).
#pragma once

#include <cstdint>

namespace hwpimg {
namespace api {

enum class ImageFormat : int32_t { Png = 0, Jpeg = 1, Tiff = 2, Pdf = 3 };

struct RenderOptions {
    ImageFormat format = ImageFormat::Png;
    int32_t dpi = 96;
    int32_t jpegQuality = 90;
    int32_t tiffCompression = 1;   // 0 none, 1 LZW, 2 PackBits
    int32_t background = -1;       // ARGB, default opaque white
    bool vectorPdf = false;        // PDF: text, lines and shapes as vectors instead of page pictures

    /// Throws HwpException(InvalidArgument) when a value is out of range.
    void validate() const;
};

} // namespace api
} // namespace hwpimg
