// Java mapping: hwpimg.render.PageRenderer
//
// Paints one laid-out page into a bitmap: objects behind the text, header
// and footer, floating objects, body lines, objects in front of the text,
// footnotes and the page number.
#pragma once

#include "hwpimg/layout/PageLayout.h"
#include "hwpimg/raster/Bitmap.h"
#include "hwpimg/render/RenderContext.h"

#include <cstdint>

namespace hwpimg {
namespace render {

class PageRenderer {
public:
    /// Size of the page bitmap in pixels at `dpi`.
    static int32_t pixelWidth(const layout::PageLayout& page, int32_t dpi);
    static int32_t pixelHeight(const layout::PageLayout& page, int32_t dpi);

    static raster::Bitmap render(RenderContext& ctx, const layout::PageLayout& page, int32_t dpi, int32_t background);
};

} // namespace render
} // namespace hwpimg
