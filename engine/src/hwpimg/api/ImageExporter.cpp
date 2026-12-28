// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/api/ImageExporter.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/codec/JpegEncoder.h"
#include "hwpimg/codec/PdfWriter.h"
#include "hwpimg/codec/PngEncoder.h"
#include "hwpimg/codec/TiffWriter.h"

namespace hwpimg {
namespace api {

// [한글] 출력 옵션 검사: dpi 1~1200, JPEG 품질 1~100, TIFF 압축 0~2, 형식 0~3 (PNG/JPEG/TIFF/PDF). 틀리면 InvalidArgument.
void RenderOptions::validate() const {
    if (dpi < 1 || dpi > 1200) throw HwpException(ErrorCode::InvalidArgument, "dpi must be 1..1200");
    if (jpegQuality < 1 || jpegQuality > 100) throw HwpException(ErrorCode::InvalidArgument, "jpegQuality must be 1..100");
    if (tiffCompression < 0 || tiffCompression > 2) {
        throw HwpException(ErrorCode::InvalidArgument, "tiffCompression must be 0 (none), 1 (LZW) or 2 (PackBits)");
    }
    int32_t f = static_cast<int32_t>(format);
    if (f < 0 || f > 3) throw HwpException(ErrorCode::InvalidArgument, "format must be 0..3");
}

// [한글] 여러 쪽 출력기 (TIFF 또는 쪽 그림 PDF). 다른 형식이면 InvalidArgument.
ImageExporter::ImageExporter(const RenderOptions& options) : options_(options) {
    options_.validate();
    if (options_.format == ImageFormat::Tiff) {
        tiff_.reset(new codec::TiffWriter(options_.tiffCompression, options_.dpi));
    } else if (options_.format == ImageFormat::Pdf) {
        pdf_.reset(new codec::PdfWriter(options_.dpi, 0));
    } else {
        throw HwpException(ErrorCode::InvalidArgument, "Multi-page output supports only TIFF and PDF");
    }
}

ImageExporter::~ImageExporter() = default;

// [한글] 비트맵 한 장을 옵션 형식의 파일 바이트로. PDF 는 무손실(Flate) 쪽 그림 PDF.
std::vector<uint8_t> ImageExporter::encode(const raster::Bitmap& bmp, const RenderOptions& options) {
    options.validate();
    switch (options.format) {
    case ImageFormat::Png:
        return codec::PngEncoder::encode(bmp, options.dpi);
    case ImageFormat::Jpeg:
        return codec::JpegEncoder::encode(bmp, options.jpegQuality, options.dpi);
    case ImageFormat::Tiff: {
        codec::TiffWriter w(options.tiffCompression, options.dpi);
        w.addPage(bmp);
        return w.finish();
    }
    default: {
        codec::PdfWriter w(options.dpi, 0);
        w.addPage(bmp);
        return w.finish();
    }
    }
}

// [한글] 쪽을 압축만 한다 (여러 스레드에서 함께 불러도 됨).
codec::EncodedPage ImageExporter::encodePage(const raster::Bitmap& bmp) const {
    return tiff_ ? tiff_->encodePage(bmp) : pdf_->encodePage(bmp);
}

// [한글] 압축한 쪽을 덧붙인다.
void ImageExporter::append(const codec::EncodedPage& page) {
    if (tiff_) tiff_->append(page);
    else pdf_->append(page);
}

// [한글] 파일 바이트를 마무리해 돌려준다 (쪽이 없으면 InvalidArgument).
std::vector<uint8_t> ImageExporter::finish() {
    return tiff_ ? tiff_->finish() : pdf_->finish();
}

} // namespace api
} // namespace hwpimg
