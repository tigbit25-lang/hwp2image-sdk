// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.codec.PdfWriter
//
// [한글] 쪽 그림을 한 쪽씩 넣는 PDF 쓰기 (쪽 그림 PDF).
//
// PDF 1.4 writer that places one image per page, sized to the page at the given DPI.
// Images are stored losslessly (FlateDecode with PNG predictors) or as JPEG (DCTDecode).
// Pages are encoded as they are added. Vector text output is a later phase.
#pragma once

#include "hwpimg/codec/ByteWriter.h"
#include "hwpimg/codec/EncodedPage.h"
#include "hwpimg/raster/Bitmap.h"

#include <cstdint>
#include <string>
#include <vector>

namespace hwpimg {
namespace codec {

class PdfWriter {
public:
    /// jpegQuality <= 0 stores pages losslessly (Flate); 1..100 stores them as JPEG.
    PdfWriter(int32_t dpi, int32_t jpegQuality);

    void addPage(const raster::Bitmap& bmp) { append(encodePage(bmp)); }
    /// Compresses a page without touching the file: may run on several threads at once.
    EncodedPage encodePage(const raster::Bitmap& bmp) const;
    /// Adds a compressed page to the file.
    void append(const EncodedPage& page);
    std::vector<uint8_t> finish();

private:
    int32_t beginObject();
    void endObject();
    static std::string num(double v);

    ByteWriter out_;
    int32_t dpi_;
    int32_t jpegQuality_;
    std::vector<int64_t> offsets_;   // byte offset of object i+1
    std::vector<int32_t> pageIds_;
    int32_t pagesId_;
};

} // namespace codec
} // namespace hwpimg
