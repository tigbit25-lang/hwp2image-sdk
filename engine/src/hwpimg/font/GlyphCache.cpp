// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/font/GlyphCache.h"

#include "hwpimg/raster/Rasterizer.h"

#include <cmath>

namespace hwpimg {
namespace font {

namespace {
// [한글] 글리프 캐시: 글리프를 크기별 알파 마스크로 래스터화해 둔다. 가짜 기울임(약 12도)과 가짜 굵게(em 의 3.5%) 값.
const double ITALIC_SHEAR = 0.21;      // about 12 degrees
const double BOLD_STRENGTH = 0.035;    // fraction of the em
const int32_t CLIP = 1 << 24;
}

// [한글] 가짜 굵게로 늘어나는 폭 (화소).
double GlyphCache::syntheticBoldAdvance(double sizePx) {
    return sizePx * BOLD_STRENGTH;
}

// [한글] 글리프 외곽선을 화소 크기·장평·기울임으로 변환한 패스 (y 는 아래로). 가짜 굵게면 옆으로 민 사본과 합친다.
raster::Path GlyphCache::glyphPath(const FontFace& face, int32_t glyph, double sizePx, double scaleX,
                                   double offsetX) {
    raster::Path outline;
    face.font().appendOutline(glyph, outline);
    double s = sizePx / face.font().unitsPerEm();
    double shear = face.syntheticItalic() ? ITALIC_SHEAR * s : 0.0;
    // x' = s*scaleX*x + shear*y + offsetX ; y' = -s*y
    raster::Path p = outline.transformed(s * scaleX, 0, shear, -s, offsetX, 0);
    if (!face.syntheticBold()) return p;
    // Union with a horizontally shifted copy (nonzero fill keeps it solid).
    raster::Path shifted = outline.transformed(s * scaleX, 0, shear, -s, offsetX + syntheticBoldAdvance(sizePx), 0);
    p.append(shifted);
    return p;
}

// [한글] (글꼴, 글리프, 크기, 장평, 소수점 위치) 로 캐시된 마스크. 없으면 만들어 넣는다 (스레드 안전).
std::shared_ptr<const raster::AlphaMask> GlyphCache::get(const FontFace& face, int32_t glyph, double sizePx,
                                                         double scaleX, int32_t subpixel) {
    int64_t sizeQ = static_cast<int64_t>(std::lround(sizePx * 16)) & 0x3FFFF;          // 18 bits
    int64_t scaleQ = static_cast<int64_t>(std::lround(scaleX * 100)) & 0x3FF;          // 10 bits
    int64_t key = (static_cast<int64_t>(face.id() & 0xFFF) << 48) | (static_cast<int64_t>(glyph & 0xFFFF) << 32)
        | (sizeQ << 14) | (scaleQ << 4) | ((subpixel & 3) << 2)
        | (face.syntheticBold() ? 2 : 0) | (face.syntheticItalic() ? 1 : 0);
    {
        std::lock_guard<std::mutex> guard(lock_);
        auto it = map_.find(key);
        if (it != map_.end()) return it->second;
    }
    raster::Path path = glyphPath(face, glyph, sizePx, scaleX,
                                  static_cast<double>(subpixel) / SUBPIXEL_STEPS);
    std::shared_ptr<const raster::AlphaMask> mask = std::make_shared<raster::AlphaMask>(
        raster::Rasterizer::fill(path, raster::Rasterizer::NONZERO, -CLIP, -CLIP, CLIP, CLIP));
    std::lock_guard<std::mutex> guard(lock_);
    int64_t size = static_cast<int64_t>(mask->width()) * mask->height() + 64;
    if (bytes_ + size > MAX_BYTES) {
        map_.clear();
        bytes_ = 0;
    }
    map_[key] = mask;
    bytes_ += size;
    return mask;
}

} // namespace font
} // namespace hwpimg
