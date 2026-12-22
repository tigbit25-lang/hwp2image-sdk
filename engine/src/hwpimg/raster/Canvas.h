// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.raster.Canvas
//
// [한글] 비트맵에 선/도형/그림을 그린다.
//
// Drawing surface over a Bitmap: fills paths, rectangles, lines and coverage
// masks with a solid ARGB colour using source-over compositing.
#pragma once

#include "hwpimg/raster/AlphaMask.h"
#include "hwpimg/raster/Bitmap.h"
#include "hwpimg/raster/Path.h"

#include <cstdint>

namespace hwpimg {
namespace raster {

class Canvas {
public:
    explicit Canvas(Bitmap& target);

    Bitmap& bitmap() { return target_; }
    int32_t width() const { return target_.width(); }
    int32_t height() const { return target_.height(); }

    void fillPath(const Path& path, int32_t fillRule, int32_t argb);
    void fillRect(double x, double y, double w, double h, int32_t argb);
    /// Straight line of the given width with butt ends.
    void drawLine(double x0, double y0, double x1, double y1, double width, int32_t argb);
    /// Composites `argb` through the coverage mask placed at mask.x(), mask.y().
    void fillMask(const AlphaMask& mask, int32_t argb);
    /// Same, with the mask shifted by (offsetX, offsetY).
    void fillMaskAt(const AlphaMask& mask, int32_t offsetX, int32_t offsetY, int32_t argb);

    /// Blends one pixel: coverage 0..255 scales the colour's alpha. Ignores the clip.
    void blendPixel(int32_t x, int32_t y, int32_t argb, int32_t coverage);

    /// Draws src[sx, sy, sw, sh] (source pixels) scaled into the destination
    /// rectangle (device pixels): bilinear when enlarging, box filter when reducing.
    void drawBitmap(const Bitmap& src, double sx, double sy, double sw, double sh,
                    double dx, double dy, double dw, double dh);

    /// Restricts drawing to [x0, x1) x [y0, y1) (intersected with the bitmap).
    void setClip(int32_t x0, int32_t y0, int32_t x1, int32_t y1);
    void resetClip();
    int32_t clipX0() const { return clipX0_; }
    int32_t clipY0() const { return clipY0_; }
    int32_t clipX1() const { return clipX1_; }
    int32_t clipY1() const { return clipY1_; }

private:
    Bitmap& target_;
    int32_t clipX0_;
    int32_t clipY0_;
    int32_t clipX1_;
    int32_t clipY1_;
};

} // namespace raster
} // namespace hwpimg
