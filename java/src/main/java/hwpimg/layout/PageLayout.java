// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.layout;

import hwpimg.model.Control;
import hwpimg.model.GenericControl;
import hwpimg.model.PageDef;
import hwpimg.model.Paragraph;

import java.util.ArrayList;

/**
 * [한글] 쪽 나누기 결과: 쪽마다 줄과 개체의 위치.
 *
 * What goes on one page: body lines (stored line segments with their page
 * position), floating objects (with a row range for split tables),
 * footnotes, header/footer and page-number settings. HWPUNIT throughout.
 */
public final class PageLayout {
    public int sectionIndex = 0;
    public int pageNumber = 1; // number shown on the page
    public int hideFlags = 0; // PageHide flags: 1 header, 2 footer, 32 page number
    public PageDef pageDef = new PageDef();
    public double bodyX = 0;
    public double bodyY = 0;
    public double bodyWidth = 0;
    public double bodyHeight = 0;
    /** [한글] 세로쓰기 구역의 쪽: 배치는 본문 폭과 높이를 바꿔 한다. 그릴 때 되돌린다. */
    public boolean vertical = false;
    public ArrayList<Line> lines = new ArrayList<>();
    public ArrayList<Block> blocks = new ArrayList<>();
    public ArrayList<Note> notes = new ArrayList<>();
    public hwpimg.model.NoteShape noteShape = new hwpimg.model.NoteShape(); // spacing and separator of `notes`
    public ArrayList<Rule> rules = new ArrayList<>();
    /** Master page drawn behind the body (a list of the section definition), or null. */
    public ArrayList<Paragraph> masterPage = null;
    /** Master page drawn over masterPage ('겹치게 하기' of a last-page or optional master), or null. */
    public ArrayList<Paragraph> masterPageOver = null;
    public Control header = null;
    public Control footer = null;
    public GenericControl pageNumberPos = null;
    /**
     * True once header, footer, master page and page-number position are fixed for this page.
     * A page that a later parallel column re-enters keeps the settings it was first finished with.
     */
    public boolean controlsSettled = false;

    public static class Line {
        public Paragraph para = null;
        public int seg = 0;
        public double x = 0; // left edge of the column
        public double y = 0; // top of the line
        public double width = 0; // column width
        public int noteNumber = 0; // endnote lines: the note's number (0 for body text)

        /** Deep copy (C++ value semantics). */
        public Line copy() {
            Line c = new Line();
            c.para = para;
            c.seg = seg;
            c.x = x;
            c.y = y;
            c.width = width;
            c.noteNumber = noteNumber;
            return c;
        }
    }

    /** A straight rule, such as the endnote separator. */
    public static class Rule {
        public double x = 0;
        public double y = 0;
        public double length = 0;
        public int lineType = 1; // border line type
        public int lineWidth = 0; // border width index
        public int color = 0; // COLORREF
        // [한글] 세로선 (단 구분선): x 에서 y 부터 length 만큼 아래로.
        public boolean vertical = false;
    }

    public static class Block {
        public Control control = null;
        public double x = 0; // top-left of the object box
        public double y = 0;
        // Tables: the vertical part drawn on this page, in table coordinates
        // (sliceBottom < 0 = the whole table).
        public double sliceTop = 0;
        public double sliceBottom = -1;
        // [한글] 앞 조각에서 밀려 그리지 못해 이 조각 맨 위에 그릴 줄의 위 (칸마다, TableRenderer.carriedLines).
        // Per cell, the top of the line carried over from the previous part (null: none).
        public double[] carry = null;
        // [한글] 나뉜 마지막 행의 저장 높이 가운데 앞 조각들이 내용 말고 더 쓴 높이 (TableRenderer.tailBottom).
        // Height of the split last row the earlier parts used beyond their content.
        public double used = 0;
        // Title rows (0 to headerHeight) drawn above a continued slice.
        // Includes nestedHeader: the repeated title rows of a table inside a cell, drawn by
        // TableRenderer.drawSlice at the top of the slice itself.
        public double headerHeight = 0;
        public double nestedHeader = 0;
        public int layer = 0; // 2 behind text, 0 with text, 3 in front of text
        public int zOrder = 0;

        /** Deep copy (C++ value semantics). */
        public Block copy() {
            Block c = new Block();
            c.control = control;
            c.x = x;
            c.y = y;
            c.sliceTop = sliceTop;
            c.sliceBottom = sliceBottom;
            c.carry = carry == null ? null : carry.clone();
            c.used = used;
            c.headerHeight = headerHeight;
            c.nestedHeader = nestedHeader;
            c.layer = layer;
            c.zOrder = zOrder;
            return c;
        }
    }

    public static class Note {
        public Control control = null;
        public int number = 1;
        // Part of the note's text on this page, in its list's coordinates (a long note
        // continues on the next page); sliceBottom < 0 = to the end.
        public double sliceTop = 0;
        public double sliceBottom = -1;

        /** Deep copy (C++ value semantics). */
        public Note copy() {
            Note c = new Note();
            c.control = control;
            c.number = number;
            c.sliceTop = sliceTop;
            c.sliceBottom = sliceBottom;
            return c;
        }
    }
}
