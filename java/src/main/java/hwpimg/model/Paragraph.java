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
    public ArrayList<Ruby> rubies = new ArrayList<>();
    /**
     * 변경 추적: 글자 [start, end) 를 넣었거나(type 1) 지웠다(type 2). 한컴 2024 기본 보기는 지운 글자를
     * 감추지 않고 빨간 가운데 줄로, 넣은 글자는 빨간 밑줄로 보이며 바뀐 줄 왼쪽에 빨간 막대를 둔다.
     */
    public ArrayList<TrackChange> trackChanges = new ArrayList<>();

    /** Tracked change range. */
    public static class TrackChange {
        public int start = 0;
        public int end = 0;
        public int type = 0;

        public TrackChange() {}

        public TrackChange(int start, int end, int type) {
            this.start = start;
            this.end = end;
            this.type = type;
        }

        /** Deep copy (C++ value semantics). */
        public TrackChange copy() { return new TrackChange(start, end, type); }
    }

    /** Tracked change type at a text index (1 inserted, 2 deleted), or 0. */
    public int trackChangeAt(int index) {
        for (TrackChange t : trackChanges) {
            if (index >= t.start && index < t.end) return t.type;
        }
        return 0;
    }
    /**
     * 저장된 줄 나눔(lineSegs)이 글자와 더 이상 맞지 않음: 인쇄하지 않는 누름틀 안내문을
     * 뺐을 때처럼. 이때는 줄을 새로 나눈다 (한컴도 인쇄할 때 다시 흘린다).
     */
    public boolean reflow = false;
    /**
     * [한글] 칸의 줄바꿈 설정이 '한 줄 유지'(자간을 조종하여 한 줄을 유지)인 칸 속 문단.
     * In a cell set to keep each paragraph on one line.
     */
    public boolean oneLine = false;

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

    /** 덧말: 본문 글자 [start, end) 위(또는 아래)에 작게 붙는 글자 (루비). */
    public static class Ruby {
        public int start = 0;
        public int end = 0;
        public String text = ""; // 덧말 글자
        public int position = 0; // 0 위, 1 아래
        public int sizeRatio = 0; // 본문 글자 크기에 대한 % (0 이면 기본 50%)
        public int align = 3; // 0 양쪽, 1 왼쪽, 2 오른쪽, 3 가운데

        /** Deep copy (C++ value semantics). */
        public Ruby copy() {
            Ruby c = new Ruby();
            c.start = start;
            c.end = end;
            c.text = text;
            c.position = position;
            c.sizeRatio = sizeRatio;
            c.align = align;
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
        c.rubies = Lists.copy(rubies, e -> e.copy());
        c.trackChanges = Lists.copy(trackChanges, e -> e.copy());
        c.reflow = reflow;
        c.oneLine = oneLine;
        return c;
    }
}
