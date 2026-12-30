// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

/** Footnote or endnote shape: separator line and spacing (HWPUNIT). */
public final class NoteShape {
    public int placement = 0; // endnotes: 0 end of document, 1 end of section
    public int lineLength = -1; // separator length; -1 = 5 cm, -2 = 2 cm, -3 = a third of the column, -4 = the column
    public int lineType = 1; // border line type (0 none)
    public int lineWidth = 1; // border width index
    public int lineColor = 0; // COLORREF
    public int aboveLine = 850; // body to separator
    public int belowLine = 567; // separator to the first note
    public int betweenNotes = 0; // between two notes
    public int numberFormat = 0; // number shape (0 digits, ...)
    public char prefix = (char) 0; // decoration around the number in the note (0 = none)
    public char suffix = ')';
    public char userChar = (char) 0; // the character repeated by number format 0x81
    public int startNumber = 1; // first number (of the document, or of each section with numbering 1)
    public int numbering = 0; // 0 runs on through the document, 1 restarts in each section, 2 on each page

    /**
     * [한글] 단 너비가 width 일 때 구분선의 길이. -1(5 cm)은 단 너비와 상관없이 5 cm 다 (한컴 2024 PDF에서 잼).
     * Separator length in a column of `width`, never longer than the column.
     */
    public double separatorLength(double width) {
        double length = lineLength > 0 ? lineLength : lineLength == -2 ? 5669 : lineLength == -3 ? width / 3
                : lineLength == -4 ? width : 14173;
        return length < width ? length : width;
    }

    /** Deep copy (C++ value semantics). */
    public NoteShape copy() {
        NoteShape c = new NoteShape();
        c.placement = placement;
        c.lineLength = lineLength;
        c.lineType = lineType;
        c.lineWidth = lineWidth;
        c.lineColor = lineColor;
        c.aboveLine = aboveLine;
        c.belowLine = belowLine;
        c.betweenNotes = betweenNotes;
        c.numberFormat = numberFormat;
        c.prefix = prefix;
        c.suffix = suffix;
        c.userChar = userChar;
        c.startNumber = startNumber;
        c.numbering = numbering;
        return c;
    }
}
