// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.equation.EqLayout
//
// [한글] 수식 트리를 상자로 조판한다.
//
// Lays out an EqNode tree into an EqBox. Sizes are in HWPUNIT; the metrics
// (glyph box 0.87/0.15 em, fraction gaps, script shifts) follow the boxes the
// Hancom equation editor stores for its equations.
#pragma once

#include "hwpimg/equation/EqBox.h"
#include "hwpimg/equation/EqNode.h"
#include "hwpimg/font/FontSet.h"

#include <string>

namespace hwpimg {
namespace equation {

class EqLayout {
public:
    EqLayout(const font::FontSet& roman, const font::FontSet& italic, const font::FontSet& bold)
        : roman_(roman), italic_(italic), bold_(bold) {}

    EqBox layout(const EqNode& node, double size, int32_t depth);

    // Metrics in em.
    static constexpr double ASCENT = 0.87;
    static constexpr double DESCENT = 0.15;
    static constexpr double AXIS = 0.33;
    static constexpr double INTEGRAL_HEIGHT = 2.0;  // ink height of an integral sign, in font sizes
    static constexpr double RULE = 0.05;

private:
    const font::FontSet& fontsFor(int32_t style) const;
    double advance(int32_t codePoint, int32_t style, double size) const;
    /// False when no font has the character.
    bool hasGlyph(int32_t codePoint, int32_t style) const;
    /// Adds one character at (x, y); returns its advance. `stretch` scales it upwards only.
    double putChar(EqBox& box, int32_t codePoint, int32_t style, double x, double y, double size, double stretch) const;
    static void strokes(EqBox& box, const char* path, double x, double y, double size, double stretch);
    /// Ink extent of a glyph above/below its baseline, in em (from the outline).
    void glyphExtent(int32_t codePoint, double& top, double& bottom) const;

    EqBox glyphs(const std::u16string& text, int32_t style, double size, bool letterItalic);
    EqBox row(const EqNode& node, double size, int32_t depth);
    EqBox fraction(const EqNode& node, double size, int32_t depth);
    EqBox root(const EqNode& node, double size, int32_t depth);
    EqBox script(const EqNode& node, double size, int32_t depth);
    EqBox bigOperator(const EqNode& node, double size);
    EqBox fence(const EqNode& node, double size, int32_t depth);
    EqBox matrix(const EqNode& node, double size, int32_t depth);
    EqBox relation(const EqNode& node, double size, int32_t depth);
    EqBox ladder(const EqNode& node, double size, int32_t depth);
    EqBox longDivision(const EqNode& node, double size, int32_t depth);
    EqBox enlarged(const EqNode& node, double size, int32_t depth);
    EqBox decoration(const EqNode& node, double size, int32_t depth);
    /// A delimiter spanning [top, bottom] (y down, relative to the baseline).
    EqBox delimiter(const std::u16string& d, double top, double bottom, double size, bool left);

    static void curve(EqBox& box, double x0, double y0, double cx, double cy, double x1, double y1, double w);

    const font::FontSet& roman_;
    const font::FontSet& italic_;
    const font::FontSet& bold_;
    double baseSize_ = 1000;
};

} // namespace equation
} // namespace hwpimg
