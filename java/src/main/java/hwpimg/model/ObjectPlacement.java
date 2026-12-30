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
    // [한글] 크기의 기준 (HWP 5.0 규격 표 70의 15~17, 18~19번 비트). 기준이 '절대값'이 아니면 width/height 는
    // 기준 크기에 대한 비율(1/100 %)이고, resolveRelativeSizes 가 HWPUNIT 으로 바꾼 뒤 '절대값'으로 돌려놓는다.
    // What the size is relative to: width 0 paper, 1 page, 2 column, 3 paragraph, 4 absolute;
    // height 0 paper, 1 page, 2 absolute. A relative size is in 1/100 percent until it is resolved.
    public int widthRelTo = 4;
    public int heightRelTo = 2;

    /** 크기 고정. / The size is protected. */
    public boolean sizeProtected() { return (attr & (1L << 20)) != 0; }
    public boolean treatAsChar() { return (attr & 0x1) != 0; }

    // [한글] '줄 간격에 영향': 글자처럼 놓인 개체의 높이도 퍼센트 줄 간격에 들어간다. The height of the inline object counts for percent spacing.
    public boolean affectsLineSpacing() { return (attr & 0x4) != 0; }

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
        c.widthRelTo = widthRelTo;
        c.heightRelTo = heightRelTo;
        return c;
    }
}
