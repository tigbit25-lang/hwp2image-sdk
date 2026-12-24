// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

/** Footnote or endnote shape: separator line and spacing (HWPUNIT). */
public final class NoteShape {
    public int placement = 0; // endnotes: 0 end of document, 1 end of section
    public int lineLength = -1; // separator length; larger than the column = the column width
    public int lineType = 1; // border line type (0 none)
    public int lineWidth = 1; // border width index
    public int lineColor = 0; // COLORREF
    public int aboveLine = 850; // body to separator
    public int belowLine = 567; // separator to the first note
    public int betweenNotes = 0; // between two notes
    public int numberFormat = 0; // number shape (0 digits, ...)
    public char prefix = (char) 0; // decoration around the number in the note (0 = none)
    public char suffix = ')';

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
        return c;
    }
}
