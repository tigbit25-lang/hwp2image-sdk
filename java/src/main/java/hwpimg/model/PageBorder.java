// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

/** Page border and background of a section (쪽 테두리/배경), for both odd and even pages. */
public final class PageBorder {
    public int borderFillId = 0; // 1-based DocInfo border fill, 0 none
    public boolean paper = false; // offsets from the paper edge, else from the body
    public boolean headerInside = false; // body-relative: the header area is inside the border
    public boolean footerInside = false;
    public int[] offset = {0, 0, 0, 0}; // left, right, top, bottom (HWPUNIT)

    /** Deep copy (C++ value semantics). */
    public PageBorder copy() {
        PageBorder c = new PageBorder();
        c.borderFillId = borderFillId;
        c.paper = paper;
        c.headerInside = headerInside;
        c.footerInside = footerInside;
        c.offset = offset.clone();
        return c;
    }
}
