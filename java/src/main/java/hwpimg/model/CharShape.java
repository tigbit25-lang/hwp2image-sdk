// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

public final class CharShape {
    public int[] faceIds = {0, 0, 0, 0, 0, 0, 0};
    public int[] ratios = {100, 100, 100, 100, 100, 100, 100}; // width %, 50..200
    public int[] spacings = {0, 0, 0, 0, 0, 0, 0}; // letter spacing %, -50..50
    public int[] relSizes = {100, 100, 100, 100, 100, 100, 100}; // relative size %
    public int[] offsets = {0, 0, 0, 0, 0, 0, 0}; // vertical offset %
    public int baseSize = 1000; // 1/100 pt
    public long attr = 0;
    public int textColor = 0;
    public int underlineColor = 0;
    public int shadeColor = -1;
    public int shadowColor = 0;
    // Shadow distance in percent of the character size, right and down (-100..100).
    public int shadowX = 10;
    public int shadowY = 10;
    public int strikeColor = 0;
    public int borderFillId = 0;

    public boolean italic() { return (attr & 0x1) != 0; }
    public boolean bold() { return (attr & 0x2) != 0; }
    public int underlineType() { return (int) ((attr >> 2) & 0x3); } // 0 none,1 below,3 above
    public int underlineShape() { return (int) ((attr >> 4) & 0xF); }
    public int outlineType() { return (int) ((attr >> 8) & 0x7); } // 0 none
    public int shadowType() { return (int) ((attr >> 11) & 0x3); } // 0 none, 1 apart, 2 joined
    public boolean emboss() { return (attr & (1L << 13)) != 0; }
    public boolean engrave() { return (attr & (1L << 14)) != 0; }
    public int strikeShape() { return (int) ((attr >> 26) & 0xF); }
    public boolean superscript() { return (attr & (1L << 15)) != 0; }
    public boolean subscript() { return (attr & (1L << 16)) != 0; }

    // 강조점 종류 (0 없음, 1 위 점, 2 위 고리, 3 ˇ, 4 물결, 5 옆 점, 6 쌍점, 7~11 악센트, 12 아래 점)
    public int emphasisMark() { return (int) ((attr >> 21) & 0xF); }
    // [한글] 글꼴에 어울리는 빈칸: 켜면 빈칸이 글꼴의 빈칸 폭, 끄면(기본) 글자 크기의 절반 폭이다.
    public boolean useFontSpace() { return (attr & (1L << 25)) != 0; }

    // Strikeout type; Hancom also sets these bits on plain text and then stores a shape id
    // (bits 26-29) that is not a line type, so such text has no strikeout.
    public int strikeout() {
        if (((attr >> 26) & 0xF) > 12) return 0;
        return (int) ((attr >> 18) & 0x7);
    }

    /** Deep copy (C++ value semantics). */
    public CharShape copy() {
        CharShape c = new CharShape();
        c.faceIds = faceIds.clone();
        c.ratios = ratios.clone();
        c.spacings = spacings.clone();
        c.relSizes = relSizes.clone();
        c.offsets = offsets.clone();
        c.baseSize = baseSize;
        c.attr = attr;
        c.textColor = textColor;
        c.underlineColor = underlineColor;
        c.shadeColor = shadeColor;
        c.shadowColor = shadowColor;
        c.shadowX = shadowX;
        c.shadowY = shadowY;
        c.strikeColor = strikeColor;
        c.borderFillId = borderFillId;
        return c;
    }
}
