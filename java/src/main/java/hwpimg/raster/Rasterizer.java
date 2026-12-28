// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.raster;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.util.DoubleList;
import hwpimg.util.FloatList;
import hwpimg.util.IntList;

/**
 * [한글] 경로를 안티에일리어싱으로 칠한다.
 *
 * Anti-aliased scanline rasterizer. Curves are flattened into line segments;
 * each segment adds its exact signed area to an accumulation buffer, and a
 * running sum along every row yields the coverage of each pixel (the
 * "signed area accumulation" technique also used by font-rs). Works for any
 * path, including overlapping contours.
 */
public final class Rasterizer {
    public static final int NONZERO = 0;
    public static final int EVEN_ODD = 1;
    /** Largest mask the rasterizer allocates (pixels). */
    public static final long MAX_MASK_PIXELS = 64L * 1024 * 1024;

    // Maximum distance (pixels) between a curve and its flattened polyline.
    private static final double FLATTEN_TOLERANCE = 0.1;
    private static final int MAX_CURVE_SEGMENTS = 256;

    private int originX;
    private int originY;
    private int width;
    private int height;
    private int stride;
    private FloatList acc = new FloatList();

    /**
     * Fills `path` (device pixel coordinates) clipped to [clipX0, clipX1) x [clipY0, clipY1).
     * Returns an empty mask when nothing is visible.
     */
    public static AlphaMask fill(Path path, int fillRule, int clipX0, int clipY0, int clipX1, int clipY1) {
        DoubleList b = new DoubleList();
        if (!path.bounds(b)) return new AlphaMask();
        for (int k = 0; k < b.size(); k++) {
            double v = b.get(k);
            if (!Double.isFinite(v)) return new AlphaMask();
        }
        double fx0 = Math.max(Math.floor(b.get(0)), (double) clipX0);
        double fy0 = Math.max(Math.floor(b.get(1)), (double) clipY0);
        double fx1 = Math.min(Math.ceil(b.get(2)), (double) clipX1);
        double fy1 = Math.min(Math.ceil(b.get(3)), (double) clipY1);
        if (fx1 <= fx0 || fy1 <= fy0) return new AlphaMask();
        int x0 = (int) fx0;
        int y0 = (int) fy0;
        int w = (int) fx1 - x0;
        int h = (int) fy1 - y0;
        if ((long) (w + 2) * h > MAX_MASK_PIXELS) {
            throw new HwpException(ErrorCode.INVALID_ARGUMENT, "Shape too large to rasterize");
        }
        Rasterizer r = new Rasterizer(x0, y0, w, h);
        r.addPath(path);
        return r.toMask(fillRule);
    }

    private Rasterizer(int originX, int originY, int width, int height) {
        this.originX = originX;
        this.originY = originY;
        this.width = width;
        this.height = height;
        stride = width + 2;
        acc = new FloatList((width + 2) * height, 0.0f);
    }

    private void addPath(Path path) {
        IntList verbs = path.verbs();
        DoubleList c = path.coords();
        int ci = 0;
        double startX = 0;
        double startY = 0;
        double curX = 0;
        double curY = 0;
        boolean open = false;
        for (int k = 0; k < verbs.size(); k++) {
            int verb = verbs.get(k);
            if (verb == Path.MOVE) {
                if (open) {
                    line(curX, curY, startX, startY);
                }
                startX = curX = c.get(ci) - originX;
                startY = curY = c.get(ci + 1) - originY;
                ci += 2;
                open = true;
            } else if (verb == Path.LINE) {
                double x = c.get(ci) - originX;
                double y = c.get(ci + 1) - originY;
                line(curX, curY, x, y);
                curX = x;
                curY = y;
                ci += 2;
            } else if (verb == Path.QUAD) {
                double x = c.get(ci + 2) - originX;
                double y = c.get(ci + 3) - originY;
                quad(curX, curY, c.get(ci) - originX, c.get(ci + 1) - originY, x, y);
                curX = x;
                curY = y;
                ci += 4;
            } else if (verb == Path.CUBIC) {
                double x = c.get(ci + 4) - originX;
                double y = c.get(ci + 5) - originY;
                cubic(curX, curY, c.get(ci) - originX, c.get(ci + 1) - originY, c.get(ci + 2) - originX, c.get(ci + 3)
                        - originY, x, y);
                curX = x;
                curY = y;
                ci += 6;
            } else { // CLOSE
                if (open) {
                    line(curX, curY, startX, startY);
                }
                curX = startX;
                curY = startY;
                open = false;
            }
        }
        if (open) {
            line(curX, curY, startX, startY);
        }
    }

    private void quad(double x0, double y0, double cx, double cy, double x1, double y1) {
        double ddx = x0 - 2 * cx + x1;
        double ddy = y0 - 2 * cy + y1;
        double dd = Math.sqrt(ddx * ddx + ddy * ddy);
        int n = (int) Math.ceil(Math.sqrt(dd / (8 * FLATTEN_TOLERANCE)));
        n = Math.max(1, Math.min(n, MAX_CURVE_SEGMENTS));
        double px = x0;
        double py = y0;
        for (int i = 1; i <= n; i++) {
            double t = (double) i / n;
            double mt = 1 - t;
            double x = mt * mt * x0 + 2 * mt * t * cx + t * t * x1;
            double y = mt * mt * y0 + 2 * mt * t * cy + t * t * y1;
            line(px, py, x, y);
            px = x;
            py = y;
        }
    }

    private void cubic(double x0, double y0, double c1x, double c1y, double c2x, double c2y, double x1, double y1) {
        double ax = x0 - 2 * c1x + c2x;
        double ay = y0 - 2 * c1y + c2y;
        double bx = c1x - 2 * c2x + x1;
        double by = c1y - 2 * c2y + y1;
        double dd = Math.max(Math.sqrt(ax * ax + ay * ay), Math.sqrt(bx * bx + by * by));
        int n = (int) Math.ceil(Math.sqrt(3 * dd / (4 * FLATTEN_TOLERANCE)));
        n = Math.max(1, Math.min(n, MAX_CURVE_SEGMENTS));
        double px = x0;
        double py = y0;
        for (int i = 1; i <= n; i++) {
            double t = (double) i / n;
            double mt = 1 - t;
            double x = mt * mt * mt * x0 + 3 * mt * mt * t * c1x + 3 * mt * t * t * c2x + t * t * t * x1;
            double y = mt * mt * mt * y0 + 3 * mt * mt * t * c1y + 3 * mt * t * t * c2y + t * t * t * y1;
            line(px, py, x, y);
            px = x;
            py = y;
        }
    }

    // Adds the signed area of the segment to the accumulation buffer. Coordinates
    // are relative to the mask origin. x is clamped to [0, width]: area left of the
    // mask still enters the running sum at column 0, which keeps fills correct.
    private void line(double ax, double ay, double bx, double by) {
        if (ay == by) return;
        double dir = 0;
        double x0 = 0;
        double y0 = 0;
        double x1 = 0;
        double y1 = 0;
        if (ay < by) {
            dir = 1.0;
            x0 = ax;
            y0 = ay;
            x1 = bx;
            y1 = by;
        } else {
            dir = -1.0;
            x0 = bx;
            y0 = by;
            x1 = ax;
            y1 = ay;
        }
        if (y1 <= 0 || y0 >= height) return;
        double dxdy = (x1 - x0) / (y1 - y0);
        double x = x0;
        if (y0 < 0) {
            x -= y0 * dxdy;
            y0 = 0;
        }
        double yEnd = Math.min(y1, (double) height);
        int yStart = (int) y0;
        int yStop = (int) Math.ceil(yEnd);
        double maxX = (double) width;
        for (int y = yStart; y < yStop; y++) {
            int row = y * stride;
            double dy = Math.min((double) (y + 1), yEnd) - Math.max((double) y, y0);
            double xNext = x + dxdy * dy;
            double d = dy * dir;
            double xa = Math.max(0.0, Math.min(maxX, Math.min(x, xNext)));
            double xb = Math.max(0.0, Math.min(maxX, Math.max(x, xNext)));
            int xai = (int) xa; // xa and xb are never negative: truncation is floor
            double xaFloor = xai;
            int xbi = (int) xb;
            if (xbi < xb) {
                xbi++;
            }
            double xbCeil = xbi;
            if (xbi <= xai + 1) {
                double xmf = 0.5 * (xa + xb) - xaFloor;
                acc.a[row + xai] += (float) (d - d * xmf);
                acc.a[row + xai + 1] += (float) (d * xmf);
            } else {
                double s = 1.0 / (xb - xa);
                double xaf = xa - xaFloor;
                double a0 = 0.5 * s * (1.0 - xaf) * (1.0 - xaf);
                double xbf = xb - xbCeil + 1.0;
                double am = 0.5 * s * xbf * xbf;
                acc.a[row + xai] += (float) (d * a0);
                if (xbi == xai + 2) {
                    acc.a[row + xai + 1] += (float) (d * (1.0 - a0 - am));
                } else {
                    double a1 = s * (1.5 - xaf);
                    acc.a[row + xai + 1] += (float) (d * (a1 - a0));
                    for (int xi = xai + 2; xi < xbi - 1; xi++) {
                        acc.a[row + xi] += (float) (d * s);
                    }
                    double a2 = a1 + (xbi - xai - 3) * s;
                    acc.a[row + xbi - 1] += (float) (d * (1.0 - a2 - am));
                }
                acc.a[row + xbi] += (float) (d * am);
            }
            x = xNext;
        }
    }

    private AlphaMask toMask(int fillRule) {
        AlphaMask mask = new AlphaMask(originX, originY, width, height);
        for (int y = 0; y < height; y++) {
            int row = y * stride;
            double sum = 0;
            for (int x = 0; x < width; x++) {
                sum += acc.get(row + x);
                double cov = Math.abs(sum);
                if (fillRule == EVEN_ODD) {
                    cov = cov % 2.0;
                    if (cov > 1.0) {
                        cov = 2.0 - cov;
                    }
                } else if (cov > 1.0) {
                    cov = 1.0;
                }
                mask.set(x, y, (int) (cov * 255.0 + 0.5));
            }
        }
        return mask;
    }
}
