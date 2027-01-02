// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.render;

import hwpimg.font.FontFace;
import hwpimg.font.FontSet;
import hwpimg.font.GlyphCache;
import hwpimg.font.SymbolShapes;
import hwpimg.font.TextPainter;
import hwpimg.raster.AlphaMask;
import hwpimg.raster.Bitmap;
import hwpimg.raster.Canvas;
import hwpimg.raster.Path;
import hwpimg.raster.Rasterizer;
import hwpimg.util.DoubleList;
import hwpimg.util.IntList;
import hwpimg.util.MathUtil;

/**
 * [한글] 그리기 대상 (비트맵 또는 벡터 PDF) 의 공통 인터페이스.
 *
 * Drawing target for the page renderer. Takes coordinates in HWPUNIT
 * (1/7200 inch) and converts them to device pixels for one resolution.
 * Keeps a stack of clip rectangles. A device made with a VectorSink sends
 * shapes, images and glyphs to the sink instead (vector PDF); `dpi` then only
 * sets the size of hairlines and of effects drawn as pictures.
 */
public final class Device {
    /** Line types (HWP border line numbering). */
    public static final int LINE_NONE = 0;
    public static final int LINE_SOLID = 1;
    public static final int LINE_DASH = 2;
    public static final int LINE_DOT = 3;
    public static final int LINE_DASH_DOT = 4;
    public static final int LINE_DASH_DOT_DOT = 5;
    public static final int LINE_LONG_DASH = 6;
    public static final int LINE_CIRCLE = 7;
    public static final int LINE_DOUBLE = 8;
    public static final int LINE_THIN_THICK = 9;
    public static final int LINE_THICK_THIN = 10;
    public static final int LINE_THIN_THICK_THIN = 11;
    /** [한글] 점선·파선 한 주기가 이 화소 수보다 짧으면 1화소 점으로 촘촘하게 그린다. */
    public static final double PATTERN_MIN_PERIOD = 4.0;
    private static final double HWPUNIT_PER_INCH = 7200.0;
    private static final double[] BORDER_WIDTHS_MM = {0.1, 0.12, 0.15, 0.2, 0.25, 0.3, 0.4, 0.5, 0.6, 0.7, 1.0, 1.5,
            2.0, 3.0, 4.0, 5.0};

    private Bitmap unused = new Bitmap(1, 1, 0); // canvas target of a vector device
    private Canvas canvas;
    private VectorSink sink = null;
    // [한글] 벡터 출력(sink)에서 쌓인 사각 자르기 영역 (HWPUNIT, x0 y0 x1 y1 네 개씩).
    // 자르기 영역 밖의 글자는 PDF 글자 층에 넣지 않는다.
    private final DoubleList sinkClips = new DoubleList();
    private GlyphCache glyphs;
    private double scale;
    private IntList clips = new IntList();

    private interface MixFn {
        int call(int ca, int cb, int shift);
    }

    private interface PatternFn {
        void call(DoubleList units);
    }

    /** True when drawing goes to a VectorSink. */
    public boolean isVector() { return sink != null; }

    /** Device pixels per HWPUNIT. */
    public double scale() { return scale; }

    public double toPx(double hu) { return hu * scale; }
    public Canvas canvas() { return canvas; }
    public GlyphCache glyphs() { return glyphs; }

    public Device(Bitmap target, GlyphCache glyphs, double dpi) {
        canvas = new Canvas(target);
        this.glyphs = glyphs;
        scale = dpi / HWPUNIT_PER_INCH;
    }

    public Device(VectorSink sink, GlyphCache glyphs, double dpi) {
        canvas = new Canvas(unused);
        this.sink = sink;
        this.glyphs = glyphs;
        scale = dpi / HWPUNIT_PER_INCH;
    }

    /** Width in HWPUNIT of a border line width index (0 = 0.1 mm ... 15 = 5 mm). */
    public static double borderWidth(int index) {
        if (index < 0) {
            index = 0;
        }
        if (index > 15) {
            index = 15;
        }
        return BORDER_WIDTHS_MM[index] * HWPUNIT_PER_INCH / 25.4;
    }

    /**
     * [한글] 비트맵에 그릴 때 좌표를 가장 가까운 화소 경계로 옮긴다 (벡터 출력은 그대로).
     * Moves a coordinate to the nearest pixel edge when drawing to a bitmap; unchanged for vector output.
     */
    public double snap(double v) {
        if (sink != null || !(scale > 0)) return v;
        return Math.round(v * scale) / scale;
    }

    /**
     * Draws a character turned a quarter to the right: its baseline runs down from (x, y).
     * [한글] 오른쪽으로 눕힌 글자를 그린다. 기준선은 (x, y) 에서 아래로 간다.
     */
    public void drawCharTurned(FontSet fonts, int codePoint, double x, double y, double size, double scaleX, int argb) {
        if (TextPainter.isInvisible(codePoint)) return;
        int[] glyph = {0};
        int faceIndex = fonts.find(codePoint, glyph);
        if (glyph[0] == 0) return;
        FontFace face = fonts.faces().get(faceIndex);
        Path upright = GlyphCache.glyphPath(face, glyph[0], size, scaleX, 0);
        fillPath(upright.transformed(0, 1, -1, 0, x, y), argb, Rasterizer.NONZERO);
        // [한글] PDF 글자 층에는 보이지 않는 글자로 넣어 찾기·복사가 되게 한다.
        if (sink != null) sink.drawTextOnly(face, glyph[0], codePoint, x, y + size * 0.5, size, scaleX, size * 0.5);
    }

    public void fillRect(double x, double y, double w, double h, int argb) {
        if (((argb >> 24) & 0xFF) == 0) return;
        if (sink != null) {
            if (!(w > 0) || !(h > 0)) return;
            Path p = new Path();
            p.addRect(x, y, w, h);
            sink.fillPath(p, Rasterizer.NONZERO, argb);
            return;
        }
        canvas.fillRect(x * scale, y * scale, w * scale, h * scale, argb);
    }

    /**
     * Fills a box with a gradient. `colors` are ARGB from the centre outwards; type 1 linear
     * (angle 0 runs upwards, 90 to the right), others radial around the centre (percent of the box).
     */
    public void fillGradient(double x, double y, double w, double h, IntList colors, int type, int angle, int centerX,
            int centerY) {
        if (colors.isEmpty() || !(w > 0) || !(h > 0)) return;
        if (colors.size() == 1) {
            fillRect(x, y, w, h, colors.get(0));
            return;
        }
        if (sink != null) {
            vectorGradient(null, x, y, w, h, colors, type, angle, centerX, centerY, 255);
            return;
        }
        gradient(x, y, w, h, colors, type, angle, centerX, centerY, null, 255);
    }

    /** Like fillGradient, limited to the inside of `path` (HWPUNIT); `opacity` 0..255. */
    public void fillGradientPath(Path path, double x, double y, double w, double h, IntList colors, int type,
            int angle, int centerX, int centerY, int opacity) {
        if (colors.isEmpty() || !(w > 0) || !(h > 0) || opacity <= 0) return;
        if (sink != null) {
            vectorGradient(path, x, y, w, h, colors, type, angle, centerX, centerY, opacity);
            return;
        }
        if (canvas.clipX1() <= canvas.clipX0() || canvas.clipY1() <= canvas.clipY0()) return;
        AlphaMask mask = Rasterizer.fill(path.transformed(scale, 0, 0, scale, 0, 0), Rasterizer.NONZERO,
                canvas.clipX0(), canvas.clipY0(), canvas.clipX1(), canvas.clipY1());
        if (mask.isEmpty()) return;
        IntList ramp = colors.copy();
        if (ramp.size() == 1) {
            ramp.add(ramp.get(0));
        }
        gradient(x, y, w, h, ramp, type, angle, centerX, centerY, mask, opacity);
    }

    private void gradient(double x, double y, double w, double h, IntList colors, int type, int angle, int centerX,
            int centerY, AlphaMask mask, int opacity) {
        double px0 = x * scale;
        double py0 = y * scale;
        double pw = w * scale;
        double ph = h * scale;
        int x0 = Math.max(canvas.clipX0(), (int) Math.floor(px0));
        int y0 = Math.max(canvas.clipY0(), (int) Math.floor(py0));
        int x1 = Math.min(canvas.clipX1(), (int) Math.ceil(px0 + pw));
        int y1 = Math.min(canvas.clipY1(), (int) Math.ceil(py0 + ph));
        double pi = 3.14159265358979323846;
        double rad = (angle % 360 + 360) % 360 * pi / 180.0;
        double dx = Math.sin(rad);
        double dy = -Math.cos(rad);
        double cx = px0 + pw / 2;
        double cy = py0 + ph / 2;
        double half = (Math.abs(dx) * pw + Math.abs(dy) * ph) / 2;
        double ox = cx - dx * half;
        double oy = cy - dy * half;
        double len = Math.max(1e-9, 2 * half);
        double ccx = px0 + pw * Math.max(0, Math.min(100, centerX)) / 100.0;
        double ccy = py0 + ph * Math.max(0, Math.min(100, centerY)) / 100.0;
        double center = type == 1 ? Math.max(0.0, Math.min(1.0, ((ccx - ox) * dx + (ccy - oy) * dy) / len)) : 0;
        double radius = Math.max(1e-9, Math.sqrt(pw * pw + ph * ph) / 2);
        int n = colors.size();
        for (int py = y0; py < y1; py++) {
            for (int px = x0; px < x1; px++) {
                double fx = px + 0.5;
                double fy = py + 0.5;
                int coverage = opacity;
                if (mask != null) {
                    int mx = px - mask.x();
                    int my = py - mask.y();
                    if (mx < 0 || my < 0 || mx >= mask.width() || my >= mask.height()) continue;
                    coverage = mask.get(mx, my) * opacity / 255;
                    if (coverage == 0) continue;
                } else if (fx < px0 || fx > px0 + pw || fy < py0 || fy > py0 + ph) {
                    continue;
                }
                double pos = 0; // 0 = first colour, 1 = last
                if (type == 1) {
                    double t = ((fx - ox) * dx + (fy - oy) * dy) / len;
                    if (t < center) {
                        pos = center > 0 ? (center - t) / center : 0;
                    } else {
                        pos = center < 1 ? (t - center) / (1 - center) : 0;
                    }
                } else {
                    double ex = fx - ccx;
                    double ey = fy - ccy;
                    pos = Math.sqrt(ex * ex + ey * ey) / radius;
                }
                pos = Math.max(0.0, Math.min(1.0, pos)) * (double) (n - 1);
                int i = Math.min(n - 2, (int) pos);
                double f = pos - (double) i;
                int a = colors.get(i);
                int b = colors.get(i + 1);
                MixFn mix = (ca, cb, shift) -> (int) MathUtil.lround(((ca >> shift) & 0xFF) * (1 - f)
                        + ((cb >> shift) & 0xFF) * f);
                canvas.blendPixel(px, py, Bitmap.argb(mix.call(a, b, 24), mix.call(a, b, 16), mix.call(a, b, 8),
                        mix.call(a, b, 0)), coverage);
            }
        }
    }

    /** Fills a path given in HWPUNIT. */
    public void fillPath(Path path, int argb) { fillPath(path, argb, Rasterizer.NONZERO); }

    /** Same with a fill rule (raster.Rasterizer.NONZERO or EVEN_ODD). */
    public void fillPath(Path path, int argb, int fillRule) {
        if (((argb >> 24) & 0xFF) == 0) return;
        if (sink != null) {
            sink.fillPath(path, fillRule, argb);
            return;
        }
        canvas.fillPath(path.transformed(scale, 0, 0, scale, 0, 0), fillRule, argb);
    }

    private void solidLine(double x1, double y1, double x2, double y2, double w, int argb) {
        if (x1 == x2 || y1 == y2) {
            // Axis-aligned: snap to whole pixels so thin borders stay crisp.
            double t = Math.max(1.0, MathUtil.round(w));
            if (y1 == y2) {
                double top = MathUtil.round(y1 - t / 2);
                double a = MathUtil.round(Math.min(x1, x2));
                double b = MathUtil.round(Math.max(x1, x2));
                if (b <= a) {
                    b = a + 1;
                }
                canvas.fillRect(a, top, b - a, t, argb);
            } else {
                double left = MathUtil.round(x1 - t / 2);
                double a = MathUtil.round(Math.min(y1, y2));
                double b = MathUtil.round(Math.max(y1, y2));
                if (b <= a) {
                    b = a + 1;
                }
                canvas.fillRect(left, a, t, b - a, argb);
            }
            return;
        }
        canvas.drawLine(x1, y1, x2, y2, Math.max(1.0, w), argb);
    }

    private void patternLine(double x1, double y1, double x2, double y2, double w, int argb, DoubleList pattern) {
        double dx = x2 - x1;
        double dy = y2 - y1;
        double len = Math.sqrt(dx * dx + dy * dy);
        if (!(len > 0)) return;
        double ux = dx / len;
        double uy = dy / len;
        // [한글] 토막 길이는 실제 선 굵기의 배수로 잰다. 한 주기가 PATTERN_MIN_PERIOD 화소보다 짧으면
        // 1화소 점과 (주기 - 1)화소(최소 1화소) 간격으로 그린다 (C++ Device::patternLine 과 같음).
        double unit = Math.max(1e-6, w);
        double period = 0;
        for (int i = 0; i < pattern.size(); i++) period += pattern.get(i) * unit;
        DoubleList use = pattern;
        if (period < PATTERN_MIN_PERIOD) {
            use = DoubleList.values(1.0, Math.max(1.0, Math.round(period - 1.0)));
            unit = 1.0;
        }
        double pos = 0;
        int k = 0;
        int guard = 0;
        while (pos < len && guard++ < 100000) {
            double seg = use.get(k % use.size()) * unit;
            boolean on = k % 2 == 0;
            double end = Math.min(len, pos + seg);
            if (on && end > pos) {
                solidLine(x1 + ux * pos, y1 + uy * pos, x1 + ux * end, y1 + uy * end, w, argb);
            }
            pos = end;
            k++;
        }
    }

    /** Draws a line `width` HWPUNIT wide (at least one pixel) in one of the LINE_* styles. */
    public void drawLine(double x1, double y1, double x2, double y2, double width, int argb, int type) {
        if (type == LINE_NONE || ((argb >> 24) & 0xFF) == 0) return;
        if (sink != null) {
            vectorLine(x1, y1, x2, y2, width, argb, type);
            return;
        }
        double ax = x1 * scale;
        double ay = y1 * scale;
        double bx = x2 * scale;
        double by = y2 * scale;
        double w = width * scale;
        switch (type) {
            // [한글] 한컴 PDF에서 잰 토막과 간격 (굵기의 배수): 2번 선은 7~7.9와 4.2, 3번 선은 1.3~1.5와 2~2.5.
            // Strokes and gaps measured in Hancom PDFs, in line widths.
            case LINE_DASH:
                patternLine(ax, ay, bx, by, w, argb, DoubleList.values(7.5, 4.2));
                return;
            case LINE_LONG_DASH:
                patternLine(ax, ay, bx, by, w, argb, DoubleList.values(8, 3));
                return;
            case LINE_DOT:
                patternLine(ax, ay, bx, by, w, argb, DoubleList.values(1.3, 2));
                return;
            case LINE_CIRCLE:
                patternLine(ax, ay, bx, by, w, argb, DoubleList.values(1, 1));
                return;
            case LINE_DASH_DOT:
                patternLine(ax, ay, bx, by, w, argb, DoubleList.values(5, 2, 1, 2));
                return;
            case LINE_DASH_DOT_DOT:
                patternLine(ax, ay, bx, by, w, argb, DoubleList.values(5, 2, 1, 2, 1, 2));
                return;
            case LINE_DOUBLE:
            case LINE_THIN_THICK:
            case LINE_THICK_THIN:
            case LINE_THIN_THICK_THIN:
                {
                    // Two (or three) parallel strokes inside the total width.
                    double len = Math.sqrt((bx - ax) * (bx - ax) + (by - ay) * (by - ay));
                    if (!(len > 0)) return;
                    double nx = -(by - ay) / len;
                    double ny = (bx - ax) / len;
                    double total = Math.max(3.0, w);
                    double thin = Math.max(1.0, total / 4);
                    double thick = type == LINE_DOUBLE ? thin : Math.max(1.0, total / 2);
                    double first = type == LINE_THICK_THIN ? thick : thin;
                    double second = type == LINE_THIN_THICK ? thick : thin;
                    double o1 = -total / 2 + first / 2;
                    double o2 = total / 2 - second / 2;
                    solidLine(ax + nx * o1, ay + ny * o1, bx + nx * o1, by + ny * o1, first, argb);
                    solidLine(ax + nx * o2, ay + ny * o2, bx + nx * o2, by + ny * o2, second, argb);
                    if (type == LINE_THIN_THICK_THIN) {
                        solidLine(ax, ay, bx, by, thin, argb);
                    }
                    return;
                }
            default:
                solidLine(ax, ay, bx, by, w, argb);
                return;
        }
    }

    /** Draws the whole bitmap, or the source rectangle (pixels), into the destination box. */
    public void drawImage(Bitmap image, double sx, double sy, double sw, double sh, double x, double y, double w,
            double h) {
        if (sink != null) {
            if (w > 0 && h > 0 && sw > 0 && sh > 0) {
                sink.drawImage(image, sx, sy, sw, sh, x, y, w, h);
            }
            return;
        }
        canvas.drawBitmap(image, sx, sy, sw, sh, x * scale, y * scale, w * scale, h * scale);
    }

    /**
     * Draws one character with its pen at (x, baseline). Size in HWPUNIT. Returns the advance in HWPUNIT.
     * `advance` is the room the layout gives the character (vector output uses it for text
     * copy); 0 when the caller has none.
     */
    public double drawChar(FontSet fonts, int codePoint, double x, double baseline, double size, double scaleX,
            int argb, double advance) {
        double sizePx = size * scale;
        if (sink != null) {
            if (TextPainter.isInvisible(codePoint)) return 0;
            if (fonts.drawsBoxed(codePoint)) {
                int syllable = FontSet.boxedSyllable(codePoint);
                double em = size * scaleX;
                double small = size * TextPainter.BOXED_SCALE;
                double inner = TextPainter.advance(fonts, syllable, small * scale, scaleX) / scale;
                drawChar(fonts, syllable, x + (em - inner) / 2, baseline - size * TextPainter.BOXED_RISE, small,
                        scaleX, argb, 0);
                sink.fillPath(FontSet.inCircle(codePoint) ? TextPainter.circlePath(x, baseline, size, scaleX)
                        : TextPainter.boxPath(x, baseline, size, scaleX), Rasterizer.NONZERO, argb);
                return em;
            }
            // [한글] 글꼴에 없는 기호는 도형으로 그린다.
            if (fonts.drawsShape(codePoint)) {
                sink.fillPath(SymbolShapes.path(codePoint, x, baseline, size, scaleX), Rasterizer.NONZERO, argb);
                return SymbolShapes.width(codePoint) * size / 1000.0 * scaleX;
            }
            int[] glyph = {0};
            int faceIndex = fonts.find(codePoint, glyph);
            FontFace face = fonts.faces().get(faceIndex);
            double adv = face.font().advanceWidth(glyph[0]) * size / face.font().unitsPerEm() * scaleX;
            double bold = face.syntheticBold() ? GlyphCache.syntheticBoldAdvance(sizePx) / scale : 0.0;
            adv += bold;
            if (glyph[0] == 0) return adv; // no font has it: leave its place empty
            // [한글] 자르기 영역에 전혀 안 걸리는 글자(표 조각 밖 등)는 PDF에 넣지 않는다. 넣으면 보이지
            // 않는 글자가 글자 층에 남아 복사·검색할 때 같은 행이 두 번 나온다.
            // Glyphs entirely outside the clip are left out of the PDF (they would stay in its text layer).
            int nc = sinkClips.size();
            if (nc >= 4) {
                double gx1 = x + Math.max(adv, size * 0.3);
                double gy0 = baseline - size * 0.8;
                double gy1 = baseline + size * 0.2;
                if (gx1 <= sinkClips.get(nc - 4) || x >= sinkClips.get(nc - 2) || gy1 <= sinkClips.get(nc - 3)
                        || gy0 >= sinkClips.get(nc - 1)) {
                    return adv;
                }
                // [한글] 글자 높이의 가운데가 자르기 영역 밖이면(반 넘게 잘려 조각만 보이면) 역시 넣지 않는다. 나뉜
                // 표 행에서 다음 조각에 온전히 다시 그려지는 줄의 조각이 글자 층에 한 번 더 남지 않게 한다.
                // A glyph whose vertical middle lies outside the clip (mostly cut away) is left out too.
                double gm = (gy0 + gy1) / 2;
                if (gm <= sinkClips.get(nc - 3) || gm >= sinkClips.get(nc - 1)) return adv;
            }
            // [한글] 글꼴에 없는 작은 삼각형은 큰 삼각형의 폭에 작은 도형으로 그린다 (TextPainter 와 같음). 글자는
            // 보이지 않게 글자 층에 넣어 찾기·복사가 되게 한다.
            int tri = fonts.smallTriangle(codePoint);
            if (tri >= 0) {
                sink.fillPath(TextPainter.smallTrianglePath(tri, x, baseline, size, scaleX, adv), Rasterizer.NONZERO, argb);
                sink.drawTextOnly(face, glyph[0], codePoint, x, baseline, size, scaleX, advance);
                return adv;
            }
            sink.drawGlyph(face, glyph[0], codePoint, x, baseline, size, scaleX, bold, argb, advance);
            int mark = fonts.markOver(codePoint);
            if (mark != 0) {
                Path outline = GlyphCache.glyphPath(face, glyph[0], size, scaleX, x);
                DoubleList b = new DoubleList();
                if (outline.bounds(b)) {
                    double top = baseline + b.get(1);
                    sink.fillPath(TextPainter.markPath(mark, b.get(0), top, b.get(2) - b.get(0), b.get(3) - b.get(1)),
                            Rasterizer.NONZERO, argb);
                }
            }
            return adv;
        }
        double adv = TextPainter.drawCodePoint(canvas, glyphs, fonts, codePoint, x * scale, baseline * scale, sizePx,
                scaleX, argb);
        return adv / scale;
    }

    /**
     * [한글] 글자 모양만 칠한다 (글자 층에는 넣지 않음). 그림자·양각처럼 같은 글자를 겹쳐 그릴 때 쓴다.
     * Fills only the shape of a character, leaving it out of the text layer: for shadows and relief.
     */
    public void fillCharShape(FontSet fonts, int codePoint, double x, double baseline, double size, double scaleX,
            int argb) {
        if (codePoint <= 32 || TextPainter.isInvisible(codePoint) || fonts.drawsBoxed(codePoint)) return;
        if (fonts.drawsShape(codePoint)) {
            fillPath(SymbolShapes.path(codePoint, x, baseline, size, scaleX), argb, Rasterizer.NONZERO);
            return;
        }
        int[] glyph = {0};
        int faceIndex = fonts.find(codePoint, glyph);
        if (glyph[0] == 0) return;
        Path path = GlyphCache.glyphPath(fonts.faces().get(faceIndex), glyph[0], size, scaleX, x);
        fillPath(path.transformed(1, 0, 0, 1, 0, baseline), argb, Rasterizer.NONZERO);
    }

    /**
     * [한글] 외곽선 글자: 속은 희고 둘레만 `width` 굵기의 선으로 그린다. 글자는 글자 층에 남는다.
     * Draws a character as an outline, `width` HWPUNIT thick, with a white inside.
     */
    public void drawCharOutline(FontSet fonts, int codePoint, double x, double baseline, double size, double scaleX,
            int argb, double width, int type, double advance) {
        int[] glyph = {0};
        int faceIndex = codePoint > 32 ? fonts.find(codePoint, glyph) : 0;
        if (glyph[0] == 0 || TextPainter.isInvisible(codePoint) || fonts.drawsBoxed(codePoint)
                || fonts.drawsShape(codePoint)) {
            drawChar(fonts, codePoint, x, baseline, size, scaleX, argb, advance);
            return;
        }
        FontFace face = fonts.faces().get(faceIndex);
        Path path = GlyphCache.glyphPath(face, glyph[0], size, scaleX, x).transformed(1, 0, 0, 1, 0, baseline);
        // [한글] 두 배 굵기로 둘레를 그은 뒤 속을 흰색으로 채운다. 획이 겹치는 자리의 안쪽 선이 남지 않는다.
        // Stroked at twice the width, then filled white: lines where strokes overlap do not show.
        ShapeRenderer.stroke(this, path, width * 2, argb, type);
        fillPath(path, Bitmap.argb(255, 255, 255, 255), Rasterizer.NONZERO);
        if (sink != null) {
            sink.drawTextOnly(face, glyph[0], codePoint, x, baseline, size, scaleX, advance);
        }
    }

    /** Intersects the clip with a rectangle; undo with popClip(). */
    public void pushClip(double x, double y, double w, double h) {
        if (sink != null) {
            sink.pushClip(x, y, w, h, null);
            double x0 = x;
            double y0 = y;
            double x1 = x + w;
            double y1 = y + h;
            int n = sinkClips.size();
            if (n >= 4) {
                x0 = Math.max(x0, sinkClips.get(n - 4));
                y0 = Math.max(y0, sinkClips.get(n - 3));
                x1 = Math.min(x1, sinkClips.get(n - 2));
                y1 = Math.min(y1, sinkClips.get(n - 1));
            }
            sinkClips.add(x0);
            sinkClips.add(y0);
            sinkClips.add(x1);
            sinkClips.add(y1);
            return;
        }
        clips.add(canvas.clipX0());
        clips.add(canvas.clipY0());
        clips.add(canvas.clipX1());
        clips.add(canvas.clipY1());
        int x0 = (int) Math.floor(x * scale);
        int y0 = (int) Math.floor(y * scale);
        int x1 = (int) Math.ceil((x + w) * scale);
        int y1 = (int) Math.ceil((y + h) * scale);
        canvas.setClip(Math.max(x0, canvas.clipX0()), Math.max(y0, canvas.clipY0()), Math.min(x1, canvas.clipX1()),
                Math.min(y1, canvas.clipY1()));
    }

    public void popClip() {
        if (sink != null) {
            sink.popClip();
            if (sinkClips.size() >= 4) sinkClips.resize(sinkClips.size() - 4);
            return;
        }
        if (clips.size() < 4) return;
        int n = clips.size();
        canvas.setClip(clips.get(n - 4), clips.get(n - 3), clips.get(n - 2), clips.get(n - 1));
        clips.resize(n - 4);
    }

    private void vectorLine(double x1, double y1, double x2, double y2, double width, int argb, int type) {
        // Hairlines stay visible: at least one pixel at the device's nominal resolution.
        double w = Math.max(width, 1.0 / scale * 0.5);
        DoubleList dash = new DoubleList();
        // [한글] 토막 길이는 선 굵기의 배수 (한컴 PDF와 같음).
        // Dash lengths in line widths, as in Hancom's PDFs.
        double unit = w;
        PatternFn pattern = (units) -> {
            for (int k = 0; k < units.size(); k++) {
                double u = units.get(k);
                dash.add(u * unit);
            }
        };
        switch (type) {
            case LINE_DASH:
                pattern.call(DoubleList.values(7.5, 4.2));
                break;
            case LINE_LONG_DASH:
                pattern.call(DoubleList.values(8, 3));
                break;
            case LINE_DOT:
                pattern.call(DoubleList.values(1.3, 2));
                break;
            case LINE_CIRCLE:
                pattern.call(DoubleList.values(1, 1));
                break;
            case LINE_DASH_DOT:
                pattern.call(DoubleList.values(5, 2, 1, 2));
                break;
            case LINE_DASH_DOT_DOT:
                pattern.call(DoubleList.values(5, 2, 1, 2, 1, 2));
                break;
            case LINE_DOUBLE:
            case LINE_THIN_THICK:
            case LINE_THICK_THIN:
            case LINE_THIN_THICK_THIN:
                {
                    double len = Math.sqrt((x2 - x1) * (x2 - x1) + (y2 - y1) * (y2 - y1));
                    if (!(len > 0)) return;
                    double nx = -(y2 - y1) / len;
                    double ny = (x2 - x1) / len;
                    double hair = 1.0 / scale;
                    double total = Math.max(3 * hair, w);
                    double thin = Math.max(hair, total / 4);
                    double thick = type == LINE_DOUBLE ? thin : Math.max(hair, total / 2);
                    double first = type == LINE_THICK_THIN ? thick : thin;
                    double second = type == LINE_THIN_THICK ? thick : thin;
                    double o1 = -total / 2 + first / 2;
                    double o2 = total / 2 - second / 2;
                    sink.strokeLine(x1 + nx * o1, y1 + ny * o1, x2 + nx * o1, y2 + ny * o1, first, argb, dash);
                    sink.strokeLine(x1 + nx * o2, y1 + ny * o2, x2 + nx * o2, y2 + ny * o2, second, argb, dash);
                    if (type == LINE_THIN_THICK_THIN) {
                        sink.strokeLine(x1, y1, x2, y2, thin, argb, dash);
                    }
                    return;
                }
            default:
                break;
        }
        sink.strokeLine(x1, y1, x2, y2, w, argb, dash);
    }

    private void vectorGradient(Path path, double x, double y, double w, double h, IntList colors, int type,
            int angle, int centerX, int centerY, int opacity) {
        // PDF shadings do not match Hancom's colour ramps: draw the gradient as a picture at the
        // device's nominal resolution (at most 2000 pixels a side).
        DoubleList box = DoubleList.values(x, y, x + w, y + h);
        if (path != null && !path.bounds(box)) return;
        double bw = box.get(2) - box.get(0);
        double bh = box.get(3) - box.get(1);
        if (!(bw > 0) || !(bh > 0)) return;
        double s = Math.min(scale, 2000.0 / Math.max(bw, bh));
        int pw = Math.max(1, (int) Math.ceil(bw * s));
        int ph = Math.max(1, (int) Math.ceil(bh * s));
        Bitmap bmp = new Bitmap(pw, ph, 0);
        Device tmp = new Device(bmp, glyphs, s * HWPUNIT_PER_INCH);
        if (path != null) {
            Path local = path.transformed(1, 0, 0, 1, -box.get(0), -box.get(1));
            tmp.fillGradientPath(local, x - box.get(0), y - box.get(1), w, h, colors, type, angle, centerX, centerY,
                    opacity);
        } else {
            tmp.fillGradient(0, 0, w, h, colors, type, angle, centerX, centerY);
        }
        sink.drawImage(bmp, 0, 0, pw, ph, box.get(0), box.get(1), pw / s, ph / s);
    }
}
