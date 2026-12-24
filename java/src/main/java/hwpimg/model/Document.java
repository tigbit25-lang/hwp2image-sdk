// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

import hwpimg.util.MathUtil;

import java.util.ArrayList;

/**
 * [한글] 문서 모델: 구역, 문단, 표, 그림, 도형 등.
 *                             SectionDefControl, ParagraphListControl, PictureControl, ShapeGeometry, PageDef, Section, Document}
 */
public final class Document {
    /** Character placed in Paragraph.text where an object control (table, picture, ...) sits. */
    public static final char OBJECT_CHAR = (char) 0xFFFC;
    /** HWPX soft hyphen element (hp:hypen): shows '-' only at the end of a line. */
    // [한글] HWPX 하이픈 요소(hp:hypen)의 내부 글자. 글 속의 U+00AD 와 달리 줄 끝에서만 '-' 로 보인다.
    public static final char SOFT_HYPHEN = (char) 0xFFF0;

    /**
     * Character placed where an inline field control sits: footnote/endnote reference or
     * automatic number. Not part of the extracted text.
     */
    public static final char FIELD_CHAR = (char) 0xFFF9;

    public SourceFormat format = SourceFormat.HWP5;
    public String version = ""; // e.g. "5.1.0.1"
    public DocInfo docInfo = new DocInfo();
    public ArrayList<Section> sections = new ArrayList<>();
    /** The file was damaged: the parts that could be read were kept and the rest skipped. */
    public boolean damaged = false;

    private interface NearFn {
        boolean call(double a, double b);
    }

    /** Makes a 4-character control id the way HWP stores it, e.g. ctrlId('t','b','l',' '). */
    public static long ctrlId(char a, char b, char c, char d) {
        return ((long) a << 24) | ((long) b << 16) | ((long) c << 8) | (long) d;
    }

    /** True for controls placed like objects (tables, pictures, shapes, equations). */
    public static boolean isObjectKind(ControlKind k) {
        return k == ControlKind.TABLE || k == ControlKind.PICTURE || k == ControlKind.SHAPE
                || k == ControlKind.EQUATION;
    }

    /**
     * A cell without its own margins ("hasMargin" off) uses the table's inner margins on all four
     * sides. Older Hancom versions stored row heights with the cell's smaller top and bottom
     * margins, but Hancom 2024 lays the rows out with the table's margins (row pitch measured
     * in its PDFs), so the rows grow to that.
     * [한글] 자체 여백이 없는 칸은 네 방향 모두 표의 안쪽 여백을 쓴다. 옛 버전이 저장한 행 높이는
     * 칸의 작은 위아래 여백 기준이지만, 한컴 2024는 표 여백으로 행을 다시 잡는다(PDF에서 행 간격 확인).
     */
    public static void applyTableMargins(TableCell cell, TableControl table) {
        cell.padding[0] = table.padding[0];
        cell.padding[1] = table.padding[1];
        cell.padding[2] = table.padding[2];
        cell.padding[3] = table.padding[3];
    }

    /** True for controls that FIELD_CHAR stands for in the text. */
    public static boolean isFieldControl(ControlKind k) {
        return k == ControlKind.FOOTNOTE || k == ControlKind.ENDNOTE || k == ControlKind.AUTO_NUMBER
                || k == ControlKind.COMPOSE;
    }

    public BinDataItem findBinData(int id) {
        for (BinDataItem b : docInfo.binData) {
            if (b.id == id) return b;
        }
        return null;
    }

    /**
     * A text box whose stored object height was not updated after it grew with its text (its
     * matrix makes it taller, which Hancom draws and lays out): the object takes that height.
     */
    public static void adoptCurrentSize(GenericControl g) {
        ShapeGeometry s = g.geometry;
        if (!g.hasPlacement || !g.children.isEmpty() || s.originalWidth <= 0 || s.originalHeight <= 0) return;
        double[] m = s.matrix;
        double w = Math.abs(m[0]) * s.originalWidth + Math.abs(m[1]) * s.originalHeight;
        double h = Math.abs(m[3]) * s.originalWidth + Math.abs(m[4]) * s.originalHeight;
        NearFn near = (a, b) -> Math.abs(a - b) <= Math.max(2.0, b * 0.02);
        // The current size, when stored, agrees with the matrix (it can also keep the old height).
        if (s.currentWidth > 0 && !near.call(w, s.currentWidth)) return;
        // Only a text box that grew taller with its text (same width): a shape scaled as a whole
        // keeps the object size.
        if (g.lists.isEmpty() || !near.call(g.placement.width, w) || h <= g.placement.height * 1.02 + 2) return;
        g.placement.height = (int) MathUtil.lround(h);
    }

    // Form object kinds (양식 개체).
    public static final int FORM_CHECK = 1;
    public static final int FORM_RADIO = 2;
    public static final int FORM_BUTTON = 3;
    public static final int FORM_EDIT = 4;
    public static final int FORM_COMBO = 5;
    public static final int FORM_LIST = 6;
    public static final int FORM_SCROLL = 7;

    /**
     * [한글] 양식 개체(선택 상자, 라디오 단추, 단추, 입력 상자 등)를 그릴 수 있는 사각형 개체로 만든다.
     * 선택 상자·라디오 단추는 한컴처럼 테두리 없이 상자 기호(☐/☑, ○/◉)와 이름(caption)을 글 상자 글로
     * 쓰고, 나머지는 틀(drawFrame)을 그리고 이름을 안에 쓴다. 크기·위치는 placement 에 미리 읽어 둔다.
     * Makes a form object drawable: a rectangle whose text box holds the box symbol and the
     * caption (check box, radio button) or the caption inside a frame (others).
     */
    public static void makeFormBox(GenericControl g, int kind, String caption, boolean checked, int charShapeId,
                                   int fontSize, boolean frame, int foreColor, int backColor, boolean opaque) {
        g.hasPlacement = true;
        ShapeGeometry sg = g.geometry;
        sg.type = ShapeGeometry.RECT;
        sg.originalWidth = sg.currentWidth = g.placement.width;
        sg.originalHeight = sg.currentHeight = g.placement.height;
        boolean button = kind == FORM_CHECK || kind == FORM_RADIO;
        if (frame && !button) {
            sg.lineColor = foreColor;
            sg.lineWidth = 33; // 0.12 mm
            sg.lineType = 1; // solid
        }
        if (opaque && !button) {
            sg.fill.fillType = 1;
            sg.fill.backgroundColor = backColor;
        }
        StringBuilder text = new StringBuilder();
        if (kind == FORM_CHECK) {
            text.append(checked ? "\u2611 " : "\u2610 ");
        } else if (kind == FORM_RADIO) {
            text.append(checked ? "\u25C9 " : "\u25CB ");
        }
        // [한글] 이름의 '&&' 는 '&' 한 글자, 홀로 쓴 '&' 는 단축키 표시라 그리지 않는다 (한컴과 같음).
        // In a caption "&&" is one '&'; a single '&' marks a shortcut key and is not drawn.
        for (int i = 0; i < caption.length(); i++) {
            if (caption.charAt(i) == '&') {
                if (i + 1 < caption.length() && caption.charAt(i + 1) == '&') {
                    text.append('&');
                    i++;
                }
                continue;
            }
            text.append(caption.charAt(i));
        }
        if (text.length() == 0) return;
        Paragraph p = new Paragraph();
        p.text = text.toString();
        CharShapeRun run = new CharShapeRun();
        run.start = 0;
        run.charShapeId = charShapeId;
        p.charShapeRuns.add(run);
        // [한글] 한 줄로 저장해 둔다: 양식 개체 이름은 줄을 바꾸지 않는다(한컴 기본 wordWrap 0).
        // Stored as one line: form captions do not wrap.
        LineSeg seg = new LineSeg();
        seg.lineHeight = seg.textHeight = fontSize;
        seg.baselineGap = fontSize * 85 / 100;
        p.lineSegs.add(seg);
        ArrayList<Paragraph> list = new ArrayList<>();
        list.add(p);
        g.lists.add(list);
        g.textVertAlign = 1;
        for (int i = 0; i < g.textMargin.length; i++) {
            g.textMargin[i] = button ? 0 : 141;
        }
    }
}
