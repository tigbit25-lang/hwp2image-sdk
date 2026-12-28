// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.codec.TiffWriter
//
// [한글] 여러 쪽 TIFF 저장 (LZW/PackBits 압축).
//
// Baseline TIFF 6.0 writer, little-endian, 8-bit RGB, one IFD per page.
// Compression: none, LZW (with horizontal predictor) or PackBits.
// Pages are encoded as they are added, so only one page bitmap is in memory.
#pragma once

#include "hwpimg/codec/ByteWriter.h"
#include "hwpimg/codec/EncodedPage.h"
#include "hwpimg/raster/Bitmap.h"

#include <cstdint>
#include <vector>

namespace hwpimg {
namespace codec {

class TiffWriter {
public:
    static const int32_t COMPRESSION_NONE = 0;
    static const int32_t COMPRESSION_LZW = 1;
    static const int32_t COMPRESSION_PACKBITS = 2;

    TiffWriter(int32_t compression, int32_t dpi);

    void addPage(const raster::Bitmap& bmp) { append(encodePage(bmp)); }
    /// Compresses a page without touching the file: may run on several threads at once.
    EncodedPage encodePage(const raster::Bitmap& bmp) const;
    /// Adds a compressed page to the file.
    void append(const EncodedPage& page);
    /// Finishes the file and returns its bytes (fills the PageNumber tags).
    std::vector<uint8_t> finish();

    static std::vector<uint8_t> lzw(const std::vector<uint8_t>& data);
    static std::vector<uint8_t> packBits(const std::vector<uint8_t>& data, int32_t rowBytes);

private:
    ByteWriter out_;
    int32_t compression_;
    int32_t dpi_;
    int32_t nextIfdLinkPos_;               // where the previous IFD stores the next-IFD offset
    std::vector<int32_t> pageNumberPos_;   // positions of PageNumber values to patch
};

} // namespace codec
} // namespace hwpimg
