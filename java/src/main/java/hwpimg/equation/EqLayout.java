// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.equation;

import hwpimg.font.FontSet;
import hwpimg.font.TextPainter;
import hwpimg.font.TrueTypeFont;
import hwpimg.raster.Path;
import hwpimg.util.DoubleList;
import hwpimg.util.IntList;

import java.util.ArrayList;

/**
 * [한글] 수식 트리를 상자로 조판한다.
 *
 * Lays out an EqNode tree into an EqBox. Sizes are in HWPUNIT; the metrics
 * (glyph box 0.87/0.15 em, fraction gaps, script shifts) follow the boxes the
 * Hancom equation editor stores for its equations.
 */
public final class EqLayout {
    // Metrics in em.
    public static final double ASCENT = 0.87;
    public static final double DESCENT = 0.15;
    public static final double AXIS = 0.33;
    public static final double INTEGRAL_HEIGHT = 2.0; // ink height of an integral sign, in font sizes
    public static final double RULE = 0.05;
    private static final int MAX_DEPTH = 64;
    private static final double SCRIPT_SCALE = 0.7;
    // smallest script size relative to... nothing: absolute floor in em of the base
    private static final double MIN_SCRIPT = 0.45;
    private static final double SUP_SHIFT = 0.43;
    private static final double SUB_SHIFT = 0.25;
    private static final double FRACTION_GAP = 0.15;
    private static final double BIN_SPACE = 0.15;
    private static final double REL_SPACE = 0.18;
    private static final double PUNCT_SPACE = 0.17;
    private static final double STROKE = 0.06;
    private static final int CURVE_STEPS = 12;

    private FontSet roman;
    private FontSet italic;
    private FontSet bold;
    private double baseSize = 1000;

    public EqLayout(FontSet roman, FontSet italic, FontSet bold) {
        this.roman = roman;
        this.italic = italic;
        this.bold = bold;
    }

    private static boolean isLatinLetter(int c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    }

    private static boolean isGreekLower(int c) { return c >= 0x03B1 && c <= 0x03C9; }

    private static IntList codePoints(String s) {
        IntList out = new IntList();
        for (int i = 0; i < s.length(); i++) {
            int c = s.charAt(i);
            if (c >= 0xD800 && c <= 0xDBFF && i + 1 < s.length()) {
                c = 0x10000 + ((c - 0xD800) << 10) + (s.charAt(i + 1) - 0xDC00);
                i++;
            }
            out.add(c);
        }
        return out;
    }

    // namespace
    private FontSet fontsFor(int style) {
        if (style == EqNode.STYLE_ITALIC) return italic;
        if (style == EqNode.STYLE_BOLD) return bold;
        return roman;
    }

    private double advance(int codePoint, int style, double size) {
        return TextPainter.advance(fontsFor(style), codePoint, size, 1.0);
    }

    /** Ink extent of a glyph above/below its baseline, in em (from the outline). */
    private void glyphExtent(int codePoint, double[] top, double[] bottom) {
        top[0] = ASCENT;
        bottom[0] = 0;
        int[] glyph = {0};
        int face = roman.find(codePoint, glyph);
        if (glyph[0] == 0) return;
        TrueTypeFont f = roman.faces().get(face).font();
        Path p = new Path();
        f.appendOutline(glyph[0], p);
        DoubleList b = new DoubleList();
        if (!p.bounds(b) || f.unitsPerEm() <= 0) return;
        top[0] = b.get(3) / f.unitsPerEm(); // y up in font units
        bottom[0] = -b.get(1) / f.unitsPerEm();
    }

    public EqBox layout(EqNode node, double size, int depth) {
        if (depth > MAX_DEPTH) return new EqBox();
        if (depth == 0) {
            baseSize = size;
        }
        switch (node.type) {
            case EqNode.ROW:
                return row(node, size, depth);
            case EqNode.TEXT:
                return glyphs(node.text, node.style, size, node.style == EqNode.STYLE_ITALIC);
            case EqNode.FUNCTION:
                {
                    EqBox b = glyphs(node.text, EqNode.STYLE_ROMAN, size, false);
                    b.cls = -1; // function: thin space before an operand
                    return b;
                }
            case EqNode.SYMBOL:
                {
                    EqBox b = glyphs(node.text, EqNode.STYLE_ROMAN, size, false);
                    b.cls = node.cls;
                    return b;
                }
            case EqNode.SPACE:
                {
                    EqBox b = new EqBox();
                    b.width = node.amount * size;
                    b.ascent = ASCENT * size;
                    b.descent = DESCENT * size;
                    b.cls = -2;
                    return b;
                }
            case EqNode.FRACTION:
                return fraction(node, size, depth);
            case EqNode.ROOT:
                return root(node, size, depth);
            case EqNode.SCRIPT:
                return script(node, size, depth);
            case EqNode.BIGOP:
                return bigOperator(node, size);
            case EqNode.FENCE:
                return fence(node, size, depth);
            case EqNode.MATRIX:
                return matrix(node, size, depth);
            case EqNode.DECORATION:
                return decoration(node, size, depth);
            default:
                return new EqBox();
        }
    }

    private EqBox glyphs(String text, int style, double size, boolean letterItalic) {
        EqBox b = new EqBox();
        b.ascent = ASCENT * size;
        b.descent = DESCENT * size;
        double x = 0;
        IntList items = codePoints(text);
        for (int k = 0; k < items.size(); k++) {
            int c = items.get(k);
            int st = style;
            if (letterItalic) {
                st = isLatinLetter(c) || isGreekLower(c) ? EqNode.STYLE_ITALIC : EqNode.STYLE_ROMAN;
            }
            EqItem it = new EqItem();
            it.kind = EqItem.GLYPH;
            it.codePoint = c;
            it.style = st;
            it.x = x;
            it.y = 0;
            it.size = size;
            b.items.add(it);
            x += advance(c, st, size);
            b.italicEnd = st == EqNode.STYLE_ITALIC;
        }
        b.width = x;
        return b;
    }

    private EqBox row(EqNode node, double size, int depth) {
        EqBox out = new EqBox();
        out.ascent = ASCENT * size;
        out.descent = DESCENT * size;
        double x = 0;
        int prevCls = -3; // nothing yet
        boolean prevItalic = false;
        double pendingAfter = 0;
        int singleCls = 0;
        for (EqNode child : node.children) {
            if (child == null) continue;
            EqBox b = layout(child, size, depth + 1);
            int cls = b.cls;
            singleCls = cls;
            double before = pendingAfter;
            pendingAfter = 0;
            // Scripts are set tight: operator spacing only at full size.
            double opScale = size >= 0.9 * baseSize ? 1.0 : 0.0;
            if (cls == EqSymbols.BIN) {
                boolean unary = prevCls == -3 || prevCls == EqSymbols.BIN || prevCls == EqSymbols.REL
                        || prevCls == EqSymbols.OPEN || prevCls == EqSymbols.PUNCT;
                if (!unary) {
                    before += BIN_SPACE * size * opScale;
                    pendingAfter = BIN_SPACE * size * opScale;
                } else {
                    cls = EqSymbols.ORD;
                }
            } else if (cls == EqSymbols.REL) {
                if (prevCls != -3) {
                    before += REL_SPACE * size * opScale;
                }
                pendingAfter = REL_SPACE * size * opScale;
            } else if (cls == EqSymbols.PUNCT) {
                pendingAfter = PUNCT_SPACE * size;
            } else if (prevCls == -1 && cls != -2 && cls != EqSymbols.OPEN) {
                before += 0.1 * size; // "sin x"
            }
            // Italic correction before upright parentheses.
            if (prevItalic && cls != -2 && (cls == EqSymbols.OPEN || cls == EqSymbols.CLOSE)) {
                before += 0.07 * size;
            }
            x += before;
            out.place(b, x, 0);
            x += b.width;
            out.ascent = Math.max(out.ascent, b.ascent);
            out.descent = Math.max(out.descent, b.descent);
            if (cls != -2) {
                prevCls = cls;
                prevItalic = b.italicEnd;
            }
            out.italicEnd = b.italicEnd;
        }
        out.width = x;
        // A single-item group keeps the class of its item (e.g. {=}, {sin}).
        out.cls = node.children.size() == 1 ? singleCls : 0;
        return out;
    }

    private EqBox fraction(EqNode node, double size, int depth) {
        EqBox num = layout(node.children.get(0), size, depth + 1);
        EqBox den = layout(node.children.get(1), size, depth + 1);
        EqBox b = new EqBox();
        double pad = 0.1 * size;
        b.width = Math.max(num.width, den.width) + 2 * pad;
        double axis = AXIS * size;
        double half = node.kind == 0 ? RULE * size / 2 : 0;
        double gap = FRACTION_GAP * size;
        double numBase = -axis - half - gap - num.descent;
        double denBase = -axis + half + gap + den.ascent;
        b.place(num, (b.width - num.width) / 2, numBase);
        b.place(den, (b.width - den.width) / 2, denBase);
        if (node.kind == 0) {
            b.line(pad * 0.5, -axis, b.width - pad * 0.5, -axis, RULE * size);
        }
        b.ascent = -numBase + num.ascent;
        b.descent = denBase + den.descent;
        return b;
    }

    private EqBox root(EqNode node, double size, int depth) {
        EqBox body = layout(node.children.get(0), size, depth + 1);
        EqBox b = new EqBox();
        double rule = RULE * size;
        double top = body.ascent + 0.12 * size + rule; // above the baseline
        double bottom = body.descent + 0.04 * size; // below the baseline
        double signW = 0.55 * size;
        double offset = 0;
        boolean hasIndex = node.children.size() > 1 && node.children.get(1) != null
                && !node.children.get(1).children.isEmpty();
        EqBox index = new EqBox();
        if (hasIndex) {
            index = layout(node.children.get(1), Math.max(size * 0.55, size * MIN_SCRIPT), depth + 1);
            offset = Math.max(0.0, index.width - 0.3 * size);
        }
        double tickY = bottom - (top + bottom) * 0.45;
        // Tick, long down stroke, up stroke, overbar.
        b.line(offset + 0.02 * size, tickY + 0.05 * size, offset + 0.14 * size, tickY - 0.02 * size, rule);
        b.line(offset + 0.14 * size, tickY - 0.02 * size, offset + 0.30 * size, bottom, rule * 1.8);
        b.line(offset + 0.30 * size, bottom, offset + signW, -top + rule / 2, rule);
        double barEnd = offset + signW + body.width + 0.12 * size;
        b.line(offset + signW, -top + rule / 2, barEnd, -top + rule / 2, rule);
        b.place(body, offset + signW + 0.06 * size, 0);
        if (hasIndex) {
            b.place(index, offset + 0.28 * size - index.width, tickY - 0.1 * size - index.descent);
        }
        b.width = barEnd + 0.04 * size;
        b.ascent = top + 0.02 * size;
        if (hasIndex) {
            b.ascent = Math.max(b.ascent, -(tickY - 0.1 * size - index.descent) + index.ascent);
        }
        b.descent = bottom;
        return b;
    }

    private EqBox bigOperator(EqNode node, double size) {
        IntList cps = codePoints(node.text);
        int c = cps.isEmpty() ? 0x2211 : cps.get(0);
        double z = node.sideLimits ? 1.1 * size : 1.35 * size;
        double[] gTop = {0};
        double[] gBottom = {0};
        glyphExtent(c, gTop, gBottom);
        // Integral signs are drawn about twice the text height, as Hancom does, stretched upwards
        // rather than scaled so they stay narrow.
        double stretch = 1.0;
        if (node.sideLimits && gTop[0] + gBottom[0] > 0.1) {
            stretch = Math.max(1.0, INTEGRAL_HEIGHT * size / ((gTop[0] + gBottom[0]) * z));
        }
        gTop[0] *= stretch;
        gBottom[0] *= stretch;
        // Centre the ink on the math axis.
        double centre = (gTop[0] - gBottom[0]) / 2 * z;
        double baseY = -AXIS * size + centre;
        EqBox b = new EqBox();
        EqItem it = new EqItem();
        it.kind = EqItem.GLYPH;
        it.codePoint = c;
        it.style = EqNode.STYLE_ROMAN;
        it.x = 0.03 * size;
        it.y = baseY;
        it.size = z;
        it.scaleY = stretch;
        b.items.add(it);
        b.width = advance(c, EqNode.STYLE_ROMAN, z) + 0.06 * size;
        b.ascent = Math.max(ASCENT * size, -baseY + gTop[0] * z);
        b.descent = Math.max(DESCENT * size, baseY + gBottom[0] * z);
        b.cls = -4; // big operator
        return b;
    }

    private EqBox script(EqNode node, double size, int depth) {
        EqNode baseNode = node.children.get(0);
        EqBox base = baseNode != null ? layout(baseNode, size, depth + 1) : new EqBox();
        double ss = Math.max(size * SCRIPT_SCALE, size * MIN_SCRIPT);
        boolean hasSub = node.children.get(1) != null;
        boolean hasSup = node.children.get(2) != null;
        EqBox sub = hasSub ? layout(node.children.get(1), ss, depth + 1) : new EqBox();
        EqBox sup = hasSup ? layout(node.children.get(2), ss, depth + 1) : new EqBox();
        EqBox b = new EqBox();
        boolean limits = baseNode != null && ((baseNode.type == EqNode.BIGOP && !baseNode.sideLimits)
                || (baseNode.type == EqNode.FUNCTION && (baseNode.text.equals("lim")
                || baseNode.text.equals("Lim"))));
        if (limits) {
            double w = Math.max(base.width, Math.max(sub.width, sup.width));
            b.place(base, (w - base.width) / 2, 0);
            b.ascent = base.ascent;
            b.descent = base.descent;
            if (hasSup) {
                double y = -base.ascent - 0.08 * size - sup.descent;
                b.place(sup, (w - sup.width) / 2, y);
                b.ascent = -y + sup.ascent;
            }
            if (hasSub) {
                double y = base.descent + 0.06 * size + sub.ascent;
                b.place(sub, (w - sub.width) / 2, y);
                b.descent = y + sub.descent;
            }
            b.width = w;
            b.cls = baseNode.type == EqNode.BIGOP ? -4 : -1;
            return b;
        }
        b.place(base, 0, 0);
        double x = base.width;
        double supY = 0;
        double subY = 0;
        double supX = x;
        double subX = x;
        if (baseNode != null && baseNode.type == EqNode.BIGOP) {
            // Integral limits beside the sign: top and bottom aligned with it.
            supY = -base.ascent + sup.ascent;
            subY = base.descent - sub.descent;
            subX = x - 0.25 * size;
            supX = x - 0.05 * size;
        } else {
            boolean simple = baseNode != null && (baseNode.type == EqNode.TEXT || baseNode.type == EqNode.SYMBOL
                    || baseNode.type == EqNode.FUNCTION);
            supY = -Math.max(Math.max(SUP_SHIFT * size, sup.descent + 0.3 * size), simple ? 0.0 : base.ascent
                    - 0.5 * sup.height());
            subY = Math.max(Math.max(SUB_SHIFT * size, sub.ascent - 0.4 * size), simple ? 0.0 : base.descent
                    - 0.3 * sub.height());
            if (hasSub && hasSup) {
                double gap = subY - sub.ascent - (supY + sup.descent);
                if (gap < 0.1 * size) {
                    subY += 0.1 * size - gap;
                }
            }
            if (base.italicEnd) {
                supX += 0.04 * size;
            }
        }
        double w = x;
        if (hasSup) {
            b.place(sup, supX, supY);
            w = Math.max(w, supX + sup.width);
        }
        if (hasSub) {
            b.place(sub, subX, subY);
            w = Math.max(w, subX + sub.width);
        }
        b.width = w + (hasSub || hasSup ? 0.03 * size : 0);
        b.ascent = Math.max(base.ascent, hasSup ? -supY + sup.ascent : 0.0);
        b.descent = Math.max(base.descent, hasSub ? subY + sub.descent : 0.0);
        b.cls = base.cls == -4 ? -4 : base.cls;
        b.italicEnd = false;
        return b;
    }

    private static void curve(EqBox box, double x0, double y0, double cx, double cy, double x1, double y1, double w) {
        double px = x0;
        double py = y0;
        for (int k = 1; k <= CURVE_STEPS; k++) {
            double t = (double) k / CURVE_STEPS;
            double u = 1 - t;
            double nx = u * u * x0 + 2 * u * t * cx + t * t * x1;
            double ny = u * u * y0 + 2 * u * t * cy + t * t * y1;
            box.line(px, py, nx, ny, w);
            px = nx;
            py = ny;
        }
    }

    /** A delimiter spanning [top, bottom] (y down, relative to the baseline). */
    private EqBox delimiter(String d, double top, double bottom, double size, boolean left) {
        EqBox b = new EqBox();
        b.ascent = -top;
        b.descent = bottom;
        if (d.isEmpty() || d.equals(".")) {
            b.width = 0.05 * size;
            return b;
        }
        double h = bottom - top;
        IntList cps = codePoints(d);
        int c = cps.get(0);
        if (h <= 1.15 * size) {
            // Normal height: the font glyph.
            EqBox g = glyphs(d.equals("\u3008") ? "\u3008" : d, EqNode.STYLE_ROMAN, size, false);
            g.cls = left ? EqSymbols.OPEN : EqSymbols.CLOSE;
            return g;
        }
        double w = Math.min(0.6 * size, 0.28 * size + 0.04 * h);
        double sw = STROKE * size;
        double mid = (top + bottom) / 2;
        double inset = 0.08 * size;
        double l = inset;
        double r = w - inset * 0.5;
        switch (c) {
            case '(':
                curve(b, r, top, l - 0.05 * size, mid, r, bottom, sw);
                break;
            case ')':
                curve(b, l, top, r + 0.05 * size, mid, l, bottom, sw);
                break;
            case '[':
                b.line(l + sw / 2, top, l + sw / 2, bottom, sw);
                b.line(l, top + sw / 2, r, top + sw / 2, sw);
                b.line(l, bottom - sw / 2, r, bottom - sw / 2, sw);
                break;
            case ']':
                b.line(r - sw / 2, top, r - sw / 2, bottom, sw);
                b.line(l, top + sw / 2, r, top + sw / 2, sw);
                b.line(l, bottom - sw / 2, r, bottom - sw / 2, sw);
                break;
            case 0x2308:
                // left ceiling
                b.line(l + sw / 2, top, l + sw / 2, bottom, sw);
                b.line(l, top + sw / 2, r, top + sw / 2, sw);
                break;
            case 0x2309:
                b.line(r - sw / 2, top, r - sw / 2, bottom, sw);
                b.line(l, top + sw / 2, r, top + sw / 2, sw);
                break;
            case 0x230A:
                // left floor
                b.line(l + sw / 2, top, l + sw / 2, bottom, sw);
                b.line(l, bottom - sw / 2, r, bottom - sw / 2, sw);
                break;
            case 0x230B:
                b.line(r - sw / 2, top, r - sw / 2, bottom, sw);
                b.line(l, bottom - sw / 2, r, bottom - sw / 2, sw);
                break;
            case '{':
            case '}':
                {
                    double xm = (l + r) / 2;
                    double tip = c == '{' ? l : r;
                    double end = c == '{' ? r : l;
                    double q = Math.min(0.12 * h, 0.3 * size);
                    curve(b, end, top, xm, top, xm, top + q, sw);
                    b.line(xm, top + q, xm, mid - q, sw);
                    curve(b, xm, mid - q, xm, mid, tip, mid, sw);
                    curve(b, tip, mid, xm, mid, xm, mid + q, sw);
                    b.line(xm, mid + q, xm, bottom - q, sw);
                    curve(b, xm, bottom - q, xm, bottom, end, bottom, sw);
                    break;
                }
            case '<':
            case 0x3008:
                b.line(r, top, l, mid, sw);
                b.line(l, mid, r, bottom, sw);
                break;
            case '>':
            case 0x3009:
                b.line(l, top, r, mid, sw);
                b.line(r, mid, l, bottom, sw);
                break;
            case 0x2016:
                {
                    double xm = w / 2;
                    b.line(xm - 0.07 * size, top, xm - 0.07 * size, bottom, sw * 0.8);
                    b.line(xm + 0.07 * size, top, xm + 0.07 * size, bottom, sw * 0.8);
                    break;
                }
            case '/':
                b.line(r, top, l, bottom, sw);
                break;
            default:
                // '|' and anything else: a straight bar
                b.line(w / 2, top, w / 2, bottom, sw * 0.8);
                break;
        }
        b.width = w;
        b.cls = left ? EqSymbols.OPEN : EqSymbols.CLOSE;
        return b;
    }

    private EqBox fence(EqNode node, double size, int depth) {
        EqBox body = layout(node.children.get(0), size, depth + 1);
        double axis = AXIS * size;
        double extent = Math.max(body.ascent - axis, body.descent + axis) + 0.05 * size;
        double top = -axis - extent;
        double bottom = -axis + extent;
        if (bottom - top <= 1.15 * size) {
            top = -ASCENT * size;
            bottom = DESCENT * size;
        }
        EqBox l = delimiter(node.left, top, bottom, size, true);
        EqBox r = delimiter(node.right, top, bottom, size, false);
        EqBox b = new EqBox();
        double x = 0;
        b.place(l, x, 0);
        x += l.width + 0.03 * size;
        b.place(body, x, 0);
        x += body.width + 0.03 * size;
        b.place(r, x, 0);
        x += r.width;
        b.width = x;
        b.ascent = Math.max(body.ascent, Math.max(l.ascent, r.ascent));
        b.descent = Math.max(body.descent, Math.max(l.descent, r.descent));
        b.cls = 0;
        return b;
    }

    private EqBox matrix(EqNode node, double size, int depth) {
        ArrayList<ArrayList<EqBox>> cells = new ArrayList<>();
        int cols = 0;
        for (EqNode r : node.children) {
            ArrayList<EqBox> row = new ArrayList<>();
            for (EqNode c : r.children) {
                row.add(layout(c, size, depth + 1));
            }
            cols = Math.max(cols, row.size());
            cells.add(row);
        }
        DoubleList colW = new DoubleList(cols, 0.0);
        DoubleList rowA = new DoubleList(cells.size(), ASCENT * size);
        DoubleList rowD = new DoubleList(cells.size(), DESCENT * size);
        for (int i = 0; i < cells.size(); i++) {
            for (int j = 0; j < cells.get(i).size(); j++) {
                colW.set(j, Math.max(colW.get(j), cells.get(i).get(j).width));
                rowA.set(i, Math.max(rowA.get(i), cells.get(i).get(j).ascent));
                rowD.set(i, Math.max(rowD.get(i), cells.get(i).get(j).descent));
            }
        }
        int kind = node.kind;
        double colGap = kind == EqNode.EQALIGN ? 0.0 : kind == EqNode.CASES ? 1.0 * size : 0.8 * size;
        double rowGap = 0.25 * size;
        double total = 0;
        for (int i = 0; i < cells.size(); i++) {
            total += rowA.get(i) + rowD.get(i) + (i > 0 ? rowGap : 0);
        }
        double axis = AXIS * size;
        double top = -axis - total / 2;
        if (kind == EqNode.PILE_LEFT && node.children.size() > 1) {
            // Multi-line equations keep the first line on the baseline.
            top = -rowA.get(0);
        }
        EqBox content = new EqBox();
        double y = top;
        double width = 0;
        for (int j = 0; j < cols; j++) {
            width += colW.get(j) + (j > 0 ? colGap : 0);
        }
        for (int i = 0; i < cells.size(); i++) {
            double base = y + rowA.get(i);
            double x = 0;
            for (int j = 0; j < cols; j++) {
                if (j < cells.get(i).size()) {
                    EqBox c = cells.get(i).get(j);
                    double dx = (colW.get(j) - c.width) / 2;
                    if (kind == EqNode.CASES || kind == EqNode.PILE_LEFT) {
                        dx = 0;
                    } else if (kind == EqNode.PILE_RIGHT) {
                        dx = colW.get(j) - c.width;
                    } else if (kind == EqNode.EQALIGN) {
                        dx = j % 2 == 0 ? colW.get(j) - c.width : 0;
                    }
                    content.place(c, x + dx, base);
                }
                x += colW.get(j) + colGap;
            }
            y = base + rowD.get(i) + rowGap;
        }
        content.width = width;
        content.ascent = -top;
        content.descent = top + total;
        String ld = "";
        String rd = "";
        if (kind == EqNode.MATRIX_PAREN) {
            ld = "(";
            rd = ")";
        } else if (kind == EqNode.MATRIX_BRACKET) {
            ld = "[";
            rd = "]";
        } else if (kind == EqNode.MATRIX_BAR) {
            ld = "|";
            rd = "|";
        } else if (kind == EqNode.CASES) {
            ld = "{";
        }
        if (ld.isEmpty() && rd.isEmpty()) {
            content.cls = 0;
            return content;
        }
        double dTop = top - 0.05 * size;
        double dBottom = top + total + 0.05 * size;
        if (dBottom - dTop <= 1.15 * size) {
            dTop = -ASCENT * size;
            dBottom = DESCENT * size;
        }
        EqBox l = delimiter(ld, dTop, dBottom, size, true);
        EqBox b = new EqBox();
        double x = 0;
        if (!ld.isEmpty()) {
            b.place(l, 0, 0);
            x = l.width + 0.1 * size;
        }
        b.place(content, x, 0);
        x += content.width;
        if (!rd.isEmpty()) {
            EqBox r = delimiter(rd, dTop, dBottom, size, false);
            x += 0.1 * size;
            b.place(r, x, 0);
            x += r.width;
        }
        b.width = x;
        b.ascent = Math.max(content.ascent, -dTop);
        b.descent = Math.max(content.descent, dBottom);
        return b;
    }

    private EqBox decoration(EqNode node, double size, int depth) {
        EqBox body = layout(node.children.get(0), size, depth + 1);
        EqBox b = new EqBox();
        b.place(body, 0, 0);
        b.width = body.width;
        b.ascent = body.ascent;
        b.descent = body.descent;
        b.italicEnd = body.italicEnd;
        double w = body.width;
        double rule = RULE * size;
        double y = -body.ascent - 0.06 * size; // bottom of an accent
        double cx = w / 2 + (body.italicEnd ? 0.05 * size : 0);
        double aw = Math.min(Math.max(w * 0.8, 0.3 * size), 0.8 * size);
        switch (node.kind) {
            case EqNode.DECO_BAR:
                b.line(0.03 * size, y, w - 0.01 * size, y, rule);
                b.ascent = -y + rule;
                break;
            case EqNode.DECO_HAT:
                b.line(cx - aw / 2, y, cx, y - 0.15 * size, rule);
                b.line(cx, y - 0.15 * size, cx + aw / 2, y, rule);
                b.ascent = -y + 0.17 * size;
                break;
            case EqNode.DECO_CHECK:
                b.line(cx - aw / 2, y - 0.15 * size, cx, y, rule);
                b.line(cx, y, cx + aw / 2, y - 0.15 * size, rule);
                b.ascent = -y + 0.17 * size;
                break;
            case EqNode.DECO_VEC:
            case EqNode.DECO_DYAD:
                {
                    double x0 = 0.02 * size;
                    double x1 = Math.max(w, 0.4 * size);
                    double ay = y - 0.08 * size;
                    b.line(x0, ay, x1, ay, rule);
                    b.line(x1 - 0.14 * size, ay - 0.07 * size, x1, ay, rule);
                    b.line(x1 - 0.14 * size, ay + 0.07 * size, x1, ay, rule);
                    if (node.kind == EqNode.DECO_DYAD) {
                        b.line(x0 + 0.14 * size, ay - 0.07 * size, x0, ay, rule);
                        b.line(x0 + 0.14 * size, ay + 0.07 * size, x0, ay, rule);
                    }
                    b.width = Math.max(b.width, x1);
                    b.ascent = -ay + 0.1 * size;
                    break;
                }
            case EqNode.DECO_DOT:
                b.line(cx - 0.035 * size, y - 0.04 * size, cx + 0.035 * size, y - 0.04 * size, 0.08 * size);
                b.ascent = -y + 0.1 * size;
                break;
            case EqNode.DECO_DDOT:
                b.line(cx - 0.15 * size, y - 0.04 * size, cx - 0.08 * size, y - 0.04 * size, 0.08 * size);
                b.line(cx + 0.08 * size, y - 0.04 * size, cx + 0.15 * size, y - 0.04 * size, 0.08 * size);
                b.ascent = -y + 0.1 * size;
                break;
            case EqNode.DECO_TILDE:
                {
                    double x0 = cx - aw / 2;
                    double x1 = cx + aw / 2;
                    double q = (x1 - x0) / 4;
                    double ty = y - 0.06 * size;
                    curve(b, x0, ty + 0.03 * size, x0 + q, ty - 0.09 * size, x0 + 2 * q, ty, rule);
                    curve(b, x0 + 2 * q, ty, x0 + 3 * q, ty + 0.09 * size, x1, ty - 0.03 * size, rule);
                    b.ascent = -y + 0.14 * size;
                    break;
                }
            case EqNode.DECO_ACUTE:
                b.line(cx - 0.05 * size, y, cx + 0.08 * size, y - 0.16 * size, rule);
                b.ascent = -y + 0.17 * size;
                break;
            case EqNode.DECO_GRAVE:
                b.line(cx + 0.05 * size, y, cx - 0.08 * size, y - 0.16 * size, rule);
                b.ascent = -y + 0.17 * size;
                break;
            case EqNode.DECO_ARCH:
                curve(b, 0.02 * size, y, w / 2, y - 0.3 * size, w, y, rule);
                b.ascent = -y + 0.18 * size;
                break;
            case EqNode.DECO_UNDERLINE:
                {
                    double uy = body.descent + 0.06 * size;
                    b.line(0, uy, w, uy, rule);
                    b.descent = uy + rule;
                    break;
                }
            case EqNode.DECO_BOX:
                {
                    double t = -body.ascent - 0.04 * size;
                    double bo = body.descent + 0.04 * size;
                    b.line(-0.02 * size, t, w + 0.02 * size, t, rule);
                    b.line(-0.02 * size, bo, w + 0.02 * size, bo, rule);
                    b.line(-0.02 * size, t, -0.02 * size, bo, rule);
                    b.line(w + 0.02 * size, t, w + 0.02 * size, bo, rule);
                    b.ascent = -t + rule;
                    b.descent = bo + rule;
                    break;
                }
            case EqNode.DECO_STRIKE:
                b.line(0, body.descent * 0.5, w, -body.ascent * 0.7, rule);
                break;
            default:
                break;
        }
        return b;
    }
}
