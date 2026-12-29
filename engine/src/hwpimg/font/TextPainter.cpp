// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/font/TextPainter.h"

#include "hwpimg/font/SymbolShapes.h"
#include "hwpimg/raster/Path.h"
#include "hwpimg/raster/Rasterizer.h"

#include <algorithm>
#include <cmath>

namespace hwpimg {
namespace font {

// [한글] 글자 그리기 (래스터). 그리지 않는 글자: 제어 문자, 폭 없는 공백·표시, 개체 자리표시, 주석 표시.
bool TextPainter::isInvisible(int32_t cp) {
    // Controls, zero-width marks, HWPX soft hyphens, object placeholders and interlinear annotation marks.
    return cp < 0x20 || cp == 0xFFF0 || cp == 0x200B || cp == 0xFEFF || cp == 0xFFFC || (cp >= 0x200C && cp <= 0x200F) ||
           (cp >= 0xFFF9 && cp <= 0xFFFB);
}

// [한글] 상자 안의 체크(mark 1)나 X(mark 2) 표시를 굵은 선 패스로 (글꼴에 ☑/☒ 가 없을 때).
raster::Path TextPainter::markPath(int32_t mark, double x, double y, double w, double h) {
    // A check mark or a cross inside the box at (x, y, w, h) in pixels, as thick strokes.
    double t = std::max(1.0, std::min(w, h) * 0.12);
    auto stroke = [t](raster::Path& p, double x1, double y1, double x2, double y2) {
        double dx = x2 - x1;
        double dy = y2 - y1;
        double len = std::sqrt(dx * dx + dy * dy);
        if (len <= 0) return;
        double nx = -dy / len * t / 2;
        double ny = dx / len * t / 2;
        p.moveTo(x1 + nx, y1 + ny);
        p.lineTo(x2 + nx, y2 + ny);
        p.lineTo(x2 - nx, y2 - ny);
        p.lineTo(x1 - nx, y1 - ny);
        p.close();
    };
    raster::Path p;
    if (mark == 3) {
        // [한글] 그림자 진 흰 원(❍): 원 오른쪽 아래에 같은 크기 원을 조금 비켜 놓아 생기는 초승달 모양 그림자.
        // A shadowed white circle: the crescent between the circle and a copy moved down and right.
        double r = std::min(w, h) / 2;
        double cx = x + w / 2, cy = y + h / 2;
        double d = r * 0.16;
        double half = d * std::sqrt(2.0) / 2;  // 두 중심 거리의 절반
        double chord = std::sqrt(std::max(0.0, r * r - half * half));
        double mx = cx + d / 2, my = cy + d / 2;
        double ux = chord / std::sqrt(2.0), uy = -chord / std::sqrt(2.0);
        double ax = mx + ux, ay = my + uy, bx = mx - ux, by = my - uy;
        const double PI = 3.14159265358979323846;
        // (ox, oy) 중심 원의 호를 from 점에서 to 점까지, 오른쪽 아래(45도)를 지나는 방향으로 잇는다.
        auto arc = [&](double ox, double oy, double fx, double fy, double tx, double ty, bool first) {
            double a0 = std::atan2(fy - oy, fx - ox);
            double a1 = std::atan2(ty - oy, tx - ox);
            double sweep = a1 - a0;
            while (sweep < 0) sweep += 2 * PI;
            double rel = PI / 4 - a0;
            while (rel < 0) rel += 2 * PI;
            if (rel > sweep) sweep -= 2 * PI;
            const int steps = 24;
            for (int i = 0; i <= steps; i++) {
                double a = a0 + sweep * i / steps;
                double px = ox + r * std::cos(a), py = oy + r * std::sin(a);
                if (first && i == 0) p.moveTo(px, py); else p.lineTo(px, py);
            }
        };
        arc(cx + d, cy + d, ax, ay, bx, by, true);
        arc(cx, cy, bx, by, ax, ay, false);
        p.close();
        return p;
    }
    if (mark == 1) {
        stroke(p, x + w * 0.22, y + h * 0.52, x + w * 0.43, y + h * 0.74);
        stroke(p, x + w * 0.40, y + h * 0.76, x + w * 0.80, y + h * 0.24);
    } else {
        stroke(p, x + w * 0.25, y + h * 0.25, x + w * 0.75, y + h * 0.75);
        stroke(p, x + w * 0.75, y + h * 0.25, x + w * 0.25, y + h * 0.75);
    }
    return p;
}

// [한글] 작은 검은 삼각형: 한컴 2024 PDF(HCR 돋움)에서 잰 크기. 긴 변 0.39em, 짧은 변 0.285em, 가운데는
// 기준선 위 0.365em. 가로는 장평을 곱하고 글자 칸 가운데에 둔다.
raster::Path TextPainter::smallTrianglePath(int32_t dir, double x, double baseline, double em, double scaleX,
                                            double adv) {
    const double longSide = 0.39 * em;
    const double shortSide = 0.285 * em;
    double cx = x + adv / 2;
    double cy = baseline - 0.365 * em;
    double hw = (dir <= 1 ? shortSide : longSide) * scaleX / 2;  // 가로 반폭
    double hh = (dir <= 1 ? longSide : shortSide) / 2;           // 세로 반높이
    raster::Path p;
    switch (dir) {
        case 0: p.moveTo(cx - hw, cy - hh); p.lineTo(cx + hw, cy); p.lineTo(cx - hw, cy + hh); break;
        case 1: p.moveTo(cx + hw, cy - hh); p.lineTo(cx - hw, cy); p.lineTo(cx + hw, cy + hh); break;
        case 2: p.moveTo(cx - hw, cy + hh); p.lineTo(cx, cy - hh); p.lineTo(cx + hw, cy + hh); break;
        default: p.moveTo(cx - hw, cy - hh); p.lineTo(cx + hw, cy - hh); p.lineTo(cx, cy + hh); break;
    }
    p.close();
    return p;
}

// [한글] 네모 친 품사 표시의 사각형 테두리 패스.
raster::Path TextPainter::boxPath(double x, double baseline, double em, double scaleX) {
    double w = em * scaleX;
    double x0 = x + w * 0.05;
    double x1 = x + w * 0.95;
    double y0 = baseline - em * 0.84;
    double y1 = baseline + em * 0.10;
    double t = std::max(0.5, em * 0.05);
    raster::Path p;
    p.moveTo(x0, y0);
    p.lineTo(x1, y0);
    p.lineTo(x1, y1);
    p.lineTo(x0, y1);
    p.close();
    p.moveTo(x0 + t, y0 + t);
    p.lineTo(x0 + t, y1 - t);
    p.lineTo(x1 - t, y1 - t);
    p.lineTo(x1 - t, y0 + t);
    p.close();
    return p;
}

// [한글] 도장 표시의 원 테두리: 한컴 2024 PDF(n080 131쪽)에서 잰 크기. 지름 0.93em, 가운데는 기준선 위 0.37em.
raster::Path TextPainter::circlePath(double x, double baseline, double em, double scaleX) {
    const double cx = x + em * scaleX / 2;
    const double cy = baseline - em * 0.37;
    const double k = 0.5522847498307936;  // 사분원을 베지에 곡선으로 그리는 계수
    raster::Path p;
    // 바깥 원과 안쪽 원은 도는 방향이 반대라 사이만 칠해진다.
    for (int32_t ring = 0; ring < 2; ring++) {
        const double r = em * 0.465 - (ring == 0 ? 0.0 : std::max(0.5, em * 0.035));
        const double rx = r * scaleX;
        const double s = ring == 0 ? r : -r;
        p.moveTo(cx + rx, cy);
        p.cubicTo(cx + rx, cy + s * k, cx + rx * k, cy + s, cx, cy + s);
        p.cubicTo(cx - rx * k, cy + s, cx - rx, cy + s * k, cx - rx, cy);
        p.cubicTo(cx - rx, cy - s * k, cx - rx * k, cy - s, cx, cy - s);
        p.cubicTo(cx + rx * k, cy - s, cx + rx, cy - s * k, cx + rx, cy);
        p.close();
    }
    return p;
}

// [한글] markPath 를 캔버스에 채운다.
void TextPainter::drawMark(raster::Canvas& canvas, int32_t mark, double x, double y, double w, double h,
                           int32_t argb) {
    canvas.fillPath(markPath(mark, x, y, w, h), raster::Rasterizer::NONZERO, argb);
}

// [한글] UTF-16 문자열의 index 위치 코드포인트. units 에 쓴 길이(1 또는 서로게이트 쌍 2)를 돌려준다.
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

// [한글] 글자 폭(화소): 글꼴 묶음에서 그 글자를 가진 글꼴의 폭 x 크기 x 장평 (+가짜 굵게 폭).
double TextPainter::advance(const FontSet& fonts, int32_t codePoint, double sizePx, double scaleX) {
    if (isInvisible(codePoint)) return 0;
    if (fonts.drawsBoxed(codePoint)) return sizePx * scaleX;
    if (fonts.drawsShape(codePoint)) return SymbolShapes::width(codePoint) * sizePx / 1000.0 * scaleX;
    int32_t glyph = 0;
    int32_t faceIndex = fonts.find(codePoint, glyph);
    const FontFace& face = fonts.faces()[faceIndex];
    double adv = face.font().advanceWidth(glyph) * sizePx / face.font().unitsPerEm() * scaleX;
    if (face.syntheticBold()) adv += GlyphCache::syntheticBoldAdvance(sizePx);
    return adv;
}

// [한글] 문자열 전체 폭 (글자 폭 + 자간).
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

// [한글] 글자 하나를 캔버스에 그리고 폭을 돌려준다. 네모 친 품사 표시는 작은 음절과 사각형으로,
// 어떤 글꼴에도 없는 글자는 '없음' 상자를 그리지 않고 자리만 비운다.
double TextPainter::drawCodePoint(raster::Canvas& canvas, GlyphCache& cache, const FontSet& fonts,
                                  int32_t codePoint, double x, double baselineY, double sizePx,
                                  double scaleX, int32_t argb) {
    if (isInvisible(codePoint)) return 0;
    if (fonts.drawsBoxed(codePoint)) {
        // Hancom's boxed part-of-speech mark: the syllable, smaller, inside a square.
        double em = sizePx * scaleX;
        int32_t syllable = FontSet::boxedSyllable(codePoint);
        double inner = advance(fonts, syllable, sizePx * BOXED_SCALE, scaleX);
        drawCodePoint(canvas, cache, fonts, syllable, x + (em - inner) / 2, baselineY - sizePx * BOXED_RISE,
                      sizePx * BOXED_SCALE, scaleX, argb);
        canvas.fillPath(FontSet::inCircle(codePoint) ? circlePath(x, baselineY, sizePx, scaleX) : boxPath(x, baselineY, sizePx, scaleX),
                        raster::Rasterizer::NONZERO, argb);
        return em;
    }
    // [한글] 글꼴에 없는 기호는 도형으로 그린다.
    if (fonts.drawsShape(codePoint)) {
        canvas.fillPath(SymbolShapes::path(codePoint, x, baselineY, sizePx, scaleX), raster::Rasterizer::NONZERO, argb);
        return SymbolShapes::width(codePoint) * sizePx / 1000.0 * scaleX;
    }
    int32_t glyph = 0;
    int32_t faceIndex = fonts.find(codePoint, glyph);
    const FontFace& face = fonts.faces()[faceIndex];
    double adv = face.font().advanceWidth(glyph) * sizePx / face.font().unitsPerEm() * scaleX;
    if (face.syntheticBold()) adv += GlyphCache::syntheticBoldAdvance(sizePx);
    if (codePoint == 0x20 || codePoint == 0xA0 || codePoint == 0x3000) return adv;
    // No font has the character: leave its place empty rather than draw a font's "missing" box.
    if (glyph == 0) return adv;
    // [한글] 글꼴에 없는 작은 삼각형은 큰 삼각형의 폭에 작은 도형으로 그린다.
    int32_t tri = fonts.smallTriangle(codePoint);
    if (tri >= 0) {
        canvas.fillPath(smallTrianglePath(tri, x, baselineY, sizePx, scaleX, adv), raster::Rasterizer::NONZERO, argb);
        return adv;
    }

    double fx = std::floor(x);
    int32_t sub = static_cast<int32_t>(std::floor((x - fx) * GlyphCache::SUBPIXEL_STEPS));
    if (sub >= GlyphCache::SUBPIXEL_STEPS) sub = GlyphCache::SUBPIXEL_STEPS - 1;
    std::shared_ptr<const raster::AlphaMask> mask = cache.get(face, glyph, sizePx, scaleX, sub);
    if (!mask->isEmpty()) {
        int32_t ox = static_cast<int32_t>(fx);
        int32_t oy = static_cast<int32_t>(std::lround(baselineY));
        canvas.fillMaskAt(*mask, ox, oy, argb);
        int32_t mark = fonts.markOver(codePoint);
        if (mark != 0) drawMark(canvas, mark, ox + mask->x(), oy + mask->y(), mask->width(), mask->height(), argb);
    }
    return adv;
}

// [한글] 문자열을 차례로 그린다 (자간 반영). 전체 폭을 돌려준다.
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
