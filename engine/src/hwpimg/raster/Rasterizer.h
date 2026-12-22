// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.raster.Rasterizer
//
// [한글] 경로를 안티에일리어싱으로 칠한다.
//
// Anti-aliased scanline rasterizer. Curves are flattened into line segments;
// each segment adds its exact signed area to an accumulation buffer, and a
// running sum along every row yields the coverage of each pixel (the
// "signed area accumulation" technique also used by font-rs). Works for any
// path, including overlapping contours.
#pragma once

#include "hwpimg/raster/AlphaMask.h"
#include "hwpimg/raster/Path.h"

#include <cstdint>
#include <vector>

namespace hwpimg {
namespace raster {

class Rasterizer {
public:
    static constexpr int32_t NONZERO = 0;
    static constexpr int32_t EVEN_ODD = 1;

    /// Fills `path` (device pixel coordinates) clipped to [clipX0, clipX1) x [clipY0, clipY1).
    /// Returns an empty mask when nothing is visible.
    static AlphaMask fill(const Path& path, int32_t fillRule,
                          int32_t clipX0, int32_t clipY0, int32_t clipX1, int32_t clipY1);

    /// Largest mask the rasterizer allocates (pixels).
    static constexpr int64_t MAX_MASK_PIXELS = 64LL * 1024 * 1024;

private:
    Rasterizer(int32_t originX, int32_t originY, int32_t width, int32_t height);

    void addPath(const Path& path);
    void line(double x0, double y0, double x1, double y1);
    void quad(double x0, double y0, double cx, double cy, double x1, double y1);
    void cubic(double x0, double y0, double c1x, double c1y, double c2x, double c2y, double x1, double y1);
    AlphaMask toMask(int32_t fillRule) const;

    int32_t originX_;
    int32_t originY_;
    int32_t width_;
    int32_t height_;
    int32_t stride_;
    std::vector<float> acc_;
};

} // namespace raster
} // namespace hwpimg
