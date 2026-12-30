// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

/** Margins, indent and spacing in HWPUNIT (HWP 5.0 values are halved by the parser). */
public final class ParaShape {
    public long attr1 = 0;
    public int leftMargin = 0;
    public int rightMargin = 0;
    public int indent = 0;
    public int spacingBefore = 0;
    public int spacingAfter = 0;
    public int lineSpacing = 160;
    public LineSpacingType lineSpacingType = LineSpacingType.PERCENT;
    public int tabDefId = 0;
    public int numberingId = 0;
    public int borderFillId = 0;
    public int[] borderSpacing = {0, 0, 0, 0}; // left, right, top, bottom
    public long attr2 = 0;
    public long attr3 = 0;

    public Align align() { return Align.fromValue((int) ((attr1 >> 2) & 0x7)); }

    // Line break unit for Latin text: 0 word, 1 hyphenation, 2 character.
    /** [한글] 줄 안 글자 세로 정렬: 0 글꼴 기준, 1 위, 2 가운데, 3 아래. Vertical alignment of the characters in a line. */
    public int lineAlign() { return (int) ((attr1 >> 20) & 0x3); }
    public int latinBreakUnit() { return (int) ((attr1 >> 5) & 0x3); }

    // Line break unit for other text: 0 word, 1 character.
    public int nonLatinBreakUnit() { return (int) ((attr1 >> 7) & 0x1); }

    // [한글] 8번 비트: 편집 용지의 줄 격자 사용. Snap lines to the section's line grid.
    public boolean snapToGrid() { return ((attr1 >> 8) & 0x1) != 0; }

    // Minimum space, percent (0..75) a space may shrink by to keep a line.
    public int minSpace() { return Math.min(75, (int) ((attr1 >> 9) & 0x7F)); }

    /**
     * [한글] 한 줄로 입력(문단 모양 속성2 비트 0-1): 줄을 나누지 않고 글자 사이를 좁혀 한 줄에 넣는다.
     * The paragraph is kept on one line by narrowing its characters.
     */
    public boolean oneLine() { return (attr2 & 0x3) == 1; }

    /** Paragraph head: 0 none, 1 outline (the section's numbering), 2 numbering, 3 bullet. */
    public int headingType() { return (int) ((attr1 >> 23) & 0x3); }

    /** Level of an outline or numbered paragraph, 0..9. */
    public int headingLevel() { return (int) ((attr1 >> 25) & 0x7); }

    /** Deep copy (C++ value semantics). */
    public ParaShape copy() {
        ParaShape c = new ParaShape();
        c.attr1 = attr1;
        c.leftMargin = leftMargin;
        c.rightMargin = rightMargin;
        c.indent = indent;
        c.spacingBefore = spacingBefore;
        c.spacingAfter = spacingAfter;
        c.lineSpacing = lineSpacing;
        c.lineSpacingType = lineSpacingType;
        c.tabDefId = tabDefId;
        c.numberingId = numberingId;
        c.borderFillId = borderFillId;
        c.borderSpacing = borderSpacing.clone();
        c.attr2 = attr2;
        c.attr3 = attr3;
        return c;
    }
}
