#include "hwpimg/font/TextPainter.h"

#include <cmath>

namespace hwpimg {
namespace font {

namespace {
bool isInvisible(int32_t cp) {
    return cp < 0x20 || cp == 0x200B || cp == 0xFEFF || cp == 0xFFFC || (cp >= 0x200C && cp <= 0x200F);
}
}

int32_t TextPainter::codePointAt(const std::u16string& text, size_t index, int32_t& units) {
    int32_t c = text[index];
    units = 1;
    if (c >= 0xD800 && c <= 0xDBFF && index + 1 < text.size()) {
        int32_t lo = text[index + 1];
        if (lo >= 0xDC00 && lo <= 0xDFFF) {
            units = 2;
            return 0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00);
        }
    }
    return c;
}

double TextPainter::advance(const FontSet& fonts, int32_t codePoint, double sizePx, double scaleX) {
    if (isInvisible(codePoint)) return 0;
    int32_t glyph = 0;
    int32_t faceIndex = fonts.find(codePoint, glyph);
    const FontFace& face = fonts.faces()[faceIndex];
    double adv = face.font().advanceWidth(glyph) * sizePx / face.font().unitsPerEm() * scaleX;
    if (face.syntheticBold()) adv += GlyphCache::syntheticBoldAdvance(sizePx);
    return adv;
}

double TextPainter::measure(const FontSet& fonts, const std::u16string& text, double sizePx, double scaleX,
                            double spacingPx) {
    double w = 0;
    for (size_t i = 0; i < text.size();) {
        int32_t units = 1;
        int32_t cp = codePointAt(text, i, units);
        w += advance(fonts, cp, sizePx, scaleX) + spacingPx;
        i += units;
    }
    return w;
}

double TextPainter::drawCodePoint(raster::Canvas& canvas, GlyphCache& cache, const FontSet& fonts,
                                  int32_t codePoint, double x, double baselineY, double sizePx,
                                  double scaleX, int32_t argb) {
    if (isInvisible(codePoint)) return 0;
    int32_t glyph = 0;
    int32_t faceIndex = fonts.find(codePoint, glyph);
    const FontFace& face = fonts.faces()[faceIndex];
    double adv = face.font().advanceWidth(glyph) * sizePx / face.font().unitsPerEm() * scaleX;
    if (face.syntheticBold()) adv += GlyphCache::syntheticBoldAdvance(sizePx);
    if (codePoint == 0x20 || codePoint == 0xA0 || codePoint == 0x3000) return adv;

    double fx = std::floor(x);
    int32_t sub = static_cast<int32_t>(std::floor((x - fx) * GlyphCache::SUBPIXEL_STEPS));
    if (sub >= GlyphCache::SUBPIXEL_STEPS) sub = GlyphCache::SUBPIXEL_STEPS - 1;
    std::shared_ptr<const raster::AlphaMask> mask = cache.get(face, glyph, sizePx, scaleX, sub);
    if (!mask->isEmpty()) {
        canvas.fillMaskAt(*mask, static_cast<int32_t>(fx), static_cast<int32_t>(std::lround(baselineY)), argb);
    }
    return adv;
}

double TextPainter::drawText(raster::Canvas& canvas, GlyphCache& cache, const FontSet& fonts,
                             const std::u16string& text, double x, double baselineY, double sizePx,
                             double scaleX, double spacingPx, int32_t argb) {
    double pen = x;
    for (size_t i = 0; i < text.size();) {
        int32_t units = 1;
        int32_t cp = codePointAt(text, i, units);
        pen += drawCodePoint(canvas, cache, fonts, cp, pen, baselineY, sizePx, scaleX, argb) + spacingPx;
        i += units;
    }
    return pen;
}

} // namespace font
} // namespace hwpimg
