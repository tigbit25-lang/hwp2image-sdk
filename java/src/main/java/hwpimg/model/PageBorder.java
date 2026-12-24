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
    // Area the background fills: 0 the paper, 1 the page body, 2 inside the border.
    // [한글] 배경을 채울 영역: 0 종이 전체, 1 쪽(본문), 2 테두리 안.
    public int fillArea = 2;

    /** Deep copy (C++ value semantics). */
    public PageBorder copy() {
        PageBorder c = new PageBorder();
        c.borderFillId = borderFillId;
        c.paper = paper;
        c.headerInside = headerInside;
        c.footerInside = footerInside;
        c.offset = offset.clone();
        c.fillArea = fillArea;
        return c;
    }
}
