// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.render;

import hwpimg.font.HancomMetrics;
import hwpimg.font.TextPainter;
import hwpimg.model.Align;
import hwpimg.model.Control;
import hwpimg.model.ControlKind;
import hwpimg.model.Document;
import hwpimg.model.GenericControl;
import hwpimg.model.Lang;
import hwpimg.model.LineSeg;
import hwpimg.model.NoteShape;
import hwpimg.model.ObjectPlacement;
import hwpimg.model.ParaShape;
import hwpimg.model.Paragraph;
import hwpimg.model.PictureControl;
import hwpimg.model.TabDef;
import hwpimg.model.TabStop;
import hwpimg.model.TableControl;
import hwpimg.util.IntList;

import java.util.ArrayList;

/**
 * [한글] 한 줄 안의 글자/개체 위치를 정한다.
 *
 * Places the characters of one stored line segment: advances from the
 * fonts, tab stops, inline objects and fields, then alignment (justify,
 * centre, right, distribute). When the text measures wider than the
 * segment (our fonts differ from the authoring program's), positions are
 * compressed to fit.
 */
public final class LineLayout {
    // [한글] 본문에 붙는 각주·미주 번호는 글자 크기의 0.75배이고 0.21배만큼 올라간다 (한컴 2024 PDF에서 잼).
    // Note reference marks: size and rise as fractions of the font size.
    public static final double NOTE_MARK_SIZE = 0.75;
    public static final double NOTE_MARK_RISE = 0.21;

    public static final int CHAR = 0;
    public static final int TAB = 1;
    public static final int OBJECT = 2; // inline (treat-as-char) object, or anchor of a floating one
    public static final int FIELD = 3; // footnote mark, page number ...
    public static final int BREAK = 4; // line/paragraph break, zero width
    private static final double DEFAULT_TAB = 4000.0; // HWPUNIT between default tab stops

    private interface DigitFn {
        int call(int cp, int base);
    }

    public static class Item {
        public int kind = CHAR;
        public int index = 0; // into Paragraph.text
        public int codePoint = 0;
        public double x = 0; // HWPUNIT from the segment's left edge (columnStart)
        public double width = 0;
        public CharStyle style = null;
        public Control control = null; // OBJECT and FIELD
        public String fieldText = ""; // FIELD
        public int leader = 0; // TAB: leader line type
        public double squeeze = 1.0; // horizontal glyph scale when the line had to be compressed
    }

    private static boolean isSpace(int cp) { return cp == 0x20 || cp == 0x3000 || cp == 0xA0; }

    /** Object and field controls of a paragraph in text order (the k-th OBJECT_CHAR / FIELD_CHAR). */
    public static void inlineControls(Paragraph para, ArrayList<Control> objects, ArrayList<Control> fields) {
        for (Control c : para.controls) {
            if (Document.isObjectKind(c.kind())) {
                objects.add(c);
            } else if (Document.isFieldControl(c.kind())) {
                fields.add(c);
            }
        }
    }

    /** Placement of an object control, or null when it has none. */
    public static ObjectPlacement placementOf(Control control) {
        switch (control.kind()) {
            case TABLE:
                return ((TableControl) control).placement;
            case PICTURE:
                return ((PictureControl) control).placement;
            default:
                {
                    GenericControl g = control instanceof GenericControl ? (GenericControl) control : null;
                    if (g != null && g.hasPlacement) return g.placement;
                    return null;
                }
        }
    }

    /** Text shown for a field control. */
    public static String fieldText(RenderContext ctx, Control control) {
        if (control.kind() == ControlKind.FOOTNOTE || control.kind() == ControlKind.ENDNOTE) {
            Integer it = ctx.noteNumbers.get(control);
            int n = it != null ? it : 1;
            return RenderContext.formatNote(n, ctx.noteShapeOf(control));
        }
        GenericControl g = control instanceof GenericControl ? (GenericControl) control : null;
        if (g == null) return "";
        if (control.kind() == ControlKind.COMPOSE) return g.composeText;
        if (g.numberType == 0) return RenderContext.formatNumber(ctx.pageNumber, g.numberFormat);
        if (g.numberType == 6) return RenderContext.formatNumber(ctx.totalPages, g.numberFormat);
        if (g.numberType >= 3 && g.numberType <= 5 && control.kind() == ControlKind.AUTO_NUMBER) {
            return RenderContext.formatNumber(ctx.objectNumber(control), g.numberFormat);
        }
        if (g.numberType == 1 || g.numberType == 2) {
            NoteShape ns = (g.numberType == 2 || ctx.inEndnote ? ctx.endnoteShape : ctx.footnoteShape).copy();
            // [한글] 번호 컨트롤에 적힌 모양이 우선이고, 없으면(0) 구역의 각주 모양을 따른다.
            if (g.numberFormat != 0) {
                ns.numberFormat = g.numberFormat;
            }
            return RenderContext.formatNote(ctx.currentNote, ns);
        }
        return "";
    }

    /** [한글] 한글이 글자를 재는 단위 (HWPUNIT). The unit Hancom measures characters in. */
    private static final double WIDTH_UNIT = 4;

    /**
     * [한글] 글자 크기에 대한 글자 폭의 비율 (장평 앞): 한컴 글자 폭 표가 있으면 그것을, 없으면 내장 글꼴의 폭을 쓴다.
     * Advance as a fraction of the font size, before the character scale.
     */
    private static double widthRatio(CharStyle style, int codePoint) {
        // [한글] 고정폭 빈칸(U+2007 로 읽음)은 글꼴과 관계없이 글자 크기의 1/4 폭이다. 한컴 2024 PDF 35개 문서에서
        // 앞뒤 글자의 간격으로 잰 값이다 (자간과 장평을 뺀 값).
        // A fixed-width space is a quarter of the font size wide, whatever the font.
        if (codePoint == 0x2007) return 0.25;
        // [한글] '글꼴에 어울리는 빈칸'을 끈 글자(기본)의 빈칸은 글꼴과 관계없이 글자 크기의 절반 폭이다.
        // [한글] 묶음 빈칸(U+00A0)도 같다. / So is a non-breaking space.
        if ((codePoint == ' ' || codePoint == 0xA0) && !style.fontSpace) return 0.5;
        // [한글] 숨은 하이픈은 폭이 없다 (줄 끝에서만 '-' 를 그린다).
        if (codePoint == Document.SOFT_HYPHEN) return 0;
        int w = HancomMetrics.width(style.metrics, codePoint);
        if (w >= 0 && style.bold) w += HancomMetrics.boldExtra(style.metrics, codePoint);
        if (w >= 0) return w / 1000.0;
        return TextPainter.advance(style.fonts, codePoint, 1000.0, 1.0) / 1000.0;
    }

    /**
     * [한글] 자간을 뺀 글자 폭. 한글은 글자를 1/1800 인치(4 HWPUNIT) 단위로 잰다: 글자 크기와 거기에 장평을 곱한 값은 끝수를
     * 버리고 글자 폭은 반올림한다 (한컴 PDF의 글자 자리 약 14만 개에서 잼).
     * Advance without letter spacing. Hancom measures characters in 1/1800 inch (4 HWPUNIT): the font size and its
     * scaled width are cut down to whole units and the advance is rounded.
     */
    public static double advance(CharStyle style, int codePoint, double size) {
        final double width = Math.floor(style.scaleX * Math.floor(size / WIDTH_UNIT + 1e-6) + 1e-6);
        // [한글] 글자 크기로 정해지는 빈칸(1/2, 1/4)은 끝수를 버린다. Spaces set as a share of the font size are cut down.
        final boolean shareOfSize = codePoint == 0x2007 || ((codePoint == ' ' || codePoint == 0xA0) && !style.fontSpace);
        return Math.floor(widthRatio(style, codePoint) * width + (shareOfSize ? 1e-6 : 0.5 + 1e-7)) * WIDTH_UNIT;
    }

    /**
     * The number a Compose control's private-use digit pieces spell, or -1; `frame` is set to
     * 1 for a circled and 3 for a boxed number.
     */
    public static int circledNumber(String text, int[] frame) {
        // Hancom writes circled and boxed numbers past the Unicode set as overlapping private-use
        // digit pieces: circled tens U+F0288.., ones U+F0292..; boxed tens U+F02B9.., ones
        // U+F02C3..; three-digit circled hundreds U+F0490.., tens U+F049A.., ones U+F04A4...
        IntList cps = new IntList();
        for (int k = 0; k < text.length(); ) {
            int[] units = {1};
            cps.add(TextPainter.codePointAt(text, k, units));
            k += units[0];
        }
        DigitFn digit = (cp, base) -> cp >= base && cp < base + 10 ? cp - base : -1;
        // [한글] 한 자리 네모 숫자 1~9 는 U+F02B1~U+F02B9 한 글자 (문단 앞 번호로 쓰는 글자 겹치기).
        if (cps.size() == 1 && cps.get(0) >= 0xF02B1 && cps.get(0) <= 0xF02B9) {
            if (frame != null) {
                frame[0] = 3;
            }
            return cps.get(0) - 0xF02B0;
        }
        if (cps.size() == 2) {
            int t = digit.call(cps.get(0), 0xF0288);
            int o = digit.call(cps.get(1), 0xF0292);
            if (t >= 0 && o >= 0) {
                if (frame != null) {
                    frame[0] = 1;
                }
                return t * 10 + o;
            }
            t = digit.call(cps.get(0), 0xF02B9);
            o = digit.call(cps.get(1), 0xF02C3);
            if (t >= 0 && o >= 0) {
                if (frame != null) {
                    frame[0] = 3;
                }
                return t * 10 + o;
            }
        } else if (cps.size() == 3) {
            int h = digit.call(cps.get(0), 0xF0490);
            int t = digit.call(cps.get(1), 0xF049A);
            int o = digit.call(cps.get(2), 0xF04A4);
            if (h >= 0 && t >= 0 && o >= 0) {
                if (frame != null) {
                    frame[0] = 1;
                }
                return h * 100 + t * 10 + o;
            }
        }
        return -1;
    }

    /**
     * Whether a Compose control writes several characters side by side inside a circle or rectangle.
     * [한글] 원·네모 틀 안에 글자 여럿을 나란히 쓰는 겹침 글자인지.
     */
    public static boolean spreadInFrame(GenericControl compose) {
        if (compose == null || !compose.composeSpread || compose.composeText.length() < 2) return false;
        if (compose.composeFrame != 1 && compose.composeFrame != 3) return false;
        for (int i = 0; i < compose.composeText.length(); i++) {
            char c = compose.composeText.charAt(i);
            if (c < 0x21 || (c >= 0xD800 && c < 0xF900)) return false; // frame marks and private-use pieces
        }
        return true;
    }

    /** [한글] 겹침 글자의 폭: 원문자와 틀 안에 펼친 글자는 전각 한 칸, 그 밖은 겹친 글자 중 가장 넓은 폭. */
    public static double composeWidth(RenderContext ctx, int charShapeId, GenericControl compose) {
        String text = compose.composeText;
        // A circled number takes a full-width cell.
        if (circledNumber(text, null) >= 0 || spreadInFrame(compose)) return ctx.style(charShapeId, Lang.LANG_HANGUL).size;
        // Overlapping characters share one cell as wide as the widest of them.
        double w = 0;
        for (int k = 0; k < text.length(); ) {
            int[] units = {1};
            int cp = TextPainter.codePointAt(text, k, units);
            CharStyle st = ctx.styleFor(charShapeId, cp);
            w = Math.max(w, charWidth(st, cp));
            k += units[0];
        }
        return w;
    }

    /** Width of a character in HWPUNIT (advance plus letter spacing). */
    public static double charWidth(CharStyle style, int codePoint) {
        double w = advance(style, codePoint, style.size);
        // [한글] 자간은 글자 폭에 대한 비율이고, 같은 단위로 반올림한다 (반은 0에서 먼 쪽으로).
        // Letter spacing is a share of the advance, rounded to the same unit (halves away from zero).
        final double extra = w / WIDTH_UNIT * style.spacing;
        final double units = Math.floor(Math.abs(extra) + 1e-7 + 0.5);
        return w + (extra < 0 ? -units : units) * WIDTH_UNIT;
    }

    /**
     * [한글] 첫 줄 들여쓰기. 들여쓰고 나면 글자 하나 남짓도 남지 않는 줄은 들여쓰지 않는다 (issue7816의 한컴 2020 PDF: 줄 너비 45356,
     * 글자 1000에서 43856은 들여 쓰고 44306부터는 쓰지 않음).
     * First line indent, not used where it would leave room for hardly one character.
     */
    // [한글] 한 줄(LineSeg)의 글자와 개체를 가로로 배치해 항목 목록을 만든다.
    // 정렬(양쪽/왼쪽/가운데/오른쪽/배분/나눔), 탭(정의된 탭과 기본 탭, 채움선), 자간, 들여쓰기·내어쓰기,
    // 문단 머리, 필드 글자, 글자처럼 취급한 개체의 자리를 반영한다.
    public static double firstIndent(RenderContext ctx, Paragraph para, double width) {
        double indent = Math.max(0, ctx.paraShape(para.paraShapeId).indent);
        if (indent <= 0) return 0;
        double size = ctx.style(para.charShapeAt(0), Lang.LANG_HANGUL).size;
        return width - indent < size * 1.2 ? 0 : indent;
    }

    /**
     * [한글] 둘째 줄부터의 내어쓰기. 첫 줄 들여쓰기처럼 글자 하나 남짓도 남지 않는 좁은 줄에는 쓰지 않는다.
     * Hanging indent of the later lines, with the same limit.
     */
    public static double hangingIndent(RenderContext ctx, Paragraph para, double width) {
        double indent = Math.max(0, -ctx.paraShape(para.paraShapeId).indent);
        if (indent <= 0) return 0;
        double size = ctx.style(para.charShapeAt(0), Lang.LANG_HANGUL).size;
        return width - indent < size * 1.2 ? 0 : indent;
    }

    /**
     * [한글] 자리 pen(줄 왼쪽 끝에서 잰 값)에 있는 탭이 끝나는 자리. follow 는 다음 탭까지의 글 너비, leader 는 채움 모양.
     * Where a tab at `pen` ends, measured from the line's left edge; `follow` is the width of the text up to
     * the next tab, `leader` receives the fill.
     */
    public static double tabEnd(TabDef tabs, double pen, double left, double width, double follow, boolean lastTab,
            int[] leader) {
        double stop = -1;
        int type = 0;
        leader[0] = 0;
        if (tabs != null) {
            for (TabStop t : tabs.stops) {
                // [한글] 뒤따르는 글이 들어가지 않는 오른쪽·가운데 탭은 건너뛴다.
                // A right or centre stop without room for the text that follows is passed over.
                final double need = t.type == 1 || t.type == 3 ? follow : t.type == 2 ? follow / 2 : 0;
                if (t.position - left - need > pen + 1) {
                    stop = Math.min((double) t.position - left, width);
                    type = t.type;
                    leader[0] = t.leader;
                    break;
                }
            }
            if (stop < 0 && tabs.autoTabRight && lastTab) {
                stop = width;
                type = 1;
            }
        }
        if (stop < 0) {
            stop = (Math.floor((pen + left) / DEFAULT_TAB) + 1) * DEFAULT_TAB - left;
        }
        double next = stop;
        if (type == 1 || type == 3) {
            next = stop - follow;
        } else if (type == 2) {
            next = Math.min(stop - follow / 2, Math.max(stop, width) - follow);
        }
        return Math.max(next, pen);
    }

    /**
     * Lays out line `segIndex` of `para`. `segs` are the paragraph's segments (stored or synthesized);
     * `areaWidth` is used when the segment has no width.
     */
    public static ArrayList<Item> layout(RenderContext ctx, Paragraph para, ArrayList<LineSeg> segs, int segIndex,
            double areaWidth) {
        ArrayList<Item> items = new ArrayList<>();
        if (segIndex < 0 || segIndex >= segs.size()) return items;
        LineSeg seg = segs.get(segIndex);
        int textLen = para.text.length();
        int start = Math.max(0, Math.min(seg.textStart, textLen));
        int end = segIndex + 1 < segs.size() ? segs.get(segIndex + 1).textStart : textLen;
        end = Math.max(start, Math.min(end, textLen));
        ParaShape ps = ctx.paraShape(para.paraShapeId);
        boolean firstLine = segIndex == 0;
        boolean lastLine = segIndex + 1 == segs.size();
        final double lineWidth = seg.segmentWidth > 0 ? seg.segmentWidth : areaWidth;
        double indentOff = firstLine ? firstIndent(ctx, para, lineWidth) : hangingIndent(ctx, para, lineWidth);
        RenderContext.ParaHeadText head = ctx.paraHead(para);
        if (!firstLine && head != null && head.head != null && head.head.autoIndent) {
            // Automatic hanging indent: later lines start under the text after the number.
            indentOff = Math.max(indentOff, Math.max(0, ps.indent) + ctx.paraHeadWidth(para, head));
        }
        double width = seg.segmentWidth > 0 ? seg.segmentWidth : areaWidth;
        // [한글] 내어쓰기·들여쓰기가 줄 너비 이상이면(좁은 칸의 "9 / 월" 등) 한컴 2024는 그 줄을 들이지 않고 줄 너비
        // 안에 놓는다. 들이면 줄이 칸 밖으로 나가 잘려 보이지 않는다.
        // An indent as wide as the line or wider is not applied; the line would sit outside the cell.
        if (indentOff >= width) indentOff = 0;
        double avail = Math.max(0.0, width - indentOff);
        ArrayList<Control> objects = new ArrayList<>();
        ArrayList<Control> fields = new ArrayList<>();
        inlineControls(para, objects, fields);
        int objIdx = 0;
        int fieldIdx = 0;
        for (int k = 0; k < start; k++) {
            if (para.text.charAt(k) == Document.OBJECT_CHAR) {
                objIdx++;
            } else if (para.text.charAt(k) == Document.FIELD_CHAR) {
                fieldIdx++;
            }
        }
        // 1. Characters with natural widths.
        for (int k = start; k < end; ) {
            int[] units = {1};
            int cp = TextPainter.codePointAt(para.text, k, units);
            Item it = new Item();
            it.index = k;
            it.codePoint = cp;
            int shapeId = para.charShapeAt(k);
            if (cp == '\t') {
                it.kind = TAB;
                it.style = ctx.style(shapeId, Lang.LANG_LATIN);
            } else if (cp == '\n' || cp == '\r') {
                it.kind = BREAK;
                it.style = ctx.style(shapeId, Lang.LANG_LATIN);
            } else if (cp == Document.OBJECT_CHAR) {
                it.kind = OBJECT;
                it.style = ctx.style(shapeId, Lang.LANG_LATIN);
                if (objIdx < objects.size()) {
                    it.control = objects.get(objIdx);
                    ObjectPlacement pl = ctx.refitted(it.control);
                    if (pl == null) pl = placementOf(it.control);
                    if (pl != null && pl.treatAsChar()) {
                        it.width = pl.width + pl.outerMargin[0] + pl.outerMargin[1];
                    }
                }
                objIdx++;
            } else if (cp == Document.FIELD_CHAR) {
                it.kind = FIELD;
                it.style = ctx.style(shapeId, Lang.LANG_LATIN);
                if (fieldIdx < fields.size()) {
                    it.control = fields.get(fieldIdx);
                    it.fieldText = fieldText(ctx, it.control);
                    boolean note = it.control.kind() == ControlKind.FOOTNOTE
                            || it.control.kind() == ControlKind.ENDNOTE;
                    double size = it.style.size * (note ? NOTE_MARK_SIZE : 1.0);
                    if (it.control.kind() == ControlKind.COMPOSE) {
                        it.width = composeWidth(ctx, shapeId, (GenericControl) it.control);
                    } else {
                        for (int k2 = 0; k2 < it.fieldText.length(); k2++) {
                            char c = it.fieldText.charAt(k2);
                            it.width += advance(it.style, c, size);
                        }
                    }
                }
                fieldIdx++;
            } else {
                it.kind = CHAR;
                it.style = ctx.styleFor(shapeId, cp);
                it.width = charWidth(it.style, cp);
            }
            items.add(it);
            k += units[0];
        }
        // Paragraph number or bullet before the first line.
        if (firstLine && head != null) {
            {
                Item it = new Item();
                it.kind = FIELD;
                it.index = start;
                it.style = ctx.paraHeadStyle(para, head);
                it.fieldText = head.text;
                it.width = ctx.paraHeadWidth(para, head);
                items.add(0, it);
            }
        }
        // 2. Pen positions with tab stops (measured from the segment's left edge).
        TabDef tabs = ctx.tabDef(ps.tabDefId);
        // [한글] 탭 자리는 줄의 왼쪽이 아니라 문단 왼쪽 여백이 시작하는 곳에서 재고, 줄 오른쪽 끝을 넘지 않는다.
        // Tab stops count from where the paragraph's left margin starts and never pass the end of the line.
        final double left = Math.max(0, ps.leftMargin);
        double pen = indentOff;
        boolean hasTab = false;
        for (int i = 0; i < items.size(); i++) {
            Item it = items.get(i);
            it.x = pen;
            if (it.kind != TAB) {
                pen += it.width;
                continue;
            }
            hasTab = true;
            // Width of the text that follows, up to the next tab, for right/centre stops.
            double follow = 0;
            for (int j = i + 1; j < items.size() && items.get(j).kind != TAB; j++) {
                follow += items.get(j).width;
            }
            boolean lastTab = true;
            for (int j = i + 1; j < items.size(); j++) {
                if (items.get(j).kind == TAB) {
                    lastTab = false;
                }
            }
            int[] leader = {0};
            final double next = tabEnd(tabs, pen, left, width, follow, lastTab, leader);
            it.width = next - pen;
            it.leader = leader[0];
            pen = next;
        }
        // 3. Alignment.
        double lineEnd = indentOff;
        int firstVisible = 0;
        int lastVisible = 0;
        boolean anyVisible = false;
        boolean endsWithBreak = false;
        for (int i = 0; i < items.size(); i++) {
            Item it = items.get(i);
            if (it.kind == BREAK) {
                endsWithBreak = true;
                continue;
            }
            if (it.kind == CHAR && isSpace(it.codePoint)) continue;
            lineEnd = it.x + it.width;
            if (!anyVisible) firstVisible = i;
            lastVisible = i;
            anyVisible = true;
        }
        double used = lineEnd; // from the segment's left edge
        double limit = indentOff + avail;
        Align align = ps.align();
        if (used > limit + 1 && anyVisible && used > indentOff) {
            // [한글] 글이 줄보다 넓으면 한컴 2024는 먼저 낱말 사이 빈칸을 문단의 '공백 최소값'까지 좁히고, 그래도 넘치는
            // 만큼만 글자를 좁힌다 (PDF에서 잼: 최소값 20% 문단의 빈칸은 폭의 0.8 배에서 멈춘다).
            // Text wider than its line: the spaces between words narrow first, down to the paragraph's minimum
            // space, and only what is still over is taken from the characters.
            double room = 0;
            double chars = 0;
            for (int i = 0; i <= lastVisible; i++) {
                final boolean space = i >= firstVisible && items.get(i).kind == CHAR && items.get(i).codePoint == ' ';
                if (space) room += items.get(i).width; else chars += items.get(i).width;
            }
            final double over = used - limit;
            final double least = ps.minSpace() / 100.0;
            double spaceScale = 1;
            double charScale = 1;
            if (hasTab || room <= 0 || chars <= 0) {
                spaceScale = charScale = avail / (used - indentOff);
            } else {
                spaceScale = 1 - Math.min(over / room, least);
                charScale = 1 - Math.max(0.0, over - room * least) / chars;
            }
            pen = indentOff;
            double old = indentOff;
            for (int i = 0; i < items.size(); i++) {
                Item it = items.get(i);
                final boolean space = i >= firstVisible && it.kind == CHAR && it.codePoint == ' ';
                final double f = space ? spaceScale : charScale;
                pen += (it.x - old) * charScale; // gaps between items, if any
                old = it.x + it.width;
                it.x = pen;
                it.width *= f;
                it.squeeze = f;
                pen += it.width;
            }
            return items;
        }
        double extra = limit - used;
        if (!anyVisible || extra <= 0) return items;
        boolean justify = align == Align.JUSTIFY && !lastLine && !endsWithBreak;
        boolean distribute = align == Align.DISTRIBUTE || align == Align.DIVIDE;
        if (hasTab && !distribute) {
            justify = false;
        }
        if (justify || (distribute && lastVisible > 0)) {
            // Spread over the spaces inside the line, or between all characters when there are none.
            // [한글] 줄 첫머리의 빈칸은 늘리지 않는다 (한컴 2024 PDF). Spaces at the start of the line keep their width.
            int spaces = 0;
            for (int i = firstVisible; i < lastVisible; i++) {
                if (items.get(i).kind == CHAR && (items.get(i).codePoint == ' ' || items.get(i).codePoint == 0x3000)) {
                    spaces++;
                }
            }
            // [한글] 배분 정렬은 글자 사이를, 나눔 정렬은 낱말 사이만 벌린다. 빈칸이 없는 나눔 줄은 왼쪽에 그대로 둔다
            // (n061 92쪽의 한컴 2024 PDF).
            // Distribute spreads the characters, Divide only the words: a divided line without spaces stays left.
            if (align == Align.DIVIDE && spaces == 0) return items;
            boolean useSpaces = spaces > 0 && align != Align.DISTRIBUTE;
            int gaps = useSpaces ? spaces : lastVisible;
            if (gaps == 0) return items;
            double per = extra / (double) gaps;
            double shift = 0;
            for (int i = 0; i < items.size(); i++) {
                items.get(i).x += shift;
                if (i >= lastVisible) continue;
                boolean gap = useSpaces ? i >= firstVisible && items.get(i).kind == CHAR
                        && (items.get(i).codePoint == ' ' || items.get(i).codePoint == 0x3000) : true;
                if (gap) {
                    items.get(i).width += per;
                    shift += per;
                }
            }
            return items;
        }
        double offset = 0;
        if (align == Align.CENTER) {
            offset = extra / 2;
        } else if (align == Align.RIGHT) {
            offset = extra;
        }
        if (offset != 0) {
            for (Item it : items) {
                it.x += offset;
            }
        }
        return items;
    }

    private LineLayout() {}
}
