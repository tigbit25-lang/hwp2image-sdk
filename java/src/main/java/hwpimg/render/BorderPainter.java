// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.render;

import hwpimg.model.BorderFill;
import hwpimg.model.BorderLine;
import hwpimg.raster.Bitmap;
import hwpimg.util.IntList;
import hwpimg.util.MathUtil;

/**
 * [한글] 테두리와 배경 칠하기.
 *
 * Paints a BorderFill: background (solid colour or picture) and the four
 * border lines of a box.
 */
public final class BorderPainter {
    private static final double HWPUNIT_PER_PIXEL = 75.0; // images without a size of their own: 96 dpi
    private static final int MAX_TILES = 400; // per direction
    private static final double HATCH_GAP = 425; // HWPUNIT between hatch lines (about 1.5 mm)
    private static final int MAX_HATCH_LINES = 2000;

    private interface LinesFn {
        void call(double dx, double dy);
    }

    private interface ClampFn {
        int call(double v);
    }

    private static int withOpacity(int argb, int opacity) {
        return Bitmap.argb(opacity, (argb >> 16) & 0xFF, (argb >> 8) & 0xFF, argb & 0xFF);
    }

    /**
     * A copy of a picture with brightness and contrast (percent) and an effect (1 grey,
     * 2 black and white) applied.
     * Hatch lines of a pattern fill (BorderFill.patternType) over the box.
     */
    public static void hatch(Device dev, int type, int argb, double x, double y, double w, double h) {
        if (w <= 0 || h <= 0) return;
        double lineWidth = 1.0 / dev.scale(); // one device pixel
        dev.pushClip(x, y, w, h);
        LinesFn lines = (dx, dy) -> {
            // Lines along (dx, dy) spaced HATCH_GAP apart across the box.
            double nx = -dy;
            double ny = dx;
            double lo = Math.min(Math.min(0.0, w * nx), Math.min(h * ny, w * nx + h * ny));
            double hi = Math.max(Math.max(0.0, w * nx), Math.max(h * ny, w * nx + h * ny));
            double len = w + h;
            int count = 0;
            for (double d = Math.ceil(lo / HATCH_GAP) * HATCH_GAP; d <= hi && count < MAX_HATCH_LINES; d += HATCH_GAP,
                    count++) {
                double cx = x + nx * d;
                double cy = y + ny * d;
                dev.drawLine(cx - dx * len, cy - dy * len, cx + dx * len, cy + dy * len, lineWidth, argb,
                        Device.LINE_SOLID);
            }
        };
        double r = Math.sqrt(0.5);
        if (type == 0 || type == 4) {
            lines.call(1, 0);
        }
        if (type == 1 || type == 4) {
            lines.call(0, 1);
        }
        if (type == 2 || type == 5) {
            lines.call(r, r);
        }
        if (type == 3 || type == 5) {
            lines.call(r, -r);
        }
        dev.popClip();
    }

    public static void fill(RenderContext ctx, Device dev, BorderFill bf, double x, double y, double w, double h) {
        if ((bf.fillType & 0x1) != 0) {
            int opacity = 255 - Math.max(0, Math.min(255, bf.alpha));
            if (bf.backgroundColor != -1) {
                dev.fillRect(x, y, w, h, withOpacity(RenderContext.colorRef(bf.backgroundColor), opacity));
            }
            if (bf.patternType >= 0 && bf.patternType <= 5 && bf.patternColor != -1) {
                hatch(dev, bf.patternType, withOpacity(RenderContext.colorRef(bf.patternColor), opacity), x, y, w, h);
            }
        }
        if ((bf.fillType & 0x4) != 0 && bf.gradientColors.size() >= 2) {
            IntList colors = new IntList();
            for (int k = 0; k < bf.gradientColors.size(); k++) {
                int c = bf.gradientColors.get(k);
                colors.add(RenderContext.colorRef(c));
            }
            dev.fillGradient(x, y, w, h, colors, bf.gradientType, bf.gradientAngle, bf.gradientCenterX,
                    bf.gradientCenterY);
        }
        if ((bf.fillType & 0x2) != 0 && bf.imageBinDataId > 0) {
            Bitmap img = ctx.image(bf.imageBinDataId);
            if (img != null && (bf.imageBrightness != 0 || bf.imageContrast != 0 || bf.imageEffect != 0)) {
                Bitmap adjusted = adjust(img, bf.imageBrightness, bf.imageContrast, bf.imageEffect);
                drawImageFill(dev, adjusted, bf.imageMode, x, y, w, h);
            } else if (img != null) {
                drawImageFill(dev, img, bf.imageMode, x, y, w, h);
            }
        }
    }

    public static Bitmap adjust(Bitmap img, int brightness, int contrast, int effect) {
        Bitmap out = new Bitmap(img.width(), img.height(), 0);
        double scale = (100.0 + Math.max(-100, Math.min(100, contrast))) / 100.0;
        double shift = Math.max(-100, Math.min(100, brightness)) * 1.28;
        ClampFn clamp = v -> (int) Math.max(0.0, Math.min(255.0, MathUtil.round(v)));
        IntList src = img.pixels();
        IntList dst = out.editPixels();
        for (int i = 0; i < src.size(); i++) {
            int p = src.get(i);
            int a = (p >> 24) & 0xFF;
            double[] c = {(double) ((p >> 16) & 0xFF), (double) ((p >> 8) & 0xFF), (double) (p & 0xFF)};
            if (effect == 1 || effect == 2) {
                double grey = 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2];
                if (effect == 2) {
                    grey = grey >= 128 ? 255 : 0;
                }
                c[0] = c[1] = c[2] = grey;
            }
            for (int k = 0; k < c.length; k++) {
                c[k] = (c[k] - 128) * scale + 128 + shift;
            }
            dst.set(i, Bitmap.argb(a, clamp.call(c[0]), clamp.call(c[1]), clamp.call(c[2])));
        }
        return out;
    }

    /** Draws a picture into a box the way a fill places it (BorderFill.imageMode). */
    public static void drawImageFill(Device dev, Bitmap img, int mode, double x, double y, double w, double h) {
        double iw = img.width() * HWPUNIT_PER_PIXEL;
        double ih = img.height() * HWPUNIT_PER_PIXEL;
        if (mode == 5 || iw <= 0 || ih <= 0 || mode < 0 || mode > 15) {
            dev.drawImage(img, 0, 0, img.width(), img.height(), x, y, w, h);
            return;
        }
        dev.pushClip(x, y, w, h);
        if (mode == 15) {
            double s = Math.min(w / iw, h / ih);
            dev.drawImage(img, 0, 0, img.width(), img.height(), x + (w - iw * s) / 2, y + (h - ih * s) / 2, iw * s,
                    ih * s);
        } else if (mode <= 4) {
            // Tiles from the top-left corner, over the whole box or along one edge.
            double y0 = mode == 2 ? y + h - ih : y;
            double x0 = mode == 4 ? x + w - iw : x;
            int nx = mode == 3 || mode == 4 ? 1 : (int) Math.ceil(w / iw);
            int ny = mode == 1 || mode == 2 ? 1 : (int) Math.ceil(h / ih);
            for (int j = 0; j < ny && j < MAX_TILES; j++) {
                for (int i = 0; i < nx && i < MAX_TILES; i++) {
                    dev.drawImage(img, 0, 0, img.width(), img.height(), x0 + i * iw, y0 + j * ih, iw, ih);
                }
            }
        } else {
            // [한글] 원래 크기가 상자보다 큰 쪽은 상자 크기로 줄인다 (m043 보기 상자의 한컴 2024 PDF).
            // A side larger than the box is reduced to the box.
            iw = Math.min(iw, w);
            ih = Math.min(ih, h);
            // Original size: 6-8 centred horizontally, 9-11 left, 12-14 right; centre, top, bottom.
            int col = mode <= 8 ? 1 : mode <= 11 ? 0 : 2;
            int row = (mode - 6) % 3; // 0 centre, 1 top, 2 bottom
            double px = col == 0 ? x : col == 1 ? x + (w - iw) / 2 : x + w - iw;
            double py = row == 1 ? y : row == 0 ? y + (h - ih) / 2 : y + h - ih;
            dev.drawImage(img, 0, 0, img.width(), img.height(), px, py, iw, ih);
        }
        dev.popClip();
    }

    /** Draws one border line from (x1, y1) to (x2, y2). */
    public static void line(Device dev, BorderLine line, double x1, double y1, double x2, double y2) {
        if (line.type == 0) return;
        int color = RenderContext.colorRef(line.color);
        if (line.color == -1) return;
        dev.drawLine(x1, y1, x2, y2, Device.borderWidth(line.width), color, line.type);
    }

    // [한글] 테두리 선 하나가 같은지 (선이 없으면 굵기·색은 보지 않는다).
    private static boolean sameLine(BorderLine a, BorderLine b) {
        if (a.type == 0 || b.type == 0) return a.type == b.type;
        return a.type == b.type && a.width == b.width && a.color == b.color;
    }

    // [한글] 실제로 칠해지는 단색 배경 (색이 없음(0xFFFFFFFF)이거나 단색 비트가 없으면 -1).
    private static long effectiveSolid(BorderFill f) {
        if ((f.fillType & 1) == 0 || f.backgroundColor == -1) return -1;
        return f.backgroundColor & 0xFFFFFFFFL;
    }

    /**
     * [한글] 두 테두리/배경이 보기에 같은지 (네 선과 실제로 칠해지는 단색 배경·무늬가 같음).
     * 그림·그러데이션 배경이 있으면 같은 것으로 보지 않는다.
     */
    public static boolean sameLook(BorderFill a, BorderFill b) {
        if ((a.fillType & ~1L) != 0 || (b.fillType & ~1L) != 0) return false;
        if (!sameLine(a.left, b.left) || !sameLine(a.right, b.right) || !sameLine(a.top, b.top)
                || !sameLine(a.bottom, b.bottom)) {
            return false;
        }
        if (effectiveSolid(a) != effectiveSolid(b)) return false;
        int pa = (a.fillType & 1) != 0 ? a.patternType : -1;
        int pb = (b.fillType & 1) != 0 ? b.patternType : -1;
        return pa == pb && (pa < 0 || a.patternColor == b.patternColor);
    }

    /** Draws all four borders of a box. */
    public static void borders(Device dev, BorderFill bf, double x, double y, double w, double h) {
        // [한글] 한컴 2024는 위·아래 가로선의 양 끝을 왼쪽·오른쪽 세로선 굵기의 절반만큼 늘려 모서리를 채운다
        // (세로선이 없음이어도 그 굵기 값으로). 세로선은 늘리지 않는다.
        double el = Device.borderWidth(bf.left.width) / 2;
        double er = Device.borderWidth(bf.right.width) / 2;
        line(dev, bf.top, x - el, y, x + w + er, y);
        line(dev, bf.bottom, x - el, y + h, x + w + er, y + h);
        line(dev, bf.left, x, y, x, y + h);
        line(dev, bf.right, x + w, y, x + w, y + h);
        // Diagonals (attr bits 2-4 slash, 5-7 backslash).
        if (((bf.attr >> 2) & 0x7) != 0) {
            line(dev, bf.diagonal, x, y + h, x + w, y);
        }
        if (((bf.attr >> 5) & 0x7) != 0) {
            line(dev, bf.diagonal, x, y, x + w, y + h);
        }
    }

    private BorderPainter() {}
}
