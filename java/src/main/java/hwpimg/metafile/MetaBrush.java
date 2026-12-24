// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.metafile;

public final class MetaBrush {
    public static final int SOLID = 0;
    public static final int NULL_STYLE = 1;
    public static final int HATCHED = 2;

    public int style = SOLID;
    public int color = 0xFFFFFF; // COLORREF
    public int hatch = 0;

    /** Deep copy (C++ value semantics). */
    public MetaBrush copy() {
        MetaBrush c = new MetaBrush();
        c.style = style;
        c.color = color;
        c.hatch = hatch;
        return c;
    }
}
