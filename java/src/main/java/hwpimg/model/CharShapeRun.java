// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

public final class CharShapeRun {
    public int start = 0; // index into Paragraph.text
    public int charShapeId = 0;

    /** Deep copy (C++ value semantics). */
    public CharShapeRun copy() {
        CharShapeRun c = new CharShapeRun();
        c.start = start;
        c.charShapeId = charShapeId;
        return c;
    }
}
