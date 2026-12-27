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
            return RenderContext.formatNumber(n, 0) + ")";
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
            NoteShape ns = g.numberType == 2 || ctx.inEndnote ? ctx.endnoteShape : ctx.footnoteShape;
            StringBuilder s = new StringBuilder();
            if (ns.prefix != 0) {
                s.append(ns.prefix);
            }
            s.append(RenderContext.formatNumber(ctx.currentNote, g.numberFormat));
            if (ns.suffix != 0) {
                s.append(ns.suffix);
            }
            return s.toString();
        }
        return "";
    }

    // Advance without letter spacing: Hancom widths when known, else the font's own.
    public static double advance(CharStyle style, int codePoint, double size) {
        // [한글] 고정폭 빈칸(U+2007 로 읽음)은 글꼴과 관계없이 글자 크기의 절반 폭이다 (한컴 2024). 내장 글꼴의
        // U+2007 폭(숫자 폭보다 넓은 글꼴이 있음)을 쓰면 시간표처럼 고정폭 빈칸이 많은 칸에서 글이 넘친다.
        // A fixed-width space is half the font size wide, whatever the font.
        if (codePoint == 0x2007) return size * 0.5 * style.scaleX;
        // [한글] '글꼴에 어울리는 빈칸'을 끈 글자(기본)의 빈칸은 글꼴과 관계없이 글자 크기의 절반 폭이다.
        if (codePoint == ' ' && !style.fontSpace) return size * 0.5 * style.scaleX;
        // [한글] 숨은 하이픈은 폭이 없다 (줄 끝에서만 '-' 를 그린다).
        if (codePoint == Document.SOFT_HYPHEN) return 0;
        int w = HancomMetrics.width(style.metrics, codePoint);
        if (w >= 0) return w * size / 1000.0 * style.scaleX;
        return TextPainter.advance(style.fonts, codePoint, size, style.scaleX);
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
        // [한글] 자간은 글자 폭에 대한 비율이다 (한컴 2024).
        return w + w * style.spacing;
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
        double indentOff = firstLine ? Math.max(0, ps.indent) : Math.max(0, -ps.indent);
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
                    ObjectPlacement pl = placementOf(it.control);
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
                    double size = it.style.size * (note ? 0.6 : 1.0);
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
            double stop = -1;
            int type = 0;
            int leader = 0;
            if (tabs != null) {
                for (TabStop t : tabs.stops) {
                    if (t.position > pen + 1) {
                        stop = t.position;
                        type = t.type;
                        leader = t.leader;
                        break;
                    }
                }
                if (stop < 0 && tabs.autoTabRight && lastTab) {
                    stop = width;
                    type = 1;
                }
            }
            if (stop < 0) {
                stop = (Math.floor(pen / DEFAULT_TAB) + 1) * DEFAULT_TAB;
            }
            double next = stop;
            if (type == 1 || type == 3) {
                next = stop - follow;
            } else if (type == 2) {
                next = stop - follow / 2;
            }
            if (next < pen) {
                next = pen;
            }
            it.width = next - pen;
            it.leader = leader;
            pen = next;
        }
        // 3. Alignment.
        double lineEnd = indentOff;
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
            lastVisible = i;
            anyVisible = true;
        }
        double used = lineEnd; // from the segment's left edge
        double limit = indentOff + avail;
        Align align = ps.align();
        if (used > limit + 1 && anyVisible && used > indentOff) {
            // Too wide with our fonts: squeeze positions after the indent.
            double f = avail / (used - indentOff);
            for (Item it : items) {
                it.x = indentOff + (it.x - indentOff) * f;
                it.width *= f;
                it.squeeze = f;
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
            int spaces = 0;
            for (int i = 0; i < lastVisible; i++) {
                if (items.get(i).kind == CHAR && isSpace(items.get(i).codePoint)) {
                    spaces++;
                }
            }
            boolean useSpaces = spaces > 0 && !distribute;
            int gaps = useSpaces ? spaces : lastVisible;
            if (gaps == 0) return items;
            double per = extra / (double) gaps;
            double shift = 0;
            for (int i = 0; i < items.size(); i++) {
                items.get(i).x += shift;
                if (i >= lastVisible) continue;
                boolean gap = useSpaces ? items.get(i).kind == CHAR && isSpace(items.get(i).codePoint) : true;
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
