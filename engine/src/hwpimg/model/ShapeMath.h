// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.model.ShapeMath
//
// [한글] 도형 변환 행렬 계산.
//
// Small helpers for the 2x3 affine matrices of shape objects, stored as
// {a, b, tx, c, d, ty}: x' = a*x + b*y + tx, y' = c*x + d*y + ty.
#pragma once

namespace hwpimg {
namespace model {

class ShapeMath {
public:
    /// m = m * n (n is applied first).
    static void compose(double* m, const double* n) {
        double a = m[0] * n[0] + m[1] * n[3];
        double b = m[0] * n[1] + m[1] * n[4];
        double tx = m[0] * n[2] + m[1] * n[5] + m[2];
        double c = m[3] * n[0] + m[4] * n[3];
        double d = m[3] * n[1] + m[4] * n[4];
        double ty = m[3] * n[2] + m[4] * n[5] + m[5];
        m[0] = a;
        m[1] = b;
        m[2] = tx;
        m[3] = c;
        m[4] = d;
        m[5] = ty;
    }
};

} // namespace model
} // namespace hwpimg
