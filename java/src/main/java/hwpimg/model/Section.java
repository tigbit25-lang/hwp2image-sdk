// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

import java.util.ArrayList;

public final class Section {
    public PageDef pageDef = new PageDef();
    /** An empty line that lands at the top of a page (not after a page break) is not shown. */
    public boolean hideFirstEmptyLine = false;
    public int outlineNumberingId = 0; // numbering of outline paragraphs (1-based, 0 none)
    public NoteShape footnoteShape = new NoteShape();
    public NoteShape endnoteShape = new NoteShape();
    public PageBorder pageBorder = new PageBorder();
    /** The section's definition (master pages among others); null for HWP 3 documents. */
    public SectionDefControl sectionDef;
    public ArrayList<Paragraph> paragraphs = new ArrayList<>();
}
