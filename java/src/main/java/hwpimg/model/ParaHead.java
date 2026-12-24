// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

/** Look of one level of a paragraph number, or of a bullet (HWP "문단 머리"). */
public final class ParaHead {
    public int align = 0; // 0 left, 1 centre, 2 right (inside the number's width)
    public boolean useInstWidth = true; // the number is as wide as its text
    public boolean autoIndent = true;
    public int widthAdjust = 0; // HWPUNIT added to the number's width
    public boolean textOffsetPercent = true;
    public int textOffset = 50; // gap before the text: percent of the font size, or HWPUNIT
    public int charShapeId = -1; // -1: the paragraph's first character's shape
    public int numberFormat = 0; // RenderContext.formatNumber format of this level's counter
    public String format = ""; // "^1." : ^n is the counter of level n
    public int start = 1;

    /** Deep copy (C++ value semantics). */
    public ParaHead copy() {
        ParaHead c = new ParaHead();
        c.align = align;
        c.useInstWidth = useInstWidth;
        c.autoIndent = autoIndent;
        c.widthAdjust = widthAdjust;
        c.textOffsetPercent = textOffsetPercent;
        c.textOffset = textOffset;
        c.charShapeId = charShapeId;
        c.numberFormat = numberFormat;
        c.format = format;
        c.start = start;
        return c;
    }

    /** Takes over the values of another object. */
    public void assign(ParaHead o) {
        align = o.align;
        useInstWidth = o.useInstWidth;
        autoIndent = o.autoIndent;
        widthAdjust = o.widthAdjust;
        textOffsetPercent = o.textOffsetPercent;
        textOffset = o.textOffset;
        charShapeId = o.charShapeId;
        numberFormat = o.numberFormat;
        format = o.format;
        start = o.start;
    }
}
