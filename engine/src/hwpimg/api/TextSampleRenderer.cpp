// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/api/TextSampleRenderer.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/font/TextPainter.h"
#include "hwpimg/raster/Canvas.h"

#include <cmath>
#include <vector>

namespace hwpimg {
namespace api {

raster::Bitmap TextSampleRenderer::render(font::FontManager& fonts, const std::u16string& text,
                                          const std::u16string& faceName, double sizePt, bool bold, bool italic,
                                          const RenderOptions& options) {
    options.validate();
    if (!(sizePt >= 1 && sizePt <= 1000)) {
        throw HwpException(ErrorCode::InvalidArgument, "Font size must be between 1 and 1000 pt");
    }
    double sizePx = sizePt * options.dpi / 72.0;
    std::shared_ptr<font::FontSet> set = fonts.resolve(faceName, bold, italic);

    std::vector<std::u16string> lines(1);
    for (char16_t c : text) {
        if (c == u'\n') lines.emplace_back();
        else if (c != u'\r') lines.back().push_back(c);
    }
    double maxWidth = 0;
    for (const std::u16string& line : lines) {
        double w = font::TextPainter::measure(*set, line, sizePx, 1.0, 0);
        if (w > maxWidth) maxWidth = w;
    }
    const font::TrueTypeFont& primary = set->primary().font();
    double ascent = primary.ascender() * sizePx / primary.unitsPerEm();
    double lineHeight = sizePx * 1.6;
    double margin = sizePx;
    double width = std::ceil(maxWidth + 2 * margin);
    double height = std::ceil(lineHeight * lines.size() + 2 * margin);
    if (width * height > static_cast<double>(raster::Bitmap::MAX_PIXELS) || width > 65000 || height > 65000) {
        throw HwpException(ErrorCode::InvalidArgument, "Text image would be too large");
    }
    raster::Bitmap bmp(static_cast<int32_t>(width), static_cast<int32_t>(height), options.background);
    raster::Canvas canvas(bmp);
    double baseline = margin + ascent + (lineHeight - sizePx) / 2;
    for (const std::u16string& line : lines) {
        font::TextPainter::drawText(canvas, fonts.glyphCache(), *set, line, margin, baseline, sizePx, 1.0, 0,
                                    raster::Bitmap::argb(255, 0, 0, 0));
        baseline += lineHeight;
    }
    return bmp;
}

} // namespace api
} // namespace hwpimg
