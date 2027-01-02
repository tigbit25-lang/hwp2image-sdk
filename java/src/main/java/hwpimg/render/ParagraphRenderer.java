// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.render;

import hwpimg.font.TextPainter;
import hwpimg.model.Align;
import hwpimg.model.BorderFill;
import hwpimg.model.Caption;
import hwpimg.model.Control;
import hwpimg.model.ControlKind;
import hwpimg.model.Document;
import hwpimg.model.EquationControl;
import hwpimg.model.GenericControl;
import hwpimg.model.Lang;
import hwpimg.model.LineSeg;
import hwpimg.model.ObjectPlacement;
import hwpimg.model.ParaShape;
import hwpimg.model.Paragraph;
import hwpimg.model.TableControl;
import hwpimg.util.DoubleList;
import hwpimg.util.IntList;
import hwpimg.util.Lists;

import java.util.ArrayList;

/**
 * [한글] 문단과 문단 목록을 그린다.
 *
 * Draws paragraphs: one stored line at a time for the page body, or whole
 * paragraph lists for table cells, headers, footers, text boxes and notes.
 * Coordinates are HWPUNIT on the page.
 */
public final class ParagraphRenderer {
    // Share of an inline object's height that sits above the baseline (HWP lays
    // treat-as-char objects out like a glyph with an 85 % ascent).
    private static final double OBJECT_ASCENT = 0.85;
    // [한글] 변경 추적 표시 색 (한컴 2024 기본: 빨강).
    private static final int TRACK_CHANGE_COLOR = 0xFFFF0000;

    // [한글] 양각·음각: 글자를 옮기는 거리(글자 크기 배수)와 어두운 쪽·밝은 쪽 색 (한컴 2024 PDF에서 잼).
    // Relief text: how far the dark and light copies move, and their colours.
    private static final double RELIEF_SHIFT = 0.0225;
    private static final int RELIEF_SHADE = 0xFF999999;
    private static final int RELIEF_LIGHT = 0xFFFFFFFF;

    private interface AtFn {
        double call(double v);
    }

    private interface VisibleFillFn {
        BorderFill call(int id);
    }

    /** A floating object of a list and where it goes. */
    public static class FloatSpot {
        public Control control;
        public double x;
        public double y;
        public double height;
        public boolean stacked; // moved below another object it may not overlap

        public FloatSpot() {}

        public FloatSpot(Control control, double x, double y, double height, boolean stacked) {
            this.control = control;
            this.x = x;
            this.y = y;
            this.height = height;
            this.stacked = stacked;
        }
    }

    // [한글] 강조점을 글자 위(아래 점은 글자 아래)에 그린다. 점과 고리는 원, 나머지는 짧은 선으로 그린다.
    private static void addCircle(hwpimg.raster.Path path, double x, double y, double rr, boolean reverse) {
        final double k = 0.5523;
        double s = reverse ? -1 : 1;
        path.moveTo(x + rr, y);
        path.cubicTo(x + rr, y + s * k * rr, x + k * rr, y + s * rr, x, y + s * rr);
        path.cubicTo(x - k * rr, y + s * rr, x - rr, y + s * k * rr, x - rr, y);
        path.cubicTo(x - rr, y - s * k * rr, x - k * rr, y - s * rr, x, y - s * rr);
        path.cubicTo(x + k * rr, y - s * rr, x + rr, y - s * k * rr, x + rr, y);
        path.close();
    }

    private static void circle(Device dev, double x, double y, double r, boolean ring, int color) {
        hwpimg.raster.Path path = new hwpimg.raster.Path();
        addCircle(path, x, y, r, false);
        if (ring) addCircle(path, x, y, r * 0.55, true);
        dev.fillPath(path, color);
    }

    /** [한글] 강조점 가로 자리: 한컴 2024는 글자 칸 왼쪽에서 0.36 쯤에 찍는다 (PDF에서 잰 값). */
    private static final double EMPHASIS_ANCHOR = 0.36;
    // [한글] 점선 탭 채움의 가운뎃점 간격 (글자 크기 배수, 한컴 2024 PDF 에서 잼: 14pt 에서 3.48pt).
    private static final double DOT_LEADER_ADVANCE = 0.2486;

    private static void drawEmphasis(Device dev, int kind, double cx, double base, double size, int color) {
        double cy = base - size * 1.03; // 글자 위 끝 바로 위
        double lw = Math.max(8.0, size * 0.04);
        double u = size * 0.09;
        int L = Device.LINE_SOLID;
        switch (kind) {
            case 1: circle(dev, cx, cy, size * 0.05, false, color); break;
            case 2: circle(dev, cx, cy, size * 0.08, true, color); break;
            case 3:
                dev.drawLine(cx - u, cy - 0.6 * u, cx, cy + 0.4 * u, lw, color, L);
                dev.drawLine(cx, cy + 0.4 * u, cx + u, cy - 0.6 * u, lw, color, L);
                break;
            case 4:
                dev.drawLine(cx - 1.5 * u, cy + 0.3 * u, cx - 0.5 * u, cy - 0.3 * u, lw, color, L);
                dev.drawLine(cx - 0.5 * u, cy - 0.3 * u, cx + 0.5 * u, cy + 0.3 * u, lw, color, L);
                dev.drawLine(cx + 0.5 * u, cy + 0.3 * u, cx + 1.5 * u, cy - 0.3 * u, lw, color, L);
                break;
            case 5: circle(dev, cx + size * 0.5, base - size * 0.75, size * 0.05, false, color); break;
            case 6:
                circle(dev, cx - size * 0.1, cy, size * 0.05, false, color);
                circle(dev, cx + size * 0.1, cy, size * 0.05, false, color);
                break;
            case 7: dev.drawLine(cx - 0.6 * u, cy - 0.6 * u, cx + 0.4 * u, cy + 0.5 * u, lw, color, L); break;
            case 8: dev.drawLine(cx + 0.6 * u, cy - 0.6 * u, cx - 0.4 * u, cy + 0.5 * u, lw, color, L); break;
            case 9:
                dev.drawLine(cx - u, cy + 0.5 * u, cx, cy - 0.5 * u, lw, color, L);
                dev.drawLine(cx, cy - 0.5 * u, cx + u, cy + 0.5 * u, lw, color, L);
                break;
            case 10: dev.drawLine(cx - u, cy, cx + u, cy, lw, color, L); break;
            case 11:
                dev.drawLine(cx - 0.5 * u, cy - 0.5 * u, cx + 0.5 * u, cy - 0.5 * u, lw, color, L);
                dev.drawLine(cx + 0.5 * u, cy - 0.5 * u, cx, cy + 0.5 * u, lw, color, L);
                break;
            case 12: circle(dev, cx, base + size * 0.22, size * 0.065, false, color); break;
            default: break;
        }
    }

    private static boolean isNote(Control c) {
        return c != null && (c.kind() == ControlKind.FOOTNOTE || c.kind() == ControlKind.ENDNOTE);
    }

    // [한글] 글자를 칸 안의 어디에 그릴지: 칸보다 좁은 글자의 왼쪽 위치와 가로 비율.
    // Where the glyph goes in its cell: left position and horizontal scale.
    private static double glyphX(LineLayout.Item it, double x, double[] glyphScale) {
        CharStyle st = it.style;
        double gx = x;
        if (it.codePoint == 0x2018 || it.codePoint == 0x201C) {
            // [한글] 전각 칸을 차지하는 여는 따옴표는 칸 오른쪽에 붙는다 (한컴 글꼴의 모양). 내장 글꼴의 좁은
            // 따옴표를 칸 왼쪽에 그리면 앞 글자에 붙고 뒤 글자와 벌어진다.
            // An opening quote with a full-width cell sits at the right of it, as Hancom's glyphs do.
            double cell = LineLayout.advance(st, it.codePoint, st.size) * it.squeeze;
            double own = TextPainter.advance(st.fonts, it.codePoint, st.size, st.scaleX * it.squeeze);
            if (cell > st.size * st.scaleX * it.squeeze * 0.8 && own < cell * 0.7) {
                gx += cell - own;
            }
        }
        if ((it.codePoint >= 0xAC00 && it.codePoint <= 0xD7A3) || it.codePoint == 0xB7 || it.codePoint == 0x387
                || it.codePoint == 0xD7 || it.codePoint == 0xF7 || it.codePoint == 0x2024 || it.codePoint == 0x2027
                || it.codePoint == 0xFF5E || it.codePoint == 0x223C) {
            // [한글] 한컴 글꼴의 한글과 가운뎃점, 곱하기·나누기 표는 칸(대개 1em) 가운데에 있다. 칸보다 좁은 내장 글꼴의 글자를 칸 왼쪽에
            // 붙이면 글이 0.02~0.04em 왼쪽으로 치우친다 (한컴 2024 PDF의 글자 위치와 비교).
            // Hangul and the middle dot sit in the middle of its cell, which is wider than the embedded glyph's own.
            double cell = LineLayout.advance(st, it.codePoint, st.size) * it.squeeze;
            double own = TextPainter.advance(st.fonts, it.codePoint, st.size, st.scaleX * it.squeeze);
            gx += (cell - own) / 2;
        }
        if (it.codePoint == 0x3008 || it.codePoint == 0x300A || it.codePoint == 0x300C || it.codePoint == 0x300E
                || it.codePoint == 0x3010 || it.codePoint == 0x3014 || it.codePoint == 0xFF08) {
            // [한글] 여는 묶음표는 칸 오른쪽 끝에 붙는다. 내장 글꼴의 너비가 칸과 많이 다르면(고딕은 좁고 명조는 넓다)
            // 오른쪽을 맞춘다.
            // An opening bracket belongs at the right end of its cell; a glyph much narrower or wider than
            // the cell is aligned there.
            double cell = LineLayout.advance(st, it.codePoint, st.size) * it.squeeze;
            double own = TextPainter.advance(st.fonts, it.codePoint, st.size, st.scaleX * it.squeeze);
            if (Math.abs(cell - own) > st.size * st.scaleX * it.squeeze * 0.2) {
                gx += cell - own;
            }
        }
        if (it.codePoint == 0xF0854 || it.codePoint == 0xF0850) {
            // [한글] 반각 여는 겹낫표: 전각 글자의 모양이 칸 오른쪽 절반에 있으므로 반 칸 왼쪽에 그린다.
            // The half-width opening bracket is the right half of the full-width glyph.
            gx += LineLayout.advance(st, it.codePoint, st.size) * it.squeeze - TextPainter.advance(st.fonts,
                    it.codePoint, st.size, st.scaleX * it.squeeze);
        }
        glyphScale[0] = st.scaleX * it.squeeze;
        if (it.codePoint == '~') {
            // [한글] 한컴의 물결표는 칸(0.55em) 안에 들어간다. 내장 글꼴의 넓은 물결표는 칸에 맞춰 좁힌다.
            // Hancom's tilde fits its cell; the embedded fonts' wider one is narrowed to it.
            double cell = LineLayout.advance(st, it.codePoint, st.size) * it.squeeze;
            double own = TextPainter.advance(st.fonts, it.codePoint, st.size, glyphScale[0]);
            if (own > cell && cell > 0) {
                glyphScale[0] *= cell / own;
            }
        }
        return gx;
    }

    // [한글] 줄의 글자 그림자와 양각·음각의 바탕을 글자보다 먼저 그린다. 한컴 2024 PDF에서 잰 모양:
    // 비연속 그림자는 (가로, 세로) 간격만큼 옮긴 글자 하나, 연속 그림자는 제자리에서 그 간격까지 0.12pt 마다 겹쳐 그린 글자들이다.
    // 양각은 회색(60%) 글자를 오른쪽 아래로, 흰 글자를 왼쪽 위로 글자 크기의 2.25%만큼 옮겨 깔고, 음각은 반대다.
    // Shadows and relief go under the text of the line, as measured in Hancom 2024 PDFs.
    private static void drawTextEffects(Device dev, ArrayList<LineLayout.Item> items, double left, double baseline) {
        double step = 12;
        for (LineLayout.Item it : items) {
            if (it.kind != LineLayout.CHAR || it.style == null || it.codePoint == Document.SOFT_HYPHEN) continue;
            CharStyle st = it.style;
            if (st.shadow == 0 && st.relief == 0) continue;
            double[] scale = {0};
            double gx = glyphX(it, left + it.x, scale);
            double base = baseline + st.baselineShift;
            if (st.shadow != 0) {
                double far = Math.max(Math.abs(st.shadowX), Math.abs(st.shadowY));
                int from = st.shadow == 1 ? 1 : 0;
                int steps = st.shadow == 1 ? 1 : Math.min(100, Math.max(1, (int) Math.ceil(far / step)));
                for (int k = from; k <= steps; k++) {
                    dev.fillCharShape(st.fonts, it.codePoint, gx + st.shadowX * k / steps,
                            base + st.shadowY * k / steps, st.size, scale[0], st.shadowColor);
                }
            }
            if (st.relief != 0) {
                double d = st.size * RELIEF_SHIFT * st.relief;
                dev.fillCharShape(st.fonts, it.codePoint, gx + d, base + d, st.size, scale[0], RELIEF_SHADE);
                dev.fillCharShape(st.fonts, it.codePoint, gx - d, base - d, st.size, scale[0], RELIEF_LIGHT);
            }
        }
    }

    // [한글] 밑줄·취소선 하나를 그 선 모양으로 그린다. 이중·삼중선은 한컴 2024처럼 가는 선 사이를 0.09em 띄우고,
    // 물결은 짧은 선을 이어 그린다.
    // Draws an underline or strikeout in its line shape: a double line opens to 0.09 em, waves are short strokes.
    private static void drawTextLine(Device dev, double x1, double x2, double y, double size, int color, int shape,
            boolean centred) {
        double width = Math.max(10.0, size * 0.05);
        if (shape == 12 || shape == 13) {
            double half = size * 0.06;
            double amp = size * 0.03;
            for (int row = 0; row < shape - 11; row++) {
                double ry = y + row * size * 0.08;
                // The wave keeps its phase along the page, so that it runs on from character to character.
                {
                    double[] k = {Math.floor(x1 / half)};
                    for (; k[0] * half < x2; k[0] += 1) {
                        double a = Math.max(x1, k[0] * half);
                        double b = Math.min(x2, (k[0] + 1) * half);
                        if (!(b > a)) continue;
                        boolean up = Math.abs(k[0]) % 2.0 < 0.5;
                        AtFn at = v -> ry + ((v - k[0] * half) / half * 2 - 1) * (up ? -amp : amp);
                        dev.drawLine(a, at.call(a), b, at.call(b), Math.max(8.0, size * 0.03), color,
                                Device.LINE_SOLID);
                    }
                }
            }
            return;
        }
        if (shape >= Device.LINE_DOUBLE && shape <= Device.LINE_THIN_THICK_THIN) {
            // Measured in Hancom PDFs: two hairlines over 0.12 em, or a thin and a thick line over 0.2 em.
            double total = shape == Device.LINE_DOUBLE ? size * 0.09 + width * 0.6 : size * 0.2;
            dev.drawLine(x1, centred ? y : y + total / 2 - width * 0.3, x2, centred ? y : y + total / 2 - width * 0.3,
                    total, color, shape);
            return;
        }
        dev.drawLine(x1, y, x2, y, width, color, shape);
    }

    /**
     * Overlapping characters (e.g. a box and a check mark): each centred in the shared cell,
     * with the circle or rectangle frame the control asks for.
     */
    private static void drawCompose(RenderContext ctx, Device dev, Paragraph para, LineLayout.Item it, double x,
            double base) {
        int shapeId = para.charShapeAt(it.index);
        CharStyle main = it.style;
        int[] frame = {1};
        int number = LineLayout.circledNumber(it.fieldText, frame);
        // [한글] 틀 안에 나란히 놓는 겹침 글자(펼침)도 원문자처럼 틀 안에 좁혀 한 줄로 쓴다 (한컴 2024: 네모 안 '10').
        // Characters spread side by side inside a frame are drawn the same way.
        GenericControl spread = it.control instanceof GenericControl ? (GenericControl) it.control : null;
        boolean framed = number < 0 && LineLayout.spreadInFrame(spread);
        if (framed) frame[0] = spread.composeFrame;
        if (number >= 0 || framed) {
            // Circled number: a thin circle with the digits squeezed inside.
            CharStyle st = ctx.style(shapeId, Lang.LANG_LATIN);
            double size = st.size;
            double cx = x + it.width / 2;
            double cy = base - size * 0.36;
            double rad = size * 0.44 * it.squeeze;
            double pen = Math.max(8.0, size * 0.045);
            if (frame[0] == 3) {
                double l = cx - rad;
                double t = cy - rad;
                double r = cx + rad;
                double b = cy + rad;
                dev.drawLine(l, t, r, t, pen, st.color, Device.LINE_SOLID);
                dev.drawLine(r, t, r, b, pen, st.color, Device.LINE_SOLID);
                dev.drawLine(r, b, l, b, pen, st.color, Device.LINE_SOLID);
                dev.drawLine(l, b, l, t, pen, st.color, Device.LINE_SOLID);
            } else {
                int steps = 48;
                double pi = 3.14159265358979323846;
                for (int i = 0; i < steps; i++) {
                    double a0 = 2 * pi * i / steps;
                    double a1 = 2 * pi * (i + 1) / steps;
                    dev.drawLine(cx + rad * Math.cos(a0), cy + rad * Math.sin(a0), cx + rad * Math.cos(a1),
                            cy + rad * Math.sin(a1), pen, st.color, Device.LINE_SOLID);
                }
            }
            StringBuilder digits = new StringBuilder();
            String chars = framed ? it.fieldText : String.valueOf(number);
            for (int k2 = 0; k2 < chars.length(); k2++) {
                char c = chars.charAt(k2);
                digits.append(c);
            }
            double dsize = size * (digits.length() > 2 ? 0.5 : 0.6);
            double total = 0;
            for (int k2 = 0; k2 < digits.length(); k2++) {
                char c = digits.charAt(k2);
                total += LineLayout.advance(st, c, dsize);
            }
            double fit = Math.min(1.0, rad * 1.6 / Math.max(1.0, total));
            double pen2 = cx - total * fit / 2;
            double dbase = cy + dsize * 0.36;
            for (int k2 = 0; k2 < digits.length(); k2++) {
                char c = digits.charAt(k2);
                pen2 += dev.drawChar(st.fonts, c, pen2, dbase, dsize, st.scaleX * fit, st.color, 0);
            }
            return;
        }
        for (int k = 0; k < it.fieldText.length(); ) {
            int[] units = {1};
            int cp = TextPainter.codePointAt(it.fieldText, k, units);
            CharStyle st = ctx.styleFor(shapeId, cp);
            double w = LineLayout.advance(st, cp, st.size);
            double cx = x + (it.width - w * it.squeeze) / 2;
            dev.drawChar(st.fonts, cp, cx, base, st.size, st.scaleX * it.squeeze, st.color, 0);
            k += units[0];
        }
        GenericControl g = it.control instanceof GenericControl ? (GenericControl) it.control : null;
        if (g == null || g.composeFrame == 0) return;
        double size = main.size;
        double side = Math.max(it.width, size);
        double cx = x + it.width / 2;
        double cy = base - size * 0.35;
        double pen = Math.max(10.0, size * 0.05);
        if (g.composeFrame == 3 || g.composeFrame == 4) {
            double l = cx - side / 2;
            double t = cy - side / 2;
            double r = cx + side / 2;
            double b = cy + side / 2;
            dev.drawLine(l, t, r, t, pen, main.color, Device.LINE_SOLID);
            dev.drawLine(r, t, r, b, pen, main.color, Device.LINE_SOLID);
            dev.drawLine(r, b, l, b, pen, main.color, Device.LINE_SOLID);
            dev.drawLine(l, b, l, t, pen, main.color, Device.LINE_SOLID);
        } else if (g.composeFrame == 1 || g.composeFrame == 2) {
            int steps = 48;
            double pi = 3.14159265358979323846;
            double rad = side / 2;
            for (int i = 0; i < steps; i++) {
                double a0 = 2 * pi * i / steps;
                double a1 = 2 * pi * (i + 1) / steps;
                dev.drawLine(cx + rad * Math.cos(a0), cy + rad * Math.sin(a0), cx + rad * Math.cos(a1),
                        cy + rad * Math.sin(a1), pen, main.color, Device.LINE_SOLID);
            }
        }
    }

    /**
     * Draws line `segIndex` of `para`. `areaX` is the left edge of the column or cell
     * (the segment's columnStart is added), `lineTop` the top of the line.
     */
    public static void drawLine(RenderContext ctx, Device dev, Paragraph para, ArrayList<LineSeg> segs, int segIndex,
            double areaX, double lineTop, double areaWidth) {
        if (segIndex < 0 || segIndex >= segs.size()) return;
        LineSeg seg = segs.get(segIndex);
        ArrayList<LineLayout.Item> items = LineLayout.layout(ctx, para, segs, segIndex, areaWidth);
        double left = areaX + seg.columnStart;
        // Some writers store a baseline at half the line height (vertically centred
        // paragraphs); keep the text's ascent inside the line like Hangul does.
        // [한글] 글자 모양의 '상대 크기'로 키운 글자는 줄 높이와 기준선에 들지 않는다. 키운 크기로 보면 문제 번호만 200%인
        // 줄이 아래로 밀려 다음 줄과 겹친다 (수학 시험지의 한컴 2024 PDF).
        // A size enlarged by the relative size does not move the line's baseline.
        double maxSize = 0;
        double ascentSize = 0;
        for (LineLayout.Item it : items) {
            if (it.kind != LineLayout.CHAR || it.style == null) continue;
            maxSize = Math.max(maxSize, it.style.size);
            ascentSize = Math.max(ascentSize, Math.min(it.style.size, it.style.lineSize));
        }
        double baseline = lineTop + Math.max((double) seg.baselineGap, ascentSize * 0.8);
        double lineHeight = seg.lineHeight > 0 ? seg.lineHeight : seg.textHeight;
        // [한글] 문단 세로 정렬이 위·가운데면 저장된 기준선은 정렬점이다 (위 0, 가운데 글자 높이의 절반). 한컴 2024는 글자
        // 기준선을 위 정렬이면 그 점에서 글꼴 어센트만큼, 가운데면 글자 크기의 0.35배만큼 아래에 둔다.
        // With top or centre line alignment the stored baseline is the alignment point; the text's
        // baseline lies one font ascent, or 0.35 em, below it.
        int lineAlign = ctx.paraShape(para.paraShapeId).lineAlign();
        if ((lineAlign == 1 || lineAlign == 2) && maxSize > 0 && !ctx.synthesized(para)) {
            boolean plain = true;
            double ascent = 0;
            for (LineLayout.Item it : items) {
                if (it.kind == LineLayout.OBJECT) plain = false;
                if (it.kind == LineLayout.CHAR && it.style != null && it.codePoint > ' ') ascent = Math.max(ascent, it.style.size * it.style.ascent);
            }
            if (plain && lineAlign == 2 && Math.abs(seg.baselineGap * 2 - seg.textHeight) <= 2) baseline = lineTop + seg.baselineGap + maxSize * 0.35;
            if (plain && lineAlign == 1 && seg.baselineGap == 0 && ascent > 0) baseline = lineTop + ascent;
        }
        // Highlighter pen and character shading first, then text and decorations.
        if (!para.highlights.isEmpty()) {
            for (LineLayout.Item it : items) {
                if (it.kind == LineLayout.BREAK || it.width <= 0) continue;
                int pen = para.highlightAt(it.index);
                if (pen < 0 || (pen & 0xFFFFFF) == 0xFFFFFF) continue; // white pen marks nothing
                dev.fillRect(left + it.x, lineTop, it.width, lineHeight, RenderContext.colorRef(pen));
            }
        }
        for (LineLayout.Item it : items) {
            if (it.style != null && ((it.style.shadeColor >> 24) & 0xFF) != 0 && it.width > 0
                    && it.kind != LineLayout.BREAK) {
                dev.fillRect(left + it.x, lineTop, it.width, lineHeight, it.style.shadeColor);
            }
        }
        // [한글] 줄의 마지막 항목: 숨은 하이픈이 여기 오면 '-' 를 그린다 (한컴 2024).
        LineLayout.Item lastItem = null;
        for (LineLayout.Item it : items) {
            if (it.kind != LineLayout.BREAK) lastItem = it;
        }
        // [한글] 변경 추적이 있는 줄은 글 왼쪽 6pt 자리에 빨간 세로 막대를 둔다 (한컴 2024 PDF에서 잼).
        if (!para.trackChanges.isEmpty()) {
            boolean changed = false;
            for (LineLayout.Item it : items) changed = changed || para.trackChangeAt(it.index) != 0;
            if (changed) {
                double bx = left - 600;
                dev.drawLine(bx, lineTop, bx, lineTop + lineHeight + Math.max(0, seg.lineSpacing) / 2.0, 60,
                        TRACK_CHANGE_COLOR, Device.LINE_SOLID);
            }
        }
        drawTextEffects(dev, items, left, baseline);
        for (LineLayout.Item it : items) {
            CharStyle st = it.style;
            double x = left + it.x;
            switch (it.kind) {
                case LineLayout.CHAR:
                    {
                        double base = baseline + st.baselineShift;
                        if (it.codePoint == Document.SOFT_HYPHEN) {
                            if (it == lastItem) dev.drawChar(st.fonts, '-', x, base, st.size, st.scaleX, st.color, 0);
                            break;
                        }
                        // [한글] 변경 추적: 넣은 글자는 빨간 글자에 빨간 밑줄, 지운 글자는 빨간 글자에 빨간 가운데 줄.
                        int change = para.trackChanges.isEmpty() ? 0 : para.trackChangeAt(it.index);
                        int color = change != 0 ? TRACK_CHANGE_COLOR : st.color;
                        double[] glyphScale = {0};
                        double gx = glyphX(it, x, glyphScale);
                        if (st.outline != 0) {
                            dev.drawCharOutline(st.fonts, it.codePoint, gx, base, st.size, glyphScale[0], color,
                                    st.size * (st.outlineThick ? 0.03 : 0.015), st.outline, it.width);
                        } else {
                            dev.drawChar(st.fonts, it.codePoint, gx, base, st.size, glyphScale[0], color, it.width);
                        }
                        if (change == 1 && !st.underline) {
                            double uy = base + st.size * 0.12;
                            dev.drawLine(x, uy, x + it.width, uy, Math.max(10.0, st.size * 0.045), color, Device.LINE_SOLID);
                        }
                        if (change == 2 && !st.strike) {
                            double sy = base - st.size * 0.3;
                            dev.drawLine(x, sy, x + it.width, sy, Math.max(10.0, st.size * 0.045), color, Device.LINE_SOLID);
                        }
                        if (st.underline) {
                            double uy = st.underlineAbove ? base - st.size * 0.9 : base + st.size * 0.12;
                            double ux1 = x + it.width;
                            // [한글] 밑줄은 줄의 글 영역(줄 정보의 폭) 오른쪽 끝을 넘지 않는다 (한컴 2024).
                            // An underline stops at the right end of the line's text area.
                            if (seg.segmentWidth > 0) ux1 = Math.min(ux1, left + seg.segmentWidth);
                            if (ux1 > x) {
                                drawTextLine(dev, x, ux1, uy, st.size, st.underlineColor, st.underlineShape, false);
                            }
                        }
                        if (st.emphasis != 0 && it.codePoint > 32) {
                            drawEmphasis(dev, st.emphasis, x + it.width * EMPHASIS_ANCHOR, base, st.size, st.color);
                        }
                        if (st.strike) {
                            double sy = base - st.size * 0.3;
                            drawTextLine(dev, x, x + it.width, sy, st.size, st.strikeColor, st.strikeShape, true);
                        }
                        break;
                    }
                case LineLayout.TAB:
                    if (it.leader != 0 && it.width > st.size) {
                        // Leader from a little after the text to a little before the next text.
                        double from = x + st.size * 0.3;
                        double to = x + it.width - st.size * 0.3;
                        double ly = baseline + st.baselineShift - st.size * 0.05;
                        if (it.leader == Device.LINE_DOT) {
                            // [한글] 점선 채움은 한컴 2024가 가운뎃점(U+00B7) 글자를 이어 찍어 그린다 (C++ 와 같음).
                            // 점 하나의 폭마다 찍고, 탭 앞뒤로 점 하나만큼 비운다.
                            double step = st.size * DOT_LEADER_ADVANCE;
                            double by = baseline + st.baselineShift;
                            for (double dx = x + step; dx + 2 * step <= x + it.width; dx += step) {
                                dev.drawChar(st.fonts, 0x00B7, dx, by, st.size, st.scaleX, st.color, step);
                            }
                        } else {
                            dev.drawLine(from, ly, to, ly, 12, st.color, it.leader);
                        }
                    }
                    break;
                case LineLayout.FIELD:
                    {
                        if (it.control != null && it.control.kind() == ControlKind.COMPOSE) {
                            drawCompose(ctx, dev, para, it, x, baseline + st.baselineShift);
                            break;
                        }
                        boolean note = isNote(it.control);
                        double size = note ? st.size * LineLayout.NOTE_MARK_SIZE : st.size;
                        double base = baseline + st.baselineShift - (note ? st.size * LineLayout.NOTE_MARK_RISE : 0);
                        double pen = x;
                        for (int k2 = 0; k2 < it.fieldText.length(); k2++) {
                            char c = it.fieldText.charAt(k2);
                            pen += dev.drawChar(st.fonts, c, pen, base, size, st.scaleX * it.squeeze, st.color, 0);
                        }
                        break;
                    }
                case LineLayout.OBJECT:
                    {
                        if (it.control == null) break;
                        ObjectPlacement pl = ctx.refitted(it.control);
                        if (pl == null) pl = LineLayout.placementOf(it.control);
                        if (pl == null || !pl.treatAsChar()) break;
                        double boxH = pl.height + pl.outerMargin[2] + pl.outerMargin[3];
                        // [한글] 줄을 직접 나눈 문단의 표는 줄 높이를 구할 때와 같은 높이로 놓는다.
                        // In a line broken here a table stands with the height the line was made for.
                        if (it.control.kind() == ControlKind.TABLE && ctx.synthesized(para)) {
                            boxH += TableRenderer.inlineHeight(ctx, (TableControl) it.control) - pl.height;
                        }
                        // A caption above or below the object is part of the character box.
                        double capAbove = 0;
                        Caption cap = it.control.caption;
                        if (cap.list >= 0 && cap.list < it.control.lists.size() && (cap.side == 2 || cap.side == 3)) {
                            double capH = listHeight(ctx, it.control.lists.get(cap.list), pl.width) + cap.gap;
                            boxH += capH;
                            if (cap.side == 2) {
                                capAbove = capH;
                            }
                        }
                        // An object taller than the text ascent starts at the line top (the line was
                        // made tall enough for it).
                        // [한글] 수식은 저장된 기준선이 줄 기준선에 놓인다. An equation stands on its own baseline.
                        final double rise = it.control.kind() == ControlKind.EQUATION
                                ? pl.outerMargin[2] + capAbove + ctx.equationAscent((EquationControl) it.control)
                                : boxH * OBJECT_ASCENT;
                        double top = Math.max(lineTop, baseline - rise) + pl.outerMargin[2] + capAbove;
                        ObjectRenderer.draw(ctx, dev, it.control, x + pl.outerMargin[0], top);
                        // [한글] 밑줄 글자 모양을 가진 글자처럼 놓인 개체는 개체 상자(바깥 여백 포함) 아래 끝에 밑줄을 긋는다
                        // (한컴 2024 PDF에서 잼: 표 아래 바깥 여백 끝, 개체 글자 폭만큼).
                        // An object set like a character with an underlined character shape gets the underline
                        // at the bottom of its box (outer margins included), as wide as the object character.
                        if (st != null && st.underline && !st.underlineAbove) {
                            double uy = top - pl.outerMargin[2] - capAbove + boxH;
                            dev.drawLine(x, uy, x + it.width, uy, Math.max(10.0, st.size * 0.05), st.underlineColor,
                                    Device.LINE_SOLID);
                        }
                        break;
                    }
                default:
                    break;
            }
        }
        // 덧말: 이 줄에 있는 본문 글자 범위 위(아래)에 작은 글자로 가운데 맞춰 그린다.
        for (Paragraph.Ruby ruby : para.rubies) {
            double minX = 1e18;
            double maxX = -1e18;
            double mainSize = 0;
            for (LineLayout.Item it : items) {
                if (it.kind != LineLayout.CHAR || it.index < ruby.start || it.index >= ruby.end) continue;
                minX = Math.min(minX, left + it.x);
                maxX = Math.max(maxX, left + it.x + it.width);
                mainSize = Math.max(mainSize, it.style.size);
            }
            if (mainSize <= 0) continue;
            int shapeId = para.charShapeAt(ruby.start);
            double ratio = (ruby.sizeRatio > 0 ? ruby.sizeRatio : 50) / 100.0;
            double total = 0;
            for (int k = 0; k < ruby.text.length(); ) {
                int[] units = {1};
                int cp = TextPainter.codePointAt(ruby.text, k, units);
                CharStyle st = ctx.styleFor(shapeId, cp);
                total += LineLayout.advance(st, cp, st.size * ratio);
                k += units[0];
            }
            double pen = ruby.align == 1 ? minX : ruby.align == 2 ? maxX - total : (minX + maxX - total) / 2;
            double size = mainSize * ratio;
            double base = ruby.position == 1 ? baseline + mainSize * 0.12 + size * 0.88 : baseline - mainSize * 0.88
                    - size * 0.12;
            for (int k = 0; k < ruby.text.length(); ) {
                int[] units = {1};
                int cp = TextPainter.codePointAt(ruby.text, k, units);
                CharStyle st = ctx.styleFor(shapeId, cp);
                pen += dev.drawChar(st.fonts, cp, pen, base, st.size * ratio, st.scaleX, st.color, 0);
                k += units[0];
            }
        }
    }

    /** Offset of the line holding `control`'s anchor from the paragraph's first line. */
    public static double anchorOffset(RenderContext ctx, Paragraph para, Control control, double width) {
        // Objects placed above and below text that are anchored after the first line go below the
        // lines before their anchor: their offset counts from the top of the anchor's line.
        ArrayList<LineSeg> segs = ctx.lineSegs(para, width);
        if (segs.size() < 2) return 0;
        ArrayList<Control> objects = new ArrayList<>();
        ArrayList<Control> fields = new ArrayList<>();
        LineLayout.inlineControls(para, objects, fields);
        int idx = 0;
        for (int k = 0; k < para.text.length(); k++) {
            if (para.text.charAt(k) != Document.OBJECT_CHAR) continue;
            if (idx < objects.size() && objects.get(idx) == control) {
                int line = 0;
                while (line + 1 < segs.size() && segs.get(line + 1).textStart <= k) {
                    line++;
                }
                return (double) (segs.get(line).vertPos - segs.get(0).vertPos);
            }
            idx++;
        }
        return 0;
    }

    /**
     * Positions of the floating objects anchored in `para`. Objects kept with the text that may
     * not overlap stack below each other, as Hancom places them.
     */
    public static ArrayList<FloatSpot> floatSpots(RenderContext ctx, Paragraph para, double paraTop, double areaX,
            double areaWidth) {
        return floatSpots(ctx, para, paraTop, areaX, areaWidth, -1e18);
    }

    /** floatSpots() whose objects do not go above `listTop`, the top of the cell list holding `para`. */
    public static ArrayList<FloatSpot> floatSpots(RenderContext ctx, Paragraph para, double paraTop, double areaX,
            double areaWidth, double listTop) {
        ArrayList<FloatSpot> spots = new ArrayList<>();
        for (Control c : para.controls) {
            ObjectPlacement pl = LineLayout.placementOf(c);
            if (pl == null || pl.treatAsChar()) continue;
            if (!Document.isObjectKind(c.kind())) continue;
            FloatSpot s = new FloatSpot(c, 0, 0, (double) pl.height, false);
            if (c.kind() == ControlKind.TABLE) {
                s.height = TableRenderer.geometry(ctx, (TableControl) c).rowY.back();
                // 조각으로 나뉜 표는 마지막 조각 아래까지. / A table in pieces reaches down to its last piece.
                ArrayList<RenderContext.NestedPart> pieces = ctx.nestedParts.get(c);
                if (pieces != null) {
                    RenderContext.NestedPart last = pieces.get(pieces.size() - 1);
                    s.height = last.y + last.to - last.from;
                }
            }
            double shift = pl.textWrap() == 1 && pl.vertRelTo() == 2 ? anchorOffset(ctx, para, c, areaWidth) : 0.0;
            double[] ref = {s.x};
            double[] ref2 = {s.y};
            ParaShape shape = ctx.paraShape(para.paraShapeId);
            ObjectRenderer.floatPosition(ctx, pl, paraTop + shift, areaX, areaWidth, ref, ref2, shape.leftMargin,
                    shape.rightMargin);
            s.x = ref[0];
            s.y = ref2[0];
            if ((pl.textWrap() == 0 || pl.textWrap() == 1) && pl.vertRelTo() == 2 && ctx.depth == 0) {
                // [한글] 머리말·꼬리말 영역 위로 올라가는 개체는 영역 위 끝에서 위 바깥 여백만큼 내려 놓는다 (C++ 와 같음).
                s.y = Math.max(s.y, ctx.floatMinY + pl.outerMargin[2]);
            }
            // [한글] 칸 속 문단 기준 개체는 위로 비켜 놓아도 칸 위 끝(목록 위)보다 위로 나가지 않는다 (한컴 2024).
            // 글과 겹치지 않는 개체는 위 바깥 여백만큼 내려 놓인다. / Its top outer margin stays clear when text does not run over it.
            final double ceiling = listTop + (pl.textWrap() <= 1 ? pl.outerMargin[2] : 0);
            final boolean lifted = pl.vertRelTo() == 2 && s.y < ceiling;
            if (lifted) s.y = ceiling;
            // [한글] 칸 위 끝에 걸린 위아래 배치 개체가 여럿이면 겹치지 않고 차례로 아래에 놓인다.
            // Several objects above and below text held at the cell's top go one below another.
            if (lifted && pl.textWrap() == 1 && !pl.allowOverlap()) {
                for (FloatSpot o : spots) {
                    ObjectPlacement op = LineLayout.placementOf(o.control);
                    if (op.textWrap() != 1 || op.vertRelTo() != 2) continue;
                    s.y = Math.max(s.y, o.y + o.height + op.outerMargin[3] + pl.outerMargin[2]);
                }
            }
            // Only square-wrapped objects: the stored lines already place objects above and below text.
            if (pl.textWrap() == 0 && pl.vertRelTo() == 2 && pl.flowWithText() && !pl.allowOverlap()) {
                for (int pass = 0; pass < 16; pass++) {
                    boolean moved = false;
                    for (FloatSpot o : spots) {
                        ObjectPlacement op = LineLayout.placementOf(o.control);
                        if (op.allowOverlap() || !op.flowWithText() || op.vertRelTo() != 2) continue;
                        if (op.textWrap() != 0) continue;
                        boolean across = s.x - pl.outerMargin[0] < o.x + op.width + op.outerMargin[1]
                                && o.x - op.outerMargin[0] < s.x + pl.width + pl.outerMargin[1];
                        boolean down = s.y - pl.outerMargin[2] < o.y + o.height + op.outerMargin[3]
                                && o.y - op.outerMargin[2] < s.y + s.height + pl.outerMargin[3];
                        if (across && down) {
                            s.y = o.y + o.height + op.outerMargin[3] + pl.outerMargin[2];
                            s.stacked = true;
                            moved = true;
                        }
                    }
                    if (!moved) break;
                }
            }
            spots.add(s);
        }
        return spots;
    }

    /**
     * Draws the floating (not treat-as-char) objects anchored in `para` whose layer matches:
     * -1 any, otherwise the object's text wrap (2 behind text, 3 in front, 0/1 with text).
     */
    public static void drawFloats(RenderContext ctx, Device dev, Paragraph para, double paraTop, double areaX,
            double areaWidth, int layer) {
        drawFloats(ctx, dev, para, paraTop, areaX, areaWidth, layer, -1e18);
    }

    public static void drawFloats(RenderContext ctx, Device dev, Paragraph para, double paraTop, double areaX,
            double areaWidth, int layer, double listTop) {
        ArrayList<FloatSpot> spots = floatSpots(ctx, para, paraTop, areaX, areaWidth, listTop);
        ArrayList<FloatSpot> chosen = new ArrayList<>();
        for (FloatSpot s : spots) {
            int wrap = LineLayout.placementOf(s.control).textWrap();
            int objLayer = wrap == 2 ? 2 : wrap == 3 ? 3 : 0;
            if (layer >= 0 && objLayer != layer) continue;
            chosen.add(s);
        }
        Lists.sort(chosen, (a,
                b) -> LineLayout.placementOf(a.control).zOrder < LineLayout.placementOf(b.control).zOrder);
        for (FloatSpot s : chosen) {
            // [한글] 바탕쪽의 어울림 그림이 종이 옆으로 삐져나가면 한컴 2024는 그리지 않는다 (m045, m046 의 옆 색인).
            // 글 앞, 글 뒤, 위아래 배치의 바탕쪽 개체는 그대로 그린다.
            // Hancom leaves out a square-wrapped master-page object that runs past the side of the paper.
            ObjectPlacement pl = LineLayout.placementOf(s.control);
            if (ctx.masterPage && pl.textWrap() == 0 && pl.horzRelTo() == 0
                    && (s.x < -1 || s.x + pl.width > ctx.paperWidth + 1)) {
                continue;
            }
            if (ctx.cellFloats != null && pl.vertRelTo() != 2 && pl.textWrap() == 3 && !pl.flowWithText()) {
                ctx.cellFloats.add(new RenderContext.CellFloat(s.control, s.x, s.y));
                continue;
            }
            ObjectRenderer.draw(ctx, dev, s.control, s.x, s.y);
        }
    }

    /**
     * Height of a paragraph list's content (bottom of its last line).
     * Top of every line of a list relative to its top, per paragraph (stored positions, run on
     * past split points; flowed positions for paragraphs without stored lines).
     * How far tables placed like characters in stored line `line` reach below the stored line
     * height (they grew since the layout was stored); 0 when they fit.
     */
    public static double inlineOverflow(RenderContext ctx, Paragraph para, ArrayList<LineSeg> segs, int line) {
        if (ctx.synthesized(para)) return 0; // broken here: line heights already include objects
        ArrayList<Control> objects = new ArrayList<>();
        ArrayList<Control> fields = new ArrayList<>();
        LineLayout.inlineControls(para, objects, fields);
        if (objects.isEmpty()) return 0;
        int n = para.text.length();
        int from = segs.get(line).textStart;
        int to = line + 1 < segs.size() ? segs.get(line + 1).textStart : n;
        double tallest = 0;
        int o = 0;
        for (int i = 0; i < n && i < to; i++) {
            if (para.text.charAt(i) != Document.OBJECT_CHAR) continue;
            Control c = o < objects.size() ? objects.get(o) : null;
            o++;
            if (i < from || c == null || c.kind() != ControlKind.TABLE) continue;
            TableControl table = (TableControl) c;
            if (!table.placement.treatAsChar()) continue;
            tallest = Math.max(tallest, TableRenderer.geometry(ctx, table).rowY.back()
                    + table.placement.outerMargin[2] + table.placement.outerMargin[3]);
        }
        return Math.max(0.0, tallest - segs.get(line).lineHeight);
    }

    /**
     * [한글] 칸마다 쪽을 나눈 표(layout.CellPager)의 칸에서 문단 k 의 떠 있는 개체를 놓을 기준 위치. 바로 앞 문단과 같은 조각에
     * 이어져 있으면 문단 위 간격 앞이다 (doc01 5쪽 그림).
     * Where the floating objects of paragraph k go in a cell split by CellPager.
     */
    public static double cellFloatTop(RenderContext ctx, ArrayList<Paragraph> paras, ArrayList<DoubleList> tops, int k) {
        DoubleList t = tops.get(k);
        if (t.isEmpty()) return 0;
        if (k == 0 || tops.get(k - 1).isEmpty() || paras.get(k - 1).lineSegs.isEmpty()) return t.get(0);
        LineSeg last = Lists.back(paras.get(k - 1).lineSegs);
        double prevEnd = tops.get(k - 1).back() + last.lineHeight + Math.max(0, last.lineSpacing)
                + ctx.paraShape(paras.get(k - 1).paraShapeId).spacingAfter;
        double before = ctx.paraShape(paras.get(k).paraShapeId).spacingBefore;
        if (before > 0 && Math.abs(t.get(0) - prevEnd - before) <= 1) return prevEnd;
        // [한글] 저장된 첫 줄이 자기 표 아래로 내려가 있으면 표는 앞 문단 끝에 놓인다 (issue1949의 5.1.7.3 표).
        // A first line stored below its own object: the object starts where the paragraph before ended.
        return t.get(0) - prevEnd > 1000 ? floatAnchorTop(ctx, paras.get(k), t.get(0), prevEnd, true) : t.get(0);
    }

    /** floatTops() for one paragraph whose first line is at `top` and whose predecessor ends at `prevEnd`. */
    // [한글] 문단 하나의 떠 있는 개체 기준 위치 (floatTops 의 한 문단 판).
    public static double floatAnchorTop(RenderContext ctx, Paragraph para, double top, double prevEnd,
            boolean stored) {
        if ((!stored && ctx.synthesized(para)) || para.lineSegs.isEmpty()) return top;
        double extent = 0; // room the stored layout left above the first line for such objects
        for (Control c : para.controls) {
            if (!Document.isObjectKind(c.kind())) continue;
            ObjectPlacement pl = LineLayout.placementOf(c);
            // [한글] 어울림(0) 개체도 센다: 폭이 넓어 옆에 글이 못 오면 저장된 배치가 첫 줄을 그 아래로
            // 내린다. 아래의 빈칸 높이 검사가 그런 경우만 고른다.
            // Square-wrapped objects too: one too wide for text beside it pushes the first line below.
            if (pl == null || pl.treatAsChar() || pl.vertRelTo() != 2 || pl.textWrap() > 1) continue;
            extent = Math.max(extent, (double) (pl.vertOffset + pl.outerMargin[2] + pl.height + pl.outerMargin[3]));
        }
        if (extent <= 0) {
            // [한글] 글 앞·뒤 개체만 있는 문단: 문단 기준 개체는 문단 위 간격 앞(문단 위 끝)에서 잰다 (한컴 2024).
            double sb = ctx.paraShape(para.paraShapeId).spacingBefore;
            if (sb > 0 && Math.abs(top - prevEnd - sb) <= 1) return prevEnd;
            return top;
        }
        double start = prevEnd + ctx.paraShape(para.paraShapeId).spacingBefore;
        // Only when the gap is the room for these objects (not for an earlier object beside the text).
        double gap = top - start;
        if (gap >= extent - 100 && gap <= extent + 1000) return start;
        // [한글] 목록 맨 앞 문단은 위로 비켜 놓은 개체를 오프셋 0 으로 보고 그 아래에 첫 줄을 둔다. 문단 위
        // 간격은 개체 자리 위에 더하지 않는다 (한컴 2024 표지).
        if (prevEnd <= 0) {
            double room = 0;
            double stack = 0; // several placed above and below text go one below another
            for (Control c : para.controls) {
                if (!Document.isObjectKind(c.kind())) continue;
                ObjectPlacement pl = LineLayout.placementOf(c);
                if (pl == null || pl.treatAsChar() || pl.vertRelTo() != 2 || pl.textWrap() > 1) continue;
                final double full = (double) pl.outerMargin[2] + pl.height + pl.outerMargin[3];
                room = Math.max(room, Math.max(0, pl.vertOffset) + full);
                stack = Math.max(stack, (double) Math.max(0, pl.vertOffset)) + full;
            }
            if (room > 0 && (Math.abs(top - room) <= 100 || Math.abs(top - stack) <= 100)) return 0;
        }
        // [한글] 첫 줄이 문단 위 간격만큼만 내려와 있으면 위아래 배치 개체도 간격 앞(문단 위 끝)에서 잰다 (doc01 5쪽 그림).
        // The paragraph's own spacing does not lower its objects.
        final double before = ctx.paraShape(para.paraShapeId).spacingBefore;
        if (before > 0 && Math.abs(top - prevEnd - before) <= 1) return prevEnd;
        return top;
    }

    /**
     * Where the floating objects of each paragraph of a list are placed from (relative to the
     * list's top), given lineTops(): the first line's top, or where the paragraph began when the
     * stored layout put its first line below a table placed above and below text anchored in it.
     */
    public static DoubleList floatTops(RenderContext ctx, ArrayList<Paragraph> paras, double width,
            ArrayList<DoubleList> tops) {
        DoubleList out = new DoubleList();
        if (ctx.cellTops.containsKey(paras)) {
            for (int k = 0; k < paras.size(); k++) out.add(k < tops.size() ? cellFloatTop(ctx, paras, tops, k) : 0.0);
            return out;
        }
        double flow = 0;
        for (int k = 0; k < paras.size(); k++) {
            ArrayList<LineSeg> segs = ctx.lineSegs(paras.get(k), width);
            out.add(segs.isEmpty() ? flow : floatAnchorTop(ctx, paras.get(k), tops.get(k).get(0), flow, false));
            if (!segs.isEmpty()) {
                LineSeg last = Lists.back(segs);
                flow = tops.get(k).back() + last.lineHeight
                        + (ctx.synthesized(paras.get(k)) ? last.lineSpacing : Math.max(0, last.lineSpacing))
                        + ctx.paraShape(paras.get(k).paraShapeId).spacingAfter;
                // [한글] 첫 줄이 자기 위아래 배치 개체와 같은 높이에 저장되고 다음 문단이 그 개체 바로 아래에서
                // 시작하면, 그 사이 빈칸은 이 개체의 자리다. 다음 문단의 개체 자리로 보면 두 개체가 겹친다.
                // Room between this paragraph and the next that this paragraph's own object fills is not
                // room for the next paragraph's object.
                if (k + 1 < paras.size() && !tops.get(k + 1).isEmpty() && !ctx.synthesized(paras.get(k))) {
                    double below = 0;
                    for (Control c : paras.get(k).controls) {
                        if (!Document.isObjectKind(c.kind())) continue;
                        ObjectPlacement pl = LineLayout.placementOf(c);
                        if (pl == null || pl.treatAsChar() || pl.vertRelTo() != 2 || pl.textWrap() != 1) continue;
                        below = Math.max(below, (double) (pl.vertOffset + pl.outerMargin[2] + pl.height + pl.outerMargin[3]));
                    }
                    below += out.back();
                    if (below > flow && Math.abs(tops.get(k + 1).get(0) - below) <= 100) flow = below;
                }
            }
        }
        return out;
    }

    /**
     * Marks the stored lines of a list stale when they run over a table above and below text;
     * true when it did.
     */
    public static boolean discardStaleLines(RenderContext ctx, ArrayList<Paragraph> paras, double width) {
        // Stored lines that run over a table placed above and below text in an earlier paragraph
        // were laid out for other cell sizes (written by another program): the list is laid out
        // again here, as Hancom does.
        // A list laid out again once is laid out again every time it is measured or drawn: its
        // paragraphs no longer have stored lines, so the check below would not find it stale again
        // and the list would be placed differently (e.g. the table's row height measured with the
        // list laid out again, the cell drawn with it placed the other way).
        // [한글] 한 번 다시 배치한 목록은 그 뒤로도 늘 다시 배치한 목록이다. 줄 정보를 버린 뒤에는 아래
        // 검사가 낡음을 다시 찾지 못해, 처음(표 높이 계산)과 나중(그리기)에 위치가 달라졌다.
        for (Paragraph para : paras) {
            if (ctx.storedLinesDiscarded(para)) return true;
        }
        double floatBottom = 0;
        double prevEnd = 0;
        double lastVp = -1e18;
        boolean stale = false;
        for (Paragraph para : paras) {
            if (ctx.synthesized(para) || para.lineSegs.isEmpty()) continue;
            ArrayList<LineSeg> segs = ctx.lineSegs(para, width);
            if (segs.get(0).vertPos + 1 < lastVp) {
                // Positions start again where the authoring program split the list across pages.
                floatBottom = 0;
                prevEnd = 0;
            } else if (segs.get(0).vertPos + 1 < floatBottom) {
                stale = true;
                break;
            }
            lastVp = Lists.back(segs).vertPos;
            double anchor = floatAnchorTop(ctx, para, segs.get(0).vertPos, prevEnd, false);
            prevEnd = Lists.back(segs).vertPos + Lists.back(segs).lineHeight
                    + Math.max(0, Lists.back(segs).lineSpacing) + ctx.paraShape(para.paraShapeId).spacingAfter;
            for (Control c : para.controls) {
                if (c.kind() != ControlKind.TABLE) continue;
                TableControl table = (TableControl) c;
                ObjectPlacement pl = table.placement;
                if (pl.treatAsChar() || pl.vertRelTo() != 2 || pl.textWrap() != 1) continue;
                floatBottom = Math.max(floatBottom, anchor + anchorOffset(ctx, para, table, width) + pl.vertOffset
                        + pl.outerMargin[2] + TableRenderer.geometry(ctx, table).rowY.back() + pl.outerMargin[3]);
            }
        }
        if (!stale) return false;
        for (Paragraph para : paras) {
            ctx.discardStoredLines(para);
        }
        return true;
    }

    /**
     * Columns set by a column definition at the start of a list (e.g. a text box laid out in two
     * columns): count and gap, 1 when there is none.
     */
    private static void listColumns(ArrayList<Paragraph> paras, int[] count, double[] gap) {
        listColumns(paras, count, gap, null);
    }

    private static void listColumns(ArrayList<Paragraph> paras, int[] count, double[] gap, GenericControl[] def) {
        count[0] = 1;
        gap[0] = 0;
        if (def != null) def[0] = null;
        if (paras.isEmpty()) return;
        for (Control c : paras.get(0).controls) {
            GenericControl g = c instanceof GenericControl ? (GenericControl) c : null;
            if (g != null && g.kind() == ControlKind.COLUMN_DEF && g.columnCount > 1) {
                count[0] = Math.min(g.columnCount, 255);
                gap[0] = g.columnGap;
                if (def != null) def[0] = g;
            }
        }
    }

    // [한글] 문단에 공백이 아닌 글자가 하나라도 있는지 (빈 줄·공백 줄은 겹쳐도 아무것도 찍히지 않는다).
    /**
     * [한글] 문단 위아래 간격이 저장된 줄 위치에 실제로 얼마나 들어갔는지의 비율 (1 또는 0.5). 쪽 나눔 없이 이어진 두 문단의
     * 저장 위치 차이에서 얻는다. 알 수 없으면 0 (간격을 더하지 않는다).
     * How much of the paragraph spaces the stored line positions hold (1 or 0.5); 0 when unknown.
     */
    private static double storedSpaceScale(RenderContext ctx, ArrayList<Paragraph> paras, double width) {
        for (int k = 1; k < paras.size(); k++) {
            if (ctx.synthesized(paras.get(k - 1)) || ctx.synthesized(paras.get(k)) || !paras.get(k - 1).controls.isEmpty()) continue;
            ArrayList<LineSeg> prev = ctx.lineSegs(paras.get(k - 1), width);
            ArrayList<LineSeg> next = ctx.lineSegs(paras.get(k), width);
            if (prev.isEmpty() || next.isEmpty()) continue;
            final int space = Math.max(0, ctx.paraShape(paras.get(k - 1).paraShapeId).spacingAfter)
                    + Math.max(0, ctx.paraShape(paras.get(k).paraShapeId).spacingBefore);
            if (space <= 0) continue;
            LineSeg pb = Lists.back(prev);
            final int stored = next.get(0).vertPos - (pb.vertPos + pb.lineHeight + Math.max(0, pb.lineSpacing));
            if (Math.abs(stored - space) <= 2) return 1.0;
            if (Math.abs(stored - space / 2) <= 2) return 0.5;
        }
        return 0;
    }

    /**
     * [한글] 칸 첫 문단에 붙는 단 정의는 그려지는 것이 아니므로 세지 않는다.
     * Column definitions (kept in the first paragraph of a list) draw nothing and do not count.
     */
    private static boolean holdsControls(Paragraph para) {
        for (Control c : para.controls) {
            if (c.kind() != ControlKind.COLUMN_DEF) return true;
        }
        return false;
    }

    // [한글] 글자처럼 취급한 표를 품은 문단인지.
    private static boolean holdsInlineTable(Paragraph para) {
        for (Control c : para.controls) {
            if (c.kind() == ControlKind.TABLE && ((TableControl) c).placement.treatAsChar()) return true;
        }
        return false;
    }

    private static boolean visibleText(Paragraph para) {
        for (int k = 0; k < para.text.length(); k++) {
            char c = para.text.charAt(k);
            if (c > 32 && c != 0x3000) return true;
        }
        return false;
    }

    /**
     * Top of each line of a list; `columns`, when given, receives each line's column (lists laid
     * out in columns start a column where their stored positions start again).
     */
    public static ArrayList<DoubleList> lineTops(RenderContext ctx, ArrayList<Paragraph> paras, double width,
            IntList columnsOut) {
        // [한글] 칸마다 쪽을 나눈 표의 칸은 줄 위치가 이미 정해져 있다 (layout.CellPager). 복사해 돌려준다 (C++ 의 값 복사).
        // Cells of a table split cell by cell have their line positions fixed.
        ArrayList<DoubleList> fixed = ctx.cellTops.get(paras);
        if (fixed != null) {
            if (columnsOut != null) columnsOut.clear();
            ArrayList<DoubleList> copy = new ArrayList<>();
            for (DoubleList t : fixed) {
                copy.add(t.copy());
                if (columnsOut != null) for (int i = 0; i < t.size(); i++) columnsOut.add(0);
            }
            return copy;
        }
        // Lines laid out again go below the tables placed above and below text before them.
        boolean relaid = discardStaleLines(ctx, paras, width);
        // [한글] 저장된 줄 정보가 하나도 없는 목록(다른 프로그램이 만든 문서 등)은 위아래 배치 표 아래로
        // 다음 문단을 놓아 줄 저장 위치가 없으므로, 다시 배치한 목록처럼 표 아래에서 이어 간다.
        // A list with no stored lines at all has no stored positions below its tables either: its
        // paragraphs go below them, as in a list laid out again.
        boolean anyStored = false;
        for (Paragraph p : paras) {
            anyStored = anyStored || !p.lineSegs.isEmpty();
        }
        boolean flowBelowFloats = relaid || !anyStored;
        ArrayList<DoubleList> tops = new ArrayList<>();
        double flow = 0; // bottom of the previous paragraph, for paragraphs without stored lines
        double base = 0; // shift of stored positions after a split point
        double lastVp = -1e18; // previous stored position
        int lastColumnStart = -1; // previous stored line's start and width
        int lastSegWidth = -1;
        boolean lastHadControls = false; // the previous paragraph holds controls (objects, equations, fields)
        boolean lastInlineTable = false; // the previous paragraph holds a table set like a character
        boolean lastHadText = false; // the previous paragraph prints some text
        final double spaceScale = storedSpaceScale(ctx, paras, width);
        double lastEnd = 0; // where the line after the previous one starts
        int lastAfter = 0; // space after the previous paragraph
        double floatBottom = 0; // bottom of tables placed above and below text in earlier paragraphs
        double prevFlow = 0; // bottom of the previous paragraph
        int[] columns = {1};
        double[] columnGap = {0};
        listColumns(paras, columns, columnGap);
        int column = 0;
        if (columnsOut != null) {
            columnsOut.clear();
        }
        for (Paragraph para : paras) {
            ArrayList<LineSeg> segs = ctx.lineSegs(para, width);
            DoubleList t = new DoubleList();
            boolean synth = ctx.synthesized(para);
            for (LineSeg seg : segs) {
                double top = 0;
                if (synth) {
                    if (flowBelowFloats && t.isEmpty() && flow < floatBottom) {
                        flow = floatBottom;
                    }
                    top = flow + seg.vertPos;
                    if (columnsOut != null) {
                        columnsOut.add(column);
                    }
                } else {
                    // Stored positions start again at 0 where the authoring program split the list
                    // across pages (e.g. a table cell continued on the next page): run them on.
                    // A restart below a table placed above and below text goes below that table.
                    // In a list laid out in columns, a restart begins the next column instead.
                    // A paragraph starting at the same stored position as the one before it is a
                    // restart too there.
                    boolean restart = seg.vertPos + 1 < lastVp || (columns[0] > 1 && t.isEmpty()
                            && seg.vertPos <= lastVp);
                    if (restart && column + 1 < columns[0]) {
                        column++;
                        base = 0;
                    } else if (seg.vertPos + 1 < lastVp) {
                        // [한글] 문단 사이에서 끊긴 저장 위치를 이을 때는 앞 문단의 아래 간격과 이 문단의 위 간격도 둔다
                        // (doc02 64쪽: 간격이 빠지면 한컴이 다음 쪽으로 넘긴 줄이 앞 쪽에 들어간다).
                        // A restart between paragraphs keeps the space after the one before and before this one.
                        // 간격 값을 절반으로 쓰는 문서도 있어, 끊기지 않은 이웃 문단의 저장 위치에서 비율을 얻는다 (spaceScale).
                        final int before = ctx.paraShape(para.paraShapeId).spacingBefore;
                        final double gap = t.isEmpty() ? (Math.max(0, lastAfter) + Math.max(0, before)) * spaceScale : 0.0;
                        base = Math.max(lastEnd + gap, t.isEmpty() ? floatBottom : 0.0) - seg.vertPos;
                    } else if (t.isEmpty() && seg.vertPos <= lastVp && base + seg.vertPos < lastEnd - 1
                            && visibleText(para) && lastHadText && !holdsControls(para) && !lastHadControls
                            && seg.columnStart == lastColumnStart && seg.segmentWidth == lastSegWidth) {
                        // [한글] 글자가 있는 새 문단이 글자가 있는 앞 문단의 마지막 줄과 같은 저장 위치·폭에
                        // 있으면(저장 값이 낡음) 그대로 두면 두 줄이 겹쳐 찍힌다. 앞 줄 다음 자리로 이어
                        // 놓는다. 개체가 있는 문단과 빈 줄은 저장된 대로 둔다.
                        // A paragraph stored at the same position as the previous line (stale stored
                        // positions) would print on top of it: it follows that line instead.
                        base = lastEnd - seg.vertPos;
                    } else if (t.isEmpty() && columns[0] == 1 && seg.vertPos == lastVp && base + seg.vertPos < lastEnd - 1
                            && seg.vertPos <= Math.max(0, ctx.paraShape(para.paraShapeId).spacingBefore)
                            && (lastInlineTable || (lastHadText && !lastHadControls))
                            && holdsInlineTable(para) && seg.columnStart == lastColumnStart && seg.segmentWidth == lastSegWidth) {
                        // [한글] 글자처럼 놓인 표만 한 줄인 문단이 이어지고 둘 다 쪽 맨 위 위치로 저장돼 있으면, 앞 표가 쪽을
                        // 채워 한컴이 다음 쪽에 놓은 것이다. 저장 위치가 줄어들지 않아 끊긴 곳으로 보이지 않으므로 따로 잇는다.
                        // Paragraphs of inline tables both stored at the top of a page: the second one was on
                        // the next page, though its position does not go back. It follows the first.
                        // 글 한 줄 다음의 표도 같다 (한컴 2020 PDF: 표 이름만 앞 쪽에 남음). / So did a table after a line of text.
                        base = lastEnd - seg.vertPos;
                    } else if (!t.isEmpty() && seg.vertPos <= lastVp && base + seg.vertPos < lastEnd - 1
                            && seg.columnStart == lastColumnStart && seg.segmentWidth == lastSegWidth) {
                        // [한글] 한 문단 안에서 다음 줄이 앞 줄과 같은 저장 위치에 있으면(저장 값이 낡음,
                        // 예: 높이가 0으로 저장된 칸의 둘째 줄) 두 줄이 겹쳐 찍힌다. 한컴 2024는 줄을 따로
                        // 놓으므로 앞 줄 다음 자리로 잇는다. 같은 높이에 시작 위치가 다른 조각(개체를 피해
                        // 나뉜 한 줄)은 저장된 대로 둔다.
                        // A later line of the same paragraph stored at the same position as the line
                        // before it (stale stored positions) would print on top of it: it follows that
                        // line. Pieces of one line split around an object (other start) stay as stored.
                        base = lastEnd - seg.vertPos;
                    }
                    if (columnsOut != null) {
                        columnsOut.add(column);
                    }
                    top = base + seg.vertPos;
                    lastVp = seg.vertPos;
                    lastColumnStart = seg.columnStart;
                    lastSegWidth = seg.segmentWidth;
                }
                // A table in the line that grew past the stored line height pushes what follows.
                double extra = inlineOverflow(ctx, para, segs, t.size());
                base += extra;
                lastEnd = top + seg.lineHeight + extra + Math.max(0, seg.lineSpacing);
                t.add(top);
            }
            double anchor = t.isEmpty() ? flow : floatAnchorTop(ctx, para, t.get(0), prevFlow, false);
            if (!segs.isEmpty()) {
                LineSeg last = Lists.back(segs);
                flow = t.back() + last.lineHeight + (synth ? last.lineSpacing : Math.max(0, last.lineSpacing))
                        + ctx.paraShape(para.paraShapeId).spacingAfter;
            }
            prevFlow = flow;
            lastAfter = segs.isEmpty() ? 0 : ctx.paraShape(para.paraShapeId).spacingAfter;
            lastHadControls = holdsControls(para);
            lastInlineTable = holdsInlineTable(para);
            lastHadText = visibleText(para);
            if (!t.isEmpty()) {
                for (Control c : para.controls) {
                    if (c.kind() != ControlKind.TABLE) continue;
                    TableControl table = (TableControl) c;
                    ObjectPlacement pl = table.placement;
                    if (pl.treatAsChar() || pl.vertRelTo() != 2 || pl.textWrap() != 1) continue;
                    floatBottom = Math.max(floatBottom, anchor + anchorOffset(ctx, para, table, width) + pl.vertOffset
                            + pl.outerMargin[2] + TableRenderer.geometry(ctx, table).rowY.back() + pl.outerMargin[3]);
                }
            }
            tops.add(t);
        }
        return tops;
    }

    /**
     * 표 칸·글상자 안 문단의 배경(문단 모양의 테두리/배경). 같은 테두리/배경을 쓰는 이어진
     * 문단들을 첫 줄 위부터 마지막 줄 아래까지 한 상자로 칠한다. 한컴은 칸 안 문단의 배경색만
     * 칠하고 테두리 선은 그리지 않으며, 흰색 배경은 칸 배경을 덮지 않으므로 칠하지 않는다.
     */
    private static void drawListBackgrounds(RenderContext ctx, Device dev, ArrayList<Paragraph> paras,
            ArrayList<DoubleList> tops, double x, double y, double width) {
        VisibleFillFn visibleFill = (id) -> {
            BorderFill bf = ctx.borderFill(id);
            if (bf == null) return null;
            boolean solid = (bf.fillType & 1) != 0 && bf.backgroundColor != -1
                    && (bf.backgroundColor & 0xFFFFFF) != 0xFFFFFF && bf.alpha < 255;
            boolean other = (bf.fillType & 6) != 0;
            boolean lines = ctx.listParagraphBorders && (bf.left.type != 0 || bf.right.type != 0
                    || bf.top.type != 0 || bf.bottom.type != 0);
            return solid || other || lines ? bf : null;
        };
        int k = 0;
        while (k < paras.size()) {
            ParaShape ps = ctx.paraShape(paras.get(k).paraShapeId);
            BorderFill bf = visibleFill.call(ps.borderFillId);
            if (bf == null || tops.get(k).isEmpty()) {
                k++;
                continue;
            }
            double top = tops.get(k).get(0);
            double bottom = top;
            int j = k;
            for (; j < paras.size(); j++) {
                if (ctx.paraShape(paras.get(j).paraShapeId).borderFillId != ps.borderFillId
                        || tops.get(j).isEmpty()) {
                    break;
                }
                ArrayList<LineSeg> segs = ctx.lineSegs(paras.get(j), width);
                for (int i = 0; i < segs.size() && i < tops.get(j).size(); i++) {
                    // [한글] 머리말·꼬리말 문단의 아래 테두리 선은 줄 간격까지 지난 자리에 놓인다 (n061 문서의 한컴 2024 PDF).
                    // In headers and footers the bottom border lies below the line's spacing.
                    final double spacing = ctx.listParagraphBorders ? Math.max(0, segs.get(i).lineSpacing) : 0;
                    bottom = Math.max(bottom, tops.get(j).get(i) + segs.get(i).lineHeight + spacing);
                }
            }
            double bx = x + ps.leftMargin - ps.borderSpacing[0];
            double bw = width - ps.leftMargin - ps.rightMargin + ps.borderSpacing[0] + ps.borderSpacing[1];
            double by = y + top - ps.borderSpacing[2];
            double bh = bottom - top + ps.borderSpacing[2] + ps.borderSpacing[3];
            if (bw > 0 && bh > 0) {
                BorderPainter.fill(ctx, dev, bf, bx, by, bw, bh);
                if (ctx.listParagraphBorders) BorderPainter.borders(dev, bf, bx, by, bw, bh);
            }
            k = Math.max(j, k + 1);
        }
    }

    /**
     * Draws a paragraph list with its top-left corner at (x, y), including the floating
     * objects anchored in it.
     */
    public static void drawList(RenderContext ctx, Device dev, ArrayList<Paragraph> paras, double x, double y,
            double width) {
        // [한글] 칸 목록이면 그 위 끝(TableRenderer 가 넘김). 안쪽 목록에는 넘기지 않는다.
        final double listTop = ctx.cellListTop;
        ctx.cellListTop = -1e18;
        IntList lineColumn = new IntList();
        ArrayList<DoubleList> tops = lineTops(ctx, paras, width, lineColumn);
        DoubleList anchors = floatTops(ctx, paras, width, tops);
        int[] columns = {1};
        double[] columnGap = {0};
        GenericControl[] columnDef = {null};
        listColumns(paras, columns, columnGap, columnDef);
        double columnWidth = (width - columnGap[0] * (columns[0] - 1)) / columns[0];
        if (columns[0] == 1) {
            drawListBackgrounds(ctx, dev, paras, tops, x, y, width);
        }
        double[] columnBottom = new double[columns[0]]; // [한글] 단마다 가장 아래 줄의 아래 끝
        int n = 0;
        for (int k = 0; k < paras.size(); k++) {
            Paragraph para = paras.get(k);
            ArrayList<LineSeg> segs = ctx.lineSegs(para, width);
            DoubleList t = tops.get(k);
            double paraTop = y + anchors.get(k);
            drawFloats(ctx, dev, para, paraTop, x, width, 2, listTop);
            for (int i = 0; i < segs.size(); i++, n++) {
                double cx = x;
                if (columns[0] > 1 && n < lineColumn.size()) {
                    cx += lineColumn.get(n) * (columnWidth + columnGap[0]);
                    int col = Math.max(0, Math.min(columns[0] - 1, lineColumn.get(n)));
                    LineSeg seg = segs.get(i);
                    columnBottom[col] = Math.max(columnBottom[col],
                            t.get(i) + (seg.lineHeight > 0 ? seg.lineHeight : seg.textHeight));
                }
                drawLine(ctx, dev, para, segs, i, cx, y + t.get(i), columns[0] > 1 ? columnWidth : width);
            }
            drawFloats(ctx, dev, para, paraTop, x, width, 0, listTop);
            drawFloats(ctx, dev, para, paraTop, x, width, 3, listTop);
        }
        // [한글] 글상자·칸 안 단의 구분선: 단 사이 간격 가운데에, 목록 위에서 양옆 단 가운데 더 긴 단의
        // 아래 끝까지 (한컴 2024: 선마다 아래 끝이 다르다).
        if (columnDef[0] != null && columnDef[0].columnLineType > 0) {
            for (int k = 0; k + 1 < columns[0]; k++) {
                double bottom = Math.max(columnBottom[k], columnBottom[k + 1]);
                if (bottom <= 0) continue;
                double lx = x + (k + 1) * columnWidth + k * columnGap[0] + columnGap[0] / 2;
                dev.drawLine(lx, y, lx, y + bottom, Device.borderWidth(columnDef[0].columnLineWidth),
                        RenderContext.colorRef(columnDef[0].columnLineColor), columnDef[0].columnLineType);
            }
        }
    }

    /** Height of a caption above or below an object, with its gap; 0 without one or beside the object. */
    // [한글] 개체 위나 아래에 달린 캡션의 높이 (개체와의 간격 포함). 옆에 달린 캡션과 캡션 없는 개체는 0.
    public static double captionHeight(RenderContext ctx, Control control) {
        Caption cap = control.caption;
        ObjectPlacement pl = LineLayout.placementOf(control);
        if (pl == null || cap.side < 2 || cap.list < 0 || cap.list >= control.lists.size()) return 0;
        return cap.gap + listHeight(ctx, control.lists.get(cap.list), pl.width);
    }

    /**
     * Bottom of the objects of the list placed beside or above and below the text of their
     * paragraph (they can reach below the last line).
     */
    public static double floatExtent(RenderContext ctx, ArrayList<Paragraph> paras, double width) {
        return floatExtent(ctx, paras, width, false);
    }

    public static double floatExtent(RenderContext ctx, ArrayList<Paragraph> paras, double width, boolean inCell) {
        // How far objects placed beside or above and below the text of their paragraph reach.
        ArrayList<DoubleList> tops = lineTops(ctx, paras, width, null);
        DoubleList anchors = floatTops(ctx, paras, width, tops);
        double bottom = 0;
        for (int k = 0; k < paras.size(); k++) {
            for (Control c : paras.get(k).controls) {
                if (!Document.isObjectKind(c.kind())) continue;
                ObjectPlacement pl = LineLayout.placementOf(c);
                if (pl == null || pl.treatAsChar() || pl.vertRelTo() != 2) continue;
                int wrap = pl.textWrap();
                if (wrap != 0 && wrap != 1) continue;
                double top = anchors.get(k) + pl.vertOffset + pl.outerMargin[2];
                if (inCell) {
                    top = Math.max(0.0, top);
                }
                bottom = Math.max(bottom, top + pl.height + captionHeight(ctx, c) + pl.outerMargin[3]);
            }
        }
        return bottom;
    }

    /**
     * Draws a list written vertically (text box with vertical writing): each stored line is a
     * column read top to bottom, the first column at `right`, the next ones to its left.
     * Characters stay upright. `length` is the column length (the box's inner height).
     * [한글] 세로쓰기 목록을 그린다. 저장된 줄 하나가 세로 단 하나이고(위에서 아래로), 첫 단이 오른쪽 끝,
     * 다음 단은 그 왼쪽에 놓인다. 글자는 세워서 그린다 (글자 높이 = 글자 크기와 폭 중 큰 값).
     */
    /** [한글] 세로쓰기에서 오른쪽으로 눕히는 기호: 괄호와 줄표. Marks turned a quarter to the right in vertical text. */
    private static boolean turnedMark(int cp) {
        switch (cp) {
            case '(': case ')': case '[': case ']': case '{': case '}': case '<': case '>': case '-': case '~':
            case 0x2013: case 0x2014: case 0x2015: case 0x2025: case 0x2026: case 0xFF08: case 0xFF09:
                return true;
            default:
                return cp >= 0x3008 && cp <= 0x3011;
        }
    }

    /** [한글] 줄 하나를 세로 단 하나로 그린다 (오른쪽 끝 right, 위 끝 top 부터 아래로). */
    public static void drawLineVertical(RenderContext ctx, Device dev, Paragraph para, ArrayList<LineSeg> segs, int i,
            double right, double top, boolean ownWidth) {
        drawLineVertical(ctx, dev, para, segs, i, right, top, ownWidth, 0, 2);
    }

    public static void drawLineVertical(RenderContext ctx, Device dev, Paragraph para, ArrayList<LineSeg> segs, int i,
            double right, double top, boolean ownWidth, double length, int direction) {
        if (i >= segs.size()) return;
        int textLen = para.text.length();
        LineSeg seg = segs.get(i);
        double colWidth = seg.lineHeight > 0 ? seg.lineHeight : seg.textHeight;
        double colLeft = right - colWidth;
        int start = Math.max(0, Math.min(seg.textStart, textLen));
        int end = i + 1 < segs.size() ? segs.get(i + 1).textStart : textLen;
        end = Math.max(start, Math.min(end, textLen));
        // [한글] 단 길이(length)를 주면 문단 정렬(가운데·오른쪽)을 세로로 적용한다: 0 회차는 길이만 재고 1 회차에 그린다.
        // With a column length the paragraph's centre or right alignment moves the text down the column:
        // pass 0 only measures, pass 1 draws.
        double y = top + seg.columnStart;
        Align align = length > 0 ? ctx.paraShape(para.paraShapeId).align() : Align.LEFT;
        boolean moved = align == Align.CENTER || align == Align.RIGHT;
        double trailing = 0; // letter spacing after the last character
        for (int pass = moved ? 0 : 1; pass < 2; pass++) {
            for (int c = start; c < end;) {
                char ch = para.text.charAt(c);
                int n = (ch >= 0xD800 && ch < 0xDC00 && c + 1 < end) ? 2 : 1;
                // 글자 하나만 담은 줄을 만들어 가로 줄처럼 그린다.
                ArrayList<LineSeg> one = new ArrayList<>();
                one.add(seg.copy());
                one.add(seg.copy());
                one.get(0).textStart = c;
                one.get(0).columnStart = 0;
                one.get(0).segmentWidth = (int) (colWidth * 4);
                one.get(1).textStart = c + n;
                ArrayList<LineLayout.Item> items = LineLayout.layout(ctx, para, one, 0, colWidth * 4);
                double w = 0;
                double size = 0;
                CharStyle style = null;
                for (LineLayout.Item it : items) {
                    if (it.kind != LineLayout.CHAR) continue;
                    w += it.width;
                    style = it.style;
                    if (it.style != null) size = Math.max(size, it.style.size);
                }
                if (!ownWidth && w > 0 && style != null) {
                    // [한글] 글상자와 표 칸: 글자를 글자 크기만 한 칸 가운데에 놓고, 칸마다 자간을 더해 내려간다. 빈칸은 제 폭만큼
                    // 내려가고, 괄호(방향 1 이면 영문·숫자도)는 오른쪽으로 눕혀 제 폭만큼 내려간다 (한컴 2024).
                    // Text boxes and cells: every character sits centred in a cell of its own size, letter spacing
                    // added; a space takes its own width; brackets (and Latin for direction 1) are turned.
                    int[] units = {1};
                    int cp = TextPainter.codePointAt(para.text, c, units);
                    double plain = LineLayout.advance(style, cp, style.size);
                    double middle = colLeft + colWidth / 2;
                    boolean turned = cp != ' ' && (turnedMark(cp) || (direction == 1 && cp < 0x2E80 && cp > ' '));
                    if (pass == 1 && turned) {
                        dev.drawCharTurned(style.fonts, cp, middle - style.size * 0.35, y, style.size, style.scaleX, style.color);
                    } else if (pass == 1 && cp != ' ') {
                        one.get(0).segmentWidth = (int) (w + 1);
                        one.get(0).baselineGap = (int) (style.size * 0.85);
                        drawLine(ctx, dev, para, one, 0, middle - plain / 2, y, w + 1);
                    }
                    y += turned || cp == ' ' ? w : style.size * (1 + style.spacing);
                    trailing = turned || cp == ' ' ? w - plain : style.size * style.spacing;
                } else if (w > 0 && pass == 1) { // 단 길이를 넘어도 저장된 줄 배치를 따라 그린다
                    one.get(0).segmentWidth = (int) (w + 1);
                    drawLine(ctx, dev, para, one, 0, colLeft + (colWidth - w) / 2, y, w + 1);
                }
                // 본문 세로쓰기(ownWidth): 한중일 글자는 정사각 칸만큼, 빈칸과 그 밖의 글자는 제 폭만큼 내려간다.
                if (ownWidth) y += ch < 0x2E80 ? w : Math.max(w, size);
                c += n;
                if (pass == 0 && c >= end) {
                    double room = Math.max(0.0, length - (y - trailing - top));
                    y = top + seg.columnStart + (align == Align.CENTER ? room / 2 : room);
                }
            }
        }
    }

    public static void drawListVertical(RenderContext ctx, Device dev, ArrayList<Paragraph> paras, double right,
            double top, double length) {
        drawListVertical(ctx, dev, paras, right, top, length, 2);
    }

    public static void drawListVertical(RenderContext ctx, Device dev, ArrayList<Paragraph> paras, double right,
            double top, double length, int direction) {
        ArrayList<DoubleList> tops = lineTops(ctx, paras, length, null);
        for (int k = 0; k < paras.size() && k < tops.size(); k++) {
            ArrayList<LineSeg> segs = ctx.lineSegs(paras.get(k), length);
            for (int i = 0; i < segs.size() && i < tops.get(k).size(); i++) {
                drawLineVertical(ctx, dev, paras.get(k), segs, i, right - tops.get(k).get(i), top, false, length, direction);
            }
        }
    }

    /**
     * How far objects behind or in front of the text (textWrap 2, 3), anchored to their
     * paragraph, reach from the top of the list. A cell or text box aligned to the middle or the
     * bottom is not lowered so far that they pass its bottom.
     * [한글] 글 뒤·글 앞 배치로 문단 기준에 놓인 개체가 목록 맨 위에서 닿는 깊이. 칸·글상자의 세로 정렬이
     * 이 개체를 아래 끝 밖으로 밀지 않게 할 때 쓴다.
     */
    public static double layeredExtent(RenderContext ctx, ArrayList<Paragraph> paras, double width) {
        return layeredExtent(ctx, paras, width, false);
    }

    public static double layeredExtent(RenderContext ctx, ArrayList<Paragraph> paras, double width, boolean inCell) {
        ArrayList<DoubleList> tops = lineTops(ctx, paras, width, null);
        DoubleList anchors = floatTops(ctx, paras, width, tops);
        double bottom = 0;
        for (int k = 0; k < paras.size(); k++) {
            for (Control c : paras.get(k).controls) {
                if (!Document.isObjectKind(c.kind())) continue;
                ObjectPlacement pl = LineLayout.placementOf(c);
                if (pl == null || pl.treatAsChar() || pl.vertRelTo() != 2) continue;
                int wrap = pl.textWrap();
                if (wrap != 2 && wrap != 3) continue;
                double top = anchors.get(k) + pl.vertOffset + pl.outerMargin[2];
                if (inCell) {
                    top = Math.max(0.0, top);
                }
                bottom = Math.max(bottom, top + pl.height + captionHeight(ctx, c) + pl.outerMargin[3]);
            }
        }
        return bottom;
    }

    /**
     * [한글] 어울림·위아래 배치(textWrap 0, 1)로 문단 기준에 놓인 개체가 목록 맨 위에서 닿는 깊이.
     * How far objects with text around them, or above and below them, reach from the top of the list.
     */
    public static double flowingExtent(RenderContext ctx, ArrayList<Paragraph> paras, double width) {
        ArrayList<DoubleList> tops = lineTops(ctx, paras, width, null);
        DoubleList anchors = floatTops(ctx, paras, width, tops);
        double bottom = 0;
        for (int k = 0; k < paras.size(); k++) {
            for (FloatSpot s : floatSpots(ctx, paras.get(k), anchors.get(k), 0, width)) {
                ObjectPlacement pl = LineLayout.placementOf(s.control);
                if (pl.vertRelTo() != 2 || !pl.flowWithText() || (pl.textWrap() != 0 && pl.textWrap() != 1)) {
                    continue;
                }
                bottom = Math.max(bottom, Math.max(s.y, (double) pl.outerMargin[2]) + s.height + captionHeight(ctx,
                        s.control) + pl.outerMargin[3]);
            }
        }
        return bottom;
    }

    public static double listHeight(RenderContext ctx, ArrayList<Paragraph> paras, double width) {
        ArrayList<DoubleList> tops = lineTops(ctx, paras, width, null);
        DoubleList anchors = floatTops(ctx, paras, width, tops);
        double bottom = 0;
        for (int k = 0; k < paras.size(); k++) {
            ArrayList<LineSeg> segs = ctx.lineSegs(paras.get(k), width);
            // [한글] 줄 안의 글자처럼 취급한 표가 저장된 줄 높이보다 커졌으면 그만큼 아래까지 닿는다
            // (lineTops 는 다음 줄만 밀어 주므로, 마지막 줄의 넘침은 여기서 더한다).
            // A table in the line that grew past the stored line height reaches that far down
            // (lineTops only pushes the lines after it).
            for (int i = 0; i < segs.size(); i++) {
                bottom = Math.max(bottom, tops.get(k).get(i) + segs.get(i).lineHeight
                        + inlineOverflow(ctx, paras.get(k), segs, i));
            }
            // Tables floating in the list above and below its text make the list as tall as they reach.
            double paraTop = anchors.get(k);
            for (Control c : paras.get(k).controls) {
                if (c.kind() != ControlKind.TABLE) continue;
                TableControl table = (TableControl) c;
                ObjectPlacement pl = table.placement;
                if (pl.treatAsChar() || pl.vertRelTo() != 2 || pl.textWrap() != 1) continue;
                double h = TableRenderer.geometry(ctx, table).rowY.back();
                // Only tables that grew past their stored size: the stored cell heights already
                // hold the others as the authoring program placed them.
                // (줄 정보가 저장되지 않은 문단은 칸 높이도 믿을 수 없으므로 항상 센다.)
                if (h <= pl.height + 1 && !ctx.synthesized(paras.get(k))) continue;
                bottom = Math.max(bottom, paraTop + pl.vertOffset + pl.outerMargin[2] + h + pl.outerMargin[3]);
            }
            // Objects pushed below each other reach past the stored layout.
            ArrayList<FloatSpot> spots = floatSpots(ctx, paras.get(k), paraTop, 0, width);
            boolean anyStacked = false;
            for (FloatSpot s : spots) {
                anyStacked = anyStacked || s.stacked;
            }
            if (anyStacked) {
                for (FloatSpot s : spots) {
                    ObjectPlacement pl = LineLayout.placementOf(s.control);
                    if (pl.vertRelTo() != 2 || !pl.flowWithText()) continue;
                    bottom = Math.max(bottom, s.y + s.height + pl.outerMargin[3]);
                }
            }
        }
        return bottom;
    }

    private ParagraphRenderer() {}
}
