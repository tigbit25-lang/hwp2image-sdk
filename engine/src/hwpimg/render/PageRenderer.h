// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.render.PageRenderer
//
// [한글] 쪽 하나를 그린다 (바탕쪽, 머리말, 본문, 각주).
//
// Paints one laid-out page into a bitmap: objects behind the text, header
// and footer, floating objects, body lines, objects in front of the text,
// footnotes and the page number.
#pragma once

#include "hwpimg/layout/PageLayout.h"
#include "hwpimg/raster/Bitmap.h"
#include "hwpimg/render/RenderContext.h"
#include "hwpimg/render/VectorSink.h"

#include <cstdint>

namespace hwpimg {
namespace render {

class Device;

class PageRenderer {
public:
    /// Size of the page bitmap in pixels at `dpi`.
    static int32_t pixelWidth(const layout::PageLayout& page, int32_t dpi);
    static int32_t pixelHeight(const layout::PageLayout& page, int32_t dpi);

    static raster::Bitmap render(RenderContext& ctx, const layout::PageLayout& page, int32_t dpi, int32_t background);
    /// Sends the page to a vector sink (PDF); `dpi` sets the size of hairlines and of effects
    /// drawn as pictures.
    static void renderVector(RenderContext& ctx, const layout::PageLayout& page, VectorSink& sink, int32_t dpi,
                             int32_t background);

private:
    static void paint(RenderContext& ctx, Device& dev, const layout::PageLayout& page);
};

} // namespace render
} // namespace hwpimg
