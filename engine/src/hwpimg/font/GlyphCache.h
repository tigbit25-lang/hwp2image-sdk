// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.font.GlyphCache
//
// [한글] 글리프 윤곽 캐시.
//
// Rasterized glyph masks keyed by font, glyph, pixel size, horizontal scale,
// quarter-pixel horizontal offset and synthetic style. Mask positions are
// relative to the pen position (integer x, baseline y).
#pragma once

#include "hwpimg/font/FontFace.h"
#include "hwpimg/raster/AlphaMask.h"

#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_map>

namespace hwpimg {
namespace font {

class GlyphCache {
public:
    static constexpr int32_t SUBPIXEL_STEPS = 4;
    /// Cache is cleared when its masks exceed this many bytes.
    static constexpr int64_t MAX_BYTES = 64LL * 1024 * 1024;

    /// `subpixel` is 0..SUBPIXEL_STEPS-1 (offset subpixel/SUBPIXEL_STEPS px).
    std::shared_ptr<const raster::AlphaMask> get(const FontFace& face, int32_t glyph, double sizePx,
                                                 double scaleX, int32_t subpixel);

    /// Builds the outline of a glyph in pixels (y down, origin at the pen).
    static raster::Path glyphPath(const FontFace& face, int32_t glyph, double sizePx, double scaleX,
                                  double offsetX);

    /// Extra advance added by synthetic bold, in pixels.
    static double syntheticBoldAdvance(double sizePx);

private:
    std::mutex lock_;
    std::unordered_map<int64_t, std::shared_ptr<const raster::AlphaMask>> map_;
    int64_t bytes_ = 0;
};

} // namespace font
} // namespace hwpimg
