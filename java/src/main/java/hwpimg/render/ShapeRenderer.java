// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.render;

import hwpimg.model.BorderFill;
import hwpimg.model.ShapeGeometry;
import hwpimg.raster.Bitmap;
import hwpimg.raster.Path;
import hwpimg.util.DoubleList;
import hwpimg.util.IntList;

/**
 * [한글] 선, 사각형, 타원, 다각형, 곡선을 그린다.
 *
 * Draws drawing objects (line, rectangle, ellipse, arc, polygon, curve):
 * builds the outline in the shape's own coordinates, maps it onto the page
 * and paints the fill and the outline.
 */
public final class ShapeRenderer {
    private static final double KAPPA = 0.5522847498; // cubic Bezier approximation of a quarter circle
    private static final double PI = 3.14159265358979323846;
    private static final double DEFAULT_LINE_WIDTH = 28; // 0.1 mm when a line has no width
    // smallest arrowhead unit (Hancom draws heads for hairlines at this size)
    private static final double MIN_ARROW_UNIT = 288;
    private static final int CURVE_STEPS = 16;
    private static final int ARC_STEPS = 48;

    private interface DirectionFn {
        boolean call(int end, boolean forward, double[] dx, double[] dy);
    }

    private interface PxFn {
        double call(double along, double perp);
    }

    private static void addEllipse(Path p, double x, double y, double w, double h) {
        double rx = w / 2;
        double ry = h / 2;
        double cx = x + rx;
        double cy = y + ry;
        double kx = rx * KAPPA;
        double ky = ry * KAPPA;
        p.moveTo(cx + rx, cy);
        p.cubicTo(cx + rx, cy + ky, cx + kx, cy + ry, cx, cy + ry);
        p.cubicTo(cx - kx, cy + ry, cx - rx, cy + ky, cx - rx, cy);
        p.cubicTo(cx - rx, cy - ky, cx - kx, cy - ry, cx, cy - ry);
        p.cubicTo(cx + kx, cy - ry, cx + rx, cy - ky, cx + rx, cy);
        p.close();
    }

    // [한글] 모서리를 가로 rx, 세로 ry 반지름의 타원 호로 깎은 사각형 (C++ addRoundRect 와 같음).
    private static void addRoundRect(Path p, double w, double h, double rx, double ry) {
        double kx = rx * (1 - KAPPA);
        double ky = ry * (1 - KAPPA);
        p.moveTo(rx, 0);
        p.lineTo(w - rx, 0);
        p.cubicTo(w - kx, 0, w, ky, w, ry);
        p.lineTo(w, h - ry);
        p.cubicTo(w, h - ky, w - kx, h, w - rx, h);
        p.lineTo(rx, h);
        p.cubicTo(kx, h, 0, h - ky, 0, h - ry);
        p.lineTo(0, ry);
        p.cubicTo(0, ky, kx, 0, rx, 0);
        p.close();
    }

    private static int withAlpha(int argb, int transparency) {
        int a = 255 - Math.max(0, Math.min(255, transparency));
        return Bitmap.argb(a, (argb >> 16) & 0xFF, (argb >> 8) & 0xFF, argb & 0xFF);
    }

    /** Mapping for a shape placed in a box (scales its own size to the box). */
    public static void boxMatrix(ShapeGeometry g, double x, double y, double w, double h, double[] m) {
        double sx = g.originalWidth > 0 ? w / g.originalWidth : 1.0;
        double sy = g.originalHeight > 0 ? h / g.originalHeight : 1.0;
        m[0] = sx;
        m[1] = 0;
        m[2] = x;
        m[3] = 0;
        m[4] = sy;
        m[5] = y;
    }

    /**
     * Mapping for a top-level shape in its box: its own matrix (rotation, flips) when that
     * matches the box, else a plain scale.
     */
    public static void topMatrix(ShapeGeometry g, double x, double y, double w, double h, double[] m) {
        groupMatrix(g, 0, 0, m);
        double[] box = new double[4];
        bounds(g, m, box);
        boolean finite = true;
        for (int k = 0; k < 6; k++) {
            finite = finite && Double.isFinite(m[k]);
        }
        double tolW = Math.max(1.0, w * 0.05);
        double tolH = Math.max(1.0, h * 0.05);
        if (finite && g.originalWidth > 0 && g.originalHeight > 0 && Math.abs(box[2] - w) <= tolW
                && Math.abs(box[3] - h) <= tolH) {
            // Keep the shape inside its box whatever the matrix translation says.
            m[2] += x - box[0];
            m[5] += y - box[1];
            return;
        }
        boxMatrix(g, x, y, w, h, m);
    }

    /** Mapping for a group member: its matrix moved to the group's origin. */
    public static void groupMatrix(ShapeGeometry g, double groupX, double groupY, double[] m) {
        for (int k = 0; k < 6; k++) {
            m[k] = g.matrix[k];
        }
        m[2] += groupX;
        m[5] += groupY;
    }

    /** Bounding box on the page of the shape's own box under `m`: {x, y, w, h}. */
    public static void bounds(ShapeGeometry g, double[] m, double[] box) {
        double[] xs = {0, (double) g.originalWidth, 0, (double) g.originalWidth};
        double[] ys = {0, 0, (double) g.originalHeight, (double) g.originalHeight};
        double minX = 1e300;
        double minY = 1e300;
        double maxX = -1e300;
        double maxY = -1e300;
        for (int k = 0; k < 4; k++) {
            double px = m[0] * xs[k] + m[1] * ys[k] + m[2];
            double py = m[3] * xs[k] + m[4] * ys[k] + m[5];
            minX = Math.min(minX, px);
            minY = Math.min(minY, py);
            maxX = Math.max(maxX, px);
            maxY = Math.max(maxY, py);
        }
        box[0] = minX;
        box[1] = minY;
        box[2] = maxX - minX;
        box[3] = maxY - minY;
    }

    /** [한글] 개체 종류별 외곽 패스 (개체 자신의 좌표계). */
    // [한글] 곡선 연결선의 모서리 하나: (x0,y0) 에서 모서리 (cx,cy) 를 둥글게 돌아 (x1,y1) 까지 4분의 1 타원 (C++ outline 안의 corner).
    private static void corner(Path p, double x0, double y0, double cx, double cy, double x1, double y1) {
        final double k = 0.5522847498;
        p.cubicTo(x0 + (cx - x0) * k, y0 + (cy - y0) * k, x1 + (cx - x1) * k, y1 + (cy - y1) * k, x1, y1);
    }

    public static Path outline(ShapeGeometry g) {
        Path p = new Path();
        double w = g.originalWidth;
        double h = g.originalHeight;
        IntList pts = g.points;
        switch (g.type) {
            case ShapeGeometry.RECT:
                {
                    // [한글] 둥근 정도는 그려지는 크기(현재 크기)의 짧은 변 기준 (C++ outline 과 같음).
                    double cw = g.currentWidth > 0 ? g.currentWidth : w;
                    double ch = g.currentHeight > 0 ? g.currentHeight : h;
                    double r = Math.min(cw, ch) * Math.max(0, Math.min(50, g.roundRate)) / 100.0;
                    double rx = cw > 0 ? Math.min(w / 2, r * w / cw) : 0;
                    double ry = ch > 0 ? Math.min(h / 2, r * h / ch) : 0;
                    if (rx > 0 && ry > 0) {
                        addRoundRect(p, w, h, rx, ry);
                    } else {
                        p.addRect(0, 0, w, h);
                    }
                    break;
                }
            case ShapeGeometry.ELLIPSE:
                addEllipse(p, 0, 0, w, h);
                break;
            case ShapeGeometry.LINE:
                if (pts.size() >= 4) {
                    int n = pts.size() / 2;
                    p.moveTo(pts.get(0), pts.get(1));
                    // [한글] 곡선 연결선: 안쪽 점은 모서리다. 하나면 4분의 1 타원 하나, 둘이면 두 점의 가운데에서 이어지는 둘.
                    // A curved connector rounds its corner points with a quarter ellipse each.
                    boolean curved = !g.segmentTypes.isEmpty() && (n == 3 || n == 4);
                    if (curved && n == 3) {
                        corner(p, pts.get(0), pts.get(1), pts.get(2), pts.get(3), pts.get(4), pts.get(5));
                    } else if (curved) {
                        double mx = (pts.get(2) + pts.get(4)) / 2.0;
                        double my = (pts.get(3) + pts.get(5)) / 2.0;
                        corner(p, pts.get(0), pts.get(1), pts.get(2), pts.get(3), mx, my);
                        corner(p, mx, my, pts.get(4), pts.get(5), pts.get(6), pts.get(7));
                    } else {
                        for (int i = 1; i < n; i++) p.lineTo(pts.get(2 * i), pts.get(2 * i + 1));
                    }
                }
                break;
            case ShapeGeometry.ARC:
                {
                    if (pts.size() < 6) break;
                    double cx = pts.get(0);
                    double cy = pts.get(1);
                    double rx = Math.max(Math.abs(pts.get(2) - cx), Math.abs(pts.get(4) - cx));
                    double ry = Math.max(Math.abs(pts.get(3) - cy), Math.abs(pts.get(5) - cy));
                    if (!(rx > 0) || !(ry > 0)) break;
                    double a1 = Math.atan2((pts.get(3) - cy) / ry, (pts.get(2) - cx) / rx);
                    double a2 = Math.atan2((pts.get(5) - cy) / ry, (pts.get(4) - cx) / rx);
                    double sweep = a2 - a1;
                    while (sweep <= 0) {
                        sweep += 2 * PI;
                    }
                    p.moveTo(cx + rx * Math.cos(a1), cy + ry * Math.sin(a1));
                    for (int k = 1; k <= ARC_STEPS; k++) {
                        double a = a1 + sweep * k / ARC_STEPS;
                        p.lineTo(cx + rx * Math.cos(a), cy + ry * Math.sin(a));
                    }
                    if (g.arcType == 1) {
                        p.lineTo(cx, cy);
                        p.close();
                    } else if (g.arcType == 2) {
                        p.close();
                    }
                    break;
                }
            case ShapeGeometry.POLYGON:
                {
                    int n = pts.size() / 2;
                    if (n < 2) break;
                    p.moveTo(pts.get(0), pts.get(1));
                    for (int k = 1; k < n; k++) {
                        p.lineTo(pts.get(2 * k), pts.get(2 * k + 1));
                    }
                    boolean closed = n > 2 && pts.get(0) == pts.get(2 * (n - 1))
                            && pts.get(1) == pts.get(2 * (n - 1) + 1);
                    if (closed) {
                        p.close();
                    }
                    break;
                }
            case ShapeGeometry.CURVE:
                {
                    // The stored points lie on the curve; curved segments get Catmull-Rom tangents.
                    int n = pts.size() / 2;
                    if (n < 2) break;
                    p.moveTo(pts.get(0), pts.get(1));
                    for (int k = 0; k + 1 < n; k++) {
                        double x0 = pts.get(2 * k);
                        double y0 = pts.get(2 * k + 1);
                        double x1 = pts.get(2 * k + 2);
                        double y1 = pts.get(2 * k + 3);
                        boolean curved = k < g.segmentTypes.size() && g.segmentTypes.get(k) == 1 && n > 2;
                        if (!curved) {
                            p.lineTo(x1, y1);
                            continue;
                        }
                        int prev = k > 0 ? k - 1 : k;
                        int next = k + 2 < n ? k + 2 : k + 1;
                        double t0x = (x1 - pts.get(2 * prev)) / 6;
                        double t0y = (y1 - pts.get(2 * prev + 1)) / 6;
                        double t1x = (pts.get(2 * next) - x0) / 6;
                        double t1y = (pts.get(2 * next + 1) - y0) / 6;
                        p.cubicTo(x0 + t0x, y0 + t0y, x1 - t1x, y1 - t1y, x1, y1);
                    }
                    boolean closed = n > 2 && pts.get(0) == pts.get(2 * (n - 1))
                            && pts.get(1) == pts.get(2 * (n - 1) + 1);
                    if (closed) {
                        p.close();
                    }
                    break;
                }
            default:
                break;
        }
        return p;
    }

    /** Strokes a path (page coordinates) as line segments with the given line type. */
    public static void stroke(Device dev, Path path, double width, int argb, int type) {
        IntList verbs = path.verbs();
        DoubleList c = path.coords();
        int i = 0;
        double sx = 0;
        double sy = 0;
        double px = 0;
        double py = 0;
        for (int k2 = 0; k2 < verbs.size(); k2++) {
            int verb = verbs.get(k2);
            if (verb == Path.MOVE) {
                px = sx = c.get(i);
                py = sy = c.get(i + 1);
                i += 2;
            } else if (verb == Path.LINE) {
                dev.drawLine(px, py, c.get(i), c.get(i + 1), width, argb, type);
                px = c.get(i);
                py = c.get(i + 1);
                i += 2;
            } else if (verb == Path.QUAD || verb == Path.CUBIC) {
                boolean cubic = verb == Path.CUBIC;
                double x1 = c.get(i);
                double y1 = c.get(i + 1);
                double x2 = c.get(i + 2);
                double y2 = c.get(i + 3);
                double x3 = cubic ? c.get(i + 4) : x2;
                double y3 = cubic ? c.get(i + 5) : y2;
                double x0 = px;
                double y0 = py;
                for (int k = 1; k <= CURVE_STEPS; k++) {
                    double t = (double) k / CURVE_STEPS;
                    double u = 1 - t;
                    double nx = 0;
                    double ny = 0;
                    if (cubic) {
                        nx = u * u * u * x0 + 3 * u * u * t * x1 + 3 * u * t * t * x2 + t * t * t * x3;
                        ny = u * u * u * y0 + 3 * u * u * t * y1 + 3 * u * t * t * y2 + t * t * t * y3;
                    } else {
                        nx = u * u * x0 + 2 * u * t * x1 + t * t * x2;
                        ny = u * u * y0 + 2 * u * t * y1 + t * t * y2;
                    }
                    dev.drawLine(px, py, nx, ny, width, argb, type);
                    px = nx;
                    py = ny;
                }
                i += cubic ? 6 : 4;
            } else if (verb == Path.CLOSE) {
                if (px != sx || py != sy) {
                    dev.drawLine(px, py, sx, sy, width, argb, type);
                }
                px = sx;
                py = sy;
            }
        }
    }

    /**
     * Draws the shape. `m` maps its own coordinates to the page (HWPUNIT):
     * x' = m[0]*x + m[1]*y + m[2], y' = m[3]*x + m[4]*y + m[5].
     */
    public static void draw(RenderContext ctx, Device dev, ShapeGeometry g, double[] m) {
        if (g.type == ShapeGeometry.NONE) return;
        Path local = outline(g);
        if (local.isEmpty()) return;
        // Path.transformed takes (a, b, c, d, e, f) with x' = a*x + c*y + e, y' = b*x + d*y + f.
        Path path = local.transformed(m[0], m[3], m[1], m[4], m[2], m[5]);
        BorderFill f = g.fill;
        boolean fillable = g.type != ShapeGeometry.LINE && !(g.type == ShapeGeometry.ARC && g.arcType == 0);
        drawShadow(dev, g, m, path, fillable);
        if (fillable && f.fillType != 0) {
            boolean axisRect = g.type == ShapeGeometry.RECT && g.roundRate == 0 && m[1] == 0 && m[3] == 0;
            if ((f.fillType & 0x1) != 0 && f.backgroundColor != -1) {
                dev.fillPath(path, withAlpha(RenderContext.colorRef(f.backgroundColor), g.fillAlpha));
            }
            if ((f.fillType & 0x1) != 0 && f.patternType >= 0 && f.patternType <= 5 && f.patternColor != -1
                    && axisRect) {
                double[] box = new double[4];
                bounds(g, m, box);
                BorderPainter.hatch(dev, f.patternType, withAlpha(RenderContext.colorRef(f.patternColor),
                        g.fillAlpha), box[0], box[1], box[2], box[3]);
            }
            if ((f.fillType & 0x6) != 0) {
                if (axisRect) {
                    double[] box = new double[4];
                    bounds(g, m, box);
                    BorderFill rest = f.copy();
                    rest.fillType &= 0x6;
                    BorderPainter.fill(ctx, dev, rest, box[0], box[1], box[2], box[3]);
                } else if ((f.fillType & 0x4) != 0 && !f.gradientColors.isEmpty()) {
                    double[] box = new double[4];
                    bounds(g, m, box);
                    IntList colors = new IntList();
                    for (int k = 0; k < f.gradientColors.size(); k++) {
                        int c = f.gradientColors.get(k);
                        colors.add(RenderContext.colorRef(c));
                    }
                    dev.fillGradientPath(path, box[0], box[1], box[2], box[3], colors, f.gradientType,
                            f.gradientAngle, f.gradientCenterX, f.gradientCenterY,
                            255 - Math.max(0, Math.min(255, g.fillAlpha)));
                }
            }
        }
        if (g.lineType > 0 && g.lineColor != -1) {
            double width = g.lineWidth > 0 ? g.lineWidth : DEFAULT_LINE_WIDTH;
            stroke(dev, path, width, RenderContext.colorRef(g.lineColor), g.lineType);
            drawLineEnds(dev, g, path, width, RenderContext.colorRef(g.lineColor));
        }
    }

    /** Mapping from the shape's box to its shadow (Path.transformed order). False for no shadow. */
    private static boolean shadowMatrix(int type, double[] box, double offsetX, double offsetY, double[] out) {
        double preset = 600; // parallel shadow distance before the stored offset
        double narrow = 0.75;
        double enlarge = 1.25;
        double shearHeight = 0.5;
        double shearSlope = 0.56756;
        double x = box[0];
        double y = box[1];
        double w = box[2];
        double h = box[3];
        double bottom = y + h;
        // out: x' = out[0]*x + out[2]*y + out[4], y' = out[1]*x + out[3]*y + out[5]
        double[] r = {1, 0, 0, 1, 0, 0};
        if (type >= 1 && type <= 4) {
            r[4] = type == 1 || type == 3 ? -preset : preset;
            r[5] = type <= 2 ? -preset : preset;
        } else if (type == 13 || type == 14) {
            double s = type == 13 ? narrow : enlarge;
            double ax = type == 13 ? x : x + w;
            double ay = type == 13 ? y : bottom;
            r[0] = s;
            r[3] = s;
            r[4] = ax - s * ax - preset;
            r[5] = ay - s * ay - preset;
        } else if (type >= 5 && type <= 8) {
            double c = type == 5 || type == 7 ? shearSlope : -shearSlope;
            double dy = type <= 6 ? shearHeight : -shearHeight;
            r[2] = c;
            r[3] = dy;
            r[4] = -c * bottom;
            r[5] = bottom - dy * bottom;
        } else if (type >= 9 && type <= 12) {
            // Perspective shadows: drawn as a parallel shadow in the same direction.
            r[4] = type == 9 || type == 11 ? -preset : preset;
            r[5] = type <= 10 ? -preset : preset;
        } else {
            return false;
        }
        r[4] += offsetX;
        r[5] += offsetY;
        for (int i = 0; i < 6; i++) {
            out[i] = r[i];
        }
        return true;
    }

    /**
     * How far a top-level shape's body sits from its declared origin: the origin is the top-left
     * of the body and its shadow together.
     */
    public static void shadowOrigin(ShapeGeometry g, double w, double h, double[] dx, double[] dy) {
        dx[0] = 0;
        dy[0] = 0;
        double[] box = {0, 0, w, h};
        double[] sm = new double[6];
        if (g.shadowType <= 0 || !shadowMatrix(g.shadowType, box, g.shadowOffsetX, g.shadowOffsetY, sm)) return;
        double minX = 0;
        double minY = 0;
        double[] cx = {0, w, 0, w};
        double[] cy = {0, 0, h, h};
        for (int i = 0; i < 4; i++) {
            minX = Math.min(minX, sm[0] * cx[i] + sm[2] * cy[i] + sm[4]);
            minY = Math.min(minY, sm[1] * cx[i] + sm[3] * cy[i] + sm[5]);
        }
        dx[0] = -minX;
        dy[0] = -minY;
    }

    /** Shadow of the shape (`path` is its outline on the page), drawn before the shape. */
    private static void drawShadow(Device dev, ShapeGeometry g, double[] m, Path path, boolean fillable) {
        if (g.shadowType <= 0 || g.shadowAlpha >= 255) return;
        double[] box = new double[4];
        bounds(g, m, box);
        double[] sm = new double[6];
        if (!shadowMatrix(g.shadowType, box, g.shadowOffsetX, g.shadowOffsetY, sm)) return;
        Path shadow = path.transformed(sm[0], sm[1], sm[2], sm[3], sm[4], sm[5]);
        int color = withAlpha(RenderContext.colorRef(g.shadowColor), g.shadowAlpha);
        if (fillable) {
            dev.fillPath(shadow, color);
        } else if (g.lineType > 0) {
            stroke(dev, shadow, g.lineWidth > 0 ? g.lineWidth : DEFAULT_LINE_WIDTH, color, g.lineType);
        }
    }

    /** Arrowheads and other end shapes at the two ends of an open outline (page coordinates). */
    private static void drawLineEnds(Device dev, ShapeGeometry g, Path path, double width, int argb) {
        if (g.headStyle <= 0 && g.tailStyle <= 0) return;
        IntList verbs = path.verbs();
        DoubleList c = path.coords();
        for (int k2 = 0; k2 < verbs.size(); k2++) {
            int v = verbs.get(k2);
            if (v == Path.CLOSE) return; // closed outlines have no ends
        }
        // Points in order (control points included: they give the end directions of curves).
        DoubleList pts = c.sub(0, c.size());
        int n = pts.size() / 2;
        if (n < 2) return;
        DirectionFn direction = (end, forward, dx, dy) -> {
            double ex = pts.get(2 * end);
            double ey = pts.get(2 * end + 1);
            for (int k = 1; k < n; k++) {
                int i = forward ? k : n - 1 - k;
                double ddx = ex - pts.get(2 * i);
                double ddy = ey - pts.get(2 * i + 1);
                double len = Math.hypot(ddx, ddy);
                if (len > 1e-6) {
                    dx[0] = ddx / len;
                    dy[0] = ddy / len;
                    return true;
                }
            }
            return false;
        };
        double[] dx = {0};
        double[] dy = {0};
        if (g.headStyle > 0 && direction.call(0, true, dx, dy)) {
            drawLineEnd(dev, g.headStyle, g.headSize, g.headFill, pts.get(0), pts.get(1), dx[0], dy[0], width, argb);
        }
        if (g.tailStyle > 0 && direction.call(n - 1, false, dx, dy)) {
            drawLineEnd(dev, g.tailStyle, g.tailSize, g.tailFill, pts.get(2 * n - 2), pts.get(2 * n - 1), dx[0],
                    dy[0], width, argb);
        }
    }

    /** One end shape with its tip at (x, y); (dx, dy) points out of the line. */
    private static void drawLineEnd(Device dev, int style, int size, boolean fill, double x, double y, double dx,
            double dy, double width, int argb) {
        if (size < 0 || size > 8) {
            size = 4;
        }
        double unit = Math.max(width, MIN_ARROW_UNIT);
        double length = unit * (2 + 2 * (size / 3));
        double h = unit * (2 + 2 * (size % 3)) / 2;
        // Local coordinates: tip at (0, 0), `along` runs back into the line, `perp` across it.
        PxFn px = (along, perp) -> x - dx * along + dy * perp;
        PxFn py = (along, perp) -> y - dy * along - dx * perp;
        Path head = new Path();
        boolean filled = true;
        switch (style) {
            case 1:
                // arrow
                head.moveTo(px.call(0, 0), py.call(0, 0));
                head.lineTo(px.call(length, -h), py.call(length, -h));
                head.lineTo(px.call(length, h), py.call(length, h));
                head.close();
                break;
            case 2:
                // spear: two open strokes
                head.moveTo(px.call(length, -h), py.call(length, -h));
                head.lineTo(px.call(0, 0), py.call(0, 0));
                head.lineTo(px.call(length, h), py.call(length, h));
                filled = false;
                break;
            case 3:
                // concave arrow
                head.moveTo(px.call(0, 0), py.call(0, 0));
                head.lineTo(px.call(length, -h), py.call(length, -h));
                head.lineTo(px.call(length * 0.7, 0), py.call(length * 0.7, 0));
                head.lineTo(px.call(length, h), py.call(length, h));
                head.close();
                break;
            case 4:
                // diamond
                head.moveTo(px.call(0, 0), py.call(0, 0));
                head.lineTo(px.call(length / 2, -h), py.call(length / 2, -h));
                head.lineTo(px.call(length, 0), py.call(length, 0));
                head.lineTo(px.call(length / 2, h), py.call(length / 2, h));
                head.close();
                filled = fill;
                break;
            case 5:
                {
                    // circle
                    double cx = length / 2;
                    double rx = length * 0.4;
                    double ry = h * 0.8;
                    double k = 0.5522847498;
                    head.moveTo(px.call(cx + rx, 0), py.call(cx + rx, 0));
                    head.cubicTo(px.call(cx + rx, k * ry), py.call(cx + rx, k * ry), px.call(cx + k * rx, ry),
                            py.call(cx + k * rx, ry), px.call(cx, ry), py.call(cx, ry));
                    head.cubicTo(px.call(cx - k * rx, ry), py.call(cx - k * rx, ry), px.call(cx - rx, k * ry),
                            py.call(cx - rx, k * ry), px.call(cx - rx, 0), py.call(cx - rx, 0));
                    head.cubicTo(px.call(cx - rx, -k * ry), py.call(cx - rx, -k * ry), px.call(cx - k * rx, -ry),
                            py.call(cx - k * rx, -ry), px.call(cx, -ry), py.call(cx, -ry));
                    head.cubicTo(px.call(cx + k * rx, -ry), py.call(cx + k * rx, -ry), px.call(cx + rx, -k * ry),
                            py.call(cx + rx, -k * ry), px.call(cx + rx, 0), py.call(cx + rx, 0));
                    head.close();
                    filled = fill;
                    break;
                }
            case 6:
                // box
                head.moveTo(px.call(0, -h), py.call(0, -h));
                head.lineTo(px.call(length, -h), py.call(length, -h));
                head.lineTo(px.call(length, h), py.call(length, h));
                head.lineTo(px.call(0, h), py.call(0, h));
                head.close();
                filled = fill;
                break;
            default:
                return;
        }
        if (filled) {
            dev.fillPath(head, argb);
        } else {
            if (style != 2) {
                dev.fillPath(head, 0xFFFFFFFF); // empty shapes hide the line under them
            }
            stroke(dev, head, width, argb, Device.LINE_SOLID);
        }
    }

    private ShapeRenderer() {}
}
