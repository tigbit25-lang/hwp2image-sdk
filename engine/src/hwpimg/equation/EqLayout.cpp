// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/equation/EqLayout.h"

#include "hwpimg/equation/EqShapes.h"
#include "hwpimg/equation/EqSymbols.h"
#include "hwpimg/font/TextPainter.h"
#include "hwpimg/raster/Path.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>

namespace hwpimg {
namespace equation {

namespace {
// [한글] 수식 트리를 상자(EqBox: 폭, 위 높이, 아래 깊이, 글자와 선 목록)로 배치한다.
// 비율 값은 글자 크기(em)에 대한 비율: 첨자 크기 0.7배(최소 0.45), 위/아래 첨자 이동, 분수 간격,
// 이항 연산·관계·구두점 앞뒤 간격, 선 굵기.
const int32_t MAX_DEPTH = 64;
const double SCRIPT_SCALE = 0.7;
const double MIN_SCRIPT = 0.45;   // smallest script size relative to... nothing: absolute floor in em of the base
const double SUP_SHIFT = 0.43;
const double SUB_SHIFT = 0.25;
const double FRACTION_GAP = 0.15;
const double BIN_SPACE = 0.15;
const double REL_SPACE = 0.18;
const double PUNCT_SPACE = 0.17;
const double STROKE = 0.06;
const double BIGG_HEIGHT = 2.1;  // "bigg /" spans a simple fraction
const double PI = 3.14159265358979323846;
const int32_t CURVE_STEPS = 12;

// [한글] 영문자·그리스 문자 판별 (변수는 기울임으로 그림).
bool isLatinLetter(int32_t c) {
    return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
}

bool isGreek(int32_t c) {
    return (c >= 0x0391 && c <= 0x03C9) || c == 0x03D1 || c == 0x03D2 || c == 0x03D5 || c == 0x03D6 || c == 0x03F1;
}

// [한글] UTF-16 문자열을 코드포인트 배열로.
std::vector<int32_t> codePoints(const std::u16string& s) {
    std::vector<int32_t> out;
    for (size_t i = 0; i < s.size(); i++) {
        int32_t c = s[i];
        if (c >= 0xD800 && c <= 0xDBFF && i + 1 < s.size()) {
            c = 0x10000 + ((c - 0xD800) << 10) + (s[i + 1] - 0xDC00);
            i++;
        }
        out.push_back(c);
    }
    return out;
}
} // namespace

// [한글] 글꼴 스타일(일반/기울임/굵게)별 글꼴 묶음.
const font::FontSet& EqLayout::fontsFor(int32_t style) const {
    if (style == EqNode::STYLE_ITALIC) return italic_;
    if (style == EqNode::STYLE_BOLD) return bold_;
    return roman_;
}

// [한글] 글자 폭 (수식 크기 기준).
double EqLayout::advance(int32_t codePoint, int32_t style, double size) const {
    return font::TextPainter::advance(fontsFor(style), codePoint, size, 1.0);
}

// [한글] 글꼴 묶음에 글자가 있는지.
bool EqLayout::hasGlyph(int32_t codePoint, int32_t style) const {
    int32_t glyph = 0;
    fontsFor(style).find(codePoint, glyph);
    return glyph != 0;
}

// [한글] 획 목록을 (x, y) 기준선에 크기 size 로 그린다. 굵기는 줄기 굵기와 비슷하게 RULE.
void EqLayout::strokes(EqBox& box, const char* path, double x, double y, double size, double stretch) {
    double u = size / 100.0, w = RULE * size;
    double px = 0, py = 0;
    const char* p = path;
    while (*p) {
        char op = *p++;
        if (op == ' ') continue;
        double v[4] = {0, 0, 0, 0};
        int32_t count = op == 'm' || op == 'l' ? 2 : op == 'd' ? 3 : 4;
        for (int32_t k = 0; k < count; k++) {
            char* end = nullptr;
            v[k] = static_cast<double>(std::strtol(p, &end, 10));
            p = end;
        }
        double ax = x + v[0] * u, ay = y - v[1] * u * stretch;
        if (op == 'm') {
            px = ax;
            py = ay;
        } else if (op == 'l') {
            box.line(px, py, ax, ay, w);
            px = ax;
            py = ay;
        } else if (op == 'q') {
            double ex = x + v[2] * u, ey = y - v[3] * u * stretch;
            curve(box, px, py, ax, ay, ex, ey, w);
            px = ex;
            py = ey;
        } else if (op == 'd') {
            box.line(ax - v[2] * u, ay, ax + v[2] * u, ay, 2 * v[2] * u);
        } else if (op == 'o') {
            double rx = v[2] * u, ry = v[3] * u * stretch;
            const int32_t steps = 2 * CURVE_STEPS;
            for (int32_t k = 0; k < steps; k++) {
                double a = 2 * PI * k / steps, e = 2 * PI * (k + 1) / steps;
                box.line(ax + rx * std::cos(a), ay + ry * std::sin(a), ax + rx * std::cos(e), ay + ry * std::sin(e), w);
            }
        }
    }
}

// [한글] 글자 하나를 상자에 넣고 폭을 돌려준다. 획이 정해진 기호는 획으로, 글꼴에 없는 글자는 비슷한 글자로 그린다.
double EqLayout::putChar(EqBox& box, int32_t c, int32_t style, double x, double y, double size, double stretch) const {
    // The strokes come first: the font set may stand in a different character for these.
    if (const EqShape* shape = EqShapes::find(c)) {
        strokes(box, shape->path, x, y, size, stretch);
        return shape->width * size / 100.0;
    }
    int32_t other = hasGlyph(c, style) ? 0 : EqShapes::similar(c);
    if (other != 0) return putChar(box, other, style, x, y, size, stretch);
    EqItem it;
    it.kind = EqItem::GLYPH;
    it.codePoint = c;
    it.style = style;
    it.x = x;
    it.y = y;
    it.size = size;
    it.scaleY = stretch;
    box.items.push_back(it);
    return advance(c, style, size);
}

// [한글] 글리프의 실제 위/아래 끝 (괄호 크기와 첨자 위치를 정할 때 씀).
void EqLayout::glyphExtent(int32_t codePoint, double& top, double& bottom) const {
    top = ASCENT;
    bottom = 0;
    int32_t glyph = 0;
    if (!hasGlyph(codePoint, EqNode::STYLE_ROMAN) && EqShapes::similar(codePoint) != 0) codePoint = EqShapes::similar(codePoint);
    int32_t face = roman_.find(codePoint, glyph);
    if (glyph == 0) return;
    const font::TrueTypeFont& f = roman_.faces()[static_cast<size_t>(face)].font();
    raster::Path p;
    f.appendOutline(glyph, p);
    std::vector<double> b;
    if (!p.bounds(b) || f.unitsPerEm() <= 0) return;
    top = b[3] / f.unitsPerEm();       // y up in font units
    bottom = -b[1] / f.unitsPerEm();
}

// [한글] 노드 종류별 배치로 나눠 보낸다 (깊이 64 넘으면 빈 상자).
EqBox EqLayout::layout(const EqNode& node, double size, int32_t depth) {
    if (depth > MAX_DEPTH) return EqBox();
    if (depth == 0) baseSize_ = size;
    switch (node.type) {
        case EqNode::ROW:
            return row(node, size, depth);
        case EqNode::TEXT:
            return glyphs(node.text, node.style, size, node.style == EqNode::STYLE_ITALIC);
        case EqNode::FUNCTION: {
            EqBox b = glyphs(node.text, EqNode::STYLE_ROMAN, size, false);
            b.cls = -1;  // function: thin space before an operand
            return b;
        }
        case EqNode::SYMBOL: {
            EqBox b = glyphs(node.text, EqNode::STYLE_ROMAN, size, false);
            b.cls = node.cls;
            return b;
        }
        case EqNode::SPACE: {
            EqBox b;
            b.width = node.amount * size;
            b.ascent = ASCENT * size;
            b.descent = DESCENT * size;
            b.cls = -2;
            return b;
        }
        case EqNode::FRACTION:
            return fraction(node, size, depth);
        case EqNode::ROOT:
            return root(node, size, depth);
        case EqNode::SCRIPT:
            return script(node, size, depth);
        case EqNode::BIGOP:
            return bigOperator(node, size);
        case EqNode::FENCE:
            return fence(node, size, depth);
        case EqNode::MATRIX:
            return matrix(node, size, depth);
        case EqNode::DECORATION:
            return decoration(node, size, depth);
        case EqNode::SCALE: {
            // Operator spacing follows the scaled size.
            double saved = baseSize_;
            baseSize_ = saved * node.amount;
            EqBox b = layout(*node.children[0], size * node.amount, depth + 1);
            baseSize_ = saved;
            return b;
        }
        case EqNode::COLOR: {
            EqBox b = layout(*node.children[0], size, depth + 1);
            for (EqItem& it : b.items) {
                if (it.color < 0) it.color = node.color;
            }
            return b;
        }
        case EqNode::BIGG:
            return enlarged(node, size, depth);
        case EqNode::RELATION:
            return relation(node, size, depth);
        case EqNode::LADDER:
            return ladder(node, size, depth);
        case EqNode::LONGDIV:
            return longDivision(node, size, depth);
        default:
            return EqBox();
    }
}

// [한글] 글자들을 가로로 놓은 상자. letterItalic 이면 영문자를 기울임으로.
EqBox EqLayout::glyphs(const std::u16string& text, int32_t style, double size, bool letterItalic) {
    EqBox b;
    b.ascent = ASCENT * size;
    b.descent = DESCENT * size;
    double x = 0;
    for (int32_t c : codePoints(text)) {
        int32_t st = style;
        if (letterItalic) st = (isLatinLetter(c) || isGreek(c)) ? EqNode::STYLE_ITALIC : EqNode::STYLE_ROMAN;
        x += putChar(b, c, st, x, 0, size, 1.0);
        b.italicEnd = st == EqNode::STYLE_ITALIC;
    }
    b.width = x;
    return b;
}

// [한글] 항목들을 가로로 잇는다. 이웃 항목의 갈래(연산/관계/구두점/함수)에 따라 사이 간격을 넣는다.
EqBox EqLayout::row(const EqNode& node, double size, int32_t depth) {
    EqBox out;
    out.ascent = ASCENT * size;
    out.descent = DESCENT * size;
    double x = 0;
    int32_t prevCls = -3;  // nothing yet
    bool prevItalic = false;
    double pendingAfter = 0;
    int32_t singleCls = 0;
    for (const auto& child : node.children) {
        if (!child) continue;
        EqBox b = layout(*child, size, depth + 1);
        int32_t cls = b.cls;
        singleCls = cls;
        double before = pendingAfter;
        pendingAfter = 0;
        // Scripts are set tight: operator spacing only at full size.
        double opScale = size >= 0.9 * baseSize_ ? 1.0 : 0.0;
        if (cls == EqSymbols::BIN) {
            bool unary = prevCls == -3 || prevCls == EqSymbols::BIN || prevCls == EqSymbols::REL ||
                         prevCls == EqSymbols::OPEN || prevCls == EqSymbols::PUNCT;
            if (!unary) {
                before += BIN_SPACE * size * opScale;
                pendingAfter = BIN_SPACE * size * opScale;
            } else {
                cls = EqSymbols::ORD;
            }
        } else if (cls == EqSymbols::REL) {
            if (prevCls != -3) before += REL_SPACE * size * opScale;
            pendingAfter = REL_SPACE * size * opScale;
        } else if (cls == EqSymbols::PUNCT) {
            pendingAfter = PUNCT_SPACE * size;
        } else if (prevCls == -1 && cls != -2 && cls != EqSymbols::OPEN) {
            before += 0.1 * size;  // "sin x"
        }
        // Italic correction before upright parentheses.
        if (prevItalic && cls != -2 && (cls == EqSymbols::OPEN || cls == EqSymbols::CLOSE)) before += 0.07 * size;
        x += before;
        out.place(b, x, 0);
        x += b.width;
        out.ascent = std::max(out.ascent, b.ascent);
        out.descent = std::max(out.descent, b.descent);
        if (cls != -2) {
            prevCls = cls;
            prevItalic = b.italicEnd;
        }
        out.italicEnd = b.italicEnd;
    }
    out.width = x;
    // A single-item group keeps the class of its item (e.g. {=}, {sin}).
    out.cls = node.children.size() == 1 ? singleCls : 0;
    return out;
}

// [한글] 분수: 분자와 분모를 가운데 맞춰 쌓고 사이에 가로선 (atop 은 선 없음).
EqBox EqLayout::fraction(const EqNode& node, double size, int32_t depth) {
    EqBox num = layout(*node.children[0], size, depth + 1);
    EqBox den = layout(*node.children[1], size, depth + 1);
    EqBox b;
    double pad = 0.1 * size;
    b.width = std::max(num.width, den.width) + 2 * pad;
    double axis = AXIS * size;
    double half = node.kind == 0 ? RULE * size / 2 : 0;
    double gap = FRACTION_GAP * size;
    double numBase = -axis - half - gap - num.descent;
    double denBase = -axis + half + gap + den.ascent;
    b.place(num, (b.width - num.width) / 2, numBase);
    b.place(den, (b.width - den.width) / 2, denBase);
    if (node.kind == 0) b.line(pad * 0.5, -axis, b.width - pad * 0.5, -axis, RULE * size);
    b.ascent = -numBase + num.ascent;
    b.descent = denBase + den.descent;
    return b;
}

// [한글] 근호: 내용 높이에 맞춘 √ 모양 선과 윗줄, 차수(있으면)는 작게 왼쪽 위에.
EqBox EqLayout::root(const EqNode& node, double size, int32_t depth) {
    EqBox body = layout(*node.children[0], size, depth + 1);
    EqBox b;
    double rule = RULE * size;
    double top = body.ascent + 0.12 * size + rule;     // above the baseline
    double bottom = body.descent + 0.04 * size;        // below the baseline
    double signW = 0.55 * size;
    double offset = 0;
    bool hasIndex = node.children.size() > 1 && node.children[1] && !node.children[1]->children.empty();
    EqBox index;
    if (hasIndex) {
        index = layout(*node.children[1], std::max(size * 0.55, size * MIN_SCRIPT), depth + 1);
        offset = std::max(0.0, index.width - 0.3 * size);
    }
    double tickY = bottom - (top + bottom) * 0.45;
    // Tick, long down stroke, up stroke, overbar.
    b.line(offset + 0.02 * size, tickY + 0.05 * size, offset + 0.14 * size, tickY - 0.02 * size, rule);
    b.line(offset + 0.14 * size, tickY - 0.02 * size, offset + 0.30 * size, bottom, rule * 1.8);
    b.line(offset + 0.30 * size, bottom, offset + signW, -top + rule / 2, rule);
    double barEnd = offset + signW + body.width + 0.12 * size;
    b.line(offset + signW, -top + rule / 2, barEnd, -top + rule / 2, rule);
    b.place(body, offset + signW + 0.06 * size, 0);
    if (hasIndex) b.place(index, offset + 0.28 * size - index.width, tickY - 0.1 * size - index.descent);
    b.width = barEnd + 0.04 * size;
    b.ascent = top + 0.02 * size;
    if (hasIndex) b.ascent = std::max(b.ascent, -(tickY - 0.1 * size - index.descent) + index.ascent);
    b.descent = bottom;
    return b;
}

// [한글] 큰 연산자: 글자를 1.35배(옆 한계값 적분은 1.1배)로 키워 수식 축 가운데에 놓는다. 적분 기호는 위아래로만 늘려 글자 높이의 약 2배로.
EqBox EqLayout::bigOperator(const EqNode& node, double size) {
    std::vector<int32_t> cps = codePoints(node.text);
    int32_t c = cps.empty() ? 0x2211 : cps[0];
    double z = node.sideLimits ? 1.1 * size : 1.35 * size;
    double gTop = 0, gBottom = 0;
    glyphExtent(c, gTop, gBottom);
    // Integral signs are drawn about twice the text height, as Hancom does, stretched upwards
    // rather than scaled so they stay narrow.
    double stretch = 1.0;
    if (node.sideLimits && gTop + gBottom > 0.1) stretch = std::max(1.0, INTEGRAL_HEIGHT * size / ((gTop + gBottom) * z));
    gTop *= stretch;
    gBottom *= stretch;
    // Centre the ink on the math axis.
    double centre = (gTop - gBottom) / 2 * z;
    double baseY = -AXIS * size + centre;
    EqBox b;
    b.width = putChar(b, c, EqNode::STYLE_ROMAN, 0.03 * size, baseY, z, stretch) + 0.06 * size;
    if (c == 0x222F || c == 0x2230) {
        // Closed double and triple integrals: a loop around the signs of the open ones.
        double w = b.width * 0.42, h = 0.22 * size, cx = b.width / 2, cy = -AXIS * size;
        curve(b, cx - w, cy, cx - w, cy - h, cx, cy - h, RULE * size);
        curve(b, cx, cy - h, cx + w, cy - h, cx + w, cy, RULE * size);
        curve(b, cx + w, cy, cx + w, cy + h, cx, cy + h, RULE * size);
        curve(b, cx, cy + h, cx - w, cy + h, cx - w, cy, RULE * size);
    }
    b.ascent = std::max(ASCENT * size, -baseY + gTop * z);
    b.descent = std::max(DESCENT * size, baseY + gBottom * z);
    b.cls = -4;  // big operator
    return b;
}

// [한글] 위/아래 첨자: 작은 크기로 기준 오른쪽 위/아래에. 큰 연산자는 한계값을 위/아래 가운데에.
EqBox EqLayout::script(const EqNode& node, double size, int32_t depth) {
    const EqNode* baseNode = node.children[0].get();
    EqBox base = baseNode ? layout(*baseNode, size, depth + 1) : EqBox();
    double ss = std::max(size * SCRIPT_SCALE, size * MIN_SCRIPT);
    bool hasSub = node.children[1] != nullptr;
    bool hasSup = node.children[2] != nullptr;
    EqBox sub = hasSub ? layout(*node.children[1], ss, depth + 1) : EqBox();
    EqBox sup = hasSup ? layout(*node.children[2], ss, depth + 1) : EqBox();
    EqBox b;
    bool limits = baseNode && ((baseNode->type == EqNode::BIGOP && !baseNode->sideLimits) ||
                               (baseNode->type == EqNode::FUNCTION && (baseNode->text == u"lim" || baseNode->text == u"Lim")));
    if (limits) {
        double w = std::max(base.width, std::max(sub.width, sup.width));
        b.place(base, (w - base.width) / 2, 0);
        b.ascent = base.ascent;
        b.descent = base.descent;
        if (hasSup) {
            double y = -base.ascent - 0.08 * size - sup.descent;
            b.place(sup, (w - sup.width) / 2, y);
            b.ascent = -y + sup.ascent;
        }
        if (hasSub) {
            double y = base.descent + 0.06 * size + sub.ascent;
            b.place(sub, (w - sub.width) / 2, y);
            b.descent = y + sub.descent;
        }
        b.width = w;
        b.cls = baseNode->type == EqNode::BIGOP ? -4 : -1;
        return b;
    }
    b.place(base, 0, 0);
    double x = base.width;
    double supY = 0;
    double subY = 0;
    double supX = x;
    double subX = x;
    if (baseNode && baseNode->type == EqNode::BIGOP) {
        // Integral limits beside the sign: top and bottom aligned with it.
        supY = -base.ascent + sup.ascent;
        subY = base.descent - sub.descent;
        subX = x - 0.25 * size;
        supX = x - 0.05 * size;
    } else {
        bool simple = baseNode && (baseNode->type == EqNode::TEXT || baseNode->type == EqNode::SYMBOL ||
                                   baseNode->type == EqNode::FUNCTION);
        supY = -std::max(std::max(SUP_SHIFT * size, sup.descent + 0.3 * size),
                         simple ? 0.0 : base.ascent - 0.5 * sup.height());
        subY = std::max(std::max(SUB_SHIFT * size, sub.ascent - 0.4 * size),
                        simple ? 0.0 : base.descent - 0.3 * sub.height());
        if (hasSub && hasSup) {
            double gap = (subY - sub.ascent) - (supY + sup.descent);
            if (gap < 0.1 * size) subY += 0.1 * size - gap;
        }
        if (base.italicEnd) supX += 0.04 * size;
    }
    double w = x;
    if (hasSup) {
        b.place(sup, supX, supY);
        w = std::max(w, supX + sup.width);
    }
    if (hasSub) {
        b.place(sub, subX, subY);
        w = std::max(w, subX + sub.width);
    }
    b.width = w + (hasSub || hasSup ? 0.03 * size : 0);
    b.ascent = std::max(base.ascent, hasSup ? -supY + sup.ascent : 0.0);
    b.descent = std::max(base.descent, hasSub ? subY + sub.descent : 0.0);
    b.cls = base.cls == -4 ? -4 : base.cls;
    b.italicEnd = false;
    return b;
}

// [한글] 2차 곡선을 짧은 선분들로 상자에 넣는다 (괄호 그리기).
void EqLayout::curve(EqBox& box, double x0, double y0, double cx, double cy, double x1, double y1, double w) {
    double px = x0, py = y0;
    for (int32_t k = 1; k <= CURVE_STEPS; k++) {
        double t = static_cast<double>(k) / CURVE_STEPS;
        double u = 1 - t;
        double nx = u * u * x0 + 2 * u * t * cx + t * t * x1;
        double ny = u * u * y0 + 2 * u * t * cy + t * t * y1;
        box.line(px, py, nx, ny, w);
        px = nx;
        py = ny;
    }
}

// [한글] 높이 (top~bottom)에 맞춘 괄호. 글자로 충분하면 글자를 키우고, 높으면 선과 곡선으로 그린다.
EqBox EqLayout::delimiter(const std::u16string& d, double top, double bottom, double size, bool left) {
    EqBox b;
    b.ascent = -top;
    b.descent = bottom;
    if (d.empty() || d == u".") {
        b.width = 0.05 * size;
        return b;
    }
    double h = bottom - top;
    std::vector<int32_t> cps = codePoints(d);
    int32_t c = cps[0];
    if (h <= 1.15 * size) {
        // Normal height: the font glyph.
        EqBox g = glyphs(d == u"\u3008" ? u"\u3008" : d, EqNode::STYLE_ROMAN, size, false);
        g.cls = left ? EqSymbols::OPEN : EqSymbols::CLOSE;
        return g;
    }
    double w = std::min(0.6 * size, 0.28 * size + 0.04 * h);
    double sw = STROKE * size;
    double mid = (top + bottom) / 2;
    double inset = 0.08 * size;
    double l = inset, r = w - inset * 0.5;
    switch (c) {
        case '(':
            curve(b, r, top, l - 0.05 * size, mid, r, bottom, sw);
            break;
        case ')':
            curve(b, l, top, r + 0.05 * size, mid, l, bottom, sw);
            break;
        case '[':
            b.line(l + sw / 2, top, l + sw / 2, bottom, sw);
            b.line(l, top + sw / 2, r, top + sw / 2, sw);
            b.line(l, bottom - sw / 2, r, bottom - sw / 2, sw);
            break;
        case ']':
            b.line(r - sw / 2, top, r - sw / 2, bottom, sw);
            b.line(l, top + sw / 2, r, top + sw / 2, sw);
            b.line(l, bottom - sw / 2, r, bottom - sw / 2, sw);
            break;
        case 0x2308:  // left ceiling
            b.line(l + sw / 2, top, l + sw / 2, bottom, sw);
            b.line(l, top + sw / 2, r, top + sw / 2, sw);
            break;
        case 0x2309:
            b.line(r - sw / 2, top, r - sw / 2, bottom, sw);
            b.line(l, top + sw / 2, r, top + sw / 2, sw);
            break;
        case 0x230A:  // left floor
            b.line(l + sw / 2, top, l + sw / 2, bottom, sw);
            b.line(l, bottom - sw / 2, r, bottom - sw / 2, sw);
            break;
        case 0x230B:
            b.line(r - sw / 2, top, r - sw / 2, bottom, sw);
            b.line(l, bottom - sw / 2, r, bottom - sw / 2, sw);
            break;
        case '{':
        case '}': {
            double xm = (l + r) / 2;
            double tip = c == '{' ? l : r;
            double end = c == '{' ? r : l;
            double q = std::min(0.12 * h, 0.3 * size);
            curve(b, end, top, xm, top, xm, top + q, sw);
            b.line(xm, top + q, xm, mid - q, sw);
            curve(b, xm, mid - q, xm, mid, tip, mid, sw);
            curve(b, tip, mid, xm, mid, xm, mid + q, sw);
            b.line(xm, mid + q, xm, bottom - q, sw);
            curve(b, xm, bottom - q, xm, bottom, end, bottom, sw);
            break;
        }
        case '<':
        case 0x3008:
            b.line(r, top, l, mid, sw);
            b.line(l, mid, r, bottom, sw);
            break;
        case '>':
        case 0x3009:
            b.line(l, top, r, mid, sw);
            b.line(r, mid, l, bottom, sw);
            break;
        case 0x2016: {
            double xm = w / 2;
            b.line(xm - 0.07 * size, top, xm - 0.07 * size, bottom, sw * 0.8);
            b.line(xm + 0.07 * size, top, xm + 0.07 * size, bottom, sw * 0.8);
            break;
        }
        case '/':
            b.line(r, top, l, bottom, sw);
            break;
        default:  // '|' and anything else: a straight bar
            b.line(w / 2, top, w / 2, bottom, sw * 0.8);
            break;
    }
    b.width = w;
    b.cls = left ? EqSymbols::OPEN : EqSymbols::CLOSE;
    return b;
}

// [한글] left ... right: 내용 높이에 맞춘 왼쪽/오른쪽 괄호로 감싼다.
EqBox EqLayout::fence(const EqNode& node, double size, int32_t depth) {
    EqBox body = layout(*node.children[0], size, depth + 1);
    double axis = AXIS * size;
    double extent = std::max(body.ascent - axis, body.descent + axis) + 0.05 * size;
    double top = -axis - extent;
    double bottom = -axis + extent;
    if (bottom - top <= 1.15 * size) {
        top = -ASCENT * size;
        bottom = DESCENT * size;
    }
    EqBox l = delimiter(node.left, top, bottom, size, true);
    EqBox r = delimiter(node.right, top, bottom, size, false);
    EqBox b;
    double x = 0;
    b.place(l, x, 0);
    x += l.width + 0.03 * size;
    b.place(body, x, 0);
    x += body.width + 0.03 * size;
    b.place(r, x, 0);
    x += r.width;
    b.width = x;
    b.ascent = std::max(body.ascent, std::max(l.ascent, r.ascent));
    b.descent = std::max(body.descent, std::max(l.descent, r.descent));
    b.cls = 0;
    return b;
}

// [한글] 행렬/쌓기/정렬: 열 폭과 행 높이를 구해 칸을 배치하고 (정렬은 왼쪽/가운데/오른쪽/& 기준), 종류에 따라 괄호를 붙인다.
EqBox EqLayout::matrix(const EqNode& node, double size, int32_t depth) {
    std::vector<std::vector<EqBox>> cells;
    size_t cols = 0;
    for (const auto& r : node.children) {
        std::vector<EqBox> row;
        for (const auto& c : r->children) row.push_back(layout(*c, size, depth + 1));
        cols = std::max(cols, row.size());
        cells.push_back(row);
    }
    std::vector<double> colW(cols, 0.0);
    std::vector<double> rowA(cells.size(), ASCENT * size);
    std::vector<double> rowD(cells.size(), DESCENT * size);
    for (size_t i = 0; i < cells.size(); i++) {
        for (size_t j = 0; j < cells[i].size(); j++) {
            colW[j] = std::max(colW[j], cells[i][j].width);
            rowA[i] = std::max(rowA[i], cells[i][j].ascent);
            rowD[i] = std::max(rowD[i], cells[i][j].descent);
        }
    }
    int32_t kind = node.kind;
    double colGap = kind == EqNode::EQALIGN ? 0.0 : kind == EqNode::CASES ? 1.0 * size : 0.8 * size;
    double rowGap = 0.25 * size;
    double total = 0;
    for (size_t i = 0; i < cells.size(); i++) total += rowA[i] + rowD[i] + (i > 0 ? rowGap : 0);
    double axis = AXIS * size;
    double top = -axis - total / 2;
    if (kind == EqNode::PILE_LEFT && node.children.size() > 1) {
        // Multi-line equations keep the first line on the baseline.
        top = -rowA[0];
    }
    EqBox content;
    double y = top;
    double width = 0;
    for (size_t j = 0; j < cols; j++) width += colW[j] + (j > 0 ? colGap : 0);
    for (size_t i = 0; i < cells.size(); i++) {
        double base = y + rowA[i];
        double x = 0;
        for (size_t j = 0; j < cols; j++) {
            if (j < cells[i].size()) {
                const EqBox& c = cells[i][j];
                double dx = (colW[j] - c.width) / 2;
                if (kind == EqNode::CASES || kind == EqNode::PILE_LEFT) dx = 0;
                else if (kind == EqNode::PILE_RIGHT) dx = colW[j] - c.width;
                else if (j < node.aligns.size()) dx = node.aligns[j] == 1 ? 0 : node.aligns[j] == 2 ? colW[j] - c.width : dx;
                else if (kind == EqNode::EQALIGN) dx = j % 2 == 0 ? colW[j] - c.width : 0;
                content.place(c, x + dx, base);
            }
            x += colW[j] + colGap;
        }
        y = base + rowD[i] + rowGap;
    }
    content.width = width;
    content.ascent = -top;
    content.descent = top + total;

    std::u16string ld, rd;
    if (kind == EqNode::MATRIX_PAREN) {
        ld = u"(";
        rd = u")";
    } else if (kind == EqNode::MATRIX_BRACKET) {
        ld = u"[";
        rd = u"]";
    } else if (kind == EqNode::MATRIX_BAR) {
        ld = u"|";
        rd = u"|";
    } else if (kind == EqNode::CASES) {
        ld = u"{";
    }
    if (ld.empty() && rd.empty()) {
        content.cls = 0;
        return content;
    }
    double dTop = top - 0.05 * size;
    double dBottom = top + total + 0.05 * size;
    if (dBottom - dTop <= 1.15 * size) {
        dTop = -ASCENT * size;
        dBottom = DESCENT * size;
    }
    EqBox l = delimiter(ld, dTop, dBottom, size, true);
    EqBox b;
    double x = 0;
    if (!ld.empty()) {
        b.place(l, 0, 0);
        x = l.width + 0.1 * size;
    }
    b.place(content, x, 0);
    x += content.width;
    if (!rd.empty()) {
        EqBox r = delimiter(rd, dTop, dBottom, size, false);
        x += 0.1 * size;
        b.place(r, x, 0);
        x += r.width;
    }
    b.width = x;
    b.ascent = std::max(content.ascent, -dTop);
    b.descent = std::max(content.descent, dBottom);
    return b;
}

// [한글] bigg 기호: 뒤에 오는 기호를 수식 축 가운데에서 분수 높이만큼 크게.
EqBox EqLayout::enlarged(const EqNode& node, double size, int32_t depth) {
    const EqNode& c = *node.children[0];
    if (c.type == EqNode::SYMBOL && c.text.size() == 1 && std::u16string(u"()[]{}|/\u2016\u3008\u3009").find(c.text[0]) != std::u16string::npos) {
        EqBox d = delimiter(c.text, -(AXIS + BIGG_HEIGHT / 2) * size, (BIGG_HEIGHT / 2 - AXIS) * size, size, c.cls == EqSymbols::OPEN);
        d.cls = c.cls;
        return d;
    }
    double z = size * BIGG_HEIGHT;
    EqBox body = layout(c, z, depth + 1);
    double dy = AXIS * (z - size);
    EqBox b;
    b.place(body, 0, dy);
    b.width = body.width;
    b.ascent = body.ascent - dy;
    b.descent = body.descent + dy;
    b.cls = body.cls;
    return b;
}

// [한글] A rel <-> {위} {아래} B: 화살표를 내용 폭만큼 늘이고 위와 아래에 작은 글자를 놓는다.
EqBox EqLayout::relation(const EqNode& node, double size, int32_t depth) {
    double ss = size * SCRIPT_SCALE;
    EqBox over = node.children[0] ? layout(*node.children[0], ss, depth + 1) : EqBox();
    EqBox under = node.children[1] ? layout(*node.children[1], ss, depth + 1) : EqBox();
    EqBox b;
    b.width = std::max(size, std::max(over.width, under.width) + 0.4 * size);
    double y = -AXIS * size;
    double rule = RULE * size;
    double x0 = 0.02 * size, x1 = b.width - 0.02 * size, h = 0.12 * size;
    const std::u16string& a = node.text;
    bool twin = a == u"\u21D0" || a == u"\u21D2" || a == u"\u21D4" || a == u"=" || a == u"\u2261";
    bool left = a == u"\u2190" || a == u"\u2194" || a == u"\u21D0" || a == u"\u21D4";
    bool right = a == u"\u2192" || a == u"\u2194" || a == u"\u21D2" || a == u"\u21D4";
    double gap = 0;
    if (left || right || twin || a.empty()) {
        double inset = twin && (left || right) ? 0.08 * size : 0;
        gap = twin ? 0.06 * size : 0;
        for (int32_t k = twin ? -1 : 1; k <= 1; k += 2) {
            b.line(x0 + (left ? inset : 0), y + k * gap, x1 - (right ? inset : 0), y + k * gap, rule);
        }
        if (left) {
            b.line(x0, y, x0 + h, y - h, rule);
            b.line(x0, y, x0 + h, y + h, rule);
        }
        if (right) {
            b.line(x1, y, x1 - h, y - h, rule);
            b.line(x1, y, x1 - h, y + h, rule);
        }
    } else {
        EqBox g = glyphs(a, EqNode::STYLE_ROMAN, size, false);
        b.place(g, (b.width - g.width) / 2, 0);
        gap = 0.2 * size;
    }
    b.ascent = -y + gap + h;
    b.descent = std::max(0.0, y + gap + h);
    if (!over.items.empty()) {
        double oy = y - gap - 0.12 * size - over.descent;
        b.place(over, (b.width - over.width) / 2, oy);
        b.ascent = -oy + over.ascent;
    }
    if (!under.items.empty()) {
        double uy = y + gap + 0.12 * size + under.ascent;
        b.place(under, (b.width - under.width) / 2, uy);
        b.descent = uy + under.descent;
    }
    b.cls = EqSymbols::REL;
    return b;
}

// [한글] 최대공약수 사다리: 줄마다 나누는 수 옆에 ㄴ 모양 선, 마지막 줄은 몫. sladder 는 끝 칸이 나머지(… 0).
EqBox EqLayout::ladder(const EqNode& node, double size, int32_t depth) {
    std::vector<std::vector<EqBox>> cells;
    size_t cols = 0;
    for (const auto& r : node.children) {
        std::vector<EqBox> row;
        for (const auto& c : r->children) row.push_back(layout(*c, size, depth + 1));
        cols = std::max(cols, row.size());
        cells.push_back(row);
    }
    EqBox b;
    if (cols == 0) return b;
    std::vector<double> colW(cols, 0.0);
    for (const auto& r : cells) {
        for (size_t j = 0; j < r.size(); j++) colW[j] = std::max(colW[j], r[j].width);
    }
    bool remainders = node.kind == 1 && cols > 2;
    double rule = RULE * size, pad = 0.15 * size, gap = 0.35 * size;
    EqBox dots = glyphs(u"\u22EF", EqNode::STYLE_ROMAN, size, false);
    std::vector<double> colX(cols, 0.0);
    double x = colW[0] + 2 * pad;
    double lineEnd = x;
    for (size_t j = 1; j < cols; j++) {
        if (remainders && j + 1 == cols) {
            lineEnd = x - gap + pad;
            x = lineEnd + dots.width + pad;
        }
        colX[j] = x;
        x += colW[j] + gap;
    }
    b.width = x - gap;
    if (!remainders) lineEnd = b.width;
    double y = 0;
    for (size_t i = 0; i < cells.size(); i++) {
        double asc = ASCENT * size, desc = DESCENT * size;
        for (const EqBox& c : cells[i]) {
            asc = std::max(asc, c.ascent);
            desc = std::max(desc, c.descent);
        }
        double base = i == 0 ? 0 : y + asc;
        bool last = i + 1 == cells.size();
        // The last row has no divisor: its cells begin under the numbers.
        size_t skip = last && i > 0 ? 1 : 0;
        for (size_t k = 0; k < cells[i].size() && k + skip < cols; k++) {
            const EqBox& c = cells[i][k];
            size_t j = k + skip;
            b.place(c, colX[j] + colW[j] - c.width, base);
            if (remainders && j + 1 == cols && !c.items.empty()) b.place(dots, colX[j] - dots.width - pad / 2, base);
        }
        double bottom = base + desc;
        if (!last) {
            double lx = colW[0] + pad;
            b.line(lx, base - asc, lx, bottom, rule);
            b.line(lx, bottom, lineEnd, bottom, rule);
        }
        if (i == 0) b.ascent = asc;
        y = bottom + 0.12 * size;
        b.descent = bottom + rule;
    }
    return b;
}

// [한글] 나눗셈 longdiv {나누는 수} {몫} {나뉘는 수 # 곱 # 나머지 ...}: 자릿수를 맞춰 쌓고, 곱 아래마다 줄을 긋는다.
// 줄 앞에 ~ 가 하나라도 있으면 그 개수만큼 오른쪽으로 민다. 없으면 몫의 자리를 따라 자동으로 맞춘다.
EqBox EqLayout::longDivision(const EqNode& node, double size, int32_t depth) {
    EqBox divisor = layout(*node.children[0], size, depth + 1);
    EqBox quotient = layout(*node.children[1], size, depth + 1);
    std::vector<EqBox> rows;
    std::vector<int32_t> shift;
    bool manual = false;
    for (const auto& r : node.children[2]->children) {
        EqNode body;
        body.type = EqNode::ROW;
        int32_t spaces = 0;
        for (const auto& cell : r->children) {
            for (const auto& c : cell->children) {
                if (c && c->type == EqNode::SPACE && body.children.empty()) spaces++;
                else body.children.push_back(c);
            }
        }
        rows.push_back(row(body, size, depth + 1));
        shift.push_back(spaces);
        manual = manual || spaces > 0;
    }
    EqBox b;
    double digit = advance('0', EqNode::STYLE_ROMAN, size);
    double rule = RULE * size, bulge = 0.14 * size, pad = 0.06 * size;
    double left = divisor.width + bulge + 2 * pad;
    double lineH = 1.12 * size;
    double dividendW = rows.empty() ? quotient.width : rows[0].width;
    double right = left + dividendW;
    double top = -ASCENT * size - 0.06 * size;
    b.place(divisor, 0, 0);
    curve(b, divisor.width + pad, top, divisor.width + pad + 2 * bulge, (top + DESCENT * size) / 2, divisor.width + pad,
          DESCENT * size, rule);
    b.line(divisor.width + pad, top, right + pad, top, rule);
    b.place(quotient, right - quotient.width, top - 0.08 * size - quotient.descent);
    b.ascent = -top + 0.08 * size + quotient.height();
    b.descent = DESCENT * size;
    for (size_t i = 0; i < rows.size(); i++) {
        double y = static_cast<double>(i) * lineH;
        double x = left;
        if (manual) {
            x = left + shift[i] * digit;
        } else if (i > 0) {
            // Product k and the remainder above it end below digit k of the quotient.
            double end = std::min(right, right - quotient.width + static_cast<double>(i / 2 + 1) * digit);
            x = end - rows[i].width;
        }
        b.place(rows[i], x, y);
        bool product = i % 2 == 1;
        if (product) b.line(left, y + DESCENT * size, right + pad, y + DESCENT * size, rule * 0.8);
        b.descent = y + rows[i].descent + rule;
    }
    b.width = right + pad;
    return b;
}

// [한글] 장식: 내용 위(또는 아래)에 ^ ‾ → ~ · 등을 내용 폭에 맞춰 놓는다.
EqBox EqLayout::decoration(const EqNode& node, double size, int32_t depth) {
    EqBox body = layout(*node.children[0], size, depth + 1);
    EqBox b;
    b.place(body, 0, 0);
    b.width = body.width;
    b.ascent = body.ascent;
    b.descent = body.descent;
    b.italicEnd = body.italicEnd;
    double w = body.width;
    double rule = RULE * size;
    double y = -body.ascent - 0.06 * size;  // bottom of an accent
    double cx = w / 2 + (body.italicEnd ? 0.05 * size : 0);
    double aw = std::min(std::max(w * 0.8, 0.3 * size), 0.8 * size);
    switch (node.kind) {
        case EqNode::DECO_BAR:
            b.line(0.03 * size, y, w - 0.01 * size, y, rule);
            b.ascent = -y + rule;
            break;
        case EqNode::DECO_HAT:
            b.line(cx - aw / 2, y, cx, y - 0.15 * size, rule);
            b.line(cx, y - 0.15 * size, cx + aw / 2, y, rule);
            b.ascent = -y + 0.17 * size;
            break;
        case EqNode::DECO_CHECK:
            b.line(cx - aw / 2, y - 0.15 * size, cx, y, rule);
            b.line(cx, y, cx + aw / 2, y - 0.15 * size, rule);
            b.ascent = -y + 0.17 * size;
            break;
        case EqNode::DECO_VEC:
        case EqNode::DECO_DYAD: {
            double x0 = 0.02 * size, x1 = std::max(w, 0.4 * size);
            double ay = y - 0.08 * size;
            b.line(x0, ay, x1, ay, rule);
            b.line(x1 - 0.14 * size, ay - 0.07 * size, x1, ay, rule);
            b.line(x1 - 0.14 * size, ay + 0.07 * size, x1, ay, rule);
            if (node.kind == EqNode::DECO_DYAD) {
                b.line(x0 + 0.14 * size, ay - 0.07 * size, x0, ay, rule);
                b.line(x0 + 0.14 * size, ay + 0.07 * size, x0, ay, rule);
            }
            b.width = std::max(b.width, x1);
            b.ascent = -ay + 0.1 * size;
            break;
        }
        case EqNode::DECO_DOT:
            b.line(cx - 0.035 * size, y - 0.04 * size, cx + 0.035 * size, y - 0.04 * size, 0.08 * size);
            b.ascent = -y + 0.1 * size;
            break;
        case EqNode::DECO_DDOT:
            b.line(cx - 0.15 * size, y - 0.04 * size, cx - 0.08 * size, y - 0.04 * size, 0.08 * size);
            b.line(cx + 0.08 * size, y - 0.04 * size, cx + 0.15 * size, y - 0.04 * size, 0.08 * size);
            b.ascent = -y + 0.1 * size;
            break;
        case EqNode::DECO_TILDE: {
            double x0 = cx - aw / 2, x1 = cx + aw / 2, q = (x1 - x0) / 4, ty = y - 0.06 * size;
            curve(b, x0, ty + 0.03 * size, x0 + q, ty - 0.09 * size, x0 + 2 * q, ty, rule);
            curve(b, x0 + 2 * q, ty, x0 + 3 * q, ty + 0.09 * size, x1, ty - 0.03 * size, rule);
            b.ascent = -y + 0.14 * size;
            break;
        }
        case EqNode::DECO_ACUTE:
            b.line(cx - 0.05 * size, y, cx + 0.08 * size, y - 0.16 * size, rule);
            b.ascent = -y + 0.17 * size;
            break;
        case EqNode::DECO_GRAVE:
            b.line(cx + 0.05 * size, y, cx - 0.08 * size, y - 0.16 * size, rule);
            b.ascent = -y + 0.17 * size;
            break;
        case EqNode::DECO_ARCH:
            curve(b, 0.02 * size, y, w / 2, y - 0.3 * size, w, y, rule);
            b.ascent = -y + 0.18 * size;
            break;
        case EqNode::DECO_UNDERLINE: {
            double uy = body.descent + 0.06 * size;
            b.line(0, uy, w, uy, rule);
            b.descent = uy + rule;
            break;
        }
        case EqNode::DECO_BOX: {
            double t = -body.ascent - 0.04 * size, bo = body.descent + 0.04 * size;
            b.line(-0.02 * size, t, w + 0.02 * size, t, rule);
            b.line(-0.02 * size, bo, w + 0.02 * size, bo, rule);
            b.line(-0.02 * size, t, -0.02 * size, bo, rule);
            b.line(w + 0.02 * size, t, w + 0.02 * size, bo, rule);
            b.ascent = -t + rule;
            b.descent = bo + rule;
            break;
        }
        case EqNode::DECO_STRIKE:
            b.line(0, body.descent * 0.5, w, -body.ascent * 0.7, rule);
            break;
        default:
            break;
    }
    return b;
}

} // namespace equation
} // namespace hwpimg
