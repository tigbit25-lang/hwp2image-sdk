// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.metafile;

public final class MetaFont {
    public double height = 0; // logical units; < 0 character height, > 0 cell height
    public double width = 0;
    public int escapement = 0; // tenths of a degree, counter-clockwise
    public int weight = 400;
    public boolean italic = false;
    public boolean underline = false;
    public boolean strikeOut = false;
    public int charset = 0;
    public String face = "";

    /** Deep copy (C++ value semantics). */
    public MetaFont copy() {
        MetaFont c = new MetaFont();
        c.height = height;
        c.width = width;
        c.escapement = escapement;
        c.weight = weight;
        c.italic = italic;
        c.underline = underline;
        c.strikeOut = strikeOut;
        c.charset = charset;
        c.face = face;
        return c;
    }
}
