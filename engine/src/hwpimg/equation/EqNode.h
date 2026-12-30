// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.equation.EqNode
//
// [한글] 수식 구문 트리의 마디.
//
// Parsed equation tree.
#pragma once

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace hwpimg {
namespace equation {

struct EqNode {
    // Node types.
    static constexpr int32_t ROW = 0;      // children side by side
    static constexpr int32_t TEXT = 1;     // text: letters italic unless `style` says otherwise
    static constexpr int32_t SYMBOL = 2;   // one operator or symbol (text) with spacing class `cls`
    static constexpr int32_t FRACTION = 3; // children[0] over children[1]; kind 1 = no bar (atop)
    static constexpr int32_t ROOT = 4;     // children[0] body, children[1] optional index
    static constexpr int32_t SCRIPT = 5;   // children[0] base, children[1] sub (or null), children[2] sup (or null)
    static constexpr int32_t BIGOP = 6;    // text = operator; sideLimits; scripts come via SCRIPT
    static constexpr int32_t FENCE = 7;    // left/right delimiters around children[0]
    static constexpr int32_t MATRIX = 8;   // children = rows (ROW of cells); kind = layout
    static constexpr int32_t DECORATION = 9; // children[0] with an accent; kind = decoration
    static constexpr int32_t SPACE = 10;   // horizontal space, `amount` in em
    static constexpr int32_t FUNCTION = 11; // upright function name; limitsUnder for lim

    static constexpr int32_t SCALE = 12;    // children[0] at `amount` times the current size
    static constexpr int32_t COLOR = 13;    // children[0] in the colour `color`
    static constexpr int32_t BIGG = 14;     // children[0] enlarged around the math axis
    static constexpr int32_t RELATION = 15; // text = arrow; children[0] above it, children[1] (or null) below
    static constexpr int32_t LADDER = 16;   // rows (ROW of cells) of divisions; kind 1 = remainders (SLADDER)
    static constexpr int32_t LONGDIV = 17;  // children[0] divisor, children[1] quotient, children[2] rows

    // Styles.
    static constexpr int32_t STYLE_ITALIC = 0;
    static constexpr int32_t STYLE_ROMAN = 1;
    static constexpr int32_t STYLE_BOLD = 2;

    // MATRIX kinds.
    static constexpr int32_t MATRIX_PLAIN = 0;
    static constexpr int32_t MATRIX_PAREN = 1;
    static constexpr int32_t MATRIX_BRACKET = 2;
    static constexpr int32_t MATRIX_BAR = 3;
    static constexpr int32_t CASES = 4;
    static constexpr int32_t PILE_CENTER = 5;
    static constexpr int32_t PILE_LEFT = 6;
    static constexpr int32_t PILE_RIGHT = 7;
    static constexpr int32_t EQALIGN = 8;

    // DECORATION kinds.
    static constexpr int32_t DECO_BAR = 0;
    static constexpr int32_t DECO_HAT = 1;
    static constexpr int32_t DECO_VEC = 2;
    static constexpr int32_t DECO_DOT = 3;
    static constexpr int32_t DECO_DDOT = 4;
    static constexpr int32_t DECO_TILDE = 5;
    static constexpr int32_t DECO_UNDERLINE = 6;
    static constexpr int32_t DECO_CHECK = 7;
    static constexpr int32_t DECO_ACUTE = 8;
    static constexpr int32_t DECO_GRAVE = 9;
    static constexpr int32_t DECO_ARCH = 10;
    static constexpr int32_t DECO_DYAD = 11;
    static constexpr int32_t DECO_BOX = 12;
    static constexpr int32_t DECO_STRIKE = 13;

    int32_t type = ROW;
    std::u16string text;
    int32_t style = STYLE_ITALIC;
    int32_t cls = 0;
    int32_t kind = 0;
    bool sideLimits = false;
    double amount = 0;
    int32_t color = -1;    // COLOR: 0x00RRGGBB
    std::vector<int32_t> aligns;  // MATRIX: column alignment (0 centre, 1 left, 2 right), empty = by kind
    std::u16string left;   // FENCE delimiters ("" or "." = none)
    std::u16string right;
    std::vector<std::shared_ptr<EqNode>> children;

    static std::shared_ptr<EqNode> make(int32_t type) {
        auto n = std::make_shared<EqNode>();
        n->type = type;
        return n;
    }
};

} // namespace equation
} // namespace hwpimg
