// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

/** Sizes that relative object sizes refer to (HWPUNIT). */
public final class SizeFrame {
    public double paperWidth = 0;
    public double paperHeight = 0;
    public double pageWidth = 0;
    public double pageHeight = 0;
    public double column = 0;

    /** Deep copy (C++ value semantics). */
    public SizeFrame copy() {
        SizeFrame c = new SizeFrame();
        c.paperWidth = paperWidth;
        c.paperHeight = paperHeight;
        c.pageWidth = pageWidth;
        c.pageHeight = pageHeight;
        c.column = column;
        return c;
    }
}
