// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.font.TextPainter
//
// [한글] 글자 한 개를 글꼴 묶음으로 그린다.
//
// Measures and draws runs of text with a FontSet: one glyph per Unicode code
// point (surrogate pairs are combined), advances from hmtx, no kerning or
// shaping. Pen positions keep quarter-pixel precision.
#pragma once

#include "hwpimg/font/FontSet.h"
#include "hwpimg/font/GlyphCache.h"
#include "hwpimg/raster/Canvas.h"

#include <cstdint>
#include <string>

namespace hwpimg {
namespace font {

class TextPainter {
public:
    /// Advance of one code point in pixels. `scaleX` is the horizontal ratio (HWP 장평, 1.0 = 100%).
    static double advance(const FontSet& fonts, int32_t codePoint, double sizePx, double scaleX);

    /// Width of a string in pixels, `spacingPx` added after every character.
    static double measure(const FontSet& fonts, const std::u16string& text, double sizePx, double scaleX,
                          double spacingPx);

    /// Draws one code point with its pen at (x, baselineY). Returns its advance.
    /// Draws a check mark (mark 1) or a cross (mark 2) inside the pixel box (x, y, w, h).
    /// Control and zero-width characters that draw nothing and take no room.
    static bool isInvisible(int32_t codePoint);
    /// Check mark (1) or cross (2) inside the box at (x, y, w, h) as a filled outline.
    static raster::Path markPath(int32_t mark, double x, double y, double w, double h);
    /// Square outline of a boxed syllable whose pen is at (x, baseline); `em` is the font size.
    static raster::Path boxPath(double x, double baseline, double em, double scaleX);
    /// [한글] 도장 표시(FontSet::SEAL_MARK)의 원. / Circle outline of the seal mark.
    static raster::Path circlePath(double x, double baseline, double em, double scaleX);
    /// [한글] 작은 검은 삼각형 도형 (dir: 0 오른쪽, 1 왼쪽, 2 위, 3 아래). 글자 칸(adv) 가운데에 놓는다.
    /// Small black triangle pointing `dir`, centred in the advance `adv`.
    static raster::Path smallTrianglePath(int32_t dir, double x, double baseline, double em, double scaleX, double adv);
    /// Size factor and pen offsets of the syllable inside a boxed mark, as fractions of the em.
    static constexpr double BOXED_SCALE = 0.68;
    static constexpr double BOXED_RISE = 0.10;
    static void drawMark(raster::Canvas& canvas, int32_t mark, double x, double y, double w, double h, int32_t argb);

    static double drawCodePoint(raster::Canvas& canvas, GlyphCache& cache, const FontSet& fonts,
                                int32_t codePoint, double x, double baselineY, double sizePx,
                                double scaleX, int32_t argb);

    /// Draws a string; returns the pen x after the last character.
    static double drawText(raster::Canvas& canvas, GlyphCache& cache, const FontSet& fonts,
                           const std::u16string& text, double x, double baselineY, double sizePx,
                           double scaleX, double spacingPx, int32_t argb);

    /// Reads the code point at `index`, combining surrogate pairs; `units` receives 1 or 2.
    static int32_t codePointAt(const std::u16string& text, size_t index, int32_t& units);
};

} // namespace font
} // namespace hwpimg
