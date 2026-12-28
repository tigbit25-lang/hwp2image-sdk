// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/codec/PdfWriter.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/codec/JpegEncoder.h"
#include "hwpimg/codec/PngEncoder.h"
#include "hwpimg/io/Deflate.h"

#include <cstdio>

namespace hwpimg {
namespace codec {

// [한글] 쪽 그림 PDF 저장기: 쪽마다 비트맵 한 장을 이미지로 넣는다.
// jpegQuality 가 0보다 크면 JPEG(DCTDecode), 0이면 무손실 Flate(PNG 예측기)로 넣는다. dpi 로 쪽 크기를 정한다.
PdfWriter::PdfWriter(int32_t dpi, int32_t jpegQuality)
    : dpi_(dpi > 0 ? dpi : 96), jpegQuality_(jpegQuality), pagesId_(0) {
    out_.ascii("%PDF-1.4\n");
    // Binary marker so transfer tools treat the file as binary.
    out_.u8('%');
    out_.u8(0xE2);
    out_.u8(0xE3);
    out_.u8(0xCF);
    out_.u8(0xD3);
    out_.u8('\n');
    // Reserve object 1 for /Pages; it is written in finish() once all kids are known.
    offsets_.push_back(0);
    pagesId_ = 1;
}

// [한글] PDF 숫자 문자열 (소수 둘째 자리까지, 끝의 0 제거).
std::string PdfWriter::num(double v) {
    char buf[32];
    std::snprintf(buf, sizeof(buf), "%.4f", v);
    std::string s = buf;
    while (!s.empty() && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
    return s;
}

// [한글] 새 간접 객체를 시작하고 xref 에 쓸 위치를 기록한다. 객체 번호를 돌려준다.
int32_t PdfWriter::beginObject() {
    offsets_.push_back(out_.size());
    int32_t id = static_cast<int32_t>(offsets_.size());
    out_.ascii(std::to_string(id) + " 0 obj\n");
    return id;
}

// [한글] 'endobj' 를 쓴다.
void PdfWriter::endObject() {
    out_.ascii("\nendobj\n");
}

// [한글] 쪽 그림 하나를 압축한다 (JPEG 또는 무손실 Flate). 파일에는 아직 쓰지 않는다.
EncodedPage PdfWriter::encodePage(const raster::Bitmap& bmp) const {
    EncodedPage page;
    page.width = bmp.width();
    page.height = bmp.height();
    if (jpegQuality_ > 0) {
        page.parts.push_back(JpegEncoder::encode(bmp, jpegQuality_, dpi_));
    } else if (bmp.isOpaque()) {
        page.parts.push_back(io::Deflate::deflateZlib(PngEncoder::filterRows(bmp, false), 6));
    } else {
        raster::Bitmap opaque(bmp.width(), bmp.height(), -1);
        const std::vector<int32_t>& src = bmp.pixels();
        std::vector<int32_t>& dst = opaque.pixels();
        for (size_t i = 0; i < src.size(); i++) {  // over white paper
            int32_t p = src[i];
            int32_t a = (p >> 24) & 0xFF;
            int32_t r = (((p >> 16) & 0xFF) * a + 255 * (255 - a) + 127) / 255;
            int32_t g = (((p >> 8) & 0xFF) * a + 255 * (255 - a) + 127) / 255;
            int32_t b = ((p & 0xFF) * a + 255 * (255 - a) + 127) / 255;
            dst[i] = raster::Bitmap::argb(255, r, g, b);
        }
        page.parts.push_back(io::Deflate::deflateZlib(PngEncoder::filterRows(opaque, false), 6));
    }
    return page;
}

// [한글] 압축한 쪽 하나를 파일에 붙인다: 이미지 XObject, 그것을 쪽 크기로 그리는 내용 스트림, 쪽 객체를 쓴다. 쪽 크기(pt) = 화소 수 x 72 / dpi.
void PdfWriter::append(const EncodedPage& page) {
    int32_t w = page.width;
    int32_t h = page.height;
    double pw = w * 72.0 / dpi_;
    double ph = h * 72.0 / dpi_;

    // Image XObject
    const std::vector<uint8_t>& data = page.parts[0];
    std::string filter = jpegQuality_ > 0 ? "/Filter /DCTDecode"
                                          : "/Filter /FlateDecode /DecodeParms << /Predictor 15 /Colors 3 /BitsPerComponent 8 /Columns " +
                                                std::to_string(w) + " >>";
    int32_t imageId = beginObject();
    out_.ascii("<< /Type /XObject /Subtype /Image /Width " + std::to_string(w) + " /Height " + std::to_string(h) +
               " /ColorSpace /DeviceRGB /BitsPerComponent 8 " + filter + " /Length " +
               std::to_string(data.size()) + " >>\nstream\n");
    out_.bytes(data);
    out_.ascii("\nendstream");
    endObject();

    // Content stream
    std::string content = "q " + num(pw) + " 0 0 " + num(ph) + " 0 0 cm /Im0 Do Q";
    int32_t contentId = beginObject();
    out_.ascii("<< /Length " + std::to_string(content.size()) + " >>\nstream\n" + content + "\nendstream");
    endObject();

    int32_t pageId = beginObject();
    out_.ascii("<< /Type /Page /Parent " + std::to_string(pagesId_) + " 0 R /MediaBox [0 0 " + num(pw) + " " +
               num(ph) + "] /Resources << /XObject << /Im0 " + std::to_string(imageId) +
               " 0 R >> >> /Contents " + std::to_string(contentId) + " 0 R >>");
    endObject();
    pageIds_.push_back(pageId);
}

// [한글] 쪽 트리(객체 1), 카탈로그, xref 표, trailer 를 쓰고 파일 바이트를 돌려준다. 쪽이 없으면 InvalidArgument.
std::vector<uint8_t> PdfWriter::finish() {
    if (pageIds_.empty()) {
        throw HwpException(ErrorCode::InvalidArgument, "PDF needs at least one page");
    }
    // Object 1: page tree
    offsets_[0] = out_.size();
    std::string kids;
    for (int32_t id : pageIds_) kids += std::to_string(id) + " 0 R ";
    out_.ascii("1 0 obj\n<< /Type /Pages /Kids [" + kids + "] /Count " + std::to_string(pageIds_.size()) + " >>");
    endObject();

    int32_t infoId = beginObject();
    out_.ascii("<< /Producer (hwpimg) >>");
    endObject();
    int32_t catalogId = beginObject();
    out_.ascii("<< /Type /Catalog /Pages 1 0 R >>");
    endObject();

    int64_t xref = out_.size();
    out_.ascii("xref\n0 " + std::to_string(offsets_.size() + 1) + "\n0000000000 65535 f \n");
    for (int64_t off : offsets_) {
        char line[24];
        std::snprintf(line, sizeof(line), "%010lld 00000 n \n", static_cast<long long>(off));
        out_.ascii(line);
    }
    out_.ascii("trailer\n<< /Size " + std::to_string(offsets_.size() + 1) + " /Root " + std::to_string(catalogId) +
               " 0 R /Info " + std::to_string(infoId) + " 0 R >>\nstartxref\n" + std::to_string(xref) + "\n%%EOF\n");
    return out_.take();
}

} // namespace codec
} // namespace hwpimg
