// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

/** Position/size block shared by objects (tables, pictures, shapes): HWP "common object attributes". */
public final class ObjectPlacement {
    public long attr = 0;
    public int vertOffset = 0;
    public int horzOffset = 0;
    public int width = 0;
    public int height = 0;
    public int zOrder = 0;
    public int[] outerMargin = {0, 0, 0, 0}; // left, right, top, bottom

    /** 크기 고정. / The size is protected. */
    public boolean sizeProtected() { return (attr & (1L << 20)) != 0; }
    public boolean treatAsChar() { return (attr & 0x1) != 0; }
    public int vertRelTo() { return (int) ((attr >> 3) & 0x3); } // 0 paper,1 page,2 para
    public int vertAlign() { return (int) ((attr >> 5) & 0x7); }
    public int horzRelTo() { return (int) ((attr >> 8) & 0x3); } // 0 paper,1 page,2 column,3 para
    public int horzAlign() { return (int) ((attr >> 10) & 0x7); }
    public boolean flowWithText() { return (attr & (1L << 13)) != 0; } // kept inside the page body
    public boolean allowOverlap() { return (attr & (1L << 14)) != 0; }

    /** 0 square (어울림), 1 top and bottom (자리차지), 2 behind text, 3 in front of text. */
    public int textWrap() { return (int) ((attr >> 21) & 0x7); }

    /** Deep copy (C++ value semantics). */
    public ObjectPlacement copy() {
        ObjectPlacement c = new ObjectPlacement();
        c.attr = attr;
        c.vertOffset = vertOffset;
        c.horzOffset = horzOffset;
        c.width = width;
        c.height = height;
        c.zOrder = zOrder;
        c.outerMargin = outerMargin.clone();
        return c;
    }
}
