// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/render/ParagraphRenderer.h"

#include "hwpimg/render/BorderPainter.h"

#include "hwpimg/font/TextPainter.h"
#include "hwpimg/render/LineBreaker.h"
#include "hwpimg/render/LineLayout.h"
#include "hwpimg/render/ObjectRenderer.h"
#include "hwpimg/render/TableRenderer.h"

#include <algorithm>
#include <cmath>
#include <string>

namespace hwpimg {
namespace render {

namespace {
// [한글] 변경 추적 표시 색 (한컴 2024 기본: 빨강).
const int32_t TRACK_CHANGE_COLOR = static_cast<int32_t>(0xFFFF0000u);
} // namespace

namespace {
// Share of an inline object's height that sits above the baseline (HWP lays
// treat-as-char objects out like a glyph with an 85 % ascent).
// [한글] 문단 그리기: 줄(글자·밑줄·인라인 개체), 떠 있는 개체, 문단 목록(칸·글상자 내용) 배치와 높이 계산.
const double OBJECT_ASCENT = 0.85;

// [한글] 양각·음각: 글자를 옮기는 거리(글자 크기 배수)와 어두운 쪽·밝은 쪽 색 (한컴 2024 PDF에서 잼).
// Relief text: how far the dark and light copies move, and their colours.
const double RELIEF_SHIFT = 0.0225;
const int32_t RELIEF_SHADE = static_cast<int32_t>(0xFF999999u);
const int32_t RELIEF_LIGHT = static_cast<int32_t>(0xFFFFFFFFu);

// [한글] 각주/미주 컨트롤인지.
bool isNote(const model::Control* c) {
    return c != nullptr && (c->kind() == model::ControlKind::Footnote || c->kind() == model::ControlKind::Endnote);
}

// [한글] 글자를 칸 안의 어디에 그릴지: 칸보다 좁은 글자의 왼쪽 위치와 가로 비율.
// Where the glyph goes in its cell: left position and horizontal scale.
double glyphX(const LineLayout::Item& it, double x, double& glyphScale) {
    const CharStyle* st = it.style;
    double gx = x;
    if (it.codePoint == 0x2018 || it.codePoint == 0x201C) {
        // [한글] 전각 칸을 차지하는 여는 따옴표는 칸 오른쪽에 붙는다 (한컴 글꼴의 모양). 내장 글꼴의 좁은
        // 따옴표를 칸 왼쪽에 그리면 앞 글자에 붙고 뒤 글자와 벌어진다.
        // An opening quote with a full-width cell sits at the right of it, as Hancom's glyphs do.
        const double cell = LineLayout::advance(*st, it.codePoint, st->size) * it.squeeze;
        const double own = font::TextPainter::advance(*st->fonts, it.codePoint, st->size, st->scaleX * it.squeeze);
        if (cell > st->size * st->scaleX * it.squeeze * 0.8 && own < cell * 0.7) gx += cell - own;
    }
    if ((it.codePoint >= 0xAC00 && it.codePoint <= 0xD7A3) || it.codePoint == 0xB7 || it.codePoint == 0x387 || it.codePoint == 0xD7 || it.codePoint == 0xF7 ||
        it.codePoint == 0x2024 || it.codePoint == 0x2027 || it.codePoint == 0xFF5E || it.codePoint == 0x223C) {
        // [한글] 한컴 글꼴의 한글과 가운뎃점, 곱하기·나누기 표는 칸(대개 1em) 가운데에 있다. 칸보다 좁은 내장 글꼴의 글자를 칸 왼쪽에
        // 붙이면 글이 0.02~0.04em 왼쪽으로 치우친다 (한컴 2024 PDF의 글자 위치와 비교).
        // Hangul and the middle dot sit in the middle of its cell, which is wider than the embedded glyph's own.
        const double cell = LineLayout::advance(*st, it.codePoint, st->size) * it.squeeze;
        const double own = font::TextPainter::advance(*st->fonts, it.codePoint, st->size, st->scaleX * it.squeeze);
        gx += (cell - own) / 2;
    }
    if (it.codePoint == 0x3008 || it.codePoint == 0x300A || it.codePoint == 0x300C || it.codePoint == 0x300E ||
        it.codePoint == 0x3010 || it.codePoint == 0x3014 || it.codePoint == 0xFF08) {
        // [한글] 여는 묶음표는 칸 오른쪽 끝에 붙는다. 내장 글꼴의 너비가 칸과 많이 다르면(고딕은 좁고 명조는 넓다)
        // 오른쪽을 맞춘다.
        // An opening bracket belongs at the right end of its cell; a glyph much narrower or wider than
        // the cell is aligned there.
        const double cell = LineLayout::advance(*st, it.codePoint, st->size) * it.squeeze;
        const double own = font::TextPainter::advance(*st->fonts, it.codePoint, st->size, st->scaleX * it.squeeze);
        if (std::abs(cell - own) > st->size * st->scaleX * it.squeeze * 0.2) gx += cell - own;
    }
    if (it.codePoint == 0xF0854 || it.codePoint == 0xF0850) {
        // [한글] 반각 여는 겹낫표: 전각 글자의 모양이 칸 오른쪽 절반에 있으므로 반 칸 왼쪽에 그린다.
        // The half-width opening bracket is the right half of the full-width glyph.
        gx += LineLayout::advance(*st, it.codePoint, st->size) * it.squeeze -
              font::TextPainter::advance(*st->fonts, it.codePoint, st->size, st->scaleX * it.squeeze);
    }
    glyphScale = st->scaleX * it.squeeze;
    if (it.codePoint == '~') {
        // [한글] 한컴의 물결표는 칸(0.55em) 안에 들어간다. 내장 글꼴의 넓은 물결표는 칸에 맞춰 좁힌다.
        // Hancom's tilde fits its cell; the embedded fonts' wider one is narrowed to it.
        const double cell = LineLayout::advance(*st, it.codePoint, st->size) * it.squeeze;
        const double own = font::TextPainter::advance(*st->fonts, it.codePoint, st->size, glyphScale);
        if (own > cell && cell > 0) glyphScale *= cell / own;
    }
    return gx;
}

// [한글] 줄의 글자 그림자와 양각·음각의 바탕을 글자보다 먼저 그린다. 한컴 2024 PDF에서 잰 모양:
// 비연속 그림자는 (가로, 세로) 간격만큼 옮긴 글자 하나, 연속 그림자는 제자리에서 그 간격까지 0.12pt 마다 겹쳐 그린 글자들이다.
// 양각은 회색(60%) 글자를 오른쪽 아래로, 흰 글자를 왼쪽 위로 글자 크기의 2.25%만큼 옮겨 깔고, 음각은 반대다.
// Shadows and relief go under the text of the line, as measured in Hancom 2024 PDFs.
void drawTextEffects(Device& dev, const std::vector<LineLayout::Item>& items, double left, double baseline) {
    const double step = 12;
    for (const LineLayout::Item& it : items) {
        if (it.kind != LineLayout::CHAR || it.style == nullptr || it.codePoint == model::SOFT_HYPHEN) continue;
        const CharStyle& st = *it.style;
        if (st.shadow == 0 && st.relief == 0) continue;
        double scale = 0;
        const double gx = glyphX(it, left + it.x, scale);
        const double base = baseline + st.baselineShift;
        if (st.shadow != 0) {
            const double far = std::max(std::abs(st.shadowX), std::abs(st.shadowY));
            const int32_t from = st.shadow == 1 ? 1 : 0;
            const int32_t steps = st.shadow == 1 ? 1 : std::min(100, std::max(1, static_cast<int32_t>(std::ceil(far / step))));
            for (int32_t k = from; k <= steps; k++) {
                dev.fillCharShape(*st.fonts, it.codePoint, gx + st.shadowX * k / steps, base + st.shadowY * k / steps, st.size,
                                  scale, st.shadowColor);
            }
        }
        if (st.relief != 0) {
            const double d = st.size * RELIEF_SHIFT * st.relief;
            dev.fillCharShape(*st.fonts, it.codePoint, gx + d, base + d, st.size, scale, RELIEF_SHADE);
            dev.fillCharShape(*st.fonts, it.codePoint, gx - d, base - d, st.size, scale, RELIEF_LIGHT);
        }
    }
}

// [한글] 밑줄·취소선 하나를 그 선 모양으로 그린다. 이중·삼중선은 한컴 2024처럼 가는 선 사이를 0.09em 띄우고,
// 물결은 짧은 선을 이어 그린다.
// Draws an underline or strikeout in its line shape: a double line opens to 0.09 em, waves are short strokes.
void drawTextLine(Device& dev, double x1, double x2, double y, double size, int32_t color, int32_t shape, bool centred) {
    const double width = std::max(10.0, size * 0.05);
    if (shape == 12 || shape == 13) {
        const double half = size * 0.06, amp = size * 0.03;
        for (int32_t row = 0; row < shape - 11; row++) {
            const double ry = y + row * size * 0.08;
            // The wave keeps its phase along the page, so that it runs on from character to character.
            for (double k = std::floor(x1 / half); k * half < x2; k += 1) {
                const double a = std::max(x1, k * half), b = std::min(x2, (k + 1) * half);
                if (!(b > a)) continue;
                const bool up = std::fmod(std::abs(k), 2.0) < 0.5;
                auto at = [&](double v) { return ry + ((v - k * half) / half * 2 - 1) * (up ? -amp : amp); };
                dev.drawLine(a, at(a), b, at(b), std::max(8.0, size * 0.03), color, Device::LINE_SOLID);
            }
        }
        return;
    }
    if (shape >= Device::LINE_DOUBLE && shape <= Device::LINE_THIN_THICK_THIN) {
        // Measured in Hancom PDFs: two hairlines over 0.12 em, or a thin and a thick line over 0.2 em.
        const double total = shape == Device::LINE_DOUBLE ? size * 0.09 + width * 0.6 : size * 0.2;
        dev.drawLine(x1, centred ? y : y + total / 2 - width * 0.3, x2, centred ? y : y + total / 2 - width * 0.3, total, color, shape);
        return;
    }
    dev.drawLine(x1, y, x2, y, width, color, shape);
}

/// Overlapping characters (e.g. a box and a check mark): each centred in the shared cell,
/// with the circle or rectangle frame the control asks for.
// [한글] 겹침 글자: 겹친 글자들을 한 칸 가운데에 겹쳐 그리고, 지정한 원/사각형 틀을 그린다.
void drawCompose(RenderContext& ctx, Device& dev, const model::Paragraph& para, const LineLayout::Item& it,
                 double x, double base) {
    int32_t shapeId = para.charShapeAt(it.index);
    const CharStyle& main = *it.style;
    int32_t frame = 1;
    int32_t number = LineLayout::circledNumber(it.fieldText, &frame);
    // [한글] 틀 안에 나란히 놓는 겹침 글자(펼침)도 원문자처럼 틀 안에 좁혀 한 줄로 쓴다 (한컴 2024: 네모 안 '10').
    // Characters spread side by side inside a frame are drawn the same way.
    const auto* spread = dynamic_cast<const model::GenericControl*>(it.control);
    const bool framed = number < 0 && LineLayout::spreadInFrame(spread);
    if (framed) frame = spread->composeFrame;
    if (number >= 0 || framed) {
        // Circled number: a thin circle with the digits squeezed inside.
        const CharStyle& st = ctx.style(shapeId, model::LANG_LATIN);
        double size = st.size;
        double cx = x + it.width / 2;
        double cy = base - size * 0.36;
        double rad = size * 0.44 * it.squeeze;
        double pen = std::max(8.0, size * 0.045);
        if (frame == 3) {
            double l = cx - rad, t = cy - rad, r = cx + rad, b = cy + rad;
            dev.drawLine(l, t, r, t, pen, st.color, Device::LINE_SOLID);
            dev.drawLine(r, t, r, b, pen, st.color, Device::LINE_SOLID);
            dev.drawLine(r, b, l, b, pen, st.color, Device::LINE_SOLID);
            dev.drawLine(l, b, l, t, pen, st.color, Device::LINE_SOLID);
        } else {
            const int32_t steps = 48;
            const double pi = 3.14159265358979323846;
            for (int32_t i = 0; i < steps; i++) {
                double a0 = 2 * pi * i / steps, a1 = 2 * pi * (i + 1) / steps;
                dev.drawLine(cx + rad * std::cos(a0), cy + rad * std::sin(a0), cx + rad * std::cos(a1),
                             cy + rad * std::sin(a1), pen, st.color, Device::LINE_SOLID);
            }
        }
        std::u16string digits;
        if (framed) digits = it.fieldText;
        else for (char c : std::to_string(number)) digits.push_back(static_cast<char16_t>(c));
        double dsize = size * (digits.size() > 2 ? 0.5 : 0.6);
        double total = 0;
        for (char16_t c : digits) total += LineLayout::advance(st, c, dsize);
        double fit = std::min(1.0, rad * 1.6 / std::max(1.0, total));
        double pen2 = cx - total * fit / 2;
        double dbase = cy + dsize * 0.36;
        for (char16_t c : digits) {
            pen2 += dev.drawChar(*st.fonts, c, pen2, dbase, dsize, st.scaleX * fit, st.color);
        }
        return;
    }
    for (size_t k = 0; k < it.fieldText.size();) {
        int32_t units = 1;
        int32_t cp = font::TextPainter::codePointAt(it.fieldText, k, units);
        const CharStyle& st = ctx.styleFor(shapeId, cp);
        double w = LineLayout::advance(st, cp, st.size);
        double cx = x + (it.width - w * it.squeeze) / 2;
        dev.drawChar(*st.fonts, cp, cx, base, st.size, st.scaleX * it.squeeze, st.color);
        k += static_cast<size_t>(units);
    }
    const auto* g = dynamic_cast<const model::GenericControl*>(it.control);
    if (g == nullptr || g->composeFrame == 0) return;
    double size = main.size;
    double side = std::max(it.width, size);
    double cx = x + it.width / 2;
    double cy = base - size * 0.35;
    double pen = std::max(10.0, size * 0.05);
    if (g->composeFrame == 3 || g->composeFrame == 4) {
        double l = cx - side / 2, t = cy - side / 2, r = cx + side / 2, b = cy + side / 2;
        dev.drawLine(l, t, r, t, pen, main.color, Device::LINE_SOLID);
        dev.drawLine(r, t, r, b, pen, main.color, Device::LINE_SOLID);
        dev.drawLine(r, b, l, b, pen, main.color, Device::LINE_SOLID);
        dev.drawLine(l, b, l, t, pen, main.color, Device::LINE_SOLID);
    } else if (g->composeFrame == 1 || g->composeFrame == 2) {
        const int32_t steps = 48;
        const double pi = 3.14159265358979323846;
        double rad = side / 2;
        for (int32_t i = 0; i < steps; i++) {
            double a0 = 2 * pi * i / steps, a1 = 2 * pi * (i + 1) / steps;
            dev.drawLine(cx + rad * std::cos(a0), cy + rad * std::sin(a0), cx + rad * std::cos(a1),
                         cy + rad * std::sin(a1), pen, main.color, Device::LINE_SOLID);
        }
    }
}
} // namespace

// [한글] 문단의 줄 하나를 그린다: LineLayout 으로 배치한 항목마다 글자(음영·밑줄·취소선 포함), 탭 채움선,
// 문단 머리, 필드 글자, 글자처럼 취급한 개체를 기준선에 맞춰 그린다.

/// [한글] 세로쓰기에서 오른쪽으로 눕히는 기호: 괄호와 줄표.
/// Marks turned a quarter to the right in vertical text: brackets and dashes.
static bool turnedMark(int32_t cp) {
    switch (cp) {
        case '(': case ')': case '[': case ']': case '{': case '}': case '<': case '>': case '-': case '~':
        case 0x2013: case 0x2014: case 0x2015: case 0x2025: case 0x2026: case 0xFF08: case 0xFF09:
            return true;
        default:
            return cp >= 0x3008 && cp <= 0x3011;
    }
}

// [한글] 강조점을 글자 위(아래 점은 글자 아래)에 그린다. 점과 고리는 원, 나머지는 짧은 선으로 그린다.
// Draws an emphasis mark centred over the character (below it for the dot below).
// [한글] 강조점 가로 자리: 한컴 2024는 글자 칸 가운데가 아니라 왼쪽에서 0.36 쯤에 찍는다 (PDF에서 잰 값).
// Horizontal anchor of an emphasis mark, as a fraction of the character advance.
static const double EMPHASIS_ANCHOR = 0.36;
// [한글] 점선 탭 채움의 가운뎃점 간격 (글자 크기 배수, 한컴 2024 PDF 에서 잼: 14pt 에서 3.48pt).
// Middle-dot advance of dotted tab leaders, as a fraction of the font size.
static const double DOT_LEADER_ADVANCE = 0.2486;

static void drawEmphasis(Device& dev, int32_t kind, double cx, double base, double size, int32_t color) {
    double cy = base - size * 1.03;  // 글자 위 끝 바로 위 / just above the top of the character
    double lw = std::max(8.0, size * 0.04);
    auto circle = [&](double x, double y, double r, bool ring) {
        raster::Path path;
        const double k = 0.5523;
        auto add = [&](double rr, bool reverse) {
            double s = reverse ? -1 : 1;
            path.moveTo(x + rr, y);
            path.cubicTo(x + rr, y + s * k * rr, x + k * rr, y + s * rr, x, y + s * rr);
            path.cubicTo(x - k * rr, y + s * rr, x - rr, y + s * k * rr, x - rr, y);
            path.cubicTo(x - rr, y - s * k * rr, x - k * rr, y - s * rr, x, y - s * rr);
            path.cubicTo(x + k * rr, y - s * rr, x + rr, y - s * k * rr, x + rr, y);
            path.close();
        };
        add(r, false);
        if (ring) add(r * 0.55, true);
        dev.fillPath(path, color);
    };
    double u = size * 0.09;
    switch (kind) {
        case 1: circle(cx, cy, size * 0.05, false); break;                        // 위 점
        case 2: circle(cx, cy, size * 0.08, true); break;                         // 위 고리
        case 3:                                                                   // ˇ
            dev.drawLine(cx - u, cy - 0.6 * u, cx, cy + 0.4 * u, lw, color, Device::LINE_SOLID);
            dev.drawLine(cx, cy + 0.4 * u, cx + u, cy - 0.6 * u, lw, color, Device::LINE_SOLID);
            break;
        case 4:                                                                   // 물결
            dev.drawLine(cx - 1.5 * u, cy + 0.3 * u, cx - 0.5 * u, cy - 0.3 * u, lw, color, Device::LINE_SOLID);
            dev.drawLine(cx - 0.5 * u, cy - 0.3 * u, cx + 0.5 * u, cy + 0.3 * u, lw, color, Device::LINE_SOLID);
            dev.drawLine(cx + 0.5 * u, cy + 0.3 * u, cx + 1.5 * u, cy - 0.3 * u, lw, color, Device::LINE_SOLID);
            break;
        case 5: circle(cx + size * 0.5, base - size * 0.75, size * 0.05, false); break;  // 옆 점
        case 6:                                                                   // 쌍점
            circle(cx - size * 0.1, cy, size * 0.05, false);
            circle(cx + size * 0.1, cy, size * 0.05, false);
            break;
        case 7: dev.drawLine(cx - 0.6 * u, cy - 0.6 * u, cx + 0.4 * u, cy + 0.5 * u, lw, color, Device::LINE_SOLID); break;  // `
        case 8: dev.drawLine(cx + 0.6 * u, cy - 0.6 * u, cx - 0.4 * u, cy + 0.5 * u, lw, color, Device::LINE_SOLID); break;  // ´
        case 9:                                                                   // ^
            dev.drawLine(cx - u, cy + 0.5 * u, cx, cy - 0.5 * u, lw, color, Device::LINE_SOLID);
            dev.drawLine(cx, cy - 0.5 * u, cx + u, cy + 0.5 * u, lw, color, Device::LINE_SOLID);
            break;
        case 10: dev.drawLine(cx - u, cy, cx + u, cy, lw, color, Device::LINE_SOLID); break;   // ¯
        case 11:                                                                  // 갈고리
            dev.drawLine(cx - 0.5 * u, cy - 0.5 * u, cx + 0.5 * u, cy - 0.5 * u, lw, color, Device::LINE_SOLID);
            dev.drawLine(cx + 0.5 * u, cy - 0.5 * u, cx, cy + 0.5 * u, lw, color, Device::LINE_SOLID);
            break;
        case 12: circle(cx, base + size * 0.22, size * 0.065, false); break;      // 아래 점
        default: break;
    }
}

void ParagraphRenderer::drawLine(RenderContext& ctx, Device& dev, const model::Paragraph& para,
                                 const std::vector<model::LineSeg>& segs, int32_t segIndex, double areaX,
                                 double lineTop, double areaWidth) {
    if (segIndex < 0 || segIndex >= static_cast<int32_t>(segs.size())) return;
    const model::LineSeg& seg = segs[static_cast<size_t>(segIndex)];
    std::vector<LineLayout::Item> items = LineLayout::layout(ctx, para, segs, segIndex, areaWidth);
    double left = areaX + seg.columnStart;
    // Some writers store a baseline at half the line height (vertically centred
    // paragraphs); keep the text's ascent inside the line like Hangul does.
    // [한글] 글자 모양의 '상대 크기'로 키운 글자는 줄 높이와 기준선에 들지 않는다. 키운 크기로 보면 문제 번호만 200%인
    // 줄이 아래로 밀려 다음 줄과 겹친다 (수학 시험지의 한컴 2024 PDF).
    // A size enlarged by the relative size does not move the line's baseline.
    double maxSize = 0;
    double ascentSize = 0;
    for (const LineLayout::Item& it : items) {
        if (it.kind != LineLayout::CHAR || it.style == nullptr) continue;
        maxSize = std::max(maxSize, it.style->size);
        ascentSize = std::max(ascentSize, std::min(it.style->size, it.style->lineSize));
    }
    double baseline = lineTop + std::max(static_cast<double>(seg.baselineGap), ascentSize * 0.8);
    double lineHeight = seg.lineHeight > 0 ? seg.lineHeight : seg.textHeight;
    // [한글] 문단 세로 정렬이 위·가운데면 저장된 기준선은 정렬점이다 (위 0, 가운데 글자 높이의 절반). 한컴 2024는 글자
    // 기준선을 위 정렬이면 그 점에서 글꼴 어센트만큼, 가운데면 글자 크기의 0.35배만큼 아래에 둔다.
    // With top or centre line alignment the stored baseline is the alignment point; the text's
    // baseline lies one font ascent, or 0.35 em, below it.
    const int32_t lineAlign = ctx.paraShape(para.paraShapeId).lineAlign();
    if ((lineAlign == 1 || lineAlign == 2) && maxSize > 0 && !ctx.synthesized(para)) {
        bool plain = true;
        double ascent = 0;
        for (const LineLayout::Item& it : items) {
            if (it.kind == LineLayout::OBJECT) plain = false;
            if (it.kind == LineLayout::CHAR && it.style != nullptr && it.codePoint > ' ') ascent = std::max(ascent, it.style->size * it.style->ascent);
        }
        if (plain && lineAlign == 2 && std::abs(seg.baselineGap * 2 - seg.textHeight) <= 2) baseline = lineTop + seg.baselineGap + maxSize * 0.35;
        if (plain && lineAlign == 1 && seg.baselineGap == 0 && ascent > 0) baseline = lineTop + ascent;
    }

    // Highlighter pen and character shading first, then text and decorations.
    if (!para.highlights.empty()) {
        for (const LineLayout::Item& it : items) {
            if (it.kind == LineLayout::BREAK || it.width <= 0) continue;
            int32_t pen = para.highlightAt(it.index);
            if (pen < 0 || (pen & 0xFFFFFF) == 0xFFFFFF) continue;  // white pen marks nothing
            dev.fillRect(left + it.x, lineTop, it.width, lineHeight, RenderContext::colorRef(pen));
        }
    }
    for (const LineLayout::Item& it : items) {
        if (it.style != nullptr && ((it.style->shadeColor >> 24) & 0xFF) != 0 && it.width > 0 &&
            it.kind != LineLayout::BREAK) {
            dev.fillRect(left + it.x, lineTop, it.width, lineHeight, it.style->shadeColor);
        }
    }
    // [한글] 줄의 마지막 항목: 숨은 하이픈이 여기 오면 '-' 를 그린다 (한컴 2024).
    const LineLayout::Item* lastItem = nullptr;
    for (const LineLayout::Item& it : items) {
        if (it.kind != LineLayout::BREAK) lastItem = &it;
    }
    // [한글] 변경 추적이 있는 줄은 글 왼쪽 6pt 자리에 빨간 세로 막대를 둔다 (한컴 2024 PDF에서 잼).
    // A line holding tracked changes gets a red bar 6 pt left of its text.
    if (!para.trackChanges.empty()) {
        bool changed = false;
        for (const LineLayout::Item& it : items) changed = changed || para.trackChangeAt(it.index) != 0;
        if (changed) {
            double bx = left - 600;
            dev.drawLine(bx, lineTop, bx, lineTop + lineHeight + std::max(0, seg.lineSpacing) / 2.0, 60, TRACK_CHANGE_COLOR,
                         Device::LINE_SOLID);
        }
    }
    drawTextEffects(dev, items, left, baseline);
    for (const LineLayout::Item& it : items) {
        const CharStyle* st = it.style;
        double x = left + it.x;
        switch (it.kind) {
            case LineLayout::CHAR: {
                double base = baseline + st->baselineShift;
                if (it.codePoint == model::SOFT_HYPHEN) {
                    if (&it == lastItem) dev.drawChar(*st->fonts, u'-', x, base, st->size, st->scaleX, st->color);
                    break;
                }
                // [한글] 변경 추적: 넣은 글자는 빨간 글자에 빨간 밑줄, 지운 글자는 빨간 글자에 빨간 가운데 줄.
                int32_t change = para.trackChanges.empty() ? 0 : para.trackChangeAt(it.index);
                int32_t color = change != 0 ? TRACK_CHANGE_COLOR : st->color;
                double glyphScale = 0;
                const double gx = glyphX(it, x, glyphScale);
                if (st->outline != 0) {
                    dev.drawCharOutline(*st->fonts, it.codePoint, gx, base, st->size, glyphScale, color,
                                        st->size * (st->outlineThick ? 0.03 : 0.015), st->outline, it.width);
                } else {
                    dev.drawChar(*st->fonts, it.codePoint, gx, base, st->size, glyphScale, color, it.width);
                }
                if (change == 1 && !st->underline) {
                    double uy = base + st->size * 0.12;
                    dev.drawLine(x, uy, x + it.width, uy, std::max(10.0, st->size * 0.045), color, Device::LINE_SOLID);
                }
                if (change == 2 && !st->strike) {
                    double sy = base - st->size * 0.3;
                    dev.drawLine(x, sy, x + it.width, sy, std::max(10.0, st->size * 0.045), color, Device::LINE_SOLID);
                }
                if (st->underline) {
                    double uy = st->underlineAbove ? base - st->size * 0.9 : base + st->size * 0.12;
                    double ux1 = x + it.width;
                    // [한글] 밑줄은 줄의 글 영역(줄 정보의 폭) 오른쪽 끝을 넘지 않는다. 칸 끝을 넘는 줄 끝 빈칸의
                    // 밑줄을 한컴 2024는 칸 안 여백 앞에서 끊는다 (PDF에서 잼).
                    // An underline stops at the right end of the line's text area (trailing spaces that
                    // run past a cell's edge are not underlined beyond it).
                    if (seg.segmentWidth > 0) ux1 = std::min(ux1, left + seg.segmentWidth);
                    if (ux1 > x) drawTextLine(dev, x, ux1, uy, st->size, st->underlineColor, st->underlineShape, false);
                }
                if (st->emphasis != 0 && it.codePoint > 32) drawEmphasis(dev, st->emphasis, x + it.width * EMPHASIS_ANCHOR, base, st->size, st->color);
                if (st->strike) {
                    double sy = base - st->size * 0.3;
                    drawTextLine(dev, x, x + it.width, sy, st->size, st->strikeColor, st->strikeShape, true);
                }
                break;
            }
            case LineLayout::TAB:
                if (it.leader != 0 && it.width > st->size) {
                    // Leader from a little after the text to a little before the next text.
                    double from = x + st->size * 0.3;
                    double to = x + it.width - st->size * 0.3;
                    double ly = baseline + st->baselineShift - st->size * 0.05;
                    if (it.leader == Device::LINE_DOT) {
                        // [한글] 점선 채움은 한컴 2024가 가운뎃점(U+00B7) 글자를 이어 찍어 그린다 (PDF 에 '·' 글자로 남음).
                        // 점 하나의 폭(글자 크기의 약 0.2486배)마다 찍고, 탭 앞뒤로 점 하나만큼 비운다.
                        // Dotted leaders: Hancom 2024 prints a run of middle dots, one dot advance apart,
                        // leaving one advance free at both ends of the tab.
                        double step = st->size * DOT_LEADER_ADVANCE;
                        double by = baseline + st->baselineShift;
                        for (double dx = x + step; dx + 2 * step <= x + it.width; dx += step) {
                            dev.drawChar(*st->fonts, 0x00B7, dx, by, st->size, st->scaleX, st->color, step);
                        }
                    } else {
                        dev.drawLine(from, ly, to, ly, 12, st->color, it.leader);
                    }
                }
                break;
            case LineLayout::FIELD: {
                if (it.control != nullptr && it.control->kind() == model::ControlKind::Compose) {
                    drawCompose(ctx, dev, para, it, x, baseline + st->baselineShift);
                    break;
                }
                bool note = isNote(it.control);
                double size = note ? st->size * LineLayout::NOTE_MARK_SIZE : st->size;
                double base = baseline + st->baselineShift - (note ? st->size * LineLayout::NOTE_MARK_RISE : 0);
                double pen = x;
                for (char16_t c : it.fieldText) {
                    pen += dev.drawChar(*st->fonts, c, pen, base, size, st->scaleX * it.squeeze, st->color);
                }
                break;
            }
            case LineLayout::OBJECT: {
                if (it.control == nullptr) break;
                const model::ObjectPlacement* pl = ctx.refitted(*it.control);
                if (pl == nullptr) pl = LineLayout::placementOf(*it.control);
                if (pl == nullptr || !pl->treatAsChar()) break;
                double boxH = pl->height + pl->outerMargin[2] + pl->outerMargin[3];
                // [한글] 줄을 직접 나눈 문단의 표는 줄 높이를 구할 때와 같은 높이로 놓는다 (글에 맞춰 늘어난 표가 아래로 밀리지 않게).
                // In a line broken here a table stands with the height the line was made for.
                if (it.control->kind() == model::ControlKind::Table && ctx.synthesized(para)) {
                    boxH += TableRenderer::inlineHeight(ctx, static_cast<const model::TableControl&>(*it.control)) - pl->height;
                }
                // A caption above or below the object is part of the character box.
                double capAbove = 0;
                const model::Caption& cap = it.control->caption;
                if (cap.list >= 0 && cap.list < static_cast<int32_t>(it.control->lists.size()) &&
                    (cap.side == 2 || cap.side == 3)) {
                    double capH = listHeight(ctx, it.control->lists[static_cast<size_t>(cap.list)], pl->width) +
                                  cap.gap;
                    boxH += capH;
                    if (cap.side == 2) capAbove = capH;
                }
                // An object taller than the text ascent starts at the line top (the line was
                // made tall enough for it).
                // [한글] 수식은 저장된 기준선이 줄 기준선에 놓인다. An equation stands on its own baseline.
                const double rise = it.control->kind() == model::ControlKind::Equation
                                        ? pl->outerMargin[2] + capAbove + ctx.equationAscent(static_cast<const model::EquationControl&>(*it.control))
                                        : boxH * OBJECT_ASCENT;
                double top = std::max(lineTop, baseline - rise) + pl->outerMargin[2] + capAbove;
                ObjectRenderer::draw(ctx, dev, *it.control, x + pl->outerMargin[0], top);
                // [한글] 밑줄 글자 모양을 가진 글자처럼 놓인 개체는 개체 상자(바깥 여백 포함) 아래 끝에 밑줄을 긋는다
                // (한컴 2024 PDF에서 잼: 표 아래 바깥 여백 끝, 개체 글자 폭만큼).
                // An object set like a character with an underlined character shape gets the underline at
                // the bottom of its box (outer margins included), as wide as the object character.
                if (st != nullptr && st->underline && !st->underlineAbove) {
                    double uy = top - pl->outerMargin[2] - capAbove + boxH;
                    dev.drawLine(x, uy, x + it.width, uy, std::max(10.0, st->size * 0.05), st->underlineColor,
                                 Device::LINE_SOLID);
                }
                break;
            }
            default:
                break;
        }
    }
    // 덧말: 이 줄에 있는 본문 글자 범위 위(아래)에 작은 글자로 가운데 맞춰 그린다.
    for (const model::Paragraph::Ruby& ruby : para.rubies) {
        double minX = 1e18, maxX = -1e18, mainSize = 0;
        for (const LineLayout::Item& it : items) {
            if (it.kind != LineLayout::CHAR || it.index < ruby.start || it.index >= ruby.end) continue;
            minX = std::min(minX, left + it.x);
            maxX = std::max(maxX, left + it.x + it.width);
            mainSize = std::max(mainSize, it.style->size);
        }
        if (mainSize <= 0) continue;
        int32_t shapeId = para.charShapeAt(ruby.start);
        double ratio = (ruby.sizeRatio > 0 ? ruby.sizeRatio : 50) / 100.0;
        double total = 0;
        for (size_t k = 0; k < ruby.text.size();) {
            int32_t units = 1;
            int32_t cp = font::TextPainter::codePointAt(ruby.text, k, units);
            const CharStyle& st = ctx.styleFor(shapeId, cp);
            total += LineLayout::advance(st, cp, st.size * ratio);
            k += static_cast<size_t>(units);
        }
        double pen = ruby.align == 1 ? minX : ruby.align == 2 ? maxX - total : (minX + maxX - total) / 2;
        double size = mainSize * ratio;
        double base = ruby.position == 1 ? baseline + mainSize * 0.12 + size * 0.88 : baseline - mainSize * 0.88 - size * 0.12;
        for (size_t k = 0; k < ruby.text.size();) {
            int32_t units = 1;
            int32_t cp = font::TextPainter::codePointAt(ruby.text, k, units);
            const CharStyle& st = ctx.styleFor(shapeId, cp);
            pen += dev.drawChar(*st.fonts, cp, pen, base, st.size * ratio, st.scaleX, st.color);
            k += static_cast<size_t>(units);
        }
    }
}

// [한글] 개체가 들어 있는 줄이 문단 첫 줄에서 얼마나 아래인지 (첫 줄 뒤에 고정된 위아래 배치 개체는 그 줄 위치부터 잰다).
double ParagraphRenderer::anchorOffset(RenderContext& ctx, const model::Paragraph& para, const model::Control& control,
                                       double width) {
    // Objects placed above and below text that are anchored after the first line go below the
    // lines before their anchor: their offset counts from the top of the anchor's line.
    const std::vector<model::LineSeg>& segs = ctx.lineSegs(para, width);
    if (segs.size() < 2) return 0;
    std::vector<const model::Control*> objects;
    std::vector<const model::Control*> fields;
    LineLayout::inlineControls(para, objects, fields);
    size_t idx = 0;
    for (size_t k = 0; k < para.text.size(); k++) {
        if (para.text[k] != model::OBJECT_CHAR) continue;
        if (idx < objects.size() && objects[idx] == &control) {
            size_t line = 0;
            while (line + 1 < segs.size() && segs[line + 1].textStart <= static_cast<int32_t>(k)) line++;
            return static_cast<double>(segs[line].vertPos - segs[0].vertPos);
        }
        idx++;
    }
    return 0;
}

// [한글] 문단에 고정된 떠 있는 개체들의 위치. 서로 겹치면 안 되는 개체는 한컴처럼 아래로 차례로 쌓는다.
std::vector<ParagraphRenderer::FloatSpot> ParagraphRenderer::floatSpots(RenderContext& ctx,
                                                                        const model::Paragraph& para, double paraTop,
                                                                        double areaX, double areaWidth, double listTop) {
    std::vector<FloatSpot> spots;
    for (const auto& c : para.controls) {
        const model::ObjectPlacement* pl = LineLayout::placementOf(*c);
        if (pl == nullptr || pl->treatAsChar()) continue;
        if (!model::isObjectKind(c->kind())) continue;
        FloatSpot s{c.get(), 0, 0, static_cast<double>(pl->height), false};
        if (c->kind() == model::ControlKind::Table) {
            const auto& table = static_cast<const model::TableControl&>(*c);
            s.height = TableRenderer::geometry(ctx, table).rowY.back();
            // 조각으로 나뉜 표는 마지막 조각 아래까지. / A table in pieces reaches down to its last piece.
            auto pieces = ctx.nestedParts.find(&table);
            if (pieces != ctx.nestedParts.end()) {
                const RenderContext::NestedPart& last = pieces->second.back();
                s.height = last.y + last.to - last.from;
            }
        }
        double shift = pl->textWrap() == 1 && pl->vertRelTo() == 2 ? anchorOffset(ctx, para, *c, areaWidth) : 0.0;
        const model::ParaShape& shape = ctx.paraShape(para.paraShapeId);
        ObjectRenderer::floatPosition(ctx, *pl, paraTop + shift, areaX, areaWidth, s.x, s.y, shape.leftMargin,
                                      shape.rightMargin);
        if ((pl->textWrap() == 0 || pl->textWrap() == 1) && pl->vertRelTo() == 2 && ctx.depth == 0) {
            // [한글] 머리말·꼬리말 영역 위로 올라가는 개체는 영역 위 끝에서 위 바깥 여백만큼 내려 놓는다 (한컴 2024).
            // Objects kept inside the header/footer area keep their top outer margin from its top.
            s.y = std::max(s.y, ctx.floatMinY + pl->outerMargin[2]);
        }
        // [한글] 칸 속 문단 기준 개체는 위로 비켜 놓아도 칸 위 끝(목록 위)보다 위로 나가지 않는다 (한컴 2024 표지:
        // 세로 오프셋 -1774, -1559 인 그림이 모두 칸 맨 위에 놓임).
        // Objects of a cell do not go above the cell's top.
        // 글과 겹치지 않는 개체는 위 바깥 여백만큼 내려 놓인다. / Its top outer margin stays clear when text does not run over it.
        const double ceiling = listTop + (pl->textWrap() <= 1 ? pl->outerMargin[2] : 0);
        const bool lifted = pl->vertRelTo() == 2 && s.y < ceiling;
        if (lifted) s.y = ceiling;
        // [한글] 칸 위 끝에 걸린 위아래 배치 개체가 여럿이면 겹치지 않고 차례로 아래에 놓인다.
        // Several objects above and below text held at the cell's top go one below another.
        if (lifted && pl->textWrap() == 1 && !pl->allowOverlap()) {
            for (const FloatSpot& o : spots) {
                const model::ObjectPlacement* op = LineLayout::placementOf(*o.control);
                if (op->textWrap() != 1 || op->vertRelTo() != 2) continue;
                s.y = std::max(s.y, o.y + o.height + op->outerMargin[3] + pl->outerMargin[2]);
            }
        }
        // Only square-wrapped objects: the stored lines already place objects above and below text.
        if (pl->textWrap() == 0 && pl->vertRelTo() == 2 && pl->flowWithText() && !pl->allowOverlap()) {
            for (int32_t pass = 0; pass < 16; pass++) {
                bool moved = false;
                for (const FloatSpot& o : spots) {
                    const model::ObjectPlacement* op = LineLayout::placementOf(*o.control);
                    if (op->allowOverlap() || !op->flowWithText() || op->vertRelTo() != 2) continue;
                    if (op->textWrap() != 0) continue;
                    bool across = s.x - pl->outerMargin[0] < o.x + op->width + op->outerMargin[1] &&
                                  o.x - op->outerMargin[0] < s.x + pl->width + pl->outerMargin[1];
                    bool down = s.y - pl->outerMargin[2] < o.y + o.height + op->outerMargin[3] &&
                                o.y - op->outerMargin[2] < s.y + s.height + pl->outerMargin[3];
                    if (across && down) {
                        s.y = o.y + o.height + op->outerMargin[3] + pl->outerMargin[2];
                        s.stacked = true;
                        moved = true;
                    }
                }
                if (!moved) break;
            }
        }
        spots.push_back(s);
    }
    return spots;
}

// [한글] 떠 있는 개체 중 지정한 층(-1 전부, 2 글 뒤, 3 글 앞, 0/1 글과 함께)만 그린다.
void ParagraphRenderer::drawFloats(RenderContext& ctx, Device& dev, const model::Paragraph& para, double paraTop,
                                   double areaX, double areaWidth, int32_t layer, double listTop) {
    std::vector<FloatSpot> spots = floatSpots(ctx, para, paraTop, areaX, areaWidth, listTop);
    std::vector<const FloatSpot*> chosen;
    for (const FloatSpot& s : spots) {
        int32_t wrap = LineLayout::placementOf(*s.control)->textWrap();
        int32_t objLayer = wrap == 2 ? 2 : wrap == 3 ? 3 : 0;
        if (layer >= 0 && objLayer != layer) continue;
        chosen.push_back(&s);
    }
    std::stable_sort(chosen.begin(), chosen.end(), [](const FloatSpot* a, const FloatSpot* b) {
        return LineLayout::placementOf(*a->control)->zOrder < LineLayout::placementOf(*b->control)->zOrder;
    });
    for (const FloatSpot* s : chosen) {
        // [한글] 바탕쪽의 어울림 그림이 종이 옆으로 삐져나가면 한컴 2024는 그리지 않는다 (m045, m046 의 옆 색인).
        // 글 앞, 글 뒤, 위아래 배치의 바탕쪽 개체는 그대로 그린다.
        // Hancom leaves out a square-wrapped master-page object that runs past the side of the paper.
        const model::ObjectPlacement* pl = LineLayout::placementOf(*s->control);
        if (ctx.masterPage && pl->textWrap() == 0 && pl->horzRelTo() == 0 &&
            (s->x < -1 || s->x + pl->width > ctx.paperWidth + 1)) {
            continue;
        }
        if (ctx.cellFloats != nullptr && pl->vertRelTo() != 2 && pl->textWrap() == 3 && !pl->flowWithText()) {
            ctx.cellFloats->push_back({s->control, s->x, s->y});
            continue;
        }
        ObjectRenderer::draw(ctx, dev, *s->control, s->x, s->y);
    }
}

// [한글] 글자처럼 취급한 표가 저장된 줄 높이보다 얼마나 더 내려가는지 (저장 뒤 표가 커진 경우; 맞으면 0).
double ParagraphRenderer::inlineOverflow(RenderContext& ctx, const model::Paragraph& para,
                                         const std::vector<model::LineSeg>& segs, size_t line) {
    if (ctx.synthesized(para)) return 0;  // broken here: line heights already include objects
    std::vector<const model::Control*> objects;
    std::vector<const model::Control*> fields;
    LineLayout::inlineControls(para, objects, fields);
    if (objects.empty()) return 0;
    int32_t n = static_cast<int32_t>(para.text.size());
    int32_t from = segs[line].textStart;
    int32_t to = line + 1 < segs.size() ? segs[line + 1].textStart : n;
    double tallest = 0;
    size_t o = 0;
    for (int32_t i = 0; i < n && i < to; i++) {
        if (para.text[static_cast<size_t>(i)] != model::OBJECT_CHAR) continue;
        const model::Control* c = o < objects.size() ? objects[o] : nullptr;
        o++;
        if (i < from || c == nullptr || c->kind() != model::ControlKind::Table) continue;
        const auto& table = static_cast<const model::TableControl&>(*c);
        if (!table.placement.treatAsChar()) continue;
        tallest = std::max(tallest, TableRenderer::geometry(ctx, table).rowY.back() +
                                        table.placement.outerMargin[2] + table.placement.outerMargin[3]);
    }
    return std::max(0.0, tallest - segs[line].lineHeight);
}

// [한글] 문단 하나의 떠 있는 개체 기준 위치 (floatTops 의 한 문단 판).
double ParagraphRenderer::floatAnchorTop(RenderContext& ctx, const model::Paragraph& para, double top,
                                         double prevEnd, bool stored) {
    if ((!stored && ctx.synthesized(para)) || para.lineSegs.empty()) return top;
    double extent = 0;  // room the stored layout left above the first line for such objects
    for (const auto& c : para.controls) {
        if (!model::isObjectKind(c->kind())) continue;
        const model::ObjectPlacement* pl = LineLayout::placementOf(*c);
        // [한글] 어울림(0) 개체도 센다: 폭이 넓어 옆에 글이 못 오면 저장된 배치가 첫 줄을 그 아래로
        // 내린다. 아래의 빈칸 높이 검사가 그런 경우만 고른다.
        // Square-wrapped objects too: one too wide for text beside it pushes the first line below.
        if (pl == nullptr || pl->treatAsChar() || pl->vertRelTo() != 2 || pl->textWrap() > 1) continue;
        extent = std::max(extent, static_cast<double>(pl->vertOffset + pl->outerMargin[2] + pl->height +
                                                      pl->outerMargin[3]));
    }
    if (extent <= 0) {
        // [한글] 글 앞·뒤 개체만 있는 문단: 문단 기준 개체는 문단 위 간격 앞(문단 위 끝)에서 잰다 (한컴 2024,
        // 머리말 문단 위 간격 400 에 오프셋 56 인 글상자가 머리말 영역 위 끝 + 56 에 놓인다).
        // Objects relative to a paragraph count from its top edge, before its spacing.
        double sb = ctx.paraShape(para.paraShapeId).spacingBefore;
        if (sb > 0 && std::abs(top - prevEnd - sb) <= 1) return prevEnd;
        return top;
    }
    double start = prevEnd + ctx.paraShape(para.paraShapeId).spacingBefore;
    // Only when the gap is the room for these objects (not for an earlier object beside the text).
    double gap = top - start;
    if (gap >= extent - 100 && gap <= extent + 1000) return start;
    // [한글] 목록 맨 앞 문단은 위로 비켜 놓은 개체를 오프셋 0 으로 보고(위 끝 밖으로 나가지 않음) 그 아래에
    // 첫 줄을 둔다. 문단 위 간격은 개체 자리 위에 더하지 않는다 (한컴 2024 표지: 위 간격 200, 오프셋
    // -1559, 높이 3240 인 그림 아래 첫 줄이 3240).
    // The first paragraph of a list: objects moved above count from offset 0, and the first line
    // sits right below them (its spacing before is not added on top).
    if (prevEnd <= 0) {
        double room = 0;
        double stack = 0;  // several placed above and below text go one below another
        for (const auto& c : para.controls) {
            if (!model::isObjectKind(c->kind())) continue;
            const model::ObjectPlacement* pl = LineLayout::placementOf(*c);
            if (pl == nullptr || pl->treatAsChar() || pl->vertRelTo() != 2 || pl->textWrap() > 1) continue;
            const double full = static_cast<double>(pl->outerMargin[2]) + pl->height + pl->outerMargin[3];
            room = std::max(room, std::max(0, pl->vertOffset) + full);
            stack = std::max(stack, static_cast<double>(std::max(0, pl->vertOffset))) + full;
        }
        if (room > 0 && (std::abs(top - room) <= 100 || std::abs(top - stack) <= 100)) return 0;
    }
    // [한글] 첫 줄이 문단 위 간격만큼만 내려와 있으면 위아래 배치 개체도 간격 앞(문단 위 끝)에서 잰다 (doc01 5쪽 그림).
    // The paragraph's own spacing does not lower its objects.
    const double before = ctx.paraShape(para.paraShapeId).spacingBefore;
    if (before > 0 && std::abs(top - prevEnd - before) <= 1) return prevEnd;
    return top;
}

// [한글] 칸마다 쪽을 나눈 표(layout::CellPager)의 칸에서 문단 k 의 떠 있는 개체를 놓을 기준 위치. 바로 앞 문단과 같은 조각에
// 이어져 있으면 문단 위 간격 앞이다 (doc01 5쪽 그림).
// Where the floating objects of paragraph k go in a cell split by CellPager.
double ParagraphRenderer::cellFloatTop(RenderContext& ctx, const std::vector<model::Paragraph>& paras,
                                       const std::vector<std::vector<double>>& tops, size_t k) {
    if (tops[k].empty()) return 0;
    if (k == 0 || tops[k - 1].empty() || paras[k - 1].lineSegs.empty()) return tops[k][0];
    const model::LineSeg& last = paras[k - 1].lineSegs.back();
    const double prevEnd = tops[k - 1].back() + last.lineHeight + std::max(0, last.lineSpacing) + ctx.paraShape(paras[k - 1].paraShapeId).spacingAfter;
    const double before = ctx.paraShape(paras[k].paraShapeId).spacingBefore;
    if (before > 0 && std::abs(tops[k][0] - prevEnd - before) <= 1) return prevEnd;
    // [한글] 저장된 첫 줄이 자기 표 아래로 내려가 있으면 표는 앞 문단 끝에 놓인다 (issue1949의 5.1.7.3 표).
    // A first line stored below its own object: the object starts where the paragraph before ended.
    return tops[k][0] - prevEnd > 1000 ? floatAnchorTop(ctx, paras[k], tops[k][0], prevEnd, true) : tops[k][0];
}

// [한글] 목록의 문단마다 떠 있는 개체를 놓을 기준 위치: 보통 첫 줄 위, 저장된 배치가 첫 줄을 자기 표 아래에 둔 경우엔 문단이 시작한 곳.
std::vector<double> ParagraphRenderer::floatTops(RenderContext& ctx, const std::vector<model::Paragraph>& paras,
                                                 double width, const std::vector<std::vector<double>>& tops) {
    std::vector<double> out;
    out.reserve(paras.size());
    if (ctx.cellTops.count(&paras) != 0) {
        for (size_t k = 0; k < paras.size(); k++) out.push_back(k < tops.size() ? cellFloatTop(ctx, paras, tops, k) : 0.0);
        return out;
    }
    double flow = 0;
    for (size_t k = 0; k < paras.size(); k++) {
        const std::vector<model::LineSeg>& segs = ctx.lineSegs(paras[k], width);
        out.push_back(segs.empty() ? flow : floatAnchorTop(ctx, paras[k], tops[k][0], flow));
        if (!segs.empty()) {
            const model::LineSeg& last = segs.back();
            flow = tops[k].back() + last.lineHeight + (ctx.synthesized(paras[k]) ? last.lineSpacing : std::max(0, last.lineSpacing)) +
                   ctx.paraShape(paras[k].paraShapeId).spacingAfter;
            // [한글] 첫 줄이 자기 위아래 배치 개체와 같은 높이에 저장되고 다음 문단이 그 개체 바로 아래에서
            // 시작하면, 그 사이 빈칸은 이 개체의 자리다. 다음 문단의 개체 자리로 보면 두 개체가 겹친다.
            // Room between this paragraph and the next that this paragraph's own object fills is not
            // room for the next paragraph's object.
            if (k + 1 < paras.size() && !tops[k + 1].empty() && !ctx.synthesized(paras[k])) {
                double below = 0;
                for (const auto& c : paras[k].controls) {
                    if (!model::isObjectKind(c->kind())) continue;
                    const model::ObjectPlacement* pl = LineLayout::placementOf(*c);
                    if (pl == nullptr || pl->treatAsChar() || pl->vertRelTo() != 2 || pl->textWrap() != 1) continue;
                    below = std::max(below, static_cast<double>(pl->vertOffset + pl->outerMargin[2] + pl->height +
                                                                pl->outerMargin[3]));
                }
                below += out.back();
                if (below > flow && std::abs(tops[k + 1][0] - below) <= 100) flow = below;
            }
        }
    }
    return out;
}

// [한글] 저장된 줄이 앞 문단의 위아래 배치 표와 겹치면 (다른 프로그램이 다른 칸 크기로 배치) 줄 정보를 버리고 다시 배치하게 표시한다. 표시했으면 true.
bool ParagraphRenderer::discardStaleLines(RenderContext& ctx, const std::vector<model::Paragraph>& paras,
                                          double width) {
    // Stored lines that run over a table placed above and below text in an earlier paragraph
    // were laid out for other cell sizes (written by another program): the list is laid out
    // again here, as Hancom does.
    // A list laid out again once is laid out again every time it is measured or drawn: its
    // paragraphs no longer have stored lines, so the check below would not find it stale again
    // and the list would be placed differently (e.g. the table's row height measured with the
    // list laid out again, the cell drawn with it placed the other way).
    // [한글] 한 번 다시 배치한 목록은 그 뒤로도 늘 다시 배치한 목록이다. 줄 정보를 버린 뒤에는 아래
    // 검사가 낡음을 다시 찾지 못해, 처음(표 높이 계산)과 나중(그리기)에 위치가 달라졌다.
    for (const model::Paragraph& para : paras) {
        if (ctx.storedLinesDiscarded(para)) return true;
    }
    double floatBottom = 0;
    double prevEnd = 0;
    double lastVp = -1e18;
    bool stale = false;
    for (const model::Paragraph& para : paras) {
        if (ctx.synthesized(para) || para.lineSegs.empty()) continue;
        const std::vector<model::LineSeg>& segs = ctx.lineSegs(para, width);
        if (segs[0].vertPos + 1 < lastVp) {
            // Positions start again where the authoring program split the list across pages.
            floatBottom = 0;
            prevEnd = 0;
        } else if (segs[0].vertPos + 1 < floatBottom) {
            stale = true;
            break;
        }
        lastVp = segs.back().vertPos;
        double anchor = floatAnchorTop(ctx, para, segs[0].vertPos, prevEnd);
        prevEnd = segs.back().vertPos + segs.back().lineHeight + std::max(0, segs.back().lineSpacing) +
                  ctx.paraShape(para.paraShapeId).spacingAfter;
        for (const auto& c : para.controls) {
            if (c->kind() != model::ControlKind::Table) continue;
            const auto& table = static_cast<const model::TableControl&>(*c);
            const model::ObjectPlacement& pl = table.placement;
            if (pl.treatAsChar() || pl.vertRelTo() != 2 || pl.textWrap() != 1) continue;
            floatBottom = std::max(floatBottom, anchor + anchorOffset(ctx, para, table, width) +
                                                    pl.vertOffset + pl.outerMargin[2] +
                                                    TableRenderer::geometry(ctx, table).rowY.back() +
                                                    pl.outerMargin[3]);
        }
    }
    if (!stale) return false;
    for (const model::Paragraph& para : paras) ctx.discardStoredLines(para);
    return true;
}

namespace {
/// Columns set by a column definition at the start of a list (e.g. a text box laid out in two
/// columns): count and gap, 1 when there is none.
// [한글] 목록 안 단 정의에서 단 수와 단 간격.
void listColumns(const std::vector<model::Paragraph>& paras, int32_t& count, double& gap,
                 const model::GenericControl** def = nullptr) {
    count = 1;
    gap = 0;
    if (def != nullptr) *def = nullptr;
    if (paras.empty()) return;
    for (const auto& c : paras[0].controls) {
        const auto* g = dynamic_cast<const model::GenericControl*>(c.get());
        if (g != nullptr && g->kind() == model::ControlKind::ColumnDef && g->columnCount > 1) {
            count = std::min<int32_t>(g->columnCount, 255);
            gap = g->columnGap;
            if (def != nullptr) *def = g;
        }
    }
}
} // namespace

namespace {
// [한글] 문단에 공백이 아닌 글자가 하나라도 있는지 (빈 줄·공백 줄은 겹쳐도 아무것도 찍히지 않는다).
bool visibleText(const model::Paragraph& para) {
    for (char16_t c : para.text) {
        if (c > 32 && c != 0x3000) return true;
    }
    return false;
}

namespace {
/// [한글] 문단 위아래 간격이 저장된 줄 위치에 실제로 얼마나 들어갔는지의 비율 (1 또는 0.5). 쪽 나눔 없이 이어진 두 문단의
/// 저장 위치 차이에서 얻는다. 알 수 없으면 0 (간격을 더하지 않는다).
/// How much of the paragraph spaces the stored line positions hold (1 or 0.5), read from two paragraphs
/// stored one after the other; 0 when unknown.
double storedSpaceScale(RenderContext& ctx, const std::vector<model::Paragraph>& paras, double width) {
    for (size_t k = 1; k < paras.size(); k++) {
        if (ctx.synthesized(paras[k - 1]) || ctx.synthesized(paras[k]) || !paras[k - 1].controls.empty()) continue;
        const std::vector<model::LineSeg>& prev = ctx.lineSegs(paras[k - 1], width);
        const std::vector<model::LineSeg>& next = ctx.lineSegs(paras[k], width);
        if (prev.empty() || next.empty()) continue;
        const int32_t space = std::max(0, ctx.paraShape(paras[k - 1].paraShapeId).spacingAfter) +
                              std::max(0, ctx.paraShape(paras[k].paraShapeId).spacingBefore);
        if (space <= 0) continue;
        const int32_t stored = next.front().vertPos - (prev.back().vertPos + prev.back().lineHeight + std::max(0, prev.back().lineSpacing));
        if (std::abs(stored - space) <= 2) return 1.0;
        if (std::abs(stored - space / 2) <= 2) return 0.5;
    }
    return 0;
}
} // namespace

} // namespace

// [한글] 칸 첫 문단에 붙는 단 정의는 그려지는 것이 아니므로 세지 않는다.
// Column definitions (kept in the first paragraph of a list) draw nothing and do not count.
static bool holdsControls(const model::Paragraph& para) {
    for (const auto& c : para.controls) {
        if (c->kind() != model::ControlKind::ColumnDef) return true;
    }
    return false;
}

// [한글] 글자처럼 취급한 표를 품은 문단인지.
static bool holdsInlineTable(const model::Paragraph& para) {
    for (const auto& c : para.controls) {
        if (c->kind() == model::ControlKind::Table && static_cast<const model::TableControl&>(*c).placement.treatAsChar()) return true;
    }
    return false;
}

// [한글] 목록의 줄마다 목록 위에서부터의 위치 (문단별). 저장된 위치를 쓰되, 작성 프로그램이 쪽에서 나눈 곳 뒤는 이어 붙이고,
// 줄 정보가 없는 문단은 흘려서 놓는다. 다시 배치한 줄은 그 앞의 위아래 배치 표 아래로 간다.
std::vector<std::vector<double>> ParagraphRenderer::lineTops(RenderContext& ctx,
                                                              const std::vector<model::Paragraph>& paras,
                                                              double width, std::vector<int32_t>* columnsOut) {
    // [한글] 칸마다 쪽을 나눈 표의 칸은 줄 위치가 이미 정해져 있다 (layout::CellPager).
    // Cells of a table split cell by cell have their line positions fixed.
    auto fixed = ctx.cellTops.find(&paras);
    if (fixed != ctx.cellTops.end()) {
        if (columnsOut != nullptr) {
            columnsOut->clear();
            for (const std::vector<double>& t : fixed->second) columnsOut->insert(columnsOut->end(), t.size(), 0);
        }
        return fixed->second;
    }
    // Lines laid out again go below the tables placed above and below text before them.
    const bool relaid = discardStaleLines(ctx, paras, width);
    // [한글] 저장된 줄 정보가 하나도 없는 목록(다른 프로그램이 만든 문서 등)은 위아래 배치 표 아래로
    // 다음 문단을 놓아 줄 저장 위치가 없으므로, 다시 배치한 목록처럼 표 아래에서 이어 간다.
    // A list with no stored lines at all has no stored positions below its tables either: its
    // paragraphs go below them, as in a list laid out again.
    bool anyStored = false;
    for (const model::Paragraph& p : paras) anyStored = anyStored || !p.lineSegs.empty();
    const bool flowBelowFloats = relaid || !anyStored;
    std::vector<std::vector<double>> tops;
    tops.reserve(paras.size());
    double flow = 0;       // bottom of the previous paragraph, for paragraphs without stored lines
    double base = 0;       // shift of stored positions after a split point
    double lastVp = -1e18; // previous stored position
    int32_t lastColumnStart = -1; // previous stored line's start and width
    int32_t lastSegWidth = -1;
    bool lastHadControls = false; // the previous paragraph holds controls (objects, equations, fields)
    bool lastInlineTable = false; // the previous paragraph holds a table set like a character
    bool lastHadText = false;     // the previous paragraph prints some text
    const double spaceScale = storedSpaceScale(ctx, paras, width);
    double lastEnd = 0;    // where the line after the previous one starts
    int32_t lastAfter = 0; // space after the previous paragraph
    double floatBottom = 0; // bottom of tables placed above and below text in earlier paragraphs
    double prevFlow = 0;    // bottom of the previous paragraph
    int32_t columns = 1;
    double columnGap = 0;
    listColumns(paras, columns, columnGap);
    int32_t column = 0;
    if (columnsOut != nullptr) columnsOut->clear();
    for (const model::Paragraph& para : paras) {
        const std::vector<model::LineSeg>& segs = ctx.lineSegs(para, width);
        std::vector<double> t;
        t.reserve(segs.size());
        bool synth = ctx.synthesized(para);
        for (const model::LineSeg& seg : segs) {
            double top;
            if (synth) {
                if (flowBelowFloats && t.empty() && flow < floatBottom) flow = floatBottom;
                top = flow + seg.vertPos;
                if (columnsOut != nullptr) columnsOut->push_back(column);
            } else {
                // Stored positions start again at 0 where the authoring program split the list
                // across pages (e.g. a table cell continued on the next page): run them on.
                // A restart below a table placed above and below text goes below that table.
                // In a list laid out in columns, a restart begins the next column instead.
                // A paragraph starting at the same stored position as the one before it is a
                // restart too there.
                bool restart = seg.vertPos + 1 < lastVp || (columns > 1 && t.empty() && seg.vertPos <= lastVp);
                if (restart && column + 1 < columns) {
                    column++;
                    base = 0;
                } else if (seg.vertPos + 1 < lastVp) {
                    // [한글] 문단 사이에서 끊긴 저장 위치를 이을 때는 앞 문단의 아래 간격과 이 문단의 위 간격도 둔다
                    // (doc02 64쪽: 간격이 빠지면 한컴이 다음 쪽으로 넘긴 줄이 앞 쪽에 들어간다).
                    // A restart between paragraphs keeps the space after the one before and before this one.
                    // 간격 값을 절반으로 쓰는 문서도 있어, 끊기지 않은 이웃 문단의 저장 위치에서 비율을 얻는다 (spaceScale).
                    // Some documents use half the value; the scale comes from neighbours stored without a restart.
                    const int32_t before = ctx.paraShape(para.paraShapeId).spacingBefore;
                    const double gap = t.empty() ? (std::max(0, lastAfter) + std::max(0, before)) * spaceScale : 0.0;
                    base = std::max(lastEnd + gap, t.empty() ? floatBottom : 0.0) - seg.vertPos;
                } else if (t.empty() && seg.vertPos <= lastVp && base + seg.vertPos < lastEnd - 1 && visibleText(para) && lastHadText &&
                           !holdsControls(para) && !lastHadControls && seg.columnStart == lastColumnStart && seg.segmentWidth == lastSegWidth) {
                    // [한글] 글자가 있는 새 문단이 글자가 있는 앞 문단의 마지막 줄과 같은 저장 위치·폭에
                    // 있으면(저장 값이 낡음) 그대로 두면 두 줄이 겹쳐 찍힌다. 앞 줄 다음 자리로 이어
                    // 놓는다. 개체가 있는 문단과 빈 줄은 저장된 대로 둔다.
                    // A paragraph stored at the same position as the previous line (stale stored
                    // positions) would print on top of it: it follows that line instead.
                    base = lastEnd - seg.vertPos;
                } else if (t.empty() && columns == 1 && seg.vertPos == lastVp && base + seg.vertPos < lastEnd - 1 &&
                           seg.vertPos <= std::max(0, ctx.paraShape(para.paraShapeId).spacingBefore) &&
                           (lastInlineTable || (lastHadText && !lastHadControls)) &&
                           holdsInlineTable(para) && seg.columnStart == lastColumnStart && seg.segmentWidth == lastSegWidth) {
                    // [한글] 글자처럼 놓인 표만 한 줄인 문단이 이어지고 둘 다 쪽 맨 위 위치로 저장돼 있으면, 앞 표가 쪽을
                    // 채워 한컴이 다음 쪽에 놓은 것이다. 저장 위치가 줄어들지 않아 끊긴 곳으로 보이지 않으므로 따로 잇는다.
                    // Paragraphs of inline tables both stored at the top of a page: the second one was on
                    // the next page, though its position does not go back. It follows the first.
                    // 글 한 줄 다음의 표도 같다 (한컴 2020 PDF: 표 이름만 앞 쪽에 남음). / So did a table after a line of text.
                    base = lastEnd - seg.vertPos;
                } else if (!t.empty() && seg.vertPos <= lastVp && base + seg.vertPos < lastEnd - 1 &&
                           seg.columnStart == lastColumnStart && seg.segmentWidth == lastSegWidth) {
                    // [한글] 한 문단 안에서 다음 줄이 앞 줄과 같은 저장 위치에 있으면(저장 값이 낡음,
                    // 예: 높이가 0으로 저장된 칸의 둘째 줄) 두 줄이 겹쳐 찍힌다. 한컴 2024는 줄을 따로
                    // 놓으므로 앞 줄 다음 자리로 잇는다. 같은 높이에 시작 위치가 다른 조각(개체를 피해
                    // 나뉜 한 줄)은 저장된 대로 둔다.
                    // A later line of the same paragraph stored at the same position as the line
                    // before it (stale stored positions) would print on top of it: it follows that
                    // line. Pieces of one line split around an object (other start) stay as stored.
                    base = lastEnd - seg.vertPos;
                }
                if (columnsOut != nullptr) columnsOut->push_back(column);
                top = base + seg.vertPos;
                lastVp = seg.vertPos;
                lastColumnStart = seg.columnStart;
                lastSegWidth = seg.segmentWidth;
            }
            // A table in the line that grew past the stored line height pushes what follows.
            double extra = inlineOverflow(ctx, para, segs, t.size());
            base += extra;
            lastEnd = top + seg.lineHeight + extra + std::max(0, seg.lineSpacing);
            t.push_back(top);
        }
        double anchor = t.empty() ? flow : floatAnchorTop(ctx, para, t[0], prevFlow);
        if (!segs.empty()) {
            const model::LineSeg& last = segs.back();
            flow = t.back() + last.lineHeight + (synth ? last.lineSpacing : std::max(0, last.lineSpacing)) + ctx.paraShape(para.paraShapeId).spacingAfter;
        }
        prevFlow = flow;
        lastAfter = segs.empty() ? 0 : ctx.paraShape(para.paraShapeId).spacingAfter;
        lastHadControls = holdsControls(para);
        lastInlineTable = holdsInlineTable(para);
        lastHadText = visibleText(para);
        if (!t.empty()) {
            for (const auto& c : para.controls) {
                if (c->kind() != model::ControlKind::Table) continue;
                const auto& table = static_cast<const model::TableControl&>(*c);
                const model::ObjectPlacement& pl = table.placement;
                if (pl.treatAsChar() || pl.vertRelTo() != 2 || pl.textWrap() != 1) continue;
                floatBottom = std::max(floatBottom, anchor + anchorOffset(ctx, para, table, width) +
                                                        pl.vertOffset + pl.outerMargin[2] +
                                                        TableRenderer::geometry(ctx, table).rowY.back() +
                                                        pl.outerMargin[3]);
            }
        }
        tops.push_back(std::move(t));
    }
    return tops;
}

namespace {
/// 표 칸·글상자 안 문단의 배경(문단 모양의 테두리/배경). 같은 테두리/배경을 쓰는 이어진
/// 문단들을 첫 줄 위부터 마지막 줄 아래까지 한 상자로 칠한다. 한컴은 칸 안 문단의 배경색만
/// 칠하고 테두리 선은 그리지 않으며, 흰색 배경은 칸 배경을 덮지 않으므로 칠하지 않는다.
// [한글] 목록 안 문단 테두리/배경을 줄보다 먼저 그린다.
void drawListBackgrounds(RenderContext& ctx, Device& dev, const std::vector<model::Paragraph>& paras,
                         const std::vector<std::vector<double>>& tops, double x, double y, double width) {
    auto visibleFill = [&](int32_t id) -> const model::BorderFill* {
        const model::BorderFill* bf = ctx.borderFill(id);
        if (bf == nullptr) return nullptr;
        bool solid = (bf->fillType & 1) != 0 && bf->backgroundColor != -1 &&
                     (bf->backgroundColor & 0xFFFFFF) != 0xFFFFFF && bf->alpha < 255;
        bool other = (bf->fillType & 6) != 0;
        bool lines = ctx.listParagraphBorders && (bf->left.type != 0 || bf->right.type != 0 || bf->top.type != 0 ||
                                                  bf->bottom.type != 0);
        return solid || other || lines ? bf : nullptr;
    };
    size_t k = 0;
    while (k < paras.size()) {
        const model::ParaShape& ps = ctx.paraShape(paras[k].paraShapeId);
        const model::BorderFill* bf = visibleFill(ps.borderFillId);
        if (bf == nullptr || tops[k].empty()) {
            k++;
            continue;
        }
        double top = tops[k].front();
        double bottom = top;
        size_t j = k;
        for (; j < paras.size(); j++) {
            if (ctx.paraShape(paras[j].paraShapeId).borderFillId != ps.borderFillId || tops[j].empty()) break;
            const std::vector<model::LineSeg>& segs = ctx.lineSegs(paras[j], width);
            for (size_t i = 0; i < segs.size() && i < tops[j].size(); i++) {
                // [한글] 머리말·꼬리말 문단의 아래 테두리 선은 줄 간격까지 지난 자리에 놓인다 (n061 문서의 한컴 2024 PDF).
                // In headers and footers the bottom border lies below the line's spacing.
                const double spacing = ctx.listParagraphBorders ? std::max(0, segs[i].lineSpacing) : 0;
                bottom = std::max(bottom, tops[j][i] + segs[i].lineHeight + spacing);
            }
        }
        double bx = x + ps.leftMargin - ps.borderSpacing[0];
        double bw = width - ps.leftMargin - ps.rightMargin + ps.borderSpacing[0] + ps.borderSpacing[1];
        double by = y + top - ps.borderSpacing[2];
        double bh = bottom - top + ps.borderSpacing[2] + ps.borderSpacing[3];
        if (bw > 0 && bh > 0) {
            BorderPainter::fill(ctx, dev, *bf, bx, by, bw, bh);
            if (ctx.listParagraphBorders) BorderPainter::borders(dev, *bf, bx, by, bw, bh);
        }
        k = std::max(j, k + 1);
    }
}
} // namespace

// [한글] 문단 목록을 (x, y) 에 그린다: 배경 → 떠 있는 개체(글 뒤) → 줄 → 떠 있는 개체(나머지).
void ParagraphRenderer::drawList(RenderContext& ctx, Device& dev, const std::vector<model::Paragraph>& paras,
                                 double x, double y, double width) {
    // [한글] 칸 목록이면 그 위 끝(TableRenderer 가 넘김). 안쪽 목록(칸 속 글상자 등)에는 넘기지 않는다.
    const double listTop = ctx.cellListTop;
    ctx.cellListTop = -1e18;
    std::vector<int32_t> lineColumn;
    std::vector<std::vector<double>> tops = lineTops(ctx, paras, width, &lineColumn);
    std::vector<double> anchors = floatTops(ctx, paras, width, tops);
    int32_t columns = 1;
    double columnGap = 0;
    const model::GenericControl* columnDef = nullptr;
    listColumns(paras, columns, columnGap, &columnDef);
    double columnWidth = (width - columnGap * (columns - 1)) / columns;
    if (columns == 1) drawListBackgrounds(ctx, dev, paras, tops, x, y, width);
    std::vector<double> columnBottom(static_cast<size_t>(columns), 0.0);  // [한글] 단마다 가장 아래 줄의 아래 끝
    size_t n = 0;
    for (size_t k = 0; k < paras.size(); k++) {
        const model::Paragraph& para = paras[k];
        const std::vector<model::LineSeg>& segs = ctx.lineSegs(para, width);
        const std::vector<double>& t = tops[k];
        double paraTop = y + anchors[k];
        drawFloats(ctx, dev, para, paraTop, x, width, 2, listTop);
        for (int32_t i = 0; i < static_cast<int32_t>(segs.size()); i++, n++) {
            double cx = x;
            if (columns > 1 && n < lineColumn.size()) {
                cx += lineColumn[n] * (columnWidth + columnGap);
                size_t col = static_cast<size_t>(std::max(0, std::min(columns - 1, lineColumn[n])));
                const model::LineSeg& seg = segs[static_cast<size_t>(i)];
                columnBottom[col] = std::max(columnBottom[col], t[static_cast<size_t>(i)] +
                                                                    (seg.lineHeight > 0 ? seg.lineHeight : seg.textHeight));
            }
            drawLine(ctx, dev, para, segs, i, cx, y + t[static_cast<size_t>(i)], columns > 1 ? columnWidth : width);
        }
        drawFloats(ctx, dev, para, paraTop, x, width, 0, listTop);
        drawFloats(ctx, dev, para, paraTop, x, width, 3, listTop);
    }
    // [한글] 글상자·칸 안 단의 구분선: 단 사이 간격 가운데에, 목록 위에서 양옆 단 가운데 더 긴 단의
    // 아래 끝까지 (한컴 2024: 선마다 아래 끝이 다르다).
    // Separator lines of columns inside a text box: from the top to the bottom of the longer of
    // the two columns beside each line.
    if (columnDef != nullptr && columnDef->columnLineType > 0) {
        for (int32_t k = 0; k + 1 < columns; k++) {
            double bottom = std::max(columnBottom[static_cast<size_t>(k)], columnBottom[static_cast<size_t>(k) + 1]);
            if (bottom <= 0) continue;
            double lx = x + (k + 1) * columnWidth + k * columnGap + columnGap / 2;
            dev.drawLine(lx, y, lx, y + bottom, Device::borderWidth(columnDef->columnLineWidth),
                         RenderContext::colorRef(columnDef->columnLineColor), columnDef->columnLineType);
        }
    }
}

// [한글] 개체 위나 아래에 달린 캡션의 높이 (개체와의 간격 포함). 옆에 달린 캡션과 캡션 없는 개체는 0.
double ParagraphRenderer::captionHeight(RenderContext& ctx, const model::Control& control) {
    const model::Caption& cap = control.caption;
    const model::ObjectPlacement* pl = LineLayout::placementOf(control);
    if (pl == nullptr || cap.side < 2 || cap.list < 0 || cap.list >= static_cast<int32_t>(control.lists.size())) return 0;
    return cap.gap + listHeight(ctx, control.lists[static_cast<size_t>(cap.list)], pl->width);
}

// [한글] 목록의 떠 있는 개체가 닿는 가장 아래 (마지막 줄보다 아래일 수 있음).
double ParagraphRenderer::floatExtent(RenderContext& ctx, const std::vector<model::Paragraph>& paras, double width,
                                      bool inCell) {
    // How far objects placed beside or above and below the text of their paragraph reach.
    std::vector<std::vector<double>> tops = lineTops(ctx, paras, width);
    std::vector<double> anchors = floatTops(ctx, paras, width, tops);
    double bottom = 0;
    for (size_t k = 0; k < paras.size(); k++) {
        for (const auto& c : paras[k].controls) {
            if (!model::isObjectKind(c->kind())) continue;
            const model::ObjectPlacement* pl = LineLayout::placementOf(*c);
            if (pl == nullptr || pl->treatAsChar() || pl->vertRelTo() != 2) continue;
            int32_t wrap = pl->textWrap();
            if (wrap != 0 && wrap != 1) continue;
            // [한글] 개체는 위 바깥 여백만큼 내려 놓이므로(ObjectRenderer::floatPosition) 닿는 끝에도 그 여백이 들어간다.
            // An object sits below its top outer margin.
            // (칸 속 개체는 칸 위 끝 아래에 놓인다: floatSpots 의 listTop)
            double top = anchors[k] + pl->vertOffset + pl->outerMargin[2];
            if (inCell) top = std::max(0.0, top);
            bottom = std::max(bottom, top + pl->height + captionHeight(ctx, *c) + pl->outerMargin[3]);
        }
    }
    return bottom;
}

// [한글] 세로쓰기: 저장된 줄의 세로 위치(vertPos)가 오른쪽 끝에서 왼쪽으로 잰 단 위치, 줄 높이가 단 폭이다.
// 단 안에서는 글자를 하나씩 위에서 아래로 쌓는다 (글자 높이 = 글자 크기와 폭 중 큰 값).
void ParagraphRenderer::drawLineVertical(RenderContext& ctx, Device& dev, const model::Paragraph& para,
                                         const std::vector<model::LineSeg>& segs, size_t i, double right, double top,
                                         bool ownWidth, double length, int32_t direction) {
    if (i >= segs.size()) return;
    const int32_t textLen = static_cast<int32_t>(para.text.size());
    const model::LineSeg& seg = segs[i];
    double colWidth = seg.lineHeight > 0 ? seg.lineHeight : seg.textHeight;
    double colLeft = right - colWidth;
    int32_t start = std::max(0, std::min(seg.textStart, textLen));
    int32_t end = i + 1 < segs.size() ? segs[i + 1].textStart : textLen;
    end = std::max(start, std::min(end, textLen));
    // [한글] 단 길이(length)를 주면 문단 정렬(가운데·오른쪽)을 세로로 적용한다: 0 회차는 길이만 재고 1 회차에 그린다.
    // With a column length the paragraph's centre or right alignment moves the text down the column:
    // pass 0 only measures, pass 1 draws.
    double y = top + seg.columnStart;
    const model::Align align = length > 0 ? ctx.paraShape(para.paraShapeId).align() : model::Align::Left;
    const bool moved = align == model::Align::Center || align == model::Align::Right;
    double trailing = 0;  // letter spacing after the last character
    for (int32_t pass = moved ? 0 : 1; pass < 2; pass++)
    for (int32_t c = start; c < end;) {
        char16_t ch = para.text[static_cast<size_t>(c)];
        int32_t n = (ch >= 0xD800 && ch < 0xDC00 && c + 1 < end) ? 2 : 1;
        // 글자 하나만 담은 줄을 만들어 가로 줄처럼 그린다.
        std::vector<model::LineSeg> one(2, seg);
        one[0].textStart = c;
        one[0].columnStart = 0;
        one[0].segmentWidth = static_cast<int32_t>(colWidth * 4);
        one[1].textStart = c + n;
        std::vector<LineLayout::Item> items = LineLayout::layout(ctx, para, one, 0, colWidth * 4);
        double w = 0, size = 0;
        const CharStyle* style = nullptr;
        for (const LineLayout::Item& it : items) {
            if (it.kind != LineLayout::CHAR) continue;
            w += it.width;
            style = it.style;
            if (it.style != nullptr) size = std::max(size, it.style->size);
        }
        if (!ownWidth && w > 0 && style != nullptr) {
            // [한글] 글상자와 표 칸: 글자를 글자 크기만 한 칸 가운데에 놓고, 칸마다 자간을 더해 내려간다. 빈칸은 제 폭만큼
            // 내려가고, 괄호(방향 1 이면 영문·숫자도)는 오른쪽으로 눕혀 제 폭만큼 내려간다 (한컴 2024).
            // Text boxes and cells: every character sits centred in a cell of its own size, letter spacing
            // added; a space takes its own width; brackets (and Latin for direction 1) are turned.
            int32_t units = 1;
            const int32_t cp = font::TextPainter::codePointAt(para.text, static_cast<size_t>(c), units);
            const double plain = LineLayout::advance(*style, cp, style->size);
            const double middle = colLeft + colWidth / 2;
            const bool turned = cp != ' ' && (turnedMark(cp) || (direction == 1 && cp < 0x2E80 && cp > ' '));
            if (pass == 1 && turned) {
                dev.drawCharTurned(*style->fonts, cp, middle - style->size * 0.35, y, style->size, style->scaleX, style->color);
            } else if (pass == 1 && cp != ' ') {
                one[0].segmentWidth = static_cast<int32_t>(w + 1);
                one[0].baselineGap = static_cast<int32_t>(style->size * 0.85);
                drawLine(ctx, dev, para, one, 0, middle - plain / 2, y, w + 1);
            }
            y += turned || cp == ' ' ? w : style->size * (1 + style->spacing);
            trailing = turned || cp == ' ' ? w - plain : style->size * style->spacing;
        } else if (w > 0 && pass == 1) {  // 단 길이를 넘어도 저장된 줄 배치를 따라 그린다
            one[0].segmentWidth = static_cast<int32_t>(w + 1);
            drawLine(ctx, dev, para, one, 0, colLeft + (colWidth - w) / 2, y, w + 1);
        }
        // 본문 세로쓰기(ownWidth): 한중일 글자는 정사각 칸(글자 크기)만큼, 빈칸과 그 밖의 글자는 제 폭만큼
        // 내려간다 (가로로 잡은 줄 나눔과 단 길이가 맞도록). 글상자는 모든 글자가 글자 크기 이상.
        if (ownWidth) y += ch < 0x2E80 ? w : std::max(w, size);
        c += n;
        if (pass == 0 && c >= end) {
            double room = std::max(0.0, length - (y - trailing - top));
            y = top + seg.columnStart + (align == model::Align::Center ? room / 2 : room);
        }
    }
}

void ParagraphRenderer::drawListVertical(RenderContext& ctx, Device& dev, const std::vector<model::Paragraph>& paras,
                                         double right, double top, double length, int32_t direction) {
    std::vector<std::vector<double>> tops = lineTops(ctx, paras, length);
    for (size_t k = 0; k < paras.size() && k < tops.size(); k++) {
        const std::vector<model::LineSeg>& segs = ctx.lineSegs(paras[k], length);
        for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
            drawLineVertical(ctx, dev, paras[k], segs, i, right - tops[k][i], top, false, length, direction);
        }
    }
}

// [한글] 글 뒤·글 앞 배치(textWrap 2, 3)로 문단 기준(vertRelTo 2)에 놓인 개체가 목록 맨 위에서 닿는 깊이.
double ParagraphRenderer::layeredExtent(RenderContext& ctx, const std::vector<model::Paragraph>& paras, double width,
                                        bool inCell) {
    std::vector<std::vector<double>> tops = lineTops(ctx, paras, width);
    std::vector<double> anchors = floatTops(ctx, paras, width, tops);
    double bottom = 0;
    for (size_t k = 0; k < paras.size(); k++) {
        for (const auto& c : paras[k].controls) {
            if (!model::isObjectKind(c->kind())) continue;
            const model::ObjectPlacement* pl = LineLayout::placementOf(*c);
            if (pl == nullptr || pl->treatAsChar() || pl->vertRelTo() != 2) continue;
            int32_t wrap = pl->textWrap();
            if (wrap != 2 && wrap != 3) continue;
            double top = anchors[k] + pl->vertOffset + pl->outerMargin[2];
            if (inCell) top = std::max(0.0, top);
            bottom = std::max(bottom, top + pl->height + captionHeight(ctx, *c) + pl->outerMargin[3]);
        }
    }
    return bottom;
}

// [한글] 어울림·위아래 배치(textWrap 0, 1)로 문단 기준에 놓인 개체가 목록 맨 위에서 닿는 깊이.
double ParagraphRenderer::flowingExtent(RenderContext& ctx, const std::vector<model::Paragraph>& paras, double width) {
    std::vector<std::vector<double>> tops = lineTops(ctx, paras, width);
    std::vector<double> anchors = floatTops(ctx, paras, width, tops);
    double bottom = 0;
    for (size_t k = 0; k < paras.size(); k++) {
        for (const FloatSpot& s : floatSpots(ctx, paras[k], anchors[k], 0, width)) {
            const model::ObjectPlacement* pl = LineLayout::placementOf(*s.control);
            if (pl->vertRelTo() != 2 || !pl->flowWithText() || (pl->textWrap() != 0 && pl->textWrap() != 1)) continue;
            bottom = std::max(bottom, std::max(s.y, static_cast<double>(pl->outerMargin[2])) + s.height + captionHeight(ctx, *s.control) + pl->outerMargin[3]);
        }
    }
    return bottom;
}

// [한글] 목록 내용의 높이 (마지막 줄 아래, 커진 표와 아래로 밀린 개체 포함). 칸 높이와 글상자 크기 계산에 쓴다.
double ParagraphRenderer::listHeight(RenderContext& ctx, const std::vector<model::Paragraph>& paras, double width) {
    std::vector<std::vector<double>> tops = lineTops(ctx, paras, width);
    std::vector<double> anchors = floatTops(ctx, paras, width, tops);
    double bottom = 0;
    for (size_t k = 0; k < paras.size(); k++) {
        const std::vector<model::LineSeg>& segs = ctx.lineSegs(paras[k], width);
        // [한글] 줄 안의 글자처럼 취급한 표가 저장된 줄 높이보다 커졌으면 그만큼 아래까지 닿는다
        // (lineTops 는 다음 줄만 밀어 주므로, 마지막 줄의 넘침은 여기서 더한다).
        // A table in the line that grew past the stored line height reaches that far down
        // (lineTops only pushes the lines after it).
        for (size_t i = 0; i < segs.size(); i++) {
            bottom = std::max(bottom, tops[k][i] + segs[i].lineHeight + inlineOverflow(ctx, paras[k], segs, i));
        }
        // Tables floating in the list above and below its text make the list as tall as they reach.
        double paraTop = anchors[k];
        for (const auto& c : paras[k].controls) {
            if (c->kind() != model::ControlKind::Table) continue;
            const auto& table = static_cast<const model::TableControl&>(*c);
            const model::ObjectPlacement& pl = table.placement;
            if (pl.treatAsChar() || pl.vertRelTo() != 2 || pl.textWrap() != 1) continue;
            double h = TableRenderer::geometry(ctx, table).rowY.back();
            // Only tables that grew past their stored size: the stored cell heights already
            // hold the others as the authoring program placed them.
            // (줄 정보가 저장되지 않은 문단은 칸 높이도 믿을 수 없으므로 항상 센다.)
            if (h <= pl.height + 1 && !ctx.synthesized(paras[k])) continue;
            bottom = std::max(bottom, paraTop + pl.vertOffset + pl.outerMargin[2] + h + pl.outerMargin[3]);
        }
        // Objects pushed below each other reach past the stored layout.
        std::vector<FloatSpot> spots = floatSpots(ctx, paras[k], paraTop, 0, width);
        bool anyStacked = false;
        for (const FloatSpot& s : spots) anyStacked = anyStacked || s.stacked;
        if (anyStacked) {
            for (const FloatSpot& s : spots) {
                const model::ObjectPlacement* pl = LineLayout::placementOf(*s.control);
                if (pl->vertRelTo() != 2 || !pl->flowWithText()) continue;
                bottom = std::max(bottom, s.y + s.height + pl->outerMargin[3]);
            }
        }
    }
    return bottom;
}

} // namespace render
} // namespace hwpimg
