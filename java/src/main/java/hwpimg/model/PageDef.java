// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

public final class PageDef {
    public int width = 59528; // A4 portrait in HWPUNIT
    public int height = 84188;
    public int marginLeft = 8504;
    public int marginRight = 8504;
    public int marginTop = 5668;
    public int marginBottom = 4252;
    public int marginHeader = 4252;
    public int marginFooter = 4252;
    public int marginGutter = 0;
    public long attr = 0;

    public boolean landscape() { return (attr & 0x1) != 0; }

    /**
     * [한글] 제본 방법: 0 한쪽, 1 맞쪽(짝수 쪽은 왼쪽과 오른쪽 여백이 바뀜), 2 위로 넘기기(제본 여백이 위에 옴).
     * Binding: 0 single-sided, 1 facing pages (even pages swap the left and right margins), 2 at the top.
     */
    public int binding() { return (int) ((attr >> 1) & 0x3); }

    /** Paper size as laid out (landscape swaps width and height). */
    public int paperWidth() { return landscape() ? height : width; }

    public int paperHeight() { return landscape() ? width : height; }

    /** Deep copy (C++ value semantics). */
    public PageDef copy() {
        PageDef c = new PageDef();
        c.width = width;
        c.height = height;
        c.marginLeft = marginLeft;
        c.marginRight = marginRight;
        c.marginTop = marginTop;
        c.marginBottom = marginBottom;
        c.marginHeader = marginHeader;
        c.marginFooter = marginFooter;
        c.marginGutter = marginGutter;
        c.attr = attr;
        return c;
    }
}
