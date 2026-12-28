// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.raster;

/**
 * [한글] 비트맵에 선/도형/그림을 그린다.
 *
 * Drawing surface over a Bitmap: fills paths, rectangles, lines and coverage
 * masks with a solid ARGB colour using source-over compositing.
 */
public final class Canvas {
    private Bitmap target;
    private int clipX0;
    private int clipY0;
    private int clipX1;
    private int clipY1;

    public Bitmap bitmap() { return target; }
    public int width() { return target.width(); }
    public int height() { return target.height(); }
    public int clipX0() { return clipX0; }
    public int clipY0() { return clipY0; }
    public int clipX1() { return clipX1; }
    public int clipY1() { return clipY1; }

    public Canvas(Bitmap target) {
        this.target = target;
        clipX0 = 0;
        clipY0 = 0;
        clipX1 = target.width();
        clipY1 = target.height();
    }

    /** Restricts drawing to [x0, x1) x [y0, y1) (intersected with the bitmap). */
    public void setClip(int x0, int y0, int x1, int y1) {
        clipX0 = Math.max(0, x0);
        clipY0 = Math.max(0, y0);
        clipX1 = Math.min(target.width(), x1);
        clipY1 = Math.min(target.height(), y1);
    }

    public void resetClip() { setClip(0, 0, target.width(), target.height()); }

    public void fillPath(Path path, int fillRule, int argb) {
        if (clipX1 <= clipX0 || clipY1 <= clipY0) return;
        AlphaMask mask = Rasterizer.fill(path, fillRule, clipX0, clipY0, clipX1, clipY1);
        fillMask(mask, argb);
    }

    public void fillRect(double x, double y, double w, double h, int argb) {
        if (!(w > 0) || !(h > 0)) return;
        Path p = new Path();
        p.addRect(x, y, w, h);
        fillPath(p, Rasterizer.NONZERO, argb);
    }

    /** Straight line of the given width with butt ends. */
    public void drawLine(double x0, double y0, double x1, double y1, double width, int argb) {
        double dx = x1 - x0;
        double dy = y1 - y0;
        double len = Math.sqrt(dx * dx + dy * dy);
        if (!(len > 0) || !(width > 0)) return;
        double nx = -dy / len * width / 2;
        double ny = dx / len * width / 2;
        Path p = new Path();
        p.moveTo(x0 + nx, y0 + ny);
        p.lineTo(x1 + nx, y1 + ny);
        p.lineTo(x1 - nx, y1 - ny);
        p.lineTo(x0 - nx, y0 - ny);
        p.close();
        fillPath(p, Rasterizer.NONZERO, argb);
    }

    /** Composites `argb` through the coverage mask placed at mask.x(), mask.y(). */
    public void fillMask(AlphaMask mask, int argb) { fillMaskAt(mask, 0, 0, argb); }

    /** Same, with the mask shifted by (offsetX, offsetY). */
    public void fillMaskAt(AlphaMask mask, int offsetX, int offsetY, int argb) {
        if (mask.isEmpty()) return;
        int baseX = mask.x() + offsetX;
        int baseY = mask.y() + offsetY;
        int my0 = Math.max(0, clipY0 - baseY);
        int my1 = Math.min(mask.height(), clipY1 - baseY);
        int mx0 = Math.max(0, clipX0 - baseX);
        int mx1 = Math.min(mask.width(), clipX1 - baseX);
        if (mx0 >= mx1 || my0 >= my1) return;
        int[] px = target.editPixels().a;
        int width = target.width();
        for (int my = my0; my < my1; my++) {
            int row = (baseY + my) * width + baseX;
            for (int mx = mx0; mx < mx1; mx++) {
                int cov = mask.get(mx, my);
                if (cov != 0) {
                    px[row + mx] = blend(px[row + mx], argb, cov);
                }
            }
        }
    }

    /** Blends one pixel: coverage 0..255 scales the colour's alpha. Ignores the clip. */
    public void blendPixel(int x, int y, int argb, int coverage) {
        target.set(x, y, blend(target.get(x, y), argb, coverage));
    }

    /** `argb` over the background colour d, its alpha scaled by coverage (0..255). */
    private static int blend(int d, int argb, int coverage) {
        int sa = ((argb >> 24) & 0xFF) * coverage; // 0..255*255
        if (sa == 0) return d;
        int sr = (argb >> 16) & 0xFF;
        int sg = (argb >> 8) & 0xFF;
        int sb = argb & 0xFF;
        if (sa == 255 * 255) return 0xFF000000 | (argb & 0xFFFFFF);
        int da = (d >> 24) & 0xFF;
        int dr = (d >> 16) & 0xFF;
        int dg = (d >> 8) & 0xFF;
        int db = d & 0xFF;
        if (da == 255) {
            // Opaque background (nearly every pixel of a page): the total weight is always 255*255.
            final int one = 255 * 255;
            int rest = one - sa;
            int r = (sr * sa + dr * rest + one / 2) / one;
            int g = (sg * sa + dg * rest + one / 2) / one;
            int b = (sb * sa + db * rest + one / 2) / one;
            return 0xFF000000 | (r << 16) | (g << 8) | b;
        }
        // Straight-alpha source-over, in units of 1/(255*255).
        int srcA = sa; // alpha_s * 65025
        int dstA = da * (255 * 255 - sa) / 255; // alpha_d * (1 - alpha_s) * 65025
        int outA = srcA + dstA;
        if (outA <= 0) return d;
        int r = (sr * srcA + dr * dstA + outA / 2) / outA;
        int g = (sg * srcA + dg * dstA + outA / 2) / outA;
        int b = (sb * srcA + db * dstA + outA / 2) / outA;
        int a = (outA + 127) / 255;
        if (a > 255) {
            a = 255;
        }
        return Bitmap.argb(a, r, g, b);
    }

    /**
     * Draws src[sx, sy, sw, sh] (source pixels) scaled into the destination
     * rectangle (device pixels): bilinear when enlarging, box filter when reducing.
     */
    public void drawBitmap(Bitmap src, double sx, double sy, double sw, double sh, double dx, double dy, double dw,
            double dh) {
        if (!(sw > 0) || !(sh > 0) || !(dw > 0) || !(dh > 0)) return;
        int x0 = Math.max(clipX0, (int) Math.floor(dx));
        int y0 = Math.max(clipY0, (int) Math.floor(dy));
        int x1 = Math.min(clipX1, (int) Math.ceil(dx + dw));
        int y1 = Math.min(clipY1, (int) Math.ceil(dy + dh));
        if (x1 <= x0 || y1 <= y0) return;
        double kx = sw / dw; // source pixels per destination pixel
        double ky = sh / dh;
        int sw0 = src.width();
        int sh0 = src.height();
        boolean shrink = kx > 1.0 || ky > 1.0;
        // Box filter over the source footprint (sampled on a grid of at most 8 x 8).
        int nx = Math.min(8, Math.max(1, (int) Math.ceil(kx)));
        int ny = Math.min(8, Math.max(1, (int) Math.ceil(ky)));
        // [한글] 줄일 때 읽을 원본 열은 모든 행에서 같으므로 한 번만 계산해 둔다.
        int[] columns = new int[shrink ? (x1 - x0) * nx : 0];
        for (int k = 0; k < columns.length; k++) {
            double px = sx + (x0 + k / nx + 0.5 - dx) * kx + ((k % nx + 0.5) / nx - 0.5) * kx;
            columns[k] = Math.min(sw0 - 1, Math.max(0, (int) Math.floor(px)));
        }
        int[] lines = new int[ny];
        int[] pixels = src.pixels().a;
        for (int y = y0; y < y1; y++) {
            // Vertical coverage of this destination row by the destination rectangle (edges anti-aliased).
            double covY = Math.min((double) (y + 1), dy + dh) - Math.max((double) y, dy);
            if (covY <= 0) continue;
            double syc = sy + (y + 0.5 - dy) * ky; // source y at the pixel centre
            for (int j = 0; j < ny && shrink; j++) {
                double py = syc + ((j + 0.5) / ny - 0.5) * ky;
                lines[j] = Math.min(sh0 - 1, Math.max(0, (int) Math.floor(py))) * sw0;
            }
            for (int x = x0; x < x1; x++) {
                double covX = Math.min((double) (x + 1), dx + dw) - Math.max((double) x, dx);
                if (covX <= 0) continue;
                double sxc = sx + (x + 0.5 - dx) * kx;
                double a = 0;
                double r = 0;
                double g = 0;
                double b = 0;
                double wsum = 0;
                if (shrink) {
                    int sumA = 0; // at most 64 * 255 * 255 each
                    int sumR = 0;
                    int sumG = 0;
                    int sumB = 0;
                    int column = (x - x0) * nx;
                    for (int j = 0; j < ny; j++) {
                        for (int i = column; i < column + nx; i++) {
                            int p = pixels[lines[j] + columns[i]];
                            int pa = (p >> 24) & 0xFF;
                            sumA += pa;
                            sumR += pa * ((p >> 16) & 0xFF);
                            sumG += pa * ((p >> 8) & 0xFF);
                            sumB += pa * (p & 0xFF);
                        }
                    }
                    a = sumA;
                    r = sumR;
                    g = sumG;
                    b = sumB;
                    wsum = nx * ny;
                } else {
                    double fx = sxc - 0.5;
                    double fy = syc - 0.5;
                    int ix = (int) Math.floor(fx);
                    int iy = (int) Math.floor(fy);
                    double tx = fx - ix;
                    double ty = fy - iy;
                    for (int j = 0; j < 2; j++) {
                        for (int i = 0; i < 2; i++) {
                            double w = (i == 0 ? 1 - tx : tx) * (j == 0 ? 1 - ty : ty);
                            if (w <= 0) continue;
                            int cx = Math.min(sw0 - 1, Math.max(0, ix + i));
                            int cy = Math.min(sh0 - 1, Math.max(0, iy + j));
                            int p = src.get(cx, cy);
                            double pa = ((p >> 24) & 0xFF) * w;
                            a += pa;
                            r += pa * ((p >> 16) & 0xFF);
                            g += pa * ((p >> 8) & 0xFF);
                            b += pa * (p & 0xFF);
                            wsum += w;
                        }
                    }
                }
                if (a <= 0 || wsum <= 0) continue;
                int outA = (int) (a / wsum + 0.5);
                int color = Bitmap.argb(255, (int) (r / a + 0.5), (int) (g / a + 0.5), (int) (b / a + 0.5));
                int coverage = (int) (outA * Math.min(1.0, covX) * Math.min(1.0, covY) + 0.5);
                if (coverage > 0) {
                    blendPixel(x, y, color, coverage);
                }
            }
        }
    }
}
