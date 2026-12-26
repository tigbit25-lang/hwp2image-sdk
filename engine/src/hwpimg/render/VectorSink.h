// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.render.VectorSink (interface)
//
// [한글] 벡터 PDF 로 보낼 그리기 명령.
//
// Receives what a Device draws as shapes, images and glyphs instead of pixels,
// for vector output such as PDF. Coordinates are HWPUNIT (1/7200 inch) from the
// top-left corner of the page, y downwards. Colours are ARGB.
#pragma once

#include "hwpimg/font/FontFace.h"
#include "hwpimg/raster/Bitmap.h"
#include "hwpimg/raster/Path.h"

#include <cstdint>
#include <vector>

namespace hwpimg {
namespace render {

class VectorSink {
public:
    virtual ~VectorSink() = default;

    /// Fills a path; fillRule is raster::Rasterizer::NONZERO or EVEN_ODD.
    virtual void fillPath(const raster::Path& path, int32_t fillRule, int32_t argb) = 0;
    /// Strokes a straight line `width` wide with butt ends. `dash` holds on/off lengths (empty: solid).
    virtual void strokeLine(double x1, double y1, double x2, double y2, double width, int32_t argb,
                            const std::vector<double>& dash) = 0;
    /// Draws the source rectangle (pixels) of an image into the destination box.
    virtual void drawImage(const raster::Bitmap& image, double sx, double sy, double sw, double sh, double x,
                           double y, double w, double h) = 0;
    /// Draws one glyph with its pen at (x, baseline); `size` is the em size. `codePoint` is the
    /// character it stands for (for text search and copy). `advance` is the room the layout gives
    /// the character (0 when unknown), so copied text gets no false spaces.
    virtual void drawGlyph(const font::FontFace& face, int32_t glyph, int32_t codePoint, double x, double baseline,
                           double size, double scaleX, double boldWidth, int32_t argb, double advance) = 0;
    /// Puts one glyph into the text layer only (not drawn), for a character drawn as a shape, so
    /// text search and copy still find it. Sinks without a text layer ignore it.
    /// [한글] 도형으로 그린 글자를 글자 층에만 넣는다(보이지 않음). 찾기·복사가 되게 한다.
    virtual void drawTextOnly(const font::FontFace& face, int32_t glyph, int32_t codePoint, double x, double baseline,
                              double size, double scaleX, double advance) {
        (void)face; (void)glyph; (void)codePoint; (void)x; (void)baseline; (void)size; (void)scaleX; (void)advance;
    }
    /// Intersects the clip with a rectangle (or with a path when `path` is given) until popClip().
    virtual void pushClip(double x, double y, double w, double h, const raster::Path* path) = 0;
    virtual void popClip() = 0;
};

} // namespace render
} // namespace hwpimg
