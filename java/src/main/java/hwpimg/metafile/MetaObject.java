// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.metafile;

public final class MetaObject {
    public static final int NONE = 0;
    public static final int PEN = 1;
    public static final int BRUSH = 2;
    public static final int FONT = 3;
    public static final int OTHER = 4; // palette, region: occupies a slot, selecting it does nothing

    public int type = NONE;
    public MetaPen pen = new MetaPen();
    public MetaBrush brush = new MetaBrush();
    public MetaFont font = new MetaFont();

    /** Deep copy (C++ value semantics). */
    public MetaObject copy() {
        MetaObject c = new MetaObject();
        c.type = type;
        c.pen = pen.copy();
        c.brush = brush.copy();
        c.font = font.copy();
        return c;
    }

    /** Takes over the values of another object. */
    public void assign(MetaObject o) {
        type = o.type;
        pen = o.pen;
        brush = o.brush;
        font = o.font;
    }
}
