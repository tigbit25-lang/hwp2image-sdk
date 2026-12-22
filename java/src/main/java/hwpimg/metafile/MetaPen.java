// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.metafile;

public final class MetaPen {
    public static final int NULL_STYLE = 5;

    public int style = 0; // PS_* (0 solid ... 5 null)
    public double width = 0; // logical units; 0 = one device pixel
    public int color = 0; // COLORREF

    /** Deep copy (C++ value semantics). */
    public MetaPen copy() {
        MetaPen c = new MetaPen();
        c.style = style;
        c.width = width;
        c.color = color;
        return c;
    }
}
