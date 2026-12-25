// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.render.BorderPainter
//
// [한글] 테두리와 배경 칠하기.
//
// Paints a BorderFill: background (solid colour or picture) and the four
// border lines of a box.
#pragma once

#include "hwpimg/model/DocInfo.h"
#include "hwpimg/render/Device.h"
#include "hwpimg/render/RenderContext.h"

namespace hwpimg {
namespace render {

class BorderPainter {
public:
    static void fill(RenderContext& ctx, Device& dev, const model::BorderFill& bf, double x, double y, double w,
                     double h);
    /// A copy of a picture with brightness and contrast (percent) and an effect (1 grey,
    /// 2 black and white) applied.
    /// Hatch lines of a pattern fill (BorderFill::patternType) over the box.
    static void hatch(Device& dev, int32_t type, int32_t argb, double x, double y, double w, double h);
    static raster::Bitmap adjust(const raster::Bitmap& img, int32_t brightness, int32_t contrast, int32_t effect);
    /// Draws a picture into a box the way a fill places it (BorderFill::imageMode).
    static void drawImageFill(Device& dev, const raster::Bitmap& img, int32_t mode, double x, double y, double w,
                              double h);
    /// Draws one border line from (x1, y1) to (x2, y2).
    static void line(Device& dev, const model::BorderLine& line, double x1, double y1, double x2, double y2);
    /// Draws all four borders of a box.
    static void borders(Device& dev, const model::BorderFill& bf, double x, double y, double w, double h);
    /// [한글] 두 테두리/배경이 보기에 같은지 (네 선의 종류·굵기·색과, 실제로 칠해지는 단색 배경·무늬가 같음).
    /// 그림·그러데이션 배경이 있으면 같은 것으로 보지 않는다.
    /// True when two border fills look the same: equal lines and the same effective solid fill.
    static bool sameLook(const model::BorderFill& a, const model::BorderFill& b);
};

} // namespace render
} // namespace hwpimg
