// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/render/EquationRenderer.h"

#include "hwpimg/equation/EqLayout.h"
#include "hwpimg/equation/EqParser.h"

#include <algorithm>
#include <cmath>

namespace hwpimg {
namespace render {

namespace {
// [한글] 수식 그리기: 스크립트를 파싱·배치해 저장된 상자 크기에 맞춰 그린다. 글꼴은 한컴 수식 글꼴과 비슷한 명조(바탕).
const char16_t* const EQUATION_FACE = u"\uBC14\uD0D5";  // 바탕: serif, like the Hancom equation font

// [한글] 조판한 크기에 대한 한글의 상자 크기 (저장된 수식 33,452개의 가운데 값).
// Hancom's box sizes relative to ours (medians over 33,452 stored equations).
const double BOX_WIDTH = 1.03;
const double BOX_HEIGHT = 0.98;
}

const model::ObjectPlacement* EquationRenderer::refit(RenderContext& ctx, const model::EquationControl& eq) {
    const model::ObjectPlacement* known = ctx.refitted(eq);
    if (known != nullptr) return known;
    model::ObjectPlacement box = eq.placement;
    double ascent = 0;
    if (!eq.script.empty() && box.width > 0 && box.height > 0) {
        std::shared_ptr<font::FontSet> roman = ctx.fonts().resolve(EQUATION_FACE, false, false);
        std::shared_ptr<font::FontSet> italic = ctx.fonts().resolve(EQUATION_FACE, false, true);
        std::shared_ptr<font::FontSet> bold = ctx.fonts().resolve(EQUATION_FACE, true, false);
        std::shared_ptr<equation::EqNode> tree = equation::EqParser::parse(eq.script);
        equation::EqLayout layout(*roman, *italic, *bold);
        equation::EqBox own = layout.layout(*tree, eq.fontSize > 0 ? eq.fontSize : 1000, 0);
        double w = own.width * BOX_WIDTH;
        double h = own.height() * BOX_HEIGHT;
        // [한글] 너비는 한글이 다시 잰 값을 따르고, 높이는 저장된 값이 더 클 때만 줄어든다. 작게 적힌 높이는 줄 높이로 그대로 쓰고
        // 수식은 줄이지 않고 그린다 (issue10147, g193 의 한컴 PDF).
        // The width follows the measured one; a stored height only shrinks. A smaller stored height stays the line's
        // height and the equation is drawn over it at its own size.
        if (w > 0 && (box.width > w * 1.25 || box.width < w * 0.7)) box.width = static_cast<int32_t>(std::lround(w));
        if (h > 0 && box.height > h * 1.12) {
            box.height = static_cast<int32_t>(std::lround(h));
            ascent = own.ascent * BOX_HEIGHT;
        }
    }
    return ctx.keepRefitted(eq, box, ascent);
}

// [한글] 수식 하나: 상자보다 높으면 줄이고 폭을 조금 맞춘 뒤, 배치 결과의 글자와 선을 그린다. 수식 색과 기준선 위치를 반영한다.
void EquationRenderer::draw(RenderContext& ctx, Device& dev, const model::EquationControl& eq, double x, double y) {
    const model::ObjectPlacement* fitted = ctx.refitted(eq);
    const bool changed = fitted != nullptr && fitted->height != eq.placement.height;
    double w = fitted != nullptr ? fitted->width : eq.placement.width;
    double h = fitted != nullptr ? fitted->height : eq.placement.height;
    if (eq.script.empty() || w <= 0 || h <= 0) return;
    std::shared_ptr<font::FontSet> roman = ctx.fonts().resolve(EQUATION_FACE, false, false);
    std::shared_ptr<font::FontSet> italic = ctx.fonts().resolve(EQUATION_FACE, false, true);
    std::shared_ptr<font::FontSet> bold = ctx.fonts().resolve(EQUATION_FACE, true, false);
    std::shared_ptr<equation::EqNode> tree = equation::EqParser::parse(eq.script);
    equation::EqLayout layout(*roman, *italic, *bold);
    double size = eq.fontSize > 0 ? eq.fontSize : 1000;
    equation::EqBox box = layout.layout(*tree, size, 0);
    if (box.width <= 0) return;

    // Fit into the stored box: shrink when taller, then adjust the width a little
    // (the Hancom equation font is narrower or wider than the bundled serif).
    // [한글] 다시 재는 문단에서 상자가 아주 작게 적혀 있으면 상자를 무시하고 제 크기로 위 끝에서부터 그린다.
    // In a paragraph measured again a box far too small is ignored: the equation is drawn at its own size from the top.
    const bool overflows = fitted != nullptr && h < box.height() * 0.7;
    double s = !overflows && box.height() > h * 1.05 ? std::max(0.5, h / box.height()) : 1.0;
    // [한글] 한글은 상자가 낮아도 글자를 줄이지 않는다 (줄 사이와 분수·괄호 높이가 우리보다 낮을 뿐). 세로 자리만 줄이고 글자 크기는
    // 지키되, 상자가 아주 낮으면 (70% 아래) 글자도 함께 줄인다.
    // Hancom does not shrink the characters: its rows, fractions and brackets are only lower than ours. Positions
    // close up vertically and the characters keep their size, unless the box is far lower.
    const double g = std::min(1.0, s / 0.7);
    double sx = std::max(0.6, std::min(1.15, w / (box.width * g))) * g;
    double baseline = !changed && !overflows && eq.baseline > 0 && eq.baseline <= 100 ? y + h * eq.baseline / 100.0 : y + box.ascent * s;
    double left = x + (w - box.width * sx) / 2;
    int32_t color = RenderContext::colorRef(eq.color);
    for (const equation::EqItem& it : box.items) {
        int32_t ink = it.color >= 0 ? static_cast<int32_t>(0xFF000000u | static_cast<uint32_t>(it.color)) : color;
        if (it.kind == equation::EqItem::GLYPH) {
            const font::FontSet& set = it.style == equation::EqNode::STYLE_ITALIC ? *italic
                                       : it.style == equation::EqNode::STYLE_BOLD ? *bold
                                                                                   : *roman;
            // A vertically stretched glyph is drawn larger and narrowed back to its width.
            double stretch = it.scaleY > 0 ? it.scaleY : 1.0;
            const double size1 = stretch > 1.01 ? s : g;  // 늘린 괄호는 줄인 높이를 따른다
            dev.drawChar(set, it.codePoint, left + it.x * sx, baseline + it.y * s, it.size * size1 * stretch,
                         sx / size1 / stretch, ink);
        } else {
            dev.drawLine(left + it.x * sx, baseline + it.y * s, left + it.x2 * sx, baseline + it.y2 * s,
                         it.width * s, ink, Device::LINE_SOLID);
        }
    }
}

} // namespace render
} // namespace hwpimg
