// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.metafile;

import hwpimg.codec.BmpDecoder;
import hwpimg.font.FontFace;
import hwpimg.font.FontSet;
import hwpimg.font.GlyphCache;
import hwpimg.font.TrueTypeFont;
import hwpimg.io.Cp949;
import hwpimg.raster.Bitmap;
import hwpimg.raster.Path;
import hwpimg.raster.Rasterizer;
import hwpimg.render.Device;
import hwpimg.render.RenderContext;
import hwpimg.util.ByteList;
import hwpimg.util.DoubleList;
import hwpimg.util.IntList;
import hwpimg.util.Lists;

import java.util.ArrayList;

/**
 * [한글] WMF/EMF 재생기가 쓰는 그리기 도우미.
 *
 * Graphics state shared by the WMF and EMF players: the object table (pens,
 * brushes, fonts), the device context stack, the logical-to-page mapping and
 * the drawing primitives, which paint through render.Device in HWPUNIT.
 */
public final class MetaPainter {
    public static final int ALTERNATE = 1;
    public static final int WINDING = 2;
    public static final int TRANSPARENT_BK = 1;
    public static final int OPAQUE_BK = 2;
    private static final double PI = 3.14159265358979323846;
    private static final double KAPPA = 0.5522847498;
    private static final int MAX_SAVED = 1024;
    private static final int MAX_OBJECTS = 65536;
    private static final int CURVE_STEPS = 16;
    private static final String DEFAULT_FACE = "굴림"; // 굴림

    private static final int[] GRAYS = {0xFFFFFF, 0xC0C0C0, 0x808080, 0x404040, 0x000000};

    private RenderContext ctx;
    private Device dev;
    private State state = new State();
    private ArrayList<State> saved = new ArrayList<>();
    private ArrayList<MetaObject> objects = new ArrayList<>();
    private boolean emf = false;
    private double devSx = 1;
    private double devSy = 1;
    private double devTx = 0;
    private double devTy = 0;
    private double pxPerMmX = 3.78;
    private double pxPerMmY = 3.78;
    private boolean clipPushed = false;

    private interface PxFn {
        double call(double a);
    }

    private interface DotFn {
        void call(double x, double y);
    }

    public static class State {
        public MetaPen pen = new MetaPen();
        public MetaBrush brush = new MetaBrush();
        public MetaFont font = new MetaFont();
        public int textColor = 0;
        public int bkColor = 0xFFFFFF;
        public int bkMode = OPAQUE_BK;
        public int textAlign = 0;
        public int fillMode = ALTERNATE;
        public int mapMode = 1;
        public double winOrgX = 0;
        public double winOrgY = 0;
        public double winExtX = 1;
        public double winExtY = 1;
        public double vpOrgX = 0;
        public double vpOrgY = 0;
        public double vpExtX = 1;
        public double vpExtY = 1;
        public boolean winExtSet = false;
        // World transform (EMF XFORM): x' = w[0]*x + w[2]*y + w[4], y' = w[1]*x + w[3]*y + w[5].
        public double[] world = {1, 0, 0, 1, 0, 0};
        public double curX = 0;
        public double curY = 0;
        public boolean clip = false;
        public double[] clipBox = {0, 0, 0, 0}; // page HWPUNIT: x0, y0, x1, y1

        /** Deep copy (C++ value semantics). */
        public State copy() {
            State c = new State();
            c.pen = pen.copy();
            c.brush = brush.copy();
            c.font = font.copy();
            c.textColor = textColor;
            c.bkColor = bkColor;
            c.bkMode = bkMode;
            c.textAlign = textAlign;
            c.fillMode = fillMode;
            c.mapMode = mapMode;
            c.winOrgX = winOrgX;
            c.winOrgY = winOrgY;
            c.winExtX = winExtX;
            c.winExtY = winExtY;
            c.vpOrgX = vpOrgX;
            c.vpOrgY = vpOrgY;
            c.vpExtX = vpExtX;
            c.vpExtY = vpExtY;
            c.winExtSet = winExtSet;
            c.world = world.clone();
            c.curX = curX;
            c.curY = curY;
            c.clip = clip;
            c.clipBox = clipBox.clone();
            return c;
        }
    }

    public State state() { return state; }

    /**
     * True: window/viewport and world transform apply (EMF). False: logical units go through
     * the window only and the device map takes the window's units (WMF).
     */
    public void setEmf(boolean emf) { this.emf = emf; }

    public void resetClip() { state.clip = false; }
    private static int argbOf(int colorRef) { return RenderContext.colorRef(colorRef & 0xFFFFFF); }

    private static int lineType(int penStyle) {
        switch (penStyle & 0xF) {
            case 1:
                return Device.LINE_DASH;
            case 2:
                return Device.LINE_DOT;
            case 3:
                return Device.LINE_DASH_DOT;
            case 4:
                return Device.LINE_DASH_DOT_DOT;
            default:
                return Device.LINE_SOLID;
        }
    }

    // namespace
    public MetaPainter(RenderContext ctx, Device dev) {
        this.ctx = ctx;
        this.dev = dev;
    }

    public void save() {
        if (saved.size() < MAX_SAVED) {
            saved.add(state.copy());
        }
    }

    /** `n` &lt; 0: pops -n saved states; n &gt; 0: returns to the n-th saved state. */
    public void restore(int n) {
        if (saved.isEmpty()) return;
        int target = 0;
        if (n < 0) {
            int back = (int) -(long) n;
            if (back > saved.size()) {
                back = saved.size();
            }
            target = saved.size() - back;
        } else if (n > 0 && n <= saved.size()) {
            target = n - 1;
        } else {
            return;
        }
        state = saved.get(target).copy();
        Lists.resize(saved, target, State::new);
    }

    /** Device units (after window/viewport) to page HWPUNIT: x' = sx*x + tx, y' = sy*y + ty. */
    public void setDeviceMap(double sx, double sy, double tx, double ty) {
        devSx = sx;
        devSy = sy;
        devTx = tx;
        devTy = ty;
    }

    /** Millimetres per device unit, for the metric mapping modes (EMF reference device). */
    public void setDeviceResolution(double pxPerMmX, double pxPerMmY) {
        if (pxPerMmX > 0) {
            this.pxPerMmX = pxPerMmX;
        }
        if (pxPerMmY > 0) {
            this.pxPerMmY = pxPerMmY;
        }
    }

    private void deviceToPage(double x, double y, double[] ox, double[] oy) {
        ox[0] = devSx * x + devTx;
        oy[0] = devSy * y + devTy;
    }

    public void map(double x, double y, double[] ox, double[] oy) {
        State s = state;
        if (!emf) {
            // WMF: the window is the picture frame.
            if (s.winExtSet && s.winExtX != 0 && s.winExtY != 0) {
                deviceToPage((x - s.winOrgX) / s.winExtX, (y - s.winOrgY) / s.winExtY, ox, oy);
            } else {
                deviceToPage(x, y, ox, oy);
            }
            return;
        }
        double wx = s.world[0] * x + s.world[2] * y + s.world[4];
        double wy = s.world[1] * x + s.world[3] * y + s.world[5];
        double dx = 0;
        double dy = 0;
        double fx = 0; // device units per logical unit for the metric modes
        switch (s.mapMode) {
            case 2:
                fx = 0.1;
                break; // MM_LOMETRIC
            case 3:
                fx = 0.01;
                break; // MM_HIMETRIC
            case 4:
                fx = 0.254;
                break; // MM_LOENGLISH
            case 5:
                fx = 0.0254;
                break; // MM_HIENGLISH
            case 6:
                fx = 25.4 / 1440;
                break; // MM_TWIPS
            default:
                break;
        }
        if (fx > 0) {
            dx = (wx - s.winOrgX) * fx * pxPerMmX + s.vpOrgX;
            dy = -(wy - s.winOrgY) * fx * pxPerMmY + s.vpOrgY;
        } else if ((s.mapMode == 7 || s.mapMode == 8) && s.winExtX != 0 && s.winExtY != 0) {
            double kx = s.vpExtX / s.winExtX;
            double ky = s.vpExtY / s.winExtY;
            if (s.mapMode == 7) { // MM_ISOTROPIC: same scale on both axes
                double k = Math.min(Math.abs(kx), Math.abs(ky));
                kx = kx < 0 ? -k : k;
                ky = ky < 0 ? -k : k;
            }
            dx = (wx - s.winOrgX) * kx + s.vpOrgX;
            dy = (wy - s.winOrgY) * ky + s.vpOrgY;
        } else {
            dx = wx - s.winOrgX + s.vpOrgX;
            dy = wy - s.winOrgY + s.vpOrgY;
        }
        deviceToPage(dx, dy, ox, oy);
    }

    /** Length of a logical horizontal / vertical distance on the page (HWPUNIT, positive). */
    public double scaleX() {
        double[] x0 = {0};
        double[] y0 = {0};
        double[] x1 = {0};
        double[] y1 = {0};
        map(0, 0, x0, y0);
        map(1, 0, x1, y1);
        return Math.hypot(x1[0] - x0[0], y1[0] - y0[0]);
    }

    public double scaleY() {
        double[] x0 = {0};
        double[] y0 = {0};
        double[] x1 = {0};
        double[] y1 = {0};
        map(0, 0, x0, y0);
        map(0, 1, x1, y1);
        return Math.hypot(x1[0] - x0[0], y1[0] - y0[0]);
    }

    // Object table.
    /** WMF: stores in the lowest free slot. */
    public void addObject(MetaObject object) {
        for (MetaObject slot : objects) {
            if (slot.type == MetaObject.NONE) {
                slot.assign(object.copy());
                return;
            }
        }
        if (objects.size() < MAX_OBJECTS) {
            objects.add(object.copy());
        }
    }

    /** EMF: stores at a given index. */
    public void setObject(int index, MetaObject object) {
        if (index < 0 || index >= MAX_OBJECTS) return;
        if (index >= objects.size()) {
            Lists.resize(objects, index + 1, MetaObject::new);
        }
        objects.set(index, object.copy());
    }

    public void selectObject(int index) {
        if (index < 0) {
            selectStock(index & 0x7FFFFFFF);
            return;
        }
        if (index >= objects.size()) return;
        MetaObject o = objects.get(index);
        if (o.type == MetaObject.PEN) {
            state.pen = o.pen.copy();
        } else if (o.type == MetaObject.BRUSH) {
            state.brush = o.brush.copy();
        } else if (o.type == MetaObject.FONT) {
            state.font = o.font.copy();
        }
    }

    /** EMF stock objects (index with the high bit set). */
    public void selectStock(int stock) {
        if (stock >= 0 && stock <= 4) {
            state.brush = new MetaBrush();
            state.brush.color = GRAYS[stock];
        } else if (stock == 5) {
            state.brush.style = MetaBrush.NULL_STYLE;
        } else if (stock == 6 || stock == 7) {
            state.pen = new MetaPen();
            state.pen.color = stock == 6 ? 0xFFFFFF : 0;
        } else if (stock == 8) {
            state.pen.style = MetaPen.NULL_STYLE;
        } else if (stock >= 10 && stock <= 17 && stock != 15) {
            state.font = new MetaFont();
        }
    }

    public void deleteObject(int index) {
        if (index >= 0 && index < objects.size()) {
            objects.set(index, new MetaObject());
        }
    }

    // Paths in logical coordinates. The players build them, then fill and/or stroke.
    public void moveTo(Path p, double x, double y) {
        double[] px = {0};
        double[] py = {0};
        map(x, y, px, py);
        p.moveTo(px[0], py[0]);
    }

    public void lineTo(Path p, double x, double y) {
        double[] px = {0};
        double[] py = {0};
        map(x, y, px, py);
        p.lineTo(px[0], py[0]);
    }

    public void cubicTo(Path p, double x1, double y1, double x2, double y2, double x3, double y3) {
        double[] a = {0};
        double[] b = {0};
        double[] c = {0};
        double[] d = {0};
        double[] e = {0};
        double[] f = {0};
        map(x1, y1, a, b);
        map(x2, y2, c, d);
        map(x3, y3, e, f);
        p.cubicTo(a[0], b[0], c[0], d[0], e[0], f[0]);
    }

    /** Ellipse inscribed in the logical box, as a closed sub-path. */
    public void ellipse(Path p, double l, double t, double r, double b) {
        double cx = (l + r) / 2;
        double cy = (t + b) / 2;
        double rx = (r - l) / 2;
        double ry = (b - t) / 2;
        double kx = rx * KAPPA;
        double ky = ry * KAPPA;
        moveTo(p, cx + rx, cy);
        cubicTo(p, cx + rx, cy + ky, cx + kx, cy + ry, cx, cy + ry);
        cubicTo(p, cx - kx, cy + ry, cx - rx, cy + ky, cx - rx, cy);
        cubicTo(p, cx - rx, cy - ky, cx - kx, cy - ry, cx, cy - ry);
        cubicTo(p, cx + kx, cy - ry, cx + rx, cy - ky, cx + rx, cy);
        p.close();
    }

    public void roundRect(Path p, double l, double t, double r, double b, double rw, double rh) {
        if (l > r) {
            double swap = l;
            l = r;
            r = swap;
        }
        if (t > b) {
            double swap = t;
            t = b;
            b = swap;
        }
        double rx = Math.min(Math.abs(rw) / 2, (r - l) / 2);
        double ry = Math.min(Math.abs(rh) / 2, (b - t) / 2);
        double kx = rx * (1 - KAPPA);
        double ky = ry * (1 - KAPPA);
        moveTo(p, l + rx, t);
        lineTo(p, r - rx, t);
        cubicTo(p, r - kx, t, r, t + ky, r, t + ry);
        lineTo(p, r, b - ry);
        cubicTo(p, r, b - ky, r - kx, b, r - rx, b);
        lineTo(p, l + rx, b);
        cubicTo(p, l + kx, b, l, b - ky, l, b - ry);
        lineTo(p, l, t + ry);
        cubicTo(p, l, t + ky, l + kx, t, l + rx, t);
        p.close();
    }

    /**
     * Arc of the ellipse in the box from the radial through (xs, ys) counter-clockwise to (xe, ye).
     * mode 0 arc, 1 chord, 2 pie. Returns the end point of the arc (logical).
     */
    public void arc(Path p, double l, double t, double r, double b, double xs, double ys, double xe, double ye,
            int mode, boolean lineToStart) {
        double cx = (l + r) / 2;
        double cy = (t + b) / 2;
        double rx = Math.abs(r - l) / 2;
        double ry = Math.abs(b - t) / 2;
        if (rx <= 0 || ry <= 0) return;
        // Angles measured counter-clockwise on screen (y down in logical space).
        double a0 = Math.atan2(-(ys - cy) / ry, (xs - cx) / rx);
        double a1 = Math.atan2(-(ye - cy) / ry, (xe - cx) / rx);
        double sweep = a1 - a0;
        if (sweep <= 1e-9) {
            sweep += 2 * PI;
        }
        PxFn px = a -> cx + rx * Math.cos(a);
        PxFn py = a -> cy - ry * Math.sin(a);
        if (mode == 2) {
            moveTo(p, cx, cy);
            lineTo(p, px.call(a0), py.call(a0));
        } else if (lineToStart) {
            lineTo(p, px.call(a0), py.call(a0));
        } else {
            moveTo(p, px.call(a0), py.call(a0));
        }
        int parts = (int) Math.ceil(sweep / (PI / 2));
        if (parts < 1) {
            parts = 1;
        }
        double step = sweep / parts;
        double k = 4.0 / 3.0 * Math.tan(step / 4);
        double a = a0;
        for (int i = 0; i < parts; i++) {
            double b2 = a + step;
            double x0 = px.call(a);
            double y0 = py.call(a);
            double x3 = px.call(b2);
            double y3 = py.call(b2);
            double d0x = -rx * Math.sin(a);
            double d0y = -ry * Math.cos(a);
            double d3x = -rx * Math.sin(b2);
            double d3y = -ry * Math.cos(b2);
            cubicTo(p, x0 + k * d0x, y0 + k * d0y, x3 - k * d3x, y3 - k * d3y, x3, y3);
            a = b2;
        }
        if (mode != 0) {
            p.close();
        }
    }

    private void beginClip() {
        clipPushed = false;
        if (!state.clip) return;
        double[] c = state.clipBox;
        dev.pushClip(c[0], c[1], Math.max(0.0, c[2] - c[0]), Math.max(0.0, c[3] - c[1]));
        clipPushed = true;
    }

    private void endClip() {
        if (clipPushed) {
            dev.popClip();
        }
        clipPushed = false;
    }

    private void strokePath(Path path, double width, int argb, int type) {
        IntList verbs = path.verbs();
        DoubleList c = path.coords();
        boolean joints = width * dev.scale() >= 2.5 && type == Device.LINE_SOLID;
        DotFn dot = (x, y) -> {
            if (!joints) return;
            Path d = new Path();
            double rr = width / 2;
            double k = rr * KAPPA;
            d.moveTo(x + rr, y);
            d.cubicTo(x + rr, y + k, x + k, y + rr, x, y + rr);
            d.cubicTo(x - k, y + rr, x - rr, y + k, x - rr, y);
            d.cubicTo(x - rr, y - k, x - k, y - rr, x, y - rr);
            d.cubicTo(x + k, y - rr, x + rr, y - k, x + rr, y);
            d.close();
            dev.fillPath(d, argb);
        };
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
                dot.call(px, py);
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
                dot.call(px, py);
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

    /** Fills `path` (already in page HWPUNIT) with the current brush, then strokes it with the pen. */
    public void fillAndStroke(Path path, boolean fill, boolean stroke) {
        if (path.isEmpty()) return;
        beginClip();
        int rule = state.fillMode == WINDING ? Rasterizer.NONZERO : Rasterizer.EVEN_ODD;
        if (fill && state.brush.style != MetaBrush.NULL_STYLE) {
            if (state.brush.style == MetaBrush.HATCHED) {
                if (state.bkMode == OPAQUE_BK) {
                    dev.fillPath(path, argbOf(state.bkColor), rule);
                }
                int c = argbOf(state.brush.color);
                dev.fillPath(path, (c & 0x00FFFFFF) | 0x60000000, rule);
            } else {
                dev.fillPath(path, argbOf(state.brush.color), rule);
            }
        }
        if (stroke && (state.pen.style & 0xF) != MetaPen.NULL_STYLE) {
            double w = state.pen.width * (scaleX() + scaleY()) / 2;
            strokePath(path, w, argbOf(state.pen.color), lineType(state.pen.style));
        }
        endClip();
    }

    // logical box
    public void fillRect(double x0, double y0, double x1, double y1, int colorRef) {
        Path p = new Path();
        moveTo(p, x0, y0);
        lineTo(p, x1, y0);
        lineTo(p, x1, y1);
        lineTo(p, x0, y1);
        p.close();
        beginClip();
        dev.fillPath(p, argbOf(colorRef), Rasterizer.NONZERO);
        endClip();
    }

    /** Intersects the clip with a logical box; resetClip() removes it. */
    public void intersectClip(double l, double t, double r, double b) {
        double[] x0 = {0};
        double[] y0 = {0};
        double[] x1 = {0};
        double[] y1 = {0};
        map(l, t, x0, y0);
        map(r, b, x1, y1);
        double[] box = {Math.min(x0[0], x1[0]), Math.min(y0[0], y1[0]), Math.max(x0[0], x1[0]),
                Math.max(y0[0], y1[0])};
        if (state.clip) {
            box[0] = Math.max(box[0], state.clipBox[0]);
            box[1] = Math.max(box[1], state.clipBox[1]);
            box[2] = Math.min(box[2], state.clipBox[2]);
            box[3] = Math.min(box[3], state.clipBox[3]);
        }
        for (int i = 0; i < 4; i++) {
            state.clipBox[i] = box[i];
        }
        state.clip = true;
    }

    /** Intersects (or with `replace`, sets) the clip with a box in device units. */
    public void clipDevice(double l, double t, double r, double b, boolean replace) {
        double[] x0 = {0};
        double[] y0 = {0};
        double[] x1 = {0};
        double[] y1 = {0};
        deviceToPage(l, t, x0, y0);
        deviceToPage(r, b, x1, y1);
        double[] box = {Math.min(x0[0], x1[0]), Math.min(y0[0], y1[0]), Math.max(x0[0], x1[0]),
                Math.max(y0[0], y1[0])};
        if (state.clip && !replace) {
            box[0] = Math.max(box[0], state.clipBox[0]);
            box[1] = Math.max(box[1], state.clipBox[1]);
            box[2] = Math.min(box[2], state.clipBox[2]);
            box[3] = Math.min(box[3], state.clipBox[3]);
        }
        for (int i = 0; i < 4; i++) {
            state.clipBox[i] = box[i];
        }
        state.clip = true;
    }

    /** Average colour of a packed DIB as a COLORREF (light grey when it cannot be read). */
    public static int averageColor(ByteList dib) {
        try {
            if (!BmpDecoder.isBmp(dib)) return 0xC0C0C0;
            Bitmap img = BmpDecoder.decode(dib);
            long r = 0;
            long g = 0;
            long b = 0;
            long n = 0;
            for (int k = 0; k < img.editPixels().size(); k++) {
                int px = img.editPixels().get(k);
                r += (px >> 16) & 0xFF;
                g += (px >> 8) & 0xFF;
                b += px & 0xFF;
                n++;
            }
            if (n == 0) return 0xC0C0C0;
            return (int) ((r / n) | ((g / n) << 8) | ((b / n) << 16));
        } catch (RuntimeException e) {
            return 0xC0C0C0;
        }
    }

    public static String decodeAnsi(ByteList data, int from, int length, int charset) {
        if (charset == 129 || charset == 1 || charset == 0) {
            // Korean (and the default charset, which on Korean systems is code page 949).
            boolean high = false;
            for (int i = 0; i < length; i++) {
                high = high || data.get(from + i) >= 0x80;
            }
            if (high && charset != 0) return Cp949.decode(data, from, length);
            if (high) {
                String k = Cp949.decode(data, from, length);
                if (k.indexOf('\uFFFD') == -1) return k;
            }
        }
        StringBuilder out = new StringBuilder();
        for (int i = 0; i < length && data.get(from + i) != 0; i++) {
            int b = data.get(from + i);
            if (charset == 2 && b >= 0x20) {
                out.append((char) (0xF000 + b)); // SYMBOL_CHARSET
            } else {
                out.append((char) b);
            }
        }
        return out.toString();
    }

    /** Text at a logical point. `dx` holds per-character advances in logical units (may be empty). */
    public void text(double x, double y, String s, DoubleList dx, int options, double[] rect) {
        MetaFont f = state.font;
        FontSet fonts = ctx.fonts().resolve(f.face.isEmpty() ? DEFAULT_FACE : f.face, f.weight >= 600, f.italic);
        if (fonts == null) return;
        TrueTypeFont primary = fonts.primary().font();
        double upm = primary.unitsPerEm() > 0 ? primary.unitsPerEm() : 1000;
        double asc = primary.ascender() / upm;
        double desc = -primary.descender() / upm;
        if (asc <= 0) {
            asc = 0.88;
        }
        if (desc <= 0) {
            desc = 0.12;
        }
        double em = Math.abs(f.height) * scaleY();
        if (f.height > 0) {
            em /= asc + desc;
        }
        if (em <= 0) {
            em = 1000;
        }
        double ascent = em * asc;
        double descent = em * desc;
        double[] rx = {0};
        double[] ry = {0};
        boolean updateCp = (state.textAlign & 1) != 0;
        if (updateCp) {
            map(state.curX, state.curY, rx, ry);
        } else {
            map(x, y, rx, ry);
        }
        // Advances along the baseline.
        IntList faceIndex = new IntList(s.length(), 0);
        IntList glyphs = new IntList(s.length(), 0);
        DoubleList adv = new DoubleList(s.length(), 0);
        double total = 0;
        double sx = scaleX();
        for (int i = 0; i < s.length(); i++) {
            int cp = s.charAt(i);
            int[] glyph = {0};
            faceIndex.set(i, fonts.find(cp, glyph));
            glyphs.set(i, glyph[0]);
            if (i < dx.size()) {
                adv.set(i, dx.get(i) * sx);
            } else {
                FontFace face = fonts.faces().get(faceIndex.get(i));
                double fu = face.font().unitsPerEm() > 0 ? face.font().unitsPerEm() : 1000;
                adv.set(i, face.font().advanceWidth(glyph[0]) * em / fu);
            }
            total += adv.get(i);
        }
        double angle = f.escapement / 10.0 * PI / 180.0;
        double ux = Math.cos(angle);
        double uy = -Math.sin(angle); // along the baseline
        double vx = -uy;
        double vy = ux; // downwards, perpendicular
        double hoff = 0;
        int ha = state.textAlign & 6;
        if (ha == 2) {
            hoff = -total;
        } else if (ha == 6) {
            hoff = -total / 2;
        }
        double voff = 0;
        int va = state.textAlign & 24;
        if (va == 0) {
            voff = ascent;
        } else if (va == 8) {
            voff = -descent;
        }
        double ox = rx[0] + ux * hoff + vx * voff;
        double oy = ry[0] + uy * hoff + vy * voff;
        beginClip();
        boolean clipped = (options & 4) != 0 && rect != null;
        if ((options & 2) != 0 && rect != null) {
            endClip();
            fillRect(rect[0], rect[1], rect[2], rect[3], state.bkColor);
            beginClip();
        } else if (state.bkMode == OPAQUE_BK && angle == 0 && total > 0) {
            Path bg = new Path();
            bg.addRect(Math.min(ox, ox + total), oy - ascent, Math.abs(total), ascent + descent);
            dev.fillPath(bg, argbOf(state.bkColor), Rasterizer.NONZERO);
        }
        if (clipped) {
            double[] x0 = {0};
            double[] y0 = {0};
            double[] x1 = {0};
            double[] y1 = {0};
            map(rect[0], rect[1], x0, y0);
            map(rect[2], rect[3], x1, y1);
            dev.pushClip(Math.min(x0[0], x1[0]), Math.min(y0[0], y1[0]), Math.abs(x1[0] - x0[0]),
                    Math.abs(y1[0] - y0[0]));
        }
        int color = argbOf(state.textColor);
        double pen = 0;
        for (int i = 0; i < s.length(); i++) {
            if (s.charAt(i) > 0x20) {
                FontFace face = fonts.faces().get(faceIndex.get(i));
                Path g = GlyphCache.glyphPath(face, glyphs.get(i), em, 1.0, 0);
                double ex = ox + ux * pen;
                double ey = oy + uy * pen;
                dev.fillPath(g.transformed(ux, uy, vx, vy, ex, ey), color, Rasterizer.NONZERO);
            }
            pen += adv.get(i);
        }
        double lw = Math.max(em * 0.05, 1.0 / dev.scale());
        if (f.underline) {
            double d = descent * 0.45;
            dev.drawLine(ox + vx * d, oy + vy * d, ox + vx * d + ux * total, oy + vy * d + uy * total, lw, color,
                    Device.LINE_SOLID);
        }
        if (f.strikeOut) {
            double d = -ascent * 0.32;
            dev.drawLine(ox + vx * d, oy + vy * d, ox + vx * d + ux * total, oy + vy * d + uy * total, lw, color,
                    Device.LINE_SOLID);
        }
        if (clipped) {
            dev.popClip();
        }
        endClip();
        if (updateCp) {
            // Advance the current position by the text width (logical units, horizontal text).
            if (sx > 0) {
                state.curX += total / sx * (ux >= 0 ? 1 : -1);
            }
        }
    }

    /** Draws a packed DIB into a logical box. `rop` is the raster operation. */
    public void bitmap(ByteList dib, double sx, double sy, double sw, double sh, double dx, double dy, double dw,
            double dh, long rop) {
        Bitmap img = null;
        try {
            if (!BmpDecoder.isBmp(dib)) return;
            img = BmpDecoder.decode(dib);
        } catch (RuntimeException e) {
            return;
        }
        if (img == null || img.width() <= 0 || img.height() <= 0) return;
        rop &= 0xFFFFFFFFL;
        // Masking blits: drop the colour the operation leaves unchanged.
        int drop = -1;
        if (rop == 0x008800C6L) {
            drop = 0xFFFFFF; // SRCAND: white keeps the destination
        } else if (rop == 0x00EE0086L || rop == 0x00660046L) {
            drop = 0; // SRCPAINT, SRCINVERT: black does
        }
        if (drop >= 0) {
            for (int k = 0; k < img.editPixels().size(); k++) {
                if ((img.editPixels().a[k] & 0xFFFFFF) == drop) {
                    img.editPixels().a[k] = 0;
                }
            }
        }
        double iw = img.width();
        double ih = img.height();
        if (sw <= 0 || sh <= 0) {
            sx = 0;
            sy = 0;
            sw = iw;
            sh = ih;
        }
        sx = Math.max(0.0, Math.min(sx, iw - 1));
        sy = Math.max(0.0, Math.min(sy, ih - 1));
        sw = Math.max(1.0, Math.min(Math.abs(sw), iw - sx));
        sh = Math.max(1.0, Math.min(Math.abs(sh), ih - sy));
        double[] x0 = {0};
        double[] y0 = {0};
        double[] x1 = {0};
        double[] y1 = {0};
        map(dx, dy, x0, y0);
        map(dx + dw, dy + dh, x1, y1);
        beginClip();
        dev.drawImage(img, sx, sy, sw, sh, Math.min(x0[0], x1[0]), Math.min(y0[0], y1[0]), Math.abs(x1[0] - x0[0]),
                Math.abs(y1[0] - y0[0]));
        endClip();
    }

    /** Blit with no source: fills the box by the raster operation. */
    public void patBlt(double x, double y, double w, double h, long rop) {
        rop &= 0xFFFFFFFFL;
        if (rop == 0x00000042L) {
            fillRect(x, y, x + w, y + h, 0);
        } else if (rop == 0x00FF0062L) {
            fillRect(x, y, x + w, y + h, 0xFFFFFF);
        } else if (rop == 0x00F00021L && state.brush.style != MetaBrush.NULL_STYLE) {
            fillRect(x, y, x + w, y + h, state.brush.color);
        }
    }
}
