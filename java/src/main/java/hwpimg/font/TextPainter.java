// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.font;

import hwpimg.raster.AlphaMask;
import hwpimg.raster.Canvas;
import hwpimg.raster.Path;
import hwpimg.raster.Rasterizer;
import hwpimg.util.MathUtil;

/**
 * [한글] 글자 한 개를 글꼴 묶음으로 그린다.
 *
 * Measures and draws runs of text with a FontSet: one glyph per Unicode code
 * point (surrogate pairs are combined), advances from hmtx, no kerning or
 * shaping. Pen positions keep quarter-pixel precision.
 */
public final class TextPainter {
    /** Size factor and pen offsets of the syllable inside a boxed mark, as fractions of the em. */
    public static final double BOXED_SCALE = 0.68;
    public static final double BOXED_RISE = 0.10;

    private interface StrokeFn {
        void call(Path p, double x1, double y1, double x2, double y2);
    }

    /**
     * Draws one code point with its pen at (x, baselineY). Returns its advance.
     * Draws a check mark (mark 1) or a cross (mark 2) inside the pixel box (x, y, w, h).
     * Control and zero-width characters that draw nothing and take no room.
     */
    public static boolean isInvisible(int cp) {
        // Controls, zero-width marks, HWPX soft hyphens, object placeholders and interlinear annotation marks.
        return cp < 0x20 || cp == 0xFFF0 || cp == 0x200B || cp == 0xFEFF || cp == 0xFFFC || (cp >= 0x200C && cp <= 0x200F)
                || (cp >= 0xFFF9 && cp <= 0xFFFB);
    }

    /** (ox, oy) 중심 원의 호를 from 점에서 to 점까지, 오른쪽 아래(45도)를 지나는 방향으로 잇는다. */
    private static void arc(Path p, double r, double ox, double oy, double fx, double fy, double tx, double ty,
            boolean first) {
        double a0 = Math.atan2(fy - oy, fx - ox);
        double a1 = Math.atan2(ty - oy, tx - ox);
        double sweep = a1 - a0;
        while (sweep < 0) sweep += 2 * Math.PI;
        double rel = Math.PI / 4 - a0;
        while (rel < 0) rel += 2 * Math.PI;
        if (rel > sweep) sweep -= 2 * Math.PI;
        int steps = 24;
        for (int i = 0; i <= steps; i++) {
            double a = a0 + sweep * i / steps;
            double px = ox + r * Math.cos(a);
            double py = oy + r * Math.sin(a);
            if (first && i == 0) p.moveTo(px, py);
            else p.lineTo(px, py);
        }
    }

    /** Check mark (1), cross (2) or a shadow for a white circle (3) inside the box at (x, y, w, h). */
    public static Path markPath(int mark, double x, double y, double w, double h) {
        // A check mark or a cross inside the box at (x, y, w, h) in pixels, as thick strokes.
        double t = Math.max(1.0, Math.min(w, h) * 0.12);
        StrokeFn stroke = (p, x1, y1, x2, y2) -> {
            double dx = x2 - x1;
            double dy = y2 - y1;
            double len = Math.sqrt(dx * dx + dy * dy);
            if (len <= 0) return;
            double nx = -dy / len * t / 2;
            double ny = dx / len * t / 2;
            p.moveTo(x1 + nx, y1 + ny);
            p.lineTo(x2 + nx, y2 + ny);
            p.lineTo(x2 - nx, y2 - ny);
            p.lineTo(x1 - nx, y1 - ny);
            p.close();
        };
        Path p = new Path();
        if (mark == 3) {
            // [한글] 그림자 진 흰 원(❍): 원 오른쪽 아래에 같은 크기 원을 조금 비켜 놓아 생기는 초승달 모양 그림자.
            double r = Math.min(w, h) / 2;
            double cx = x + w / 2;
            double cy = y + h / 2;
            double d = r * 0.16;
            double half = d * Math.sqrt(2.0) / 2; // 두 중심 거리의 절반
            double chord = Math.sqrt(Math.max(0.0, r * r - half * half));
            double mx = cx + d / 2;
            double my = cy + d / 2;
            double ux = chord / Math.sqrt(2.0);
            double uy = -chord / Math.sqrt(2.0);
            double ax = mx + ux, ay = my + uy, bx = mx - ux, by = my - uy;
            arc(p, r, cx + d, cy + d, ax, ay, bx, by, true);
            arc(p, r, cx, cy, bx, by, ax, ay, false);
            p.close();
            return p;
        }
        if (mark == 1) {
            stroke.call(p, x + w * 0.22, y + h * 0.52, x + w * 0.43, y + h * 0.74);
            stroke.call(p, x + w * 0.40, y + h * 0.76, x + w * 0.80, y + h * 0.24);
        } else {
            stroke.call(p, x + w * 0.25, y + h * 0.25, x + w * 0.75, y + h * 0.75);
            stroke.call(p, x + w * 0.75, y + h * 0.25, x + w * 0.25, y + h * 0.75);
        }
        return p;
    }

    /** Square outline of a boxed syllable whose pen is at (x, baseline); `em` is the font size. */
    /**
     * [한글] 작은 검은 삼각형: 한컴 2024 PDF(HCR 돋움)에서 잰 크기. 긴 변 0.39em, 짧은 변 0.285em, 가운데는
     * 기준선 위 0.365em. 가로는 장평을 곱하고 글자 칸(adv) 가운데에 둔다.
     */
    public static Path smallTrianglePath(int dir, double x, double baseline, double em, double scaleX, double adv) {
        final double longSide = 0.39 * em;
        final double shortSide = 0.285 * em;
        double cx = x + adv / 2;
        double cy = baseline - 0.365 * em;
        double hw = (dir <= 1 ? shortSide : longSide) * scaleX / 2; // 가로 반폭
        double hh = (dir <= 1 ? longSide : shortSide) / 2; // 세로 반높이
        Path p = new Path();
        switch (dir) {
            case 0: p.moveTo(cx - hw, cy - hh); p.lineTo(cx + hw, cy); p.lineTo(cx - hw, cy + hh); break;
            case 1: p.moveTo(cx + hw, cy - hh); p.lineTo(cx - hw, cy); p.lineTo(cx + hw, cy + hh); break;
            case 2: p.moveTo(cx - hw, cy + hh); p.lineTo(cx, cy - hh); p.lineTo(cx + hw, cy + hh); break;
            default: p.moveTo(cx - hw, cy - hh); p.lineTo(cx + hw, cy - hh); p.lineTo(cx, cy + hh); break;
        }
        p.close();
        return p;
    }

    /** [한글] 도장 표시의 원 테두리: 한컴 2024 PDF(n080 131쪽)에서 잰 크기. 지름 0.93em, 가운데는 기준선 위 0.37em. */
    public static Path circlePath(double x, double baseline, double em, double scaleX) {
        final double cx = x + em * scaleX / 2;
        final double cy = baseline - em * 0.37;
        final double k = 0.5522847498307936; // 사분원을 베지에 곡선으로 그리는 계수
        Path p = new Path();
        // 바깥 원과 안쪽 원은 도는 방향이 반대라 사이만 칠해진다.
        for (int ring = 0; ring < 2; ring++) {
            final double r = em * 0.465 - (ring == 0 ? 0.0 : Math.max(0.5, em * 0.035));
            final double rx = r * scaleX;
            final double s = ring == 0 ? r : -r;
            p.moveTo(cx + rx, cy);
            p.cubicTo(cx + rx, cy + s * k, cx + rx * k, cy + s, cx, cy + s);
            p.cubicTo(cx - rx * k, cy + s, cx - rx, cy + s * k, cx - rx, cy);
            p.cubicTo(cx - rx, cy - s * k, cx - rx * k, cy - s, cx, cy - s);
            p.cubicTo(cx + rx * k, cy - s, cx + rx, cy - s * k, cx + rx, cy);
            p.close();
        }
        return p;
    }

    public static Path boxPath(double x, double baseline, double em, double scaleX) {
        double w = em * scaleX;
        double x0 = x + w * 0.05;
        double x1 = x + w * 0.95;
        double y0 = baseline - em * 0.84;
        double y1 = baseline + em * 0.10;
        double t = Math.max(0.5, em * 0.05);
        Path p = new Path();
        p.moveTo(x0, y0);
        p.lineTo(x1, y0);
        p.lineTo(x1, y1);
        p.lineTo(x0, y1);
        p.close();
        p.moveTo(x0 + t, y0 + t);
        p.lineTo(x0 + t, y1 - t);
        p.lineTo(x1 - t, y1 - t);
        p.lineTo(x1 - t, y0 + t);
        p.close();
        return p;
    }

    public static void drawMark(Canvas canvas, int mark, double x, double y, double w, double h, int argb) {
        canvas.fillPath(markPath(mark, x, y, w, h), Rasterizer.NONZERO, argb);
    }

    /** Reads the code point at `index`, combining surrogate pairs; `units` receives 1 or 2. */
    public static int codePointAt(String text, int index, int[] units) {
        int c = text.charAt(index);
        units[0] = 1;
        if (c >= 0xD800 && c <= 0xDBFF && index + 1 < text.length()) {
            int lo = text.charAt(index + 1);
            if (lo >= 0xDC00 && lo <= 0xDFFF) {
                units[0] = 2;
                return 0x10000 + ((c - 0xD800) << 10) + (lo - 0xDC00);
            }
        }
        return c;
    }

    /** Advance of one code point in pixels. `scaleX` is the horizontal ratio (HWP 장평, 1.0 = 100%). */
    public static double advance(FontSet fonts, int codePoint, double sizePx, double scaleX) {
        if (isInvisible(codePoint)) return 0;
        if (fonts.drawsBoxed(codePoint)) return sizePx * scaleX;
        if (fonts.drawsShape(codePoint)) return SymbolShapes.width(codePoint) * sizePx / 1000.0 * scaleX;
        int[] glyph = {0};
        int faceIndex = fonts.find(codePoint, glyph);
        FontFace face = fonts.faces().get(faceIndex);
        double adv = face.font().advanceWidth(glyph[0]) * sizePx / face.font().unitsPerEm() * scaleX;
        if (face.syntheticBold()) {
            adv += GlyphCache.syntheticBoldAdvance(sizePx);
        }
        return adv;
    }

    /** Width of a string in pixels, `spacingPx` added after every character. */
    public static double measure(FontSet fonts, String text, double sizePx, double scaleX, double spacingPx) {
        double w = 0;
        for (int i = 0; i < text.length(); ) {
            int[] units = {1};
            int cp = codePointAt(text, i, units);
            w += advance(fonts, cp, sizePx, scaleX) + spacingPx;
            i += units[0];
        }
        return w;
    }

    public static double drawCodePoint(Canvas canvas, GlyphCache cache, FontSet fonts, int codePoint, double x,
            double baselineY, double sizePx, double scaleX, int argb) {
        if (isInvisible(codePoint)) return 0;
        if (fonts.drawsBoxed(codePoint)) {
            // Hancom's boxed part-of-speech mark: the syllable, smaller, inside a square.
            double em = sizePx * scaleX;
            int syllable = FontSet.boxedSyllable(codePoint);
            double inner = advance(fonts, syllable, sizePx * BOXED_SCALE, scaleX);
            drawCodePoint(canvas, cache, fonts, syllable, x + (em - inner) / 2, baselineY - sizePx * BOXED_RISE,
                    sizePx * BOXED_SCALE, scaleX, argb);
            canvas.fillPath(FontSet.inCircle(codePoint) ? circlePath(x, baselineY, sizePx, scaleX) : boxPath(x, baselineY, sizePx, scaleX),
                    Rasterizer.NONZERO, argb);
            return em;
        }
        // [한글] 글꼴에 없는 기호는 도형으로 그린다.
        if (fonts.drawsShape(codePoint)) {
            canvas.fillPath(SymbolShapes.path(codePoint, x, baselineY, sizePx, scaleX), Rasterizer.NONZERO, argb);
            return SymbolShapes.width(codePoint) * sizePx / 1000.0 * scaleX;
        }
        int[] glyph = {0};
        int faceIndex = fonts.find(codePoint, glyph);
        FontFace face = fonts.faces().get(faceIndex);
        double adv = face.font().advanceWidth(glyph[0]) * sizePx / face.font().unitsPerEm() * scaleX;
        if (face.syntheticBold()) {
            adv += GlyphCache.syntheticBoldAdvance(sizePx);
        }
        if (codePoint == 0x20 || codePoint == 0xA0 || codePoint == 0x3000) return adv;
        // No font has the character: leave its place empty rather than draw a font's "missing" box.
        if (glyph[0] == 0) return adv;
        // [한글] 글꼴에 없는 작은 삼각형은 큰 삼각형의 폭에 작은 도형으로 그린다.
        int tri = fonts.smallTriangle(codePoint);
        if (tri >= 0) {
            canvas.fillPath(smallTrianglePath(tri, x, baselineY, sizePx, scaleX, adv), Rasterizer.NONZERO, argb);
            return adv;
        }
        double fx = Math.floor(x);
        int sub = (int) Math.floor((x - fx) * GlyphCache.SUBPIXEL_STEPS);
        if (sub >= GlyphCache.SUBPIXEL_STEPS) {
            sub = GlyphCache.SUBPIXEL_STEPS - 1;
        }
        AlphaMask mask = cache.get(face, glyph[0], sizePx, scaleX, sub);
        if (!mask.isEmpty()) {
            int ox = (int) fx;
            int oy = (int) MathUtil.lround(baselineY);
            canvas.fillMaskAt(mask, ox, oy, argb);
            int mark = fonts.markOver(codePoint);
            if (mark != 0) {
                drawMark(canvas, mark, ox + mask.x(), oy + mask.y(), mask.width(), mask.height(), argb);
            }
        }
        return adv;
    }

    /** Draws a string; returns the pen x after the last character. */
    public static double drawText(Canvas canvas, GlyphCache cache, FontSet fonts, String text, double x,
            double baselineY, double sizePx, double scaleX, double spacingPx, int argb) {
        double pen = x;
        for (int i = 0; i < text.length(); ) {
            int[] units = {1};
            int cp = codePointAt(text, i, units);
            pen += drawCodePoint(canvas, cache, fonts, cp, pen, baselineY, sizePx, scaleX, argb) + spacingPx;
            i += units[0];
        }
        return pen;
    }

    private TextPainter() {}
}
