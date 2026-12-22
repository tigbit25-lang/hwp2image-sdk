// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

import hwpimg.util.Lists;

import java.util.ArrayList;

public final class Paragraph {
    /**
     * Text with control characters normalised:
     *   '\t' tab, '\n' line break, OBJECT_CHAR for an object control (see controls),
     *   U+00A0 non-breaking space, U+2007 fixed-width space, '-' soft hyphen.
     */
    public String text = "";
    public int paraShapeId = 0;
    public int styleId = 0;
    public int breakType = 0; // bit flags: 1 section, 2 multi-column, 4 page, 8 column
    public ArrayList<CharShapeRun> charShapeRuns = new ArrayList<>();
    public ArrayList<LineSeg> lineSegs = new ArrayList<>();
    /**
     * Controls in the order their characters appear in the text (OBJECT_CHAR) plus
     * non-visual controls (section/column definitions, headers, footnotes, ...).
     */
    public ArrayList<Control> controls = new ArrayList<>();
    public ArrayList<Highlight> highlights = new ArrayList<>();

    /** Highlighter pen ranges: characters [start, end) get a background of `color` (COLORREF). */
    public static class Highlight {
        public int start = 0;
        public int end = 0;
        public int color = 0;

        public Highlight() {}

        public Highlight(int start, int end, int color) {
            this.start = start;
            this.end = end;
            this.color = color;
        }

        /** Deep copy (C++ value semantics). */
        public Highlight copy() {
            Highlight c = new Highlight();
            c.start = start;
            c.end = end;
            c.color = color;
            return c;
        }
    }

    /** Highlighter colour at a text index, or -1. */
    public int highlightAt(int index) {
        for (Highlight h : highlights) {
            if (index >= h.start && index < h.end) return h.color;
        }
        return -1;
    }

    public int charShapeAt(int index) {
        int id = charShapeRuns.isEmpty() ? 0 : charShapeRuns.get(0).charShapeId;
        for (CharShapeRun r : charShapeRuns) {
            if (r.start <= index) {
                id = r.charShapeId;
            } else {
                break;
            }
        }
        return id;
    }

    /** Deep copy (C++ value semantics). */
    public Paragraph copy() {
        Paragraph c = new Paragraph();
        c.text = text;
        c.paraShapeId = paraShapeId;
        c.styleId = styleId;
        c.breakType = breakType;
        c.charShapeRuns = Lists.copy(charShapeRuns, e -> e.copy());
        c.lineSegs = Lists.copy(lineSegs, e -> e.copy());
        c.controls = new ArrayList<>(controls);
        c.highlights = Lists.copy(highlights, e -> e.copy());
        return c;
    }
}
