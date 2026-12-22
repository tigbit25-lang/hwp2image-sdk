// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.metafile;

import hwpimg.raster.Path;
import hwpimg.render.Device;
import hwpimg.render.RenderContext;
import hwpimg.util.ByteList;
import hwpimg.util.DoubleList;
import hwpimg.util.IntList;
import hwpimg.util.MathUtil;
import hwpimg.util.Str;

/**
 * [한글] EMF 그림을 그린다.
 *
 * Plays an Enhanced Metafile (EMF) into a box on the page: world transform,
 * window/viewport mapping, paths, pens, brushes, fonts, Unicode text and
 * device-independent bitmaps. EMF+ records in comments are skipped; the GDI
 * records that dual EMF+ files carry are drawn.
 */
public final class EmfPlayer {
    public static final int MAX_RECORDS = 2000000;

    private interface EmitFn {
        void call(Path p, boolean fill, boolean stroke);
    }

    private interface PxFn {
        double call(long i);
    }

    private static class Rec {
        private ByteList d;
        private int start;
        private int size;

        public Rec(ByteList d, int start, int size) {
            this.d = d;
            this.start = start;
            this.size = size;
        }

        public long u32(int o) {
            if (o + 4 > size) return 0;
            int p = start + o;
            return (long) d.get(p) | ((long) d.get(p + 1) << 8) | ((long) d.get(p + 2) << 16)
                    | ((long) d.get(p + 3) << 24);
        }

        public int i32(int o) {
            long v = u32(o);
            return (int) (v >= 0x80000000L ? v - 0x100000000L : v);
        }

        public int u16(int o) {
            if (o + 2 > size) return 0;
            return d.get(start + o) | (d.get(start + o + 1) << 8);
        }

        public int i16(int o) {
            int v = u16(o);
            return v >= 0x8000 ? v - 0x10000 : v;
        }

        public double f32(int o) {
            float f = Float.intBitsToFloat(i32(o));
            if (!Double.isFinite(f)) return 0;
            return f;
        }

        public int size() { return size; }
        public int at(int o) { return start + o; }
        public int u8(int o) { return d.get(start + o); }
        public ByteList data() { return d; }
        public boolean has(int o, int len) { return o <= size && len <= size - o; }

        /** BITMAPINFO at (offBmi, cbBmi) followed by the bits at (offBits, cbBits), as one packed DIB. */
        public ByteList dib(long offBmi, long cbBmi, long offBits, long cbBits) {
            ByteList out = new ByteList();
            if (cbBmi <= 0 || !has(MathUtil.clampSize(offBmi), MathUtil.clampSize(cbBmi))) return out;
            if (cbBits < 0 || !has(MathUtil.clampSize(offBits), MathUtil.clampSize(cbBits))) return out;
            out.addRange(d, at(MathUtil.clampSize(offBmi)), (at(MathUtil.clampSize(offBmi)) + (int) cbBmi));
            out.addRange(d, at(MathUtil.clampSize(offBits)), (at(MathUtil.clampSize(offBits)) + (int) cbBits));
            return out;
        }
    }

    private static void multiply(double[] a, double[] b, double[] out) {
        // out = a then b (apply a first): x' = b(a(x)).
        double[] r = new double[6];
        r[0] = a[0] * b[0] + a[1] * b[2];
        r[1] = a[0] * b[1] + a[1] * b[3];
        r[2] = a[2] * b[0] + a[3] * b[2];
        r[3] = a[2] * b[1] + a[3] * b[3];
        r[4] = a[4] * b[0] + a[5] * b[2] + b[4];
        r[5] = a[4] * b[1] + a[5] * b[3] + b[5];
        for (int i = 0; i < 6; i++) {
            out[i] = r[i];
        }
    }

    // namespace
    public static boolean isEmf(ByteList d) {
        if (d.size() < 88) return false;
        Rec h = new Rec(d, 0, d.size());
        return h.u32(0) == 1 && h.u32(40) == 0x464D4520L && h.u32(4) >= 88 && h.u32(4) <= (long) d.size();
    }

    public static void play(RenderContext ctx, Device dev, ByteList d, double x, double y, double w, double h) {
        if (!isEmf(d) || w <= 0 || h <= 0) return;
        Rec hdr = new Rec(d, 0, d.size());
        double[] bounds = {(double) hdr.i32(8), (double) hdr.i32(12), (double) hdr.i32(16), (double) hdr.i32(20)};
        double[] frame = {(double) hdr.i32(24), (double) hdr.i32(28), (double) hdr.i32(32), (double) hdr.i32(36)};
        double devX = hdr.i32(72);
        double devY = hdr.i32(76);
        double mmX = hdr.i32(80);
        double mmY = hdr.i32(84);
        double pxPerMmX = devX > 0 && mmX > 0 ? devX / mmX : 3.78;
        double pxPerMmY = devY > 0 && mmY > 0 ? devY / mmY : 3.78;
        // Picture frame in device pixels.
        double fx0 = frame[0] * pxPerMmX / 100;
        double fy0 = frame[1] * pxPerMmY / 100;
        double fx1 = frame[2] * pxPerMmX / 100;
        double fy1 = frame[3] * pxPerMmY / 100;
        if (fx1 - fx0 < 1 || fy1 - fy0 < 1) {
            fx0 = bounds[0];
            fy0 = bounds[1];
            fx1 = bounds[2] + 1;
            fy1 = bounds[3] + 1;
        }
        if (fx1 <= fx0 || fy1 <= fy0) return;
        MetaPainter painter = new MetaPainter(ctx, dev);
        painter.setEmf(true);
        painter.setDeviceResolution(pxPerMmX, pxPerMmY);
        double sx = w / (fx1 - fx0);
        double sy = h / (fy1 - fy0);
        painter.setDeviceMap(sx, sy, x - fx0 * sx, y - fy0 * sy);
        boolean[] inPath = {false};
        Path[] path = {new Path()}; // current path bracket (page HWPUNIT)
        boolean figureOpen = false;
        EmitFn emit = (p, fill, stroke) -> {
            if (inPath[0]) {
                path[0].append(p);
            } else {
                painter.fillAndStroke(p, fill, stroke);
            }
        };
        dev.pushClip(x, y, w, h);
        int pos = 0;
        int n = 0;
        while (pos + 8 <= d.size() && n++ < MAX_RECORDS) {
            Rec head = new Rec(d, pos, d.size() - pos);
            long type = head.u32(0);
            long size = head.u32(4);
            if (size < 8 || (size & 3) != 0 || MathUtil.clampSize(size) > d.size() - pos) break;
            Rec r = new Rec(d, pos, MathUtil.clampSize(size));
            pos += MathUtil.clampSize(size);
            MetaPainter.State st = painter.state();
            if (type == 14) break; // EOF
            switch ((int) type) {
                case 9:
                    st.winExtX = r.i32(8);
                    st.winExtY = r.i32(12);
                    break;
                case 10:
                    st.winOrgX = r.i32(8);
                    st.winOrgY = r.i32(12);
                    break;
                case 11:
                    st.vpExtX = r.i32(8);
                    st.vpExtY = r.i32(12);
                    break;
                case 12:
                    st.vpOrgX = r.i32(8);
                    st.vpOrgY = r.i32(12);
                    break;
                case 17:
                    st.mapMode = r.i32(8);
                    break;
                case 18:
                    st.bkMode = r.i32(8);
                    break;
                case 19:
                    st.fillMode = r.i32(8);
                    break;
                case 22:
                    st.textAlign = r.i32(8);
                    break;
                case 24:
                    st.textColor = (int) (r.u32(8) & 0xFFFFFF);
                    break;
                case 25:
                    st.bkColor = (int) (r.u32(8) & 0xFFFFFF);
                    break;
                case 33:
                    painter.save();
                    break;
                case 34:
                    painter.restore(r.i32(8));
                    break;
                case 35:
                    // SETWORLDTRANSFORM
                    for (int i = 0; i < 6; i++) {
                        st.world[i] = r.f32(8 + 4 * i);
                    }
                    break;
                case 36:
                    {
                        // MODIFYWORLDTRANSFORM
                        double[] xf = new double[6];
                        for (int i = 0; i < 6; i++) {
                            xf[i] = r.f32(8 + 4 * i);
                        }
                        long mode = r.u32(32);
                        if (mode == 1) {
                            double[] id = {1, 0, 0, 1, 0, 0};
                            for (int i = 0; i < 6; i++) {
                                st.world[i] = id[i];
                            }
                        } else if (mode == 2) {
                            multiply(xf, st.world, st.world);
                        } else if (mode == 3) {
                            multiply(st.world, xf, st.world);
                        } else if (mode == 4) {
                            for (int i = 0; i < 6; i++) {
                                st.world[i] = xf[i];
                            }
                        }
                        break;
                    }
                case 37:
                    painter.selectObject(r.i32(8));
                    break;
                case 40:
                    painter.deleteObject(r.i32(8));
                    break;
                case 38:
                    {
                        // CREATEPEN
                        MetaObject o = new MetaObject();
                        o.type = MetaObject.PEN;
                        o.pen.style = r.i32(12) & 0xF;
                        o.pen.width = Math.abs(r.i32(16));
                        o.pen.color = (int) (r.u32(24) & 0xFFFFFF);
                        painter.setObject(r.i32(8), o);
                        break;
                    }
                case 95:
                    {
                        // EXTCREATEPEN
                        MetaObject o = new MetaObject();
                        o.type = MetaObject.PEN;
                        long style = r.u32(28);
                        o.pen.style = (int) (style & 0xF);
                        o.pen.width = (style & 0x00010000L) != 0 ? (double) r.u32(32) : 0.0;
                        if (r.u32(36) == 1) {
                            o.pen.style = MetaPen.NULL_STYLE; // BS_NULL brush
                        }
                        o.pen.color = (int) (r.u32(40) & 0xFFFFFF);
                        painter.setObject(r.i32(8), o);
                        break;
                    }
                case 39:
                    {
                        // CREATEBRUSHINDIRECT
                        MetaObject o = new MetaObject();
                        o.type = MetaObject.BRUSH;
                        o.brush.style = r.i32(12);
                        o.brush.color = (int) (r.u32(16) & 0xFFFFFF);
                        o.brush.hatch = r.i32(20);
                        if (o.brush.style > 2) {
                            o.brush.style = MetaBrush.SOLID;
                        }
                        painter.setObject(r.i32(8), o);
                        break;
                    }
                case 93:
                // CREATEDIBPATTERNBRUSHPT
                case 94:
                    {
                        // CREATEMONOBRUSH
                        MetaObject o = new MetaObject();
                        o.type = MetaObject.BRUSH;
                        o.brush.color = MetaPainter.averageColor(r.dib(r.u32(16), r.u32(20), r.u32(24), r.u32(28)));
                        painter.setObject(r.i32(8), o);
                        break;
                    }
                case 82:
                    {
                        // EXTCREATEFONTINDIRECTW
                        MetaObject o = new MetaObject();
                        o.type = MetaObject.FONT;
                        o.font.height = r.i32(12);
                        o.font.width = r.i32(16);
                        o.font.escapement = r.i32(20);
                        o.font.weight = r.i32(28);
                        if (r.has(32, 8)) {
                            o.font.italic = r.u8(32) != 0;
                            o.font.underline = r.u8(33) != 0;
                            o.font.strikeOut = r.u8(34) != 0;
                            o.font.charset = r.u8(35);
                        }
                        for (int i = 0; i < 32 && r.has(40 + 2 * i, 2); i++) {
                            int c = r.u16(40 + 2 * i);
                            if (c == 0) break;
                            o.font.face += (char) c;
                        }
                        painter.setObject(r.i32(8), o);
                        break;
                    }
                case 49:
                    {
                        // CREATEPALETTE
                        MetaObject o = new MetaObject();
                        o.type = MetaObject.OTHER;
                        painter.setObject(r.i32(8), o);
                        break;
                    }
                case 27:
                    // MOVETOEX
                    st.curX = r.i32(8);
                    st.curY = r.i32(12);
                    if (inPath[0]) {
                        painter.moveTo(path[0], st.curX, st.curY);
                        figureOpen = true;
                    }
                    break;
                case 54:
                    {
                        // LINETO
                        double nx = r.i32(8);
                        double ny = r.i32(12);
                        if (inPath[0]) {
                            if (!figureOpen) {
                                painter.moveTo(path[0], st.curX, st.curY);
                            }
                            painter.lineTo(path[0], nx, ny);
                            figureOpen = true;
                        } else {
                            Path p = new Path();
                            painter.moveTo(p, st.curX, st.curY);
                            painter.lineTo(p, nx, ny);
                            painter.fillAndStroke(p, false, true);
                        }
                        st.curX = nx;
                        st.curY = ny;
                        break;
                    }
                case 2:
                case 3:
                case 4:
                case 5:
                case 6:
                case 85:
                case 86:
                case 87:
                case 88:
                case 89:
                    {
                        boolean small = type >= 85;
                        // 2 bezier, 3 polygon, 4 polyline, 5 bezierTo, 6 polylineTo
                        long kind = small ? type - 83 : type;
                        long count = r.u32(24);
                        int step = small ? 4 : 8;
                        if (count <= 0 || !r.has(28, MathUtil.clampSize(count) * step)) break;
                        PxFn px = (i) -> {
                            int o = 28 + MathUtil.clampSize(i) * step;
                            return small ? r.i16(o) : r.i32(o);
                        };
                        PxFn py = (i) -> {
                            int o = 28 + MathUtil.clampSize(i) * step + step / 2;
                            return small ? r.i16(o) : r.i32(o);
                        };
                        Path p = new Path();
                        boolean to = kind == 5 || kind == 6;
                        long first = 0;
                        if (to) {
                            if (inPath[0] && figureOpen) {
                                // continue the open figure
                            } else {
                                painter.moveTo(p, st.curX, st.curY);
                            }
                        } else {
                            painter.moveTo(p, px.call(0), py.call(0));
                            first = 1;
                        }
                        if (kind == 2 || kind == 5) {
                            for (long i = first; i + 2 < count; i += 3) {
                                painter.cubicTo(p, px.call(i), py.call(i), px.call(i + 1), py.call(i + 1),
                                        px.call(i + 2), py.call(i + 2));
                            }
                        } else {
                            for (long i = first; i < count; i++) {
                                painter.lineTo(p, px.call(i), py.call(i));
                            }
                        }
                        if (kind == 3) {
                            p.close();
                        }
                        if (to) {
                            st.curX = px.call(count - 1);
                            st.curY = py.call(count - 1);
                        }
                        if (inPath[0]) {
                            if (to && figureOpen) {
                                // Append without the leading move: replay the segments onto the path.
                                IntList verbs = p.verbs();
                                DoubleList c = p.coords();
                                int ci = 0;
                                for (int k2 = 0; k2 < verbs.size(); k2++) {
                                    int v = verbs.get(k2);
                                    if (v == Path.LINE) {
                                        path[0].lineTo(c.get(ci), c.get(ci + 1));
                                        ci += 2;
                                    } else if (v == Path.CUBIC) {
                                        path[0].cubicTo(c.get(ci), c.get(ci + 1), c.get(ci + 2), c.get(ci + 3),
                                                c.get(ci + 4), c.get(ci + 5));
                                        ci += 6;
                                    } else if (v == Path.MOVE) {
                                        ci += 2;
                                    }
                                }
                            } else {
                                path[0].append(p);
                            }
                            figureOpen = kind != 3;
                        } else {
                            painter.fillAndStroke(p, kind == 3, true);
                        }
                        break;
                    }
                case 7:
                case 8:
                case 90:
                case 91:
                    {
                        // POLYPOLYLINE(16), POLYPOLYGON(16)
                        boolean small = type >= 90;
                        boolean polygon = type == 8 || type == 91;
                        long polys = r.u32(24);
                        long total = r.u32(28);
                        int step = small ? 4 : 8;
                        if (polys <= 0 || polys > 1000000 || total <= 0) break;
                        int ptStart = 32 + MathUtil.clampSize(polys) * 4;
                        if (!r.has(ptStart, MathUtil.clampSize(total) * step)) break;
                        Path p = new Path();
                        long idx = 0;
                        for (long k = 0; k < polys; k++) {
                            long cnt = r.u32(32 + MathUtil.clampSize(k) * 4);
                            if (cnt <= 0 || idx + cnt > total) break;
                            for (long i = 0; i < cnt; i++) {
                                int o = ptStart + MathUtil.clampSize(idx + i) * step;
                                double vx = small ? r.i16(o) : r.i32(o);
                                double vy = small ? r.i16(o + step / 2) : r.i32(o + step / 2);
                                if (i == 0) {
                                    painter.moveTo(p, vx, vy);
                                } else {
                                    painter.lineTo(p, vx, vy);
                                }
                            }
                            if (polygon) {
                                p.close();
                            }
                            idx += cnt;
                        }
                        emit.call(p, polygon, true);
                        break;
                    }
                case 42:
                case 43:
                case 44:
                    {
                        // ELLIPSE, RECTANGLE, ROUNDRECT
                        double l = r.i32(8);
                        double t = r.i32(12);
                        double rr = r.i32(16);
                        double b = r.i32(20);
                        Path p = new Path();
                        if (type == 42) {
                            painter.ellipse(p, l, t, rr, b);
                        } else if (type == 43) {
                            painter.moveTo(p, l, t);
                            painter.lineTo(p, rr, t);
                            painter.lineTo(p, rr, b);
                            painter.lineTo(p, l, b);
                            p.close();
                        } else {
                            painter.roundRect(p, l, t, rr, b, r.i32(24), r.i32(28));
                        }
                        emit.call(p, true, true);
                        break;
                    }
                case 45:
                case 46:
                case 47:
                case 55:
                    {
                        // ARC, CHORD, PIE, ARCTO
                        Path p = new Path();
                        int mode = type == 46 ? 1 : type == 47 ? 2 : 0;
                        boolean arcTo = type == 55;
                        if (arcTo && !(inPath[0] && figureOpen)) {
                            painter.moveTo(p, st.curX, st.curY);
                        }
                        painter.arc(p, r.i32(8), r.i32(12), r.i32(16), r.i32(20), r.i32(24), r.i32(28), r.i32(32),
                                r.i32(36), mode, arcTo);
                        if (arcTo) {
                            // Current position moves to the end of the arc.
                            double cx = (r.i32(8) + r.i32(16)) / 2.0;
                            double cy = (r.i32(12) + r.i32(20)) / 2.0;
                            double rx = Math.abs(r.i32(16) - r.i32(8)) / 2.0;
                            double ry = Math.abs(r.i32(20) - r.i32(12)) / 2.0;
                            if (rx > 0 && ry > 0) {
                                double a = Math.atan2(-(r.i32(36) - cy) / ry, (r.i32(32) - cx) / rx);
                                st.curX = cx + rx * Math.cos(a);
                                st.curY = cy - ry * Math.sin(a);
                            }
                        }
                        emit.call(p, mode != 0, true);
                        if (inPath[0]) {
                            figureOpen = mode == 0;
                        }
                        break;
                    }
                case 59:
                    // BEGINPATH
                    inPath[0] = true;
                    path[0] = new Path();
                    figureOpen = false;
                    break;
                case 60:
                    // ENDPATH
                    inPath[0] = false;
                    break;
                case 61:
                    // CLOSEFIGURE
                    if (inPath[0]) {
                        path[0].close();
                        figureOpen = false;
                    }
                    break;
                case 68:
                    // ABORTPATH
                    inPath[0] = false;
                    path[0] = new Path();
                    break;
                case 62:
                case 63:
                case 64:
                    // FILLPATH, STROKEANDFILLPATH, STROKEPATH
                    inPath[0] = false;
                    painter.fillAndStroke(path[0], type != 64, type != 62);
                    path[0] = new Path();
                    break;
                case 67:
                    {
                        // SELECTCLIPPATH: approximated by the path's bounding box
                        DoubleList b = new DoubleList();
                        if (path[0].bounds(b)) {
                            // Convert back from page units to device units for clipDevice.
                            double ix0 = (b.get(0) - (x - fx0 * sx)) / sx;
                            double iy0 = (b.get(1) - (y - fy0 * sy)) / sy;
                            double ix1 = (b.get(2) - (x - fx0 * sx)) / sx;
                            double iy1 = (b.get(3) - (y - fy0 * sy)) / sy;
                            painter.clipDevice(ix0, iy0, ix1, iy1, r.u32(8) == 5);
                        }
                        path[0] = new Path();
                        inPath[0] = false;
                        break;
                    }
                case 30:
                    // INTERSECTCLIPRECT
                    painter.intersectClip(r.i32(8), r.i32(12), r.i32(16), r.i32(20));
                    break;
                case 75:
                    {
                        // EXTSELECTCLIPRGN
                        long cb = r.u32(8);
                        long mode = r.u32(12);
                        if (cb < 32) {
                            if (mode == 5) {
                                painter.resetClip();
                            }
                        } else if (mode == 5 || mode == 1) {
                            painter.clipDevice(r.i32(32), r.i32(36), r.i32(40), r.i32(44), mode == 5);
                        }
                        break;
                    }
                case 83:
                case 84:
                    {
                        // EXTTEXTOUTA, EXTTEXTOUTW
                        double tx = r.i32(36);
                        double ty = r.i32(40);
                        long nChars = r.u32(44);
                        long offStr = r.u32(48);
                        int options = (int) r.u32(52);
                        double[] rect = {(double) r.i32(56), (double) r.i32(60), (double) r.i32(64),
                                (double) r.i32(68)};
                        long offDx = r.u32(72);
                        if (nChars <= 0 || nChars > 100000) {
                            if ((options & 2) != 0) {
                                painter.fillRect(rect[0], rect[1], rect[2], rect[3], st.bkColor);
                            }
                            break;
                        }
                        boolean wide = type == 84;
                        int bytes = MathUtil.clampSize(nChars) * (wide ? 2 : 1);
                        if (!r.has(MathUtil.clampSize(offStr), bytes)) break;
                        StringBuilder s = new StringBuilder();
                        if (wide) {
                            for (long i = 0; i < nChars; i++) {
                                s.append((char) r.u16(MathUtil.clampSize(offStr + 2 * i)));
                            }
                        } else {
                            Str.set(s, MetaPainter.decodeAnsi(r.data(), r.at(MathUtil.clampSize(offStr)), bytes,
                                    st.font.charset));
                        }
                        DoubleList dx = new DoubleList();
                        int stride = (options & 0x2000) != 0 ? 8 : 4; // ETO_PDY: x and y advances
                        if (offDx > 0 && r.has(MathUtil.clampSize(offDx), MathUtil.clampSize(nChars) * stride)) {
                            for (long i = 0; i < nChars && MathUtil.clampSize(i) < s.length(); i++) {
                                dx.add(r.i32(MathUtil.clampSize(offDx) + MathUtil.clampSize(i) * stride));
                            }
                            // Surrogate pairs: the second unit carries no advance of its own.
                        }
                        boolean hasRect = rect[2] > rect[0] && rect[3] > rect[1];
                        painter.text(tx, ty, s.toString(), dx, options, hasRect ? rect : null);
                        break;
                    }
                case 81:
                    {
                        // STRETCHDIBITS
                        ByteList dib = r.dib(r.u32(48), r.u32(52), r.u32(56), r.u32(60));
                        painter.bitmap(dib, r.i32(32), r.i32(36), r.i32(40), r.i32(44), r.i32(8 + 16), r.i32(28),
                                r.i32(72), r.i32(76), r.u32(68));
                        break;
                    }
                case 80:
                    {
                        // SETDIBITSTODEVICE
                        ByteList dib = r.dib(r.u32(48), r.u32(52), r.u32(56), r.u32(60));
                        double cw = r.i32(40);
                        double ch = r.i32(44);
                        painter.bitmap(dib, r.i32(32), r.i32(36), cw, ch, r.i32(24), r.i32(28), cw, ch, 0x00CC0020L);
                        break;
                    }
                case 76:
                case 77:
                    {
                        // BITBLT, STRETCHBLT
                        double dxp = r.i32(24);
                        double dyp = r.i32(28);
                        double dw = r.i32(32);
                        double dh = r.i32(36);
                        long rop = r.u32(40);
                        long cbBmi = r.u32(88);
                        if (cbBmi == 0) {
                            painter.patBlt(dxp, dyp, dw, dh, rop);
                            break;
                        }
                        ByteList dib = r.dib(r.u32(84), cbBmi, r.u32(92), r.u32(96));
                        double sw = type == 77 ? r.i32(100) : dw;
                        double shh = type == 77 ? r.i32(104) : dh;
                        painter.bitmap(dib, r.i32(44), r.i32(48), sw, shh, dxp, dyp, dw, dh, rop);
                        break;
                    }
                default:
                    break;
            }
        }
        dev.popClip();
    }

    private EmfPlayer() {}
}
