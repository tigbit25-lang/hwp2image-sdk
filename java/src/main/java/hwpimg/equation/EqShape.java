// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.equation;

public final class EqShape {
    public int codePoint;
    public int width; // advance, in 1/100 em
    /**
     * Strokes in 1/100 em, y up from the baseline: "m x y" moves, "l x y" draws a line,
     * "q cx cy x y" a quadratic curve, "o cx cy rx ry" an ellipse, "d cx cy r" a dot.
     */
    public String path = null;

    public EqShape() {}

    public EqShape(int codePoint, int width, String path) {
        this.codePoint = codePoint;
        this.width = width;
        this.path = path;
    }
}
