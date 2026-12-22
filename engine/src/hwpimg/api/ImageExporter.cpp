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

void RenderOptions::validate() const {
    if (dpi < 1 || dpi > 1200) throw HwpException(ErrorCode::InvalidArgument, "dpi must be 1..1200");
    if (jpegQuality < 1 || jpegQuality > 100) throw HwpException(ErrorCode::InvalidArgument, "jpegQuality must be 1..100");
    if (tiffCompression < 0 || tiffCompression > 2) {
        throw HwpException(ErrorCode::InvalidArgument, "tiffCompression must be 0 (none), 1 (LZW) or 2 (PackBits)");
    }
    int32_t f = static_cast<int32_t>(format);
    if (f < 0 || f > 3) throw HwpException(ErrorCode::InvalidArgument, "format must be 0..3");
}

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

void ImageExporter::addPage(const raster::Bitmap& bmp) {
    if (tiff_) tiff_->addPage(bmp);
    else pdf_->addPage(bmp);
}

std::vector<uint8_t> ImageExporter::finish() {
    return tiff_ ? tiff_->finish() : pdf_->finish();
}

} // namespace api
} // namespace hwpimg
