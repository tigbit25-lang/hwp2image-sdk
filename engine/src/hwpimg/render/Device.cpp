// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/render/Device.h"

#include "hwpimg/font/SymbolShapes.h"
#include "hwpimg/font/TextPainter.h"
#include "hwpimg/raster/Rasterizer.h"
#include "hwpimg/render/ShapeRenderer.h"

#include <algorithm>
#include <cmath>
#include <initializer_list>

namespace hwpimg {
namespace render {

namespace {
// [한글] 그리기 장치: HWPUNIT(1/7200 인치) 좌표를 받아 비트맵 캔버스나 벡터 출력(sink_, 벡터 PDF)으로 그린다.
// sink_ 가 있으면 벡터로, 없으면 scale_(화소/HWPUNIT)을 곱해 래스터로 그린다.
// BORDER_WIDTHS_MM: HWP 선 굵기 번호(0~15)별 mm 값.
const double HWPUNIT_PER_INCH = 7200.0;
const double BORDER_WIDTHS_MM[16] = {0.1, 0.12, 0.15, 0.2, 0.25, 0.3, 0.4, 0.5,
                                     0.6, 0.7, 1.0, 1.5, 2.0, 3.0, 4.0, 5.0};
}

Device::Device(raster::Bitmap& target, font::GlyphCache& glyphs, double dpi)
    : canvas_(target), glyphs_(glyphs), scale_(dpi / HWPUNIT_PER_INCH) {}

Device::Device(VectorSink& sink, font::GlyphCache& glyphs, double dpi)
    : canvas_(unused_), sink_(&sink), glyphs_(glyphs), scale_(dpi / HWPUNIT_PER_INCH) {}

// [한글] 선 굵기 번호를 HWPUNIT 굵기로 (번호는 0~15 로 제한).
double Device::borderWidth(int32_t index) {
    if (index < 0) index = 0;
    if (index > 15) index = 15;
    return BORDER_WIDTHS_MM[index] * HWPUNIT_PER_INCH / 25.4;
}

// [한글] 사각형을 단색으로 채운다.
void Device::fillRect(double x, double y, double w, double h, int32_t argb) {
    if (((argb >> 24) & 0xFF) == 0) return;
    if (sink_ != nullptr) {
        if (!(w > 0) || !(h > 0)) return;
        raster::Path p;
        p.addRect(x, y, w, h);
        sink_->fillPath(p, raster::Rasterizer::NONZERO, argb);
        return;
    }
    canvas_.fillRect(x * scale_, y * scale_, w * scale_, h * scale_, argb);
}

double Device::snap(double v) const {
    if (sink_ != nullptr || !(scale_ > 0)) return v;
    return std::round(v * scale_) / scale_;
}

// [한글] 사각형을 그러데이션으로 채운다.
void Device::fillGradient(double x, double y, double w, double h, const std::vector<int32_t>& colors, int32_t type,
                          int32_t angle, int32_t centerX, int32_t centerY) {
    if (colors.empty() || !(w > 0) || !(h > 0)) return;
    if (colors.size() == 1) {
        fillRect(x, y, w, h, colors[0]);
        return;
    }
    if (sink_ != nullptr) {
        vectorGradient(nullptr, x, y, w, h, colors, type, angle, centerX, centerY, 255);
        return;
    }
    gradient(x, y, w, h, colors, type, angle, centerX, centerY, nullptr, 255);
}

// [한글] 패스 모양 안만 그러데이션으로 채운다 (패스를 알파 마스크로 만들어 씀).
void Device::fillGradientPath(const raster::Path& path, double x, double y, double w, double h,
                              const std::vector<int32_t>& colors, int32_t type, int32_t angle, int32_t centerX,
                              int32_t centerY, int32_t opacity) {
    if (colors.empty() || !(w > 0) || !(h > 0) || opacity <= 0) return;
    if (sink_ != nullptr) {
        vectorGradient(&path, x, y, w, h, colors, type, angle, centerX, centerY, opacity);
        return;
    }
    if (canvas_.clipX1() <= canvas_.clipX0() || canvas_.clipY1() <= canvas_.clipY0()) return;
    raster::AlphaMask mask =
        raster::Rasterizer::fill(path.transformed(scale_, 0, 0, scale_, 0, 0), raster::Rasterizer::NONZERO,
                                 canvas_.clipX0(), canvas_.clipY0(), canvas_.clipX1(), canvas_.clipY1());
    if (mask.isEmpty()) return;
    std::vector<int32_t> ramp = colors;
    if (ramp.size() == 1) ramp.push_back(ramp[0]);
    gradient(x, y, w, h, ramp, type, angle, centerX, centerY, &mask, opacity);
}

// [한글] 그러데이션 공통 구현. type 1 은 선형(angle 방향, 중심점에서 양쪽으로 퍼짐), 그 밖은 중심에서의 거리로 퍼지는 원형.
// angle 은 선형 방향(도), centerX/Y 는 중심 위치(%). 색은 여러 개를 고르게 나눠 잇는다. mask 가 있으면 그 안만 칠한다.
void Device::gradient(double x, double y, double w, double h, const std::vector<int32_t>& colors, int32_t type,
                      int32_t angle, int32_t centerX, int32_t centerY, const raster::AlphaMask* mask,
                      int32_t opacity) {
    double px0 = x * scale_, py0 = y * scale_, pw = w * scale_, ph = h * scale_;
    int32_t x0 = std::max(canvas_.clipX0(), static_cast<int32_t>(std::floor(px0)));
    int32_t y0 = std::max(canvas_.clipY0(), static_cast<int32_t>(std::floor(py0)));
    int32_t x1 = std::min(canvas_.clipX1(), static_cast<int32_t>(std::ceil(px0 + pw)));
    int32_t y1 = std::min(canvas_.clipY1(), static_cast<int32_t>(std::ceil(py0 + ph)));
    const double pi = 3.14159265358979323846;
    double rad = (((angle % 360) + 360) % 360) * pi / 180.0;
    double dx = std::sin(rad);
    double dy = -std::cos(rad);
    double cx = px0 + pw / 2;
    double cy = py0 + ph / 2;
    double half = (std::fabs(dx) * pw + std::fabs(dy) * ph) / 2;
    double ox = cx - dx * half;
    double oy = cy - dy * half;
    double len = std::max(1e-9, 2 * half);
    double ccx = px0 + pw * std::max(0, std::min(100, centerX)) / 100.0;
    double ccy = py0 + ph * std::max(0, std::min(100, centerY)) / 100.0;
    double center = type == 1 ? std::max(0.0, std::min(1.0, ((ccx - ox) * dx + (ccy - oy) * dy) / len)) : 0;
    double radius = std::max(1e-9, std::sqrt(pw * pw + ph * ph) / 2);
    size_t n = colors.size();
    for (int32_t py = y0; py < y1; py++) {
        for (int32_t px = x0; px < x1; px++) {
            double fx = px + 0.5, fy = py + 0.5;
            int32_t coverage = opacity;
            if (mask != nullptr) {
                int32_t mx = px - mask->x(), my = py - mask->y();
                if (mx < 0 || my < 0 || mx >= mask->width() || my >= mask->height()) continue;
                coverage = mask->get(mx, my) * opacity / 255;
                if (coverage == 0) continue;
            } else if (fx < px0 || fx > px0 + pw || fy < py0 || fy > py0 + ph) {
                continue;
            }
            double pos;  // 0 = first colour, 1 = last
            if (type == 1) {
                double t = ((fx - ox) * dx + (fy - oy) * dy) / len;
                if (t < center) pos = center > 0 ? (center - t) / center : 0;
                else pos = center < 1 ? (t - center) / (1 - center) : 0;
            } else {
                double ex = fx - ccx, ey = fy - ccy;
                pos = std::sqrt(ex * ex + ey * ey) / radius;
            }
            pos = std::max(0.0, std::min(1.0, pos)) * static_cast<double>(n - 1);
            size_t i = std::min(n - 2, static_cast<size_t>(pos));
            double f = pos - static_cast<double>(i);
            int32_t a = colors[i], b = colors[i + 1];
            auto mix = [f](int32_t ca, int32_t cb, int32_t shift) {
                return static_cast<int32_t>(std::lround(((ca >> shift) & 0xFF) * (1 - f) + ((cb >> shift) & 0xFF) * f));
            };
            canvas_.blendPixel(px, py, raster::Bitmap::argb(mix(a, b, 24), mix(a, b, 16), mix(a, b, 8), mix(a, b, 0)),
                               coverage);
        }
    }
}

// [한글] 패스를 단색으로 채운다 (기본은 nonzero 규칙).
void Device::fillPath(const raster::Path& path, int32_t argb) {
    fillPath(path, argb, raster::Rasterizer::NONZERO);
}

void Device::fillPath(const raster::Path& path, int32_t argb, int32_t fillRule) {
    if (((argb >> 24) & 0xFF) == 0) return;
    if (sink_ != nullptr) {
        sink_->fillPath(path, fillRule, argb);
        return;
    }
    canvas_.fillPath(path.transformed(scale_, 0, 0, scale_, 0, 0), fillRule, argb);
}

// [한글] 굵기 w 의 실선 (선분을 사각형 패스로 바꿔 채운다; 화소 좌표).
void Device::solidLine(double x1, double y1, double x2, double y2, double w, int32_t argb) {
    if (x1 == x2 || y1 == y2) {
        // Axis-aligned: snap to whole pixels so thin borders stay crisp.
        double t = std::max(1.0, std::round(w));
        if (y1 == y2) {
            double top = std::round(y1 - t / 2);
            double a = std::round(std::min(x1, x2));
            double b = std::round(std::max(x1, x2));
            if (b <= a) b = a + 1;
            canvas_.fillRect(a, top, b - a, t, argb);
        } else {
            double left = std::round(x1 - t / 2);
            double a = std::round(std::min(y1, y2));
            double b = std::round(std::max(y1, y2));
            if (b <= a) b = a + 1;
            canvas_.fillRect(left, a, t, b - a, argb);
        }
        return;
    }
    canvas_.drawLine(x1, y1, x2, y2, std::max(1.0, w), argb);
}

// [한글] 점선/파선: 선 굵기의 배수로 된 켜짐/꺼짐 길이 패턴을 반복해 그린다 (화소 좌표).
void Device::patternLine(double x1, double y1, double x2, double y2, double w, int32_t argb,
                         const std::vector<double>& pattern) {
    double dx = x2 - x1;
    double dy = y2 - y1;
    double len = std::sqrt(dx * dx + dy * dy);
    if (!(len > 0)) return;
    double ux = dx / len;
    double uy = dy / len;
    // [한글] 토막 길이는 실제 선 굵기의 배수로 잰다 (1화소로 올리면 가는 점선의 간격이 한컴보다
    // 두세 배 넓어진다). 한 주기가 PATTERN_MIN_PERIOD 화소보다 짧으면 토막을 그대로 나눌 수 없으므로,
    // 1화소 점과 (주기 - 1)화소(최소 1화소) 간격으로 촘촘하게 그린다.
    // Dash lengths follow the real width. A pattern finer than a few pixels becomes one-pixel
    // dots with the remaining period as the gap (at least a pixel), as dense as Hancom's.
    double unit = std::max(1e-6, w);
    double period = 0;
    for (double u : pattern) period += u * unit;
    std::vector<double> fine;
    if (period < PATTERN_MIN_PERIOD) {
        fine = {1.0, std::max(1.0, std::round(period - 1.0))};
        unit = 1.0;
    }
    const std::vector<double>& use = fine.empty() ? pattern : fine;
    double pos = 0;
    size_t k = 0;
    int32_t guard = 0;
    while (pos < len && guard++ < 100000) {
        double seg = use[k % use.size()] * unit;
        bool on = (k % 2) == 0;
        double end = std::min(len, pos + seg);
        if (on && end > pos) solidLine(x1 + ux * pos, y1 + uy * pos, x1 + ux * end, y1 + uy * end, w, argb);
        pos = end;
        k++;
    }
}

// [한글] HWP 선 종류별로 선을 그린다: 실선, 파선, 긴 파선, 점선, 일점쇄선, 이점쇄선, 이중선, 가는-굵은 이중선, 삼중선.
// 이중/삼중선은 전체 굵기 안에 평행선 2~3개로 그린다. 종류 없음이나 투명색이면 그리지 않는다.
void Device::drawLine(double x1, double y1, double x2, double y2, double width, int32_t argb, int32_t type) {
    if (type == LINE_NONE || ((argb >> 24) & 0xFF) == 0) return;
    if (sink_ != nullptr) {
        vectorLine(x1, y1, x2, y2, width, argb, type);
        return;
    }
    double ax = x1 * scale_, ay = y1 * scale_, bx = x2 * scale_, by = y2 * scale_;
    double w = width * scale_;
    switch (type) {
        // [한글] 한컴 2024 PDF는 파선과 점선을 모두 짧은 토막으로 그린다: 토막 약 1.3~1.5배 굵기,
        // 간격 약 2~2.5배 굵기 (여러 문서의 PDF에서 잼).
        // Hancom 2024 draws dashed and dotted lines as short strokes (measured in its PDFs).
        case LINE_DASH:
            patternLine(ax, ay, bx, by, w, argb, {1.5, 2.5});
            return;
        case LINE_LONG_DASH:
            patternLine(ax, ay, bx, by, w, argb, {8, 3});
            return;
        case LINE_DOT:
            patternLine(ax, ay, bx, by, w, argb, {1.3, 2});
            return;
        case LINE_CIRCLE:
            patternLine(ax, ay, bx, by, w, argb, {1, 1});
            return;
        case LINE_DASH_DOT:
            patternLine(ax, ay, bx, by, w, argb, {5, 2, 1, 2});
            return;
        case LINE_DASH_DOT_DOT:
            patternLine(ax, ay, bx, by, w, argb, {5, 2, 1, 2, 1, 2});
            return;
        case LINE_DOUBLE:
        case LINE_THIN_THICK:
        case LINE_THICK_THIN:
        case LINE_THIN_THICK_THIN: {
            // Two (or three) parallel strokes inside the total width.
            double len = std::sqrt((bx - ax) * (bx - ax) + (by - ay) * (by - ay));
            if (!(len > 0)) return;
            double nx = -(by - ay) / len;
            double ny = (bx - ax) / len;
            double total = std::max(3.0, w);
            double thin = std::max(1.0, total / 4);
            double thick = type == LINE_DOUBLE ? thin : std::max(1.0, total / 2);
            double first = type == LINE_THICK_THIN ? thick : thin;
            double second = type == LINE_THIN_THICK ? thick : thin;
            double o1 = -total / 2 + first / 2;
            double o2 = total / 2 - second / 2;
            solidLine(ax + nx * o1, ay + ny * o1, bx + nx * o1, by + ny * o1, first, argb);
            solidLine(ax + nx * o2, ay + ny * o2, bx + nx * o2, by + ny * o2, second, argb);
            if (type == LINE_THIN_THICK_THIN) solidLine(ax, ay, bx, by, thin, argb);
            return;
        }
        default:
            solidLine(ax, ay, bx, by, w, argb);
            return;
    }
}

// [한글] 그림의 (sx,sy,sw,sh) 영역을 대상 사각형에 늘려 그린다.
void Device::drawImage(const raster::Bitmap& image, double sx, double sy, double sw, double sh,
                       double x, double y, double w, double h) {
    if (sink_ != nullptr) {
        if (w > 0 && h > 0 && sw > 0 && sh > 0) sink_->drawImage(image, sx, sy, sw, sh, x, y, w, h);
        return;
    }
    canvas_.drawBitmap(image, sx, sy, sw, sh, x * scale_, y * scale_, w * scale_, h * scale_);
}

// [한글] 글자 하나를 그리고 다음 글자까지의 폭(HWPUNIT)을 돌려준다.
// 벡터 출력: 글리프를 그대로 넘기고(검색 가능한 글자), 네모 친 글자·위 표시 같은 합성 글자는 패스로 그린다.
// 어떤 글꼴에도 없는 글자는 자리만 비운다. 래스터: TextPainter 로 그린다.
double Device::drawChar(const font::FontSet& fonts, int32_t codePoint, double x, double baseline, double size,
                        double scaleX, int32_t argb, double advance) {
    double sizePx = size * scale_;
    if (sink_ != nullptr) {
        if (font::TextPainter::isInvisible(codePoint)) return 0;
        if (fonts.drawsBoxed(codePoint)) {
            using font::TextPainter;
            int32_t syllable = font::FontSet::boxedSyllable(codePoint);
            double em = size * scaleX;
            double small = size * TextPainter::BOXED_SCALE;
            double inner = TextPainter::advance(fonts, syllable, small * scale_, scaleX) / scale_;
            drawChar(fonts, syllable, x + (em - inner) / 2, baseline - size * TextPainter::BOXED_RISE, small,
                     scaleX, argb);
            sink_->fillPath(font::FontSet::inCircle(codePoint) ? TextPainter::circlePath(x, baseline, size, scaleX)
                                                                  : TextPainter::boxPath(x, baseline, size, scaleX),
                            raster::Rasterizer::NONZERO, argb);
            return em;
        }
        // [한글] 글꼴에 없는 기호는 도형으로 그린다.
        if (fonts.drawsShape(codePoint)) {
            sink_->fillPath(font::SymbolShapes::path(codePoint, x, baseline, size, scaleX), raster::Rasterizer::NONZERO, argb);
            return font::SymbolShapes::width(codePoint) * size / 1000.0 * scaleX;
        }
        int32_t glyph = 0;
        int32_t faceIndex = fonts.find(codePoint, glyph);
        const font::FontFace& face = fonts.faces()[static_cast<size_t>(faceIndex)];
        double adv = face.font().advanceWidth(glyph) * size / face.font().unitsPerEm() * scaleX;
        double bold = face.syntheticBold() ? font::GlyphCache::syntheticBoldAdvance(sizePx) / scale_ : 0.0;
        adv += bold;
        if (glyph == 0) return adv;  // no font has it: leave its place empty
        // [한글] 자르기 영역에 전혀 안 걸리는 글자(표 조각 밖 등)는 PDF에 넣지 않는다. 넣으면 보이지
        // 않는 글자가 글자 층에 남아 복사·검색할 때 같은 행이 두 번 나온다.
        // Glyphs entirely outside the clip are left out of the PDF (they would stay in its text layer).
        size_t nc = sinkClips_.size();
        if (nc >= 4) {
            double gx1 = x + std::max(adv, size * 0.3);
            double gy0 = baseline - size * 0.8, gy1 = baseline + size * 0.2;
            if (gx1 <= sinkClips_[nc - 4] || x >= sinkClips_[nc - 2] || gy1 <= sinkClips_[nc - 3] || gy0 >= sinkClips_[nc - 1])
                return adv;
            // [한글] 글자 높이의 가운데가 자르기 영역 밖이면(반 넘게 잘려 조각만 보이면) 역시 넣지 않는다. 나뉜
            // 표 행에서 다음 조각에 온전히 다시 그려지는 줄의 조각이 글자 층에 한 번 더 남지 않게 한다.
            // A glyph whose vertical middle lies outside the clip (mostly cut away) is left out too.
            double gm = (gy0 + gy1) / 2;
            if (gm <= sinkClips_[nc - 3] || gm >= sinkClips_[nc - 1]) return adv;
        }
        // [한글] 글꼴에 없는 작은 삼각형은 큰 삼각형의 폭에 작은 도형으로 그린다 (TextPainter 와 같음). 글자는
        // 보이지 않게 글자 층에 넣어 찾기·복사가 되게 한다.
        // A small triangle missing from the fonts is drawn as a shape; the character stays in the text layer.
        int32_t tri = fonts.smallTriangle(codePoint);
        if (tri >= 0) {
            sink_->fillPath(font::TextPainter::smallTrianglePath(tri, x, baseline, size, scaleX, adv),
                            raster::Rasterizer::NONZERO, argb);
            sink_->drawTextOnly(face, glyph, codePoint, x, baseline, size, scaleX, advance);
            return adv;
        }
        sink_->drawGlyph(face, glyph, codePoint, x, baseline, size, scaleX, bold, argb, advance);
        int32_t mark = fonts.markOver(codePoint);
        if (mark != 0) {
            raster::Path outline = font::GlyphCache::glyphPath(face, glyph, size, scaleX, x);
            std::vector<double> b;
            if (outline.bounds(b)) {
                double top = baseline + b[1];
                sink_->fillPath(font::TextPainter::markPath(mark, b[0], top, b[2] - b[0], b[3] - b[1]),
                                raster::Rasterizer::NONZERO, argb);
            }
        }
        return adv;
    }
    double adv = font::TextPainter::drawCodePoint(canvas_, glyphs_, fonts, codePoint, x * scale_,
                                                  baseline * scale_, sizePx, scaleX, argb);
    GlyphAudit& a = audit();
    if (a.enabled && codePoint > 32 && !font::TextPainter::isInvisible(codePoint)) {
        // [한글] 글자 상자: 기준선 위 0.8em ~ 아래 0.2em, 폭은 진행 폭. 자르기 영역과 겹치지 않으면 가려진 글자.
        float x0 = static_cast<float>(x * scale_), x1 = static_cast<float>(x * scale_ + std::max(adv, sizePx * 0.3));
        float y0 = static_cast<float>(baseline * scale_ - sizePx * 0.8), y1 = static_cast<float>(baseline * scale_ + sizePx * 0.2);
        bool hidden = x1 <= canvas_.clipX0() || x0 >= canvas_.clipX1() || y1 <= canvas_.clipY0() || y0 >= canvas_.clipY1();
        // [한글] 위·아래 자르기 끝이 글자 높이의 3%~85% 사이를 지나면 일부만 보이는 글자다.
        double h = y1 - y0;
        double top = std::max<double>(y0, canvas_.clipY0()), bottom = std::min<double>(y1, canvas_.clipY1());
        bool cut = !hidden && h > 0 && bottom - top < h * 0.85 && bottom - top > h * 0.03;
        a.boxes.push_back({x0, y0, x1, y1, codePoint, hidden, cut});
    }
    return adv / scale_;
}

void Device::drawCharTurned(const font::FontSet& fonts, int32_t codePoint, double x, double y, double size,
                            double scaleX, int32_t argb) {
    if (font::TextPainter::isInvisible(codePoint)) return;
    int32_t glyph = 0;
    int32_t faceIndex = fonts.find(codePoint, glyph);
    if (glyph == 0) return;
    const font::FontFace& face = fonts.faces()[static_cast<size_t>(faceIndex)];
    raster::Path upright = font::GlyphCache::glyphPath(face, glyph, size, scaleX, 0);
    fillPath(upright.transformed(0, 1, -1, 0, x, y), argb, raster::Rasterizer::NONZERO);
    // [한글] PDF 글자 층에는 보이지 않는 글자로 넣어 찾기·복사가 되게 한다.
    if (sink_ != nullptr) sink_->drawTextOnly(face, glyph, codePoint, x, y + size * 0.5, size, scaleX, size * 0.5);
}

void Device::fillCharShape(const font::FontSet& fonts, int32_t codePoint, double x, double baseline, double size,
                           double scaleX, int32_t argb) {
    if (codePoint <= 32 || font::TextPainter::isInvisible(codePoint) || fonts.drawsBoxed(codePoint)) return;
    if (fonts.drawsShape(codePoint)) {
        fillPath(font::SymbolShapes::path(codePoint, x, baseline, size, scaleX), argb, raster::Rasterizer::NONZERO);
        return;
    }
    int32_t glyph = 0;
    int32_t faceIndex = fonts.find(codePoint, glyph);
    if (glyph == 0) return;
    raster::Path path = font::GlyphCache::glyphPath(fonts.faces()[static_cast<size_t>(faceIndex)], glyph, size, scaleX, x);
    fillPath(path.transformed(1, 0, 0, 1, 0, baseline), argb, raster::Rasterizer::NONZERO);
}

void Device::drawCharOutline(const font::FontSet& fonts, int32_t codePoint, double x, double baseline, double size,
                             double scaleX, int32_t argb, double width, int32_t type, double advance) {
    int32_t glyph = 0;
    int32_t faceIndex = codePoint > 32 ? fonts.find(codePoint, glyph) : 0;
    if (glyph == 0 || font::TextPainter::isInvisible(codePoint) || fonts.drawsBoxed(codePoint) || fonts.drawsShape(codePoint)) {
        drawChar(fonts, codePoint, x, baseline, size, scaleX, argb, advance);
        return;
    }
    const font::FontFace& face = fonts.faces()[static_cast<size_t>(faceIndex)];
    raster::Path path = font::GlyphCache::glyphPath(face, glyph, size, scaleX, x).transformed(1, 0, 0, 1, 0, baseline);
    // [한글] 두 배 굵기로 둘레를 그은 뒤 속을 흰색으로 채운다. 획이 겹치는 자리의 안쪽 선이 남지 않는다.
    // Stroked at twice the width, then filled white: lines where strokes overlap do not show.
    ShapeRenderer::stroke(*this, path, width * 2, argb, type);
    fillPath(path, raster::Bitmap::argb(255, 255, 255, 255), raster::Rasterizer::NONZERO);
    if (sink_ != nullptr) sink_->drawTextOnly(face, glyph, codePoint, x, baseline, size, scaleX, advance);
}

Device::GlyphAudit& Device::audit() {
    static thread_local GlyphAudit a;
    return a;
}

// [한글] 자르기 영역을 현재 영역과 겹치는 부분으로 좁히고, 이전 영역은 스택에 둔다.
void Device::pushClip(double x, double y, double w, double h) {
    if (sink_ != nullptr) {
        sink_->pushClip(x, y, w, h, nullptr);
        double x0 = x, y0 = y, x1 = x + w, y1 = y + h;
        size_t n = sinkClips_.size();
        if (n >= 4) {
            x0 = std::max(x0, sinkClips_[n - 4]);
            y0 = std::max(y0, sinkClips_[n - 3]);
            x1 = std::min(x1, sinkClips_[n - 2]);
            y1 = std::min(y1, sinkClips_[n - 1]);
        }
        sinkClips_.insert(sinkClips_.end(), {x0, y0, x1, y1});
        return;
    }
    clips_.push_back(canvas_.clipX0());
    clips_.push_back(canvas_.clipY0());
    clips_.push_back(canvas_.clipX1());
    clips_.push_back(canvas_.clipY1());
    int32_t x0 = static_cast<int32_t>(std::floor(x * scale_));
    int32_t y0 = static_cast<int32_t>(std::floor(y * scale_));
    int32_t x1 = static_cast<int32_t>(std::ceil((x + w) * scale_));
    int32_t y1 = static_cast<int32_t>(std::ceil((y + h) * scale_));
    canvas_.setClip(std::max(x0, canvas_.clipX0()), std::max(y0, canvas_.clipY0()),
                    std::min(x1, canvas_.clipX1()), std::min(y1, canvas_.clipY1()));
}

// [한글] 이전 자르기 영역으로 되돌린다.
void Device::popClip() {
    if (sink_ != nullptr) {
        sink_->popClip();
        if (sinkClips_.size() >= 4) sinkClips_.resize(sinkClips_.size() - 4);
        return;
    }
    if (clips_.size() < 4) return;
    size_t n = clips_.size();
    canvas_.setClip(clips_[n - 4], clips_[n - 3], clips_[n - 2], clips_[n - 1]);
    clips_.resize(n - 4);
}

// [한글] 벡터 출력에서의 선 그리기 (선 종류별 패턴을 패스로 만들어 넘김).
void Device::vectorLine(double x1, double y1, double x2, double y2, double width, int32_t argb, int32_t type) {
    // Hairlines stay visible: at least one pixel at the device's nominal resolution.
    double w = std::max(width, 1.0 / scale_ * 0.5);
    std::vector<double> dash;
    // [한글] 토막 길이는 선 굵기의 배수 (한컴 PDF도 굵기 0.36pt 선을 0.47pt 토막, 0.72pt 간격으로 그림).
    // Dash lengths in line widths, as in Hancom's PDFs.
    double unit = w;
    auto pattern = [&dash, unit](std::initializer_list<double> units) {
        for (double u : units) dash.push_back(u * unit);
    };
    switch (type) {
        case LINE_DASH: pattern({1.5, 2.5}); break;
        case LINE_LONG_DASH: pattern({8, 3}); break;
        case LINE_DOT: pattern({1.3, 2}); break;
        case LINE_CIRCLE: pattern({1, 1}); break;
        case LINE_DASH_DOT: pattern({5, 2, 1, 2}); break;
        case LINE_DASH_DOT_DOT: pattern({5, 2, 1, 2, 1, 2}); break;
        case LINE_DOUBLE:
        case LINE_THIN_THICK:
        case LINE_THICK_THIN:
        case LINE_THIN_THICK_THIN: {
            double len = std::sqrt((x2 - x1) * (x2 - x1) + (y2 - y1) * (y2 - y1));
            if (!(len > 0)) return;
            double nx = -(y2 - y1) / len;
            double ny = (x2 - x1) / len;
            double hair = 1.0 / scale_;
            double total = std::max(3 * hair, w);
            double thin = std::max(hair, total / 4);
            double thick = type == LINE_DOUBLE ? thin : std::max(hair, total / 2);
            double first = type == LINE_THICK_THIN ? thick : thin;
            double second = type == LINE_THIN_THICK ? thick : thin;
            double o1 = -total / 2 + first / 2;
            double o2 = total / 2 - second / 2;
            sink_->strokeLine(x1 + nx * o1, y1 + ny * o1, x2 + nx * o1, y2 + ny * o1, first, argb, dash);
            sink_->strokeLine(x1 + nx * o2, y1 + ny * o2, x2 + nx * o2, y2 + ny * o2, second, argb, dash);
            if (type == LINE_THIN_THICK_THIN) sink_->strokeLine(x1, y1, x2, y2, thin, argb, dash);
            return;
        }
        default: break;
    }
    sink_->strokeLine(x1, y1, x2, y2, w, argb, dash);
}

// [한글] 벡터 출력에서의 그러데이션: 좁은 띠 여러 개로 나눠 채운다.
void Device::vectorGradient(const raster::Path* path, double x, double y, double w, double h,
                            const std::vector<int32_t>& colors, int32_t type, int32_t angle, int32_t centerX,
                            int32_t centerY, int32_t opacity) {
    // PDF shadings do not match Hancom's colour ramps: draw the gradient as a picture at the
    // device's nominal resolution (at most 2000 pixels a side).
    std::vector<double> box = {x, y, x + w, y + h};
    if (path != nullptr && !path->bounds(box)) return;
    double bw = box[2] - box[0];
    double bh = box[3] - box[1];
    if (!(bw > 0) || !(bh > 0)) return;
    double s = std::min(scale_, 2000.0 / std::max(bw, bh));
    int32_t pw = std::max(1, static_cast<int32_t>(std::ceil(bw * s)));
    int32_t ph = std::max(1, static_cast<int32_t>(std::ceil(bh * s)));
    raster::Bitmap bmp(pw, ph, 0);
    Device tmp(bmp, glyphs_, s * HWPUNIT_PER_INCH);
    if (path != nullptr) {
        raster::Path local = path->transformed(1, 0, 0, 1, -box[0], -box[1]);
        tmp.fillGradientPath(local, x - box[0], y - box[1], w, h, colors, type, angle, centerX, centerY, opacity);
    } else {
        tmp.fillGradient(0, 0, w, h, colors, type, angle, centerX, centerY);
    }
    sink_->drawImage(bmp, 0, 0, pw, ph, box[0], box[1], pw / s, ph / s);
}

} // namespace render
} // namespace hwpimg
