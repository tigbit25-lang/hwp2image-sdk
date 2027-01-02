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
     * [한글] 비율로 정한 크기는 개체 요소에 한컴이 계산해 둔 현재 크기가 있으면 그것을 쓴다.
     * A relative size takes the size Hancom worked out and stored with the shape, when there is one.
     */
    public static void useCurrentSize(ObjectPlacement p, ShapeGeometry g) {
        if (p.widthRelTo != 4 && g.currentWidth > 0) {
            p.width = g.currentWidth;
            p.widthRelTo = 4;
        }
        if (p.heightRelTo != 2 && g.currentHeight > 0) {
            p.height = g.currentHeight;
            p.heightRelTo = 2;
        }
    }

    /**
     * [한글] 칸 간격이 있는 표: 칸 사이와 표 둘레가 그만큼 벌어지고 칸마다 테두리를 따로 그린다 (한컴 2020 PDF: 표 너비 = 칸 너비의
     * 합 + (열 수 + 1) x 간격). 칸의 자리를 간격의 반씩(표 끝에서는 전부) 넓히고 넓힌 만큼을 칸 여백에 더한다.
     * A table with cell spacing: each cell takes half the spacing around it (all of it at the table's edge) into its
     * place and its padding, so lines and rows are worked out as in any table; only its box is drawn gap inside.
     */
    public static void spreadCellSpacing(TableControl table) {
        final int s = table.cellSpacing;
        if (s <= 0 || s > 5000) return;
        int rows = table.rows;
        int cols = table.cols;
        for (TableCell c : table.cells) {
            rows = Math.max(rows, c.row + c.rowSpan);
            cols = Math.max(cols, c.col + c.colSpan);
        }
        for (TableCell c : table.cells) {
            final boolean own = c.ownMargins || c.padding[0] != 0 || c.padding[1] != 0 || c.padding[2] != 0 || c.padding[3] != 0;
            c.gap[0] = c.col == 0 ? s : s - s / 2;
            c.gap[1] = c.col + c.colSpan == cols ? s : s / 2;
            c.gap[2] = c.row == 0 ? s : s - s / 2;
            c.gap[3] = c.row + c.rowSpan == rows ? s : s / 2;
            for (int k = 0; k < 4; k++) c.padding[k] = (own ? c.padding[k] : table.padding[k]) + c.gap[k];
            c.ownMargins = true;
            c.width += c.gap[0] + c.gap[1];
            if (c.height > 0) c.height += c.gap[2] + c.gap[3];
        }
    }

    /**
     * [한글] 비율(1/100 %)로 적힌 개체 크기를 HWPUNIT 으로 바꾼다. 500%를 넘는 값은 비율이 아니라 다른 프로그램이
     * 기준만 잘못 적은 길이로 보고 그대로 둔다.
     * Turns relative object sizes into lengths. Values beyond 500 percent are lengths whose reference was
     * written wrongly by another program.
     */
    public static void resolveRelativeSizes(DocInfo info, ArrayList<Paragraph> paras, SizeFrame frame, int depth) {
        if (depth > 16) return;
        int most = 50000;
        for (Paragraph para : paras) {
            double paraWidth = frame.column;
            if (para.paraShapeId >= 0 && para.paraShapeId < info.paraShapes.size()) {
                ParaShape ps = info.paraShapes.get(para.paraShapeId);
                paraWidth = Math.max(0.0, paraWidth - ps.leftMargin - ps.rightMargin);
            }
            for (Control c : para.controls) {
                TableControl table = c instanceof TableControl ? (TableControl) c : null;
                PictureControl picture = c instanceof PictureControl ? (PictureControl) c : null;
                GenericControl generic = c instanceof GenericControl ? (GenericControl) c : null;
                ObjectPlacement p = table != null ? table.placement : picture != null ? picture.placement
                        : generic != null ? generic.placement : null;
                if (table != null && p.widthRelTo >= 0 && p.widthRelTo < 4) {
                    // [한글] 표의 높이는 행이 정한다. 칸 너비의 합과 맞지 않는 너비 비율은 한컴 PDF 에서 기준 너비 전체가 되고, 더해진
                    // 너비는 첫 열이 갖는다 (issue8733).
                    // Rows decide a table's height. A width that does not agree with the cells becomes the whole reference width,
                    // and the first column takes the difference.
                    double[] refs = {frame.paperWidth, frame.pageWidth, frame.column, paraWidth};
                    double ref = refs[p.widthRelTo];
                    double cells = 0;
                    for (TableCell cell : table.cells) {
                        cells += cell.row == 0 ? cell.width : 0;
                    }
                    double wanted = ref * p.width / 10000.0;
                    if (cells > 0 && Math.abs(wanted - cells) <= cells * 0.02) {
                        p.width = (int) MathUtil.lround(wanted);
                    } else if (cells > 0 && ref > cells) {
                        for (TableCell cell : table.cells) {
                            cell.width += cell.col == 0 ? (int) MathUtil.lround(ref - cells) : 0;
                        }
                        p.width = (int) MathUtil.lround(ref);
                    } else {
                        p.width = (int) MathUtil.lround(cells > 0 ? cells : ref);
                    }
                    p.widthRelTo = 4;
                }
                if (table != null) {
                    p.heightRelTo = 2;
                }
                if (p != null) {
                    double[] widths = {frame.paperWidth, frame.pageWidth, frame.column, paraWidth};
                    if (p.widthRelTo >= 0 && p.widthRelTo < 4 && p.width > 0 && p.width <= most) {
                        p.width = (int) MathUtil.lround(widths[p.widthRelTo] * p.width / 10000.0);
                    }
                    if (p.heightRelTo >= 0 && p.heightRelTo < 2 && p.height > 0 && p.height <= most) {
                        p.height = (int) MathUtil.lround((p.heightRelTo == 0 ? frame.paperHeight
                                : frame.pageHeight) * p.height / 10000.0);
                    }
                    p.widthRelTo = 4;
                    p.heightRelTo = 2;
                }
                SizeFrame inner = frame.copy();
                if (table != null) {
                    spreadCellSpacing(table);
                    for (TableCell cell : table.cells) {
                        if (cell.listIndex < 0 || cell.listIndex >= table.lists.size()) continue;
                        inner.column = Math.max(0, cell.width - cell.padding[0] - cell.padding[1]);
                        resolveRelativeSizes(info, table.lists.get(cell.listIndex), inner, depth + 1);
                    }
                    continue;
                }
                if (generic != null && generic.hasPlacement) {
                    inner.column = Math.max(0, generic.placement.width - generic.textMargin[0]
                            - generic.textMargin[1]);
                }
                for (ArrayList<Paragraph> list : c.lists) {
                    resolveRelativeSizes(info, list, inner, depth + 1);
                }
            }
        }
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

    /**
     * [한글] 읽은 구역을 마무리한다: 비율로 적힌 개체 크기를 길이로 바꾸고, 문서와 구역의 시작 번호(규격 표 14, 129, 133)를
     * 그 구역 첫 문단의 '새 번호로 시작' 컨트롤로 넣는다.
     * Finishes the sections after reading: relative object sizes become lengths, and the numbers the document and
     * its sections start at become new-number controls of the section's first paragraph.
     */
    public static void finishSections(Document doc) {
        DocInfo info = doc.docInfo;
        for (int s = 0; s < doc.sections.size(); s++) {
            Section sec = doc.sections.get(s);
            PageDef pd = sec.pageDef;
            SizeFrame frame = new SizeFrame();
            frame.paperWidth = pd.paperWidth();
            frame.paperHeight = pd.paperHeight();
            frame.pageWidth = Math.max(0, pd.paperWidth() - pd.marginLeft - pd.marginRight - (pd.binding() == 2 ? 0
                    : pd.marginGutter));
            frame.pageHeight = Math.max(0, pd.paperHeight() - pd.marginTop - pd.marginBottom - pd.marginHeader
                    - pd.marginFooter - (pd.binding() == 2 ? pd.marginGutter : 0));
            frame.column = frame.pageWidth;
            resolveRelativeSizes(info, sec.paragraphs, frame, 0);
            if (sec.paragraphs.isEmpty() || sec.sectionDef == null) continue;
            SectionDefControl def = sec.sectionDef;
            // Number types: 0 page, 1 footnote, 2 endnote, 3 picture, 4 table, 5 equation.
            int[] start = {def.startNumbers[0], 0, 0, def.startNumbers[1], def.startNumbers[2], def.startNumbers[3]};
            if (def.footnoteShape.numbering == 1) {
                start[1] = Math.max(1, def.footnoteShape.startNumber);
            }
            if (def.endnoteShape.numbering == 1) {
                start[2] = Math.max(1, def.endnoteShape.startNumber);
            }
            if (s == 0) {
                if (start[1] == 0 && def.footnoteShape.startNumber > 1) {
                    start[1] = def.footnoteShape.startNumber;
                }
                if (start[2] == 0 && def.endnoteShape.startNumber > 1) {
                    start[2] = def.endnoteShape.startNumber;
                }
                for (int t = 0; t < 6; t++) {
                    if (start[t] == 0 && info.beginNumbers[t] > 1) {
                        start[t] = info.beginNumbers[t];
                    }
                }
            }
            ArrayList<Control> numbers = new ArrayList<>();
            for (int t = 0; t < 6; t++) {
                if (start[t] <= 0) continue;
                GenericControl c = new GenericControl(ControlKind.NEW_NUMBER, 0);
                c.numberType = t;
                c.newNumber = start[t];
                numbers.add(c);
            }
            ArrayList<Control> controls = sec.paragraphs.get(0).controls;
            controls.addAll(0, numbers);
        }
    }
}
