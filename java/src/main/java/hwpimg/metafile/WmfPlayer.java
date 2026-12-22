// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.metafile;

import hwpimg.raster.Path;
import hwpimg.render.Device;
import hwpimg.render.RenderContext;
import hwpimg.util.ByteList;
import hwpimg.util.DoubleList;
import hwpimg.util.MathUtil;

/**
 * [한글] WMF 그림을 그린다.
 *
 * Plays a Windows Metafile (WMF, with or without the placeable header) into a
 * box on the page: pens, brushes, fonts, lines, polygons, rectangles,
 * ellipses, arcs, text and device-independent bitmaps.
 */
public final class WmfPlayer {
    public static final int PLACEABLE_KEY = 0x9AC6CDD7;
    /** Most records played from one metafile. */
    public static final int MAX_RECORDS = 2000000;

    private static class Reader {
        private ByteList d;
        private int start;
        private int end;

        public Reader(ByteList d, int start, int end) {
            this.d = d;
            this.start = start;
            this.end = end;
        }

        public int u16(int word) {
            int o = start + word * 2;
            if (o + 2 > end) return 0;
            return d.get(o) | (d.get(o + 1) << 8);
        }

        public int s16(int word) {
            int v = u16(word);
            return v >= 0x8000 ? v - 0x10000 : v;
        }

        public long u32(int word) { return (long) u16(word) | ((long) u16(word + 1) << 16); }
        public int words() { return (end - start) / 2; }
        public int bytes(int word) { return start + word * 2; }
        public ByteList data() { return d; }

        public int bytesLeft(int word) {
            int o = start + word * 2;
            return o >= end ? 0 : end - o;
        }

        public ByteList copy(int word) {
            int o = start + word * 2;
            if (o >= end) return new ByteList();
            return d.sub(o, end);
        }
    }

    private static int le32(ByteList d, int o) {
        if (o + 4 > d.size()) return 0;
        return d.get(o) | (d.get(o + 1) << 8) | (d.get(o + 2) << 16) | (d.get(o + 3) << 24);
    }

    private static int le16(ByteList d, int o) {
        if (o + 2 > d.size()) return 0;
        return d.get(o) | (d.get(o + 1) << 8);
    }

    private static int s16(ByteList d, int o) {
        int v = le16(d, o);
        return v >= 0x8000 ? v - 0x10000 : v;
    }

    private static int headerStart(ByteList d) { return le32(d, 0) == PLACEABLE_KEY ? 22 : 0; }

    // Average colour of a packed DIB (COLORREF), for pattern brushes.
    private static int averageColor(ByteList dib) { return MetaPainter.averageColor(dib); }

    private static void growBounds(double[] b, double x, double y) {
        b[0] = Math.min(b[0], x);
        b[1] = Math.min(b[1], y);
        b[2] = Math.max(b[2], x);
        b[3] = Math.max(b[3], y);
    }

    // namespace
    public static boolean isWmf(ByteList d) {
        if (d.size() < 18) return false;
        int h = headerStart(d);
        if (h == 22 && d.size() < 40) return false;
        int type = le16(d, h);
        int headerSize = le16(d, h + 2);
        int version = le16(d, h + 4);
        return (type == 1 || type == 2) && headerSize == 9 && (version == 0x0100 || version == 0x0300);
    }

    public static void play(RenderContext ctx, Device dev, ByteList d, double x, double y, double w, double h) {
        if (!isWmf(d) || w <= 0 || h <= 0) return;
        int start = headerStart(d) + 18;
        // Frame: the placeable bounding box, else the first window, else the extent of the drawing.
        double[] frame = {0, 0, 0, 0};
        boolean haveFrame = false;
        if (start == 40) {
            frame[0] = s16(d, 6);
            frame[1] = s16(d, 8);
            frame[2] = s16(d, 10);
            frame[3] = s16(d, 12);
            haveFrame = frame[2] != frame[0] && frame[3] != frame[1];
        }
        boolean hasWindow = false;
        double[] bounds = {1e18, 1e18, -1e18, -1e18};
        {
            int p = start;
            int n = 0;
            while (p + 6 <= d.size() && n++ < MAX_RECORDS) {
                int size = le32(d, p);
                int fn = le16(d, p + 4);
                if (Integer.compareUnsigned(size, 3) < 0 || p + MathUtil.clampSize(size & 0xFFFFFFFFL) * 2 > d.size()
                        || fn == 0) {
                    break;
                }
                Reader r = new Reader(d, p + 6, p + MathUtil.clampSize(size & 0xFFFFFFFFL) * 2);
                if (fn == 0x020C) {
                    hasWindow = true;
                }
                if (!hasWindow && !haveFrame) {
                    if (fn == 0x0214 || fn == 0x0213) {
                        growBounds(bounds, r.s16(1), r.s16(0));
                    } else if (fn == 0x041B || fn == 0x0418 || fn == 0x061C) {
                        int o = fn == 0x061C ? 2 : 0;
                        growBounds(bounds, r.s16(o + 3), r.s16(o + 2));
                        growBounds(bounds, r.s16(o + 1), r.s16(o));
                    } else if (fn == 0x0325 || fn == 0x0324) {
                        int count = r.s16(0);
                        for (int i = 0; i < count && 2 + 2 * i < r.words(); i++) {
                            growBounds(bounds, r.s16(1 + 2 * i), r.s16(2 + 2 * i));
                        }
                    }
                }
                p += MathUtil.clampSize(size & 0xFFFFFFFFL) * 2;
            }
        }
        if (!haveFrame && !hasWindow) {
            if (bounds[2] <= bounds[0] || bounds[3] <= bounds[1]) return;
            for (int i = 0; i < 4; i++) {
                frame[i] = bounds[i];
            }
            haveFrame = true;
        }
        MetaPainter painter = new MetaPainter(ctx, dev);
        painter.setEmf(false);
        painter.setDeviceMap(w, h, x, y);
        MetaPainter.State st0 = painter.state();
        if (haveFrame) {
            st0.winOrgX = frame[0];
            st0.winOrgY = frame[1];
            st0.winExtX = frame[2] - frame[0];
            st0.winExtY = frame[3] - frame[1];
            st0.winExtSet = true;
        }
        dev.pushClip(x, y, w, h);
        int p = start;
        int n = 0;
        while (p + 6 <= d.size() && n++ < MAX_RECORDS) {
            int size = le32(d, p);
            int fn = le16(d, p + 4);
            if (Integer.compareUnsigned(size, 3) < 0 || p + MathUtil.clampSize(size & 0xFFFFFFFFL) * 2 > d.size()
                    || fn == 0) {
                break;
            }
            Reader r = new Reader(d, p + 6, p + MathUtil.clampSize(size & 0xFFFFFFFFL) * 2);
            p += MathUtil.clampSize(size & 0xFFFFFFFFL) * 2;
            MetaPainter.State st = painter.state();
            switch (fn) {
                case 0x020B:
                    // SETWINDOWORG
                    st.winOrgX = r.s16(1);
                    st.winOrgY = r.s16(0);
                    break;
                case 0x020C:
                    // SETWINDOWEXT (a zero extent is invalid and ignored)
                    if (r.s16(1) != 0 && r.s16(0) != 0) {
                        st.winExtX = r.s16(1);
                        st.winExtY = r.s16(0);
                        st.winExtSet = true;
                    }
                    break;
                case 0x020F:
                    // OFFSETWINDOWORG
                    st.winOrgX += r.s16(1);
                    st.winOrgY += r.s16(0);
                    break;
                case 0x0410:
                    // SCALEWINDOWEXT
                    if (r.s16(2) != 0 && r.s16(0) != 0) {
                        st.winExtX = st.winExtX * r.s16(3) / r.s16(2);
                        st.winExtY = st.winExtY * r.s16(1) / r.s16(0);
                    }
                    break;
                case 0x0103:
                    st.mapMode = r.u16(0);
                    break;
                case 0x0201:
                    st.bkColor = (int) (r.u32(0) & 0xFFFFFF);
                    break;
                case 0x0209:
                    st.textColor = (int) (r.u32(0) & 0xFFFFFF);
                    break;
                case 0x0102:
                    st.bkMode = r.u16(0);
                    break;
                case 0x0106:
                    st.fillMode = r.u16(0);
                    break;
                case 0x012E:
                    st.textAlign = r.u16(0);
                    break;
                case 0x001E:
                    painter.save();
                    break;
                case 0x0127:
                    painter.restore(r.s16(0));
                    break;
                case 0x012D:
                    painter.selectObject(r.u16(0));
                    break;
                case 0x01F0:
                    painter.deleteObject(r.u16(0));
                    break;
                case 0x02FA:
                    {
                        // CREATEPENINDIRECT
                        MetaObject o = new MetaObject();
                        o.type = MetaObject.PEN;
                        o.pen.style = r.u16(0);
                        o.pen.width = Math.abs(r.s16(1));
                        o.pen.color = (int) (r.u32(3) & 0xFFFFFF);
                        painter.addObject(o);
                        break;
                    }
                case 0x02FC:
                    {
                        // CREATEBRUSHINDIRECT
                        MetaObject o = new MetaObject();
                        o.type = MetaObject.BRUSH;
                        o.brush.style = r.u16(0);
                        o.brush.color = (int) (r.u32(1) & 0xFFFFFF);
                        o.brush.hatch = r.u16(3);
                        if (o.brush.style > 2) {
                            o.brush.style = MetaBrush.SOLID;
                        }
                        painter.addObject(o);
                        break;
                    }
                case 0x0142:
                // DIBCREATEPATTERNBRUSH
                case 0x01F9:
                    {
                        // CREATEPATTERNBRUSH
                        MetaObject o = new MetaObject();
                        o.type = MetaObject.BRUSH;
                        o.brush.color = averageColor(r.copy(2));
                        painter.addObject(o);
                        break;
                    }
                case 0x02FB:
                    {
                        // CREATEFONTINDIRECT
                        MetaObject o = new MetaObject();
                        o.type = MetaObject.FONT;
                        o.font.height = r.s16(0);
                        o.font.width = r.s16(1);
                        o.font.escapement = r.s16(2);
                        o.font.weight = r.s16(4);
                        ByteList b = r.data();
                        int from = r.bytes(5);
                        int left = r.bytesLeft(5);
                        if (left >= 8) {
                            o.font.italic = b.get(from) != 0;
                            o.font.underline = b.get(from + 1) != 0;
                            o.font.strikeOut = b.get(from + 2) != 0;
                            o.font.charset = b.get(from + 3);
                            int len = 0;
                            while (8 + len < left && len < 32 && b.get(from + 8 + len) != 0) {
                                len++;
                            }
                            o.font.face = MetaPainter.decodeAnsi(b, from + 8, len, o.font.charset == 0 ? 129
                                    : o.font.charset);
                        }
                        painter.addObject(o);
                        break;
                    }
                case 0x00F7:
                // CREATEPALETTE
                case 0x06FF:
                    {
                        // CREATEREGION
                        MetaObject o = new MetaObject();
                        o.type = MetaObject.OTHER;
                        painter.addObject(o);
                        break;
                    }
                case 0x0214:
                    // MOVETO
                    st.curX = r.s16(1);
                    st.curY = r.s16(0);
                    break;
                case 0x0213:
                    {
                        // LINETO
                        Path path = new Path();
                        painter.moveTo(path, st.curX, st.curY);
                        painter.lineTo(path, r.s16(1), r.s16(0));
                        painter.fillAndStroke(path, false, true);
                        st.curX = r.s16(1);
                        st.curY = r.s16(0);
                        break;
                    }
                case 0x0325:
                // POLYLINE
                case 0x0324:
                    {
                        // POLYGON
                        int count = r.s16(0);
                        if (count < 2 || 1 + 2 * count > r.words()) break;
                        Path path = new Path();
                        for (int i = 0; i < count; i++) {
                            if (i == 0) {
                                painter.moveTo(path, r.s16(1), r.s16(2));
                            } else {
                                painter.lineTo(path, r.s16(1 + 2 * i), r.s16(2 + 2 * i));
                            }
                        }
                        if (fn == 0x0324) {
                            path.close();
                        }
                        painter.fillAndStroke(path, fn == 0x0324, true);
                        break;
                    }
                case 0x0538:
                    {
                        // POLYPOLYGON
                        int polys = r.u16(0);
                        int pt = 1 + polys;
                        Path path = new Path();
                        for (int k = 0; k < polys; k++) {
                            int count = r.u16(1 + k);
                            if (pt + count * 2 > r.words()) break;
                            for (int i = 0; i < count; i++) {
                                double px = r.s16(pt + 2 * i);
                                double py = r.s16(pt + 2 * i + 1);
                                if (i == 0) {
                                    painter.moveTo(path, px, py);
                                } else {
                                    painter.lineTo(path, px, py);
                                }
                            }
                            if (count > 0) {
                                path.close();
                            }
                            pt += count * 2;
                        }
                        painter.fillAndStroke(path, true, true);
                        break;
                    }
                case 0x041B:
                    {
                        // RECTANGLE
                        Path path = new Path();
                        double l = r.s16(3);
                        double t = r.s16(2);
                        double rr = r.s16(1);
                        double b = r.s16(0);
                        painter.moveTo(path, l, t);
                        painter.lineTo(path, rr, t);
                        painter.lineTo(path, rr, b);
                        painter.lineTo(path, l, b);
                        path.close();
                        painter.fillAndStroke(path, true, true);
                        break;
                    }
                case 0x061C:
                    {
                        // ROUNDRECT
                        Path path = new Path();
                        painter.roundRect(path, r.s16(5), r.s16(4), r.s16(3), r.s16(2), r.s16(1), r.s16(0));
                        painter.fillAndStroke(path, true, true);
                        break;
                    }
                case 0x0418:
                    {
                        // ELLIPSE
                        Path path = new Path();
                        painter.ellipse(path, r.s16(3), r.s16(2), r.s16(1), r.s16(0));
                        painter.fillAndStroke(path, true, true);
                        break;
                    }
                case 0x0817:
                // ARC
                case 0x081A:
                // PIE
                case 0x0830:
                    {
                        // CHORD
                        Path path = new Path();
                        int mode = fn == 0x0817 ? 0 : fn == 0x081A ? 2 : 1;
                        painter.arc(path, r.s16(7), r.s16(6), r.s16(5), r.s16(4), r.s16(3), r.s16(2), r.s16(1),
                                r.s16(0), mode, false);
                        painter.fillAndStroke(path, mode != 0, true);
                        break;
                    }
                case 0x041F:
                    {
                        // SETPIXEL
                        double px = r.s16(3);
                        double py = r.s16(2);
                        painter.fillRect(px, py, px + 1, py + 1, (int) (r.u32(0) & 0xFFFFFF));
                        break;
                    }
                case 0x0521:
                    {
                        // TEXTOUT
                        int len = r.s16(0);
                        if (len <= 0 || len > r.bytesLeft(1)) break;
                        int after = 1 + (len + 1) / 2;
                        String s = MetaPainter.decodeAnsi(r.data(), r.bytes(1), len, st.font.charset);
                        painter.text(r.s16(after + 1), r.s16(after), s, new DoubleList(), 0, null);
                        break;
                    }
                case 0x0A32:
                    {
                        // EXTTEXTOUT
                        double ty = r.s16(0);
                        double tx = r.s16(1);
                        int len = r.s16(2);
                        int options = r.u16(3);
                        int at = 4;
                        double[] rect = {0, 0, 0, 0};
                        boolean hasRect = (options & 6) != 0 && r.words() >= 8;
                        if (hasRect) {
                            rect[0] = r.s16(4);
                            rect[1] = r.s16(5);
                            rect[2] = r.s16(6);
                            rect[3] = r.s16(7);
                            at = 8;
                        }
                        if (len < 0 || len > r.bytesLeft(at)) {
                            break;
                        }
                        String s = MetaPainter.decodeAnsi(r.data(), r.bytes(at), len, st.font.charset);
                        DoubleList dx = new DoubleList();
                        int dxAt = at + (len + 1) / 2;
                        if (r.words() >= dxAt + len) {
                            // One advance per byte; double-byte characters take the sum of their two entries.
                            int bi = 0;
                            ByteList b = r.data();
                            int from = r.bytes(at);
                            for (int ci = 0; ci < s.length() && bi < len; ci++) {
                                double a = r.s16(dxAt + bi);
                                boolean dbcs = b.get(from + bi) >= 0x80 && s.charAt(ci) >= 0x80 && bi + 1 < len;
                                if (dbcs) {
                                    a += r.s16(dxAt + bi + 1);
                                }
                                bi += dbcs ? 2 : 1;
                                dx.add(a);
                            }
                        }
                        painter.text(tx, ty, s, dx, options, hasRect ? rect : null);
                        break;
                    }
                case 0x0F43:
                    {
                        // STRETCHDIB
                        long rop = r.u32(0);
                        painter.bitmap(r.copy(11), r.s16(6), r.s16(5), r.s16(4), r.s16(3), r.s16(10), r.s16(9),
                                r.s16(8), r.s16(7), rop);
                        break;
                    }
                case 0x0B41:
                    {
                        // DIBSTRETCHBLT
                        long rop = r.u32(0);
                        if (size == 0x0B + 3) {
                            painter.patBlt(r.s16(10), r.s16(9), r.s16(8), r.s16(7), rop);
                        } else {
                            painter.bitmap(r.copy(10), r.s16(5), r.s16(4), r.s16(3), r.s16(2), r.s16(9), r.s16(8),
                                    r.s16(7), r.s16(6), rop);
                        }
                        break;
                    }
                case 0x0940:
                    {
                        // DIBBITBLT
                        long rop = r.u32(0);
                        if (size == 0x09 + 3) {
                            painter.patBlt(r.s16(8), r.s16(7), r.s16(6), r.s16(5), rop);
                        } else {
                            double wd = r.s16(5);
                            double ht = r.s16(4);
                            painter.bitmap(r.copy(8), r.s16(3), r.s16(2), wd, ht, r.s16(7), r.s16(6), wd, ht, rop);
                        }
                        break;
                    }
                case 0x061D:
                    // PATBLT
                    painter.patBlt(r.s16(5), r.s16(4), r.s16(3), r.s16(2), r.u32(0));
                    break;
                case 0x0416:
                    // INTERSECTCLIPRECT
                    painter.intersectClip(r.s16(3), r.s16(2), r.s16(1), r.s16(0));
                    break;
                case 0x012C:
                    // SELECTCLIPREGION
                    painter.resetClip();
                    break;
                default:
                    break;
            }
        }
        dev.popClip();
    }

    private WmfPlayer() {}
}
