// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

/** Layout result stored by the authoring program (HWP PARA_LINE_SEG / HWPX linesegarray). */
public final class LineSeg {
    public int textStart = 0; // index into Paragraph.text
    public int vertPos = 0;
    public int lineHeight = 0;
    public int textHeight = 0;
    public int baselineGap = 0;
    public int lineSpacing = 0;
    public int columnStart = 0;
    public int segmentWidth = 0;
    public long flags = 0;

    /** Deep copy (C++ value semantics). */
    public LineSeg copy() {
        LineSeg c = new LineSeg();
        c.textStart = textStart;
        c.vertPos = vertPos;
        c.lineHeight = lineHeight;
        c.textHeight = textHeight;
        c.baselineGap = baselineGap;
        c.lineSpacing = lineSpacing;
        c.columnStart = columnStart;
        c.segmentWidth = segmentWidth;
        c.flags = flags;
        return c;
    }
}
