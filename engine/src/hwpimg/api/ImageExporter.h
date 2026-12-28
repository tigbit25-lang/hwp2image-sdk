// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.api.ImageExporter
//
// [한글] 그린 쪽 그림을 PNG/JPEG/TIFF/PDF 파일이나 버퍼로 저장한다.
//
// Turns rendered page bitmaps into PNG, JPEG, TIFF or PDF bytes.
// Single images: encode(). Multi-page TIFF/PDF: begin(), addPage() per page, finish().
#pragma once

#include "hwpimg/api/RenderOptions.h"
#include "hwpimg/codec/EncodedPage.h"
#include "hwpimg/raster/Bitmap.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace hwpimg {
namespace codec {
class TiffWriter;
class PdfWriter;
} // namespace codec

namespace api {

class ImageExporter {
public:
    explicit ImageExporter(const RenderOptions& options);
    ~ImageExporter();

    /// One page as a complete file of the configured format.
    static std::vector<uint8_t> encode(const raster::Bitmap& bmp, const RenderOptions& options);

    /// Multi-page output (TIFF or PDF only).
    void addPage(const raster::Bitmap& bmp) { append(encodePage(bmp)); }
    /// The two halves of addPage: encodePage may run on several threads at once, append adds the
    /// pages in the order of the calls.
    codec::EncodedPage encodePage(const raster::Bitmap& bmp) const;
    void append(const codec::EncodedPage& page);
    std::vector<uint8_t> finish();

private:
    RenderOptions options_;
    std::unique_ptr<codec::TiffWriter> tiff_;
    std::unique_ptr<codec::PdfWriter> pdf_;
};

} // namespace api
} // namespace hwpimg
