// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Symbols of the equation palette that the bundled fonts do not have, as strokes.
#pragma once

#include <cstdint>

namespace hwpimg {
namespace equation {

struct EqShape {
    int32_t codePoint;
    int32_t width;       // advance, in 1/100 em
    /// Strokes in 1/100 em, y up from the baseline: "m x y" moves, "l x y" draws a line,
    /// "q cx cy x y" a quadratic curve, "o cx cy rx ry" an ellipse, "d cx cy r" a dot.
    const char* path;
};

class EqShapes {
public:
    /// The strokes of a symbol, null when there are none.
    static const EqShape* find(int32_t codePoint);
    /// A similar character to use when the font lacks this one, 0 when there is none.
    static int32_t similar(int32_t codePoint);
};

} // namespace equation
} // namespace hwpimg
