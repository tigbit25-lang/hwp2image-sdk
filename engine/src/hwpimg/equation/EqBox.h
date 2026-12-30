// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.equation.EqBox
//
// [한글] 수식 조판 상자 (너비, 높이, 기준선).
//
// Laid-out equation part: size around its baseline and the glyphs and lines
// to draw, relative to its origin (left end of the baseline; y grows down).
#pragma once

#include <cstdint>
#include <vector>

namespace hwpimg {
namespace equation {

struct EqItem {
    static constexpr int32_t GLYPH = 0;
    static constexpr int32_t LINE = 1;

    int32_t kind = GLYPH;
    int32_t codePoint = 0;
    int32_t style = 0;     // EqNode::STYLE_*
    double x = 0;          // glyph pen position / line start
    double y = 0;          // glyph baseline / line start
    double size = 0;       // glyph size (HWPUNIT)
    double scaleY = 1;     // vertical stretch of a glyph
    double x2 = 0;         // line end
    double y2 = 0;
    double width = 0;      // line thickness
    int32_t color = -1;    // 0x00RRGGBB, -1 = the colour of the equation
};

struct EqBox {
    double width = 0;
    double ascent = 0;   // above the baseline
    double descent = 0;  // below the baseline
    int32_t cls = 0;     // spacing class of the whole box (EqSymbols)
    bool italicEnd = false;  // ends with an italic letter (needs a little room before upright text)
    std::vector<EqItem> items;

    double height() const { return ascent + descent; }

    /// Adds `other` with its origin at (dx, dy).
    void place(const EqBox& other, double dx, double dy) {
        for (EqItem it : other.items) {
            it.x += dx;
            it.y += dy;
            it.x2 += dx;
            it.y2 += dy;
            items.push_back(it);
        }
    }

    void line(double x1, double y1, double x2, double y2, double w) {
        EqItem it;
        it.kind = EqItem::LINE;
        it.x = x1;
        it.y = y1;
        it.x2 = x2;
        it.y2 = y2;
        it.width = w;
        items.push_back(it);
    }
};

} // namespace equation
} // namespace hwpimg
