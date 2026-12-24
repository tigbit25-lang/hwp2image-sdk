// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/codec/ImageDecoder.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/codec/BmpDecoder.h"
#include "hwpimg/codec/GifDecoder.h"
#include "hwpimg/codec/JpegDecoder.h"
#include "hwpimg/codec/PcxDecoder.h"
#include "hwpimg/codec/PngDecoder.h"
#include "hwpimg/codec/TiffDecoder.h"

namespace hwpimg {
namespace codec {

// [한글] 문서 속 그림 데이터가 지원하는 형식(PNG, JPEG, GIF, TIFF, PCX, BMP)인지 머리 바이트로 판별한다.
bool ImageDecoder::canDecode(const std::vector<uint8_t>& d) {
    return PngDecoder::isPng(d) || JpegDecoder::isJpeg(d) || GifDecoder::isGif(d) || TiffDecoder::isTiff(d) ||
           PcxDecoder::isPcx(d) || BmpDecoder::isBmp(d);
}

// [한글] 형식을 판별해 알맞은 디코더로 푼다. 어느 것도 아니면 UnsupportedFormat (그림 자리는 빈 칸으로 그려진다).
std::unique_ptr<raster::Bitmap> ImageDecoder::decode(const std::vector<uint8_t>& d) {
    if (PngDecoder::isPng(d)) return PngDecoder::decode(d);
    if (JpegDecoder::isJpeg(d)) return JpegDecoder::decode(d);
    if (GifDecoder::isGif(d)) return GifDecoder::decode(d);
    if (TiffDecoder::isTiff(d)) return TiffDecoder::decode(d);
    if (PcxDecoder::isPcx(d)) return PcxDecoder::decode(d);
    if (BmpDecoder::isBmp(d)) return BmpDecoder::decode(d);
    throw HwpException(ErrorCode::UnsupportedFormat, "Unsupported image format");
}

} // namespace codec
} // namespace hwpimg
