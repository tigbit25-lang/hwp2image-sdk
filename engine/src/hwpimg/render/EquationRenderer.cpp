// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/render/EquationRenderer.h"

#include "hwpimg/equation/EqLayout.h"
#include "hwpimg/equation/EqParser.h"

#include <algorithm>

namespace hwpimg {
namespace render {

namespace {
// [한글] 수식 그리기: 스크립트를 파싱·배치해 저장된 상자 크기에 맞춰 그린다. 글꼴은 한컴 수식 글꼴과 비슷한 명조(바탕).
const char16_t* const EQUATION_FACE = u"\uBC14\uD0D5";  // 바탕: serif, like the Hancom equation font
}

// [한글] 수식 하나: 상자보다 높으면 줄이고 폭을 조금 맞춘 뒤, 배치 결과의 글자와 선을 그린다. 수식 색과 기준선 위치를 반영한다.
void EquationRenderer::draw(RenderContext& ctx, Device& dev, const model::EquationControl& eq, double x, double y) {
    double w = eq.placement.width;
    double h = eq.placement.height;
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
    double s = box.height() > h * 1.05 ? std::max(0.5, h / box.height()) : 1.0;
    double sx = std::max(0.6, std::min(1.15, w / (box.width * s))) * s;
    double baseline = eq.baseline > 0 && eq.baseline <= 100 ? y + h * eq.baseline / 100.0 : y + box.ascent * s;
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
            dev.drawChar(set, it.codePoint, left + it.x * sx, baseline + it.y * s, it.size * s * stretch,
                         sx / s / stretch, ink);
        } else {
            dev.drawLine(left + it.x * sx, baseline + it.y * s, left + it.x2 * sx, baseline + it.y2 * s,
                         it.width * s, ink, Device::LINE_SOLID);
        }
    }
}

} // namespace render
} // namespace hwpimg
