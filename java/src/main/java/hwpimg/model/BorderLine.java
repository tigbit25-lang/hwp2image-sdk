// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

public final class BorderLine {
    public int type = 0; // 0 none, 1 solid, 2 dash, 3 dot, ...
    public int width = 0; // index into the HWP width table (0 = 0.1 mm)
    public int color = 0;

    /** Deep copy (C++ value semantics). */
    public BorderLine copy() {
        BorderLine c = new BorderLine();
        c.type = type;
        c.width = width;
        c.color = color;
        return c;
    }
}
