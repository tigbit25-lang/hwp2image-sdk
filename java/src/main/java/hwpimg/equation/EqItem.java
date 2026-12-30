// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.equation;

public final class EqItem {
    public static final int GLYPH = 0;
    public static final int LINE = 1;

    public int kind = GLYPH;
    public int codePoint = 0;
    public int style = 0; // EqNode.STYLE_*
    public double x = 0; // glyph pen position / line start
    public double y = 0; // glyph baseline / line start
    public double size = 0; // glyph size (HWPUNIT)
    public double scaleY = 1; // vertical stretch of a glyph
    public double x2 = 0; // line end
    public double y2 = 0;
    public double width = 0; // line thickness
    public int color = -1; // 0x00RRGGBB, -1 = the colour of the equation

    /** Deep copy (C++ value semantics). */
    public EqItem copy() {
        EqItem c = new EqItem();
        c.kind = kind;
        c.codePoint = codePoint;
        c.style = style;
        c.x = x;
        c.y = y;
        c.size = size;
        c.scaleY = scaleY;
        c.x2 = x2;
        c.y2 = y2;
        c.width = width;
        c.color = color;
        return c;
    }
}
