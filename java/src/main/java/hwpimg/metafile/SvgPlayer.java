// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.metafile;

import hwpimg.raster.Path;
import hwpimg.raster.Rasterizer;
import hwpimg.render.Device;
import hwpimg.render.ShapeRenderer;
import hwpimg.util.ByteList;
import hwpimg.xml.XmlElement;
import hwpimg.xml.XmlParser;

import java.util.HashMap;
import java.util.Map;
import java.util.TreeMap;

/**
 * [한글] SVG 그림을 그린다. 자주 쓰는 부분만 다룬다: svg(viewBox), g, rect, circle, ellipse, line,
 * polyline, polygon, path(모든 명령), transform, fill/stroke/opacity, style 속성, 선형·원형 그러데이션
 * (정지점 색의 평균으로 칠함). 글자(text)와 필터는 그리지 않는다.
 *
 * Plays an SVG picture into a box on the page (C++ SvgPlayer).
 */
public final class SvgPlayer {
    /** Most elements drawn from one picture. */
    public static final int MAX_ELEMENTS = 200000;

    private static final double PI = Math.PI;

    private SvgPlayer() {}

    // 2차원 변환 행렬 (x' = a x + c y + e, y' = b x + d y + f).
    private static final class Matrix {
        double a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;

        Matrix times(Matrix m) { // this * m (m 을 먼저 적용)
            Matrix r = new Matrix();
            r.a = a * m.a + c * m.b;
            r.b = b * m.a + d * m.b;
            r.c = a * m.c + c * m.d;
            r.d = b * m.c + d * m.d;
            r.e = a * m.e + c * m.f + e;
            r.f = b * m.e + d * m.f + f;
            return r;
        }

        double scale() { return Math.sqrt(Math.abs(a * d - b * c)); }
    }

    // 물려받는 스타일.
    private static final class Style {
        int fill = 0xFF000000;
        int stroke = 0;
        double strokeWidth = 1;
        double fillOpacity = 1;
        double strokeOpacity = 1;
        double opacity = 1;
        int fillRule = Rasterizer.NONZERO;

        Style copy() {
            Style s = new Style();
            s.fill = fill;
            s.stroke = stroke;
            s.strokeWidth = strokeWidth;
            s.fillOpacity = fillOpacity;
            s.strokeOpacity = strokeOpacity;
            s.opacity = opacity;
            s.fillRule = fillRule;
            return s;
        }
    }

    private static final class Player {
        final Device dev;
        final Map<String, Integer> paints = new HashMap<>();
        int count = 0;

        Player(Device d) { dev = d; }
    }

    private static boolean isSpace(char ch) { return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == ','; }

    // C 의 atof 처럼 앞쪽 숫자 부분만 읽는다.
    private static double atof(String v) {
        int i = 0;
        int n = v.length();
        while (i < n && (v.charAt(i) == ' ' || v.charAt(i) == '\t' || v.charAt(i) == '\n' || v.charAt(i) == '\r')) i++;
        int start = i;
        if (i < n && (v.charAt(i) == '-' || v.charAt(i) == '+')) i++;
        boolean digits = false;
        while (i < n && Character.isDigit(v.charAt(i))) {
            i++;
            digits = true;
        }
        if (i < n && v.charAt(i) == '.') {
            i++;
            while (i < n && Character.isDigit(v.charAt(i))) {
                i++;
                digits = true;
            }
        }
        if (!digits) return 0;
        if (i < n && (v.charAt(i) == 'e' || v.charAt(i) == 'E')) {
            int j = i + 1;
            if (j < n && (v.charAt(j) == '-' || v.charAt(j) == '+')) j++;
            if (j < n && Character.isDigit(v.charAt(j))) {
                while (j < n && Character.isDigit(v.charAt(j))) j++;
                i = j;
            }
        }
        try {
            return Double.parseDouble(v.substring(start, i));
        } catch (NumberFormatException ex) {
            return 0;
        }
    }

    // 문자열에서 숫자를 차례로 읽는다.
    private static final class NumberReader {
        final String s;
        int pos = 0;

        NumberReader(String text) { s = text; }

        void skip() {
            while (pos < s.length() && isSpace(s.charAt(pos))) pos++;
        }

        boolean hasNumber() {
            skip();
            if (pos >= s.length()) return false;
            char ch = s.charAt(pos);
            return (ch >= '0' && ch <= '9') || ch == '-' || ch == '+' || ch == '.';
        }

        double next() {
            skip();
            int start = pos;
            if (pos < s.length() && (s.charAt(pos) == '-' || s.charAt(pos) == '+')) pos++;
            boolean dot = false;
            while (pos < s.length()) {
                char ch = s.charAt(pos);
                if (ch >= '0' && ch <= '9') {
                    pos++;
                } else if (ch == '.' && !dot) {
                    dot = true;
                    pos++;
                } else if ((ch == 'e' || ch == 'E') && pos + 1 < s.length()) {
                    pos++;
                    if (s.charAt(pos) == '-' || s.charAt(pos) == '+') pos++;
                } else {
                    break;
                }
            }
            if (pos == start) {
                pos++;
                return 0;
            }
            return atof(s.substring(start, pos));
        }

        boolean flag() {
            skip();
            if (pos < s.length() && (s.charAt(pos) == '0' || s.charAt(pos) == '1')) return s.charAt(pos++) == '1';
            return next() != 0;
        }
    }

    private static double length(String v, double fallback, double percentOf) {
        if (v.isEmpty()) return fallback;
        double n = atof(v);
        if (v.indexOf('%') >= 0) return percentOf * n / 100;
        if (v.contains("mm")) return n * 96 / 25.4;
        if (v.contains("cm")) return n * 96 / 2.54;
        if (v.contains("in")) return n * 96;
        if (v.contains("pt")) return n * 96 / 72;
        return n;
    }

    private static double length(String v, double fallback) { return length(v, fallback, 0); }

    private static int hexDigit(char ch) {
        if (ch >= '0' && ch <= '9') return ch - '0';
        if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
        if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
        return 0;
    }

    private static String trim(String v) {
        int a = 0;
        int b = v.length();
        while (a < b && (v.charAt(a) == ' ' || v.charAt(a) == '\t' || v.charAt(a) == '\n' || v.charAt(a) == '\r')) a++;
        while (b > a && (v.charAt(b - 1) == ' ' || v.charAt(b - 1) == '\t' || v.charAt(b - 1) == '\n'
                || v.charAt(b - 1) == '\r')) b--;
        return v.substring(a, b);
    }

    private static final String[] NAMES = {"black", "white", "red", "green", "blue", "yellow", "gray", "grey",
        "silver", "maroon", "navy", "olive", "purple", "teal", "lime", "aqua", "cyan", "fuchsia", "magenta", "orange",
        "darkgray", "lightgray", "darkblue", "darkred", "darkgreen", "brown", "pink"};
    private static final int[] NAME_RGB = {0x000000, 0xFFFFFF, 0xFF0000, 0x008000, 0x0000FF, 0xFFFF00, 0x808080,
        0x808080, 0xC0C0C0, 0x800000, 0x000080, 0x808000, 0x800080, 0x008080, 0x00FF00, 0x00FFFF, 0x00FFFF, 0xFF00FF,
        0xFF00FF, 0xFFA500, 0xA9A9A9, 0xD3D3D3, 0x00008B, 0x8B0000, 0x006400, 0xA52A2A, 0xFFC0CB};

    private static int parseColor(String raw, Player pl, int fallback) {
        String v = trim(raw);
        if (v.isEmpty()) return fallback;
        if (v.equals("none") || v.equals("transparent")) return 0;
        if (v.startsWith("url(")) {
            int hash = v.indexOf('#');
            int close = v.indexOf(')');
            if (hash >= 0 && close > hash) {
                Integer p = pl.paints.get(v.substring(hash + 1, close));
                if (p != null) return p;
            }
            return fallback;
        }
        int r = 0;
        int g = 0;
        int b = 0;
        if (v.charAt(0) == '#') {
            if (v.length() >= 7) {
                r = hexDigit(v.charAt(1)) * 16 + hexDigit(v.charAt(2));
                g = hexDigit(v.charAt(3)) * 16 + hexDigit(v.charAt(4));
                b = hexDigit(v.charAt(5)) * 16 + hexDigit(v.charAt(6));
            } else if (v.length() >= 4) {
                r = hexDigit(v.charAt(1)) * 17;
                g = hexDigit(v.charAt(2)) * 17;
                b = hexDigit(v.charAt(3)) * 17;
            }
        } else if (v.startsWith("rgb")) {
            int open = v.indexOf('(');
            String inner = open < 0 ? "" : v.substring(open + 1);
            NumberReader nr = new NumberReader(inner);
            double[] c = {0, 0, 0};
            for (int k = 0; k < 3 && nr.hasNumber(); k++) {
                c[k] = nr.next();
                if (nr.pos < inner.length() && inner.charAt(nr.pos) == '%') {
                    c[k] = c[k] * 255 / 100;
                    nr.pos++;
                }
            }
            r = (int) Math.max(0.0, Math.min(255.0, c[0]));
            g = (int) Math.max(0.0, Math.min(255.0, c[1]));
            b = (int) Math.max(0.0, Math.min(255.0, c[2]));
        } else {
            boolean found = false;
            for (int k = 0; k < NAMES.length; k++) {
                if (v.equals(NAMES[k])) {
                    r = (NAME_RGB[k] >> 16) & 0xFF;
                    g = (NAME_RGB[k] >> 8) & 0xFF;
                    b = NAME_RGB[k] & 0xFF;
                    found = true;
                    break;
                }
            }
            if (!found) return fallback;
        }
        return 0xFF000000 | (r << 16) | (g << 8) | b;
    }

    // 속성 값: style 속성 안의 선언이 표현 속성보다 앞선다.
    private static String prop(XmlElement el, String name) {
        String style = el.attr("style");
        if (!style.isEmpty()) {
            int pos = 0;
            while (pos < style.length()) {
                int end = style.indexOf(';', pos);
                if (end < 0) end = style.length();
                String decl = style.substring(pos, end);
                int colon = decl.indexOf(':');
                if (colon >= 0 && trim(decl.substring(0, colon)).equals(name)) return trim(decl.substring(colon + 1));
                pos = end + 1;
            }
        }
        return el.attr(name);
    }

    private static Matrix parseTransform(String t) {
        Matrix m = new Matrix();
        int pos = 0;
        while (pos < t.length()) {
            int open = t.indexOf('(', pos);
            if (open < 0) break;
            int close = t.indexOf(')', open);
            if (close < 0) break;
            String name = trim(t.substring(pos, open));
            while (!name.isEmpty() && isSpace(name.charAt(0))) name = name.substring(1);
            String args = t.substring(open + 1, close);
            NumberReader nr = new NumberReader(args);
            double[] v = new double[6];
            int n = 0;
            while (n < 6 && nr.hasNumber()) v[n++] = nr.next();
            Matrix op = new Matrix();
            if (name.equals("matrix") && n == 6) {
                op.a = v[0];
                op.b = v[1];
                op.c = v[2];
                op.d = v[3];
                op.e = v[4];
                op.f = v[5];
            } else if (name.equals("translate")) {
                op.e = v[0];
                op.f = n > 1 ? v[1] : 0;
            } else if (name.equals("scale")) {
                op.a = v[0];
                op.d = n > 1 ? v[1] : v[0];
            } else if (name.equals("rotate")) {
                double r = v[0] * PI / 180;
                Matrix rot = new Matrix();
                rot.a = Math.cos(r);
                rot.b = Math.sin(r);
                rot.c = -Math.sin(r);
                rot.d = Math.cos(r);
                if (n >= 3) {
                    Matrix to = new Matrix();
                    Matrix back = new Matrix();
                    to.e = v[1];
                    to.f = v[2];
                    back.e = -v[1];
                    back.f = -v[2];
                    op = to.times(rot).times(back);
                } else {
                    op = rot;
                }
            } else if (name.equals("skewX")) {
                op.c = Math.tan(v[0] * PI / 180);
            } else if (name.equals("skewY")) {
                op.b = Math.tan(v[0] * PI / 180);
            }
            m = m.times(op);
            pos = close + 1;
        }
        return m;
    }

    private static double ang(double ux, double uy, double vx, double vy) {
        return Math.atan2(ux * vy - uy * vx, ux * vx + uy * vy);
    }

    // 끝점 표기 원호를 3차 곡선들로 바꿔 패스에 잇는다.
    private static void arcTo(Path path, double x1, double y1, double rx, double ry, double angle, boolean large,
            boolean sweep, double x2, double y2) {
        if (rx == 0 || ry == 0 || (x1 == x2 && y1 == y2)) {
            path.lineTo(x2, y2);
            return;
        }
        rx = Math.abs(rx);
        ry = Math.abs(ry);
        double phi = angle * PI / 180;
        double cp = Math.cos(phi);
        double sp = Math.sin(phi);
        double dx = (x1 - x2) / 2;
        double dy = (y1 - y2) / 2;
        double xp = cp * dx + sp * dy;
        double yp = -sp * dx + cp * dy;
        double lambda = (xp * xp) / (rx * rx) + (yp * yp) / (ry * ry);
        if (lambda > 1) {
            double s = Math.sqrt(lambda);
            rx *= s;
            ry *= s;
        }
        double num = rx * rx * ry * ry - rx * rx * yp * yp - ry * ry * xp * xp;
        double den = rx * rx * yp * yp + ry * ry * xp * xp;
        double coef = den > 0 ? Math.sqrt(Math.max(0.0, num / den)) : 0;
        if (large == sweep) coef = -coef;
        double cxp = coef * rx * yp / ry;
        double cyp = -coef * ry * xp / rx;
        double cx = cp * cxp - sp * cyp + (x1 + x2) / 2;
        double cy = sp * cxp + cp * cyp + (y1 + y2) / 2;
        double t1 = ang(1, 0, (xp - cxp) / rx, (yp - cyp) / ry);
        double dt = ang((xp - cxp) / rx, (yp - cyp) / ry, (-xp - cxp) / rx, (-yp - cyp) / ry);
        if (!sweep && dt > 0) dt -= 2 * PI;
        if (sweep && dt < 0) dt += 2 * PI;
        int segs = Math.max(1, (int) Math.ceil(Math.abs(dt) / (PI / 2)));
        double step = dt / segs;
        double k = 4.0 / 3.0 * Math.tan(step / 4);
        for (int i = 0; i < segs; i++) {
            double a1 = t1 + i * step;
            double a2 = a1 + step;
            double c1 = Math.cos(a1);
            double s1 = Math.sin(a1);
            double c2 = Math.cos(a2);
            double s2 = Math.sin(a2);
            double p1x = c1 - k * s1;
            double p1y = s1 + k * c1;
            double p2x = c2 + k * s2;
            double p2y = s2 - k * c2;
            path.cubicTo(cx + rx * p1x * cp - ry * p1y * sp, cy + rx * p1x * sp + ry * p1y * cp,
                    cx + rx * p2x * cp - ry * p2y * sp, cy + rx * p2x * sp + ry * p2y * cp,
                    cx + rx * c2 * cp - ry * s2 * sp, cy + rx * c2 * sp + ry * s2 * cp);
        }
    }

    // path 요소의 d 속성.
    private static Path parsePathData(String d) {
        Path path = new Path();
        NumberReader nr = new NumberReader(d);
        char cmd = 0;
        double cx = 0;
        double cy = 0;
        double sx = 0;
        double sy = 0;
        double lcx = 0;
        double lcy = 0;
        char prev = 0;
        boolean open = false;
        int guard = 0;
        while (guard++ < 1000000) {
            nr.skip();
            if (nr.pos >= d.length()) break;
            char ch = d.charAt(nr.pos);
            if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z')) {
                cmd = ch;
                nr.pos++;
                if (cmd == 'Z' || cmd == 'z') {
                    if (open) path.close();
                    cx = sx;
                    cy = sy;
                    open = false;
                    prev = cmd;
                    continue;
                }
            } else if (cmd == 0 || !nr.hasNumber()) {
                nr.pos++;
                continue;
            }
            boolean rel = cmd >= 'a';
            char up = (char) (rel ? cmd - 32 : cmd);
            double ox = rel ? cx : 0;
            double oy = rel ? cy : 0;
            if (!nr.hasNumber()) continue;
            switch (up) {
                case 'M':
                    cx = ox + nr.next();
                    cy = oy + nr.next();
                    path.moveTo(cx, cy);
                    sx = cx;
                    sy = cy;
                    open = true;
                    cmd = rel ? 'l' : 'L';
                    break;
                case 'L':
                    cx = ox + nr.next();
                    cy = oy + nr.next();
                    path.lineTo(cx, cy);
                    break;
                case 'H':
                    cx = ox + nr.next();
                    path.lineTo(cx, cy);
                    break;
                case 'V':
                    cy = oy + nr.next();
                    path.lineTo(cx, cy);
                    break;
                case 'C': {
                    double x1 = ox + nr.next();
                    double y1 = oy + nr.next();
                    double x2 = ox + nr.next();
                    double y2 = oy + nr.next();
                    cx = ox + nr.next();
                    cy = oy + nr.next();
                    path.cubicTo(x1, y1, x2, y2, cx, cy);
                    lcx = x2;
                    lcy = y2;
                    break;
                }
                case 'S': {
                    boolean smooth = prev == 'C' || prev == 'c' || prev == 'S' || prev == 's';
                    double x1 = smooth ? 2 * cx - lcx : cx;
                    double y1 = smooth ? 2 * cy - lcy : cy;
                    double x2 = ox + nr.next();
                    double y2 = oy + nr.next();
                    cx = ox + nr.next();
                    cy = oy + nr.next();
                    path.cubicTo(x1, y1, x2, y2, cx, cy);
                    lcx = x2;
                    lcy = y2;
                    break;
                }
                case 'Q': {
                    double x1 = ox + nr.next();
                    double y1 = oy + nr.next();
                    cx = ox + nr.next();
                    cy = oy + nr.next();
                    path.quadTo(x1, y1, cx, cy);
                    lcx = x1;
                    lcy = y1;
                    break;
                }
                case 'T': {
                    boolean smooth = prev == 'Q' || prev == 'q' || prev == 'T' || prev == 't';
                    double x1 = smooth ? 2 * cx - lcx : cx;
                    double y1 = smooth ? 2 * cy - lcy : cy;
                    cx = ox + nr.next();
                    cy = oy + nr.next();
                    path.quadTo(x1, y1, cx, cy);
                    lcx = x1;
                    lcy = y1;
                    break;
                }
                case 'A': {
                    double rx = nr.next();
                    double ry = nr.next();
                    double rot = nr.next();
                    boolean large = nr.flag();
                    boolean sweep = nr.flag();
                    double x2 = ox + nr.next();
                    double y2 = oy + nr.next();
                    arcTo(path, cx, cy, rx, ry, rot, large, sweep, x2, y2);
                    cx = x2;
                    cy = y2;
                    break;
                }
                default:
                    nr.next();
                    break;
            }
            prev = cmd;
        }
        return path;
    }

    private static void addEllipse(Path path, double cx, double cy, double rx, double ry) {
        final double k = 0.5522847498;
        path.moveTo(cx + rx, cy);
        path.cubicTo(cx + rx, cy + k * ry, cx + k * rx, cy + ry, cx, cy + ry);
        path.cubicTo(cx - k * rx, cy + ry, cx - rx, cy + k * ry, cx - rx, cy);
        path.cubicTo(cx - rx, cy - k * ry, cx - k * rx, cy - ry, cx, cy - ry);
        path.cubicTo(cx + k * rx, cy - ry, cx + rx, cy - k * ry, cx + rx, cy);
        path.close();
    }

    private static int withAlpha(int argb, double alpha) {
        double a = ((argb >>> 24) & 0xFF) * Math.max(0.0, Math.min(1.0, alpha));
        return (int) ((Math.round(a) << 24) | (argb & 0xFFFFFFL));
    }

    private static double number(String v, double fallback) { return v.isEmpty() ? fallback : atof(v); }

    private static void collectPaints(XmlElement el, Map<String, XmlElement> grads) {
        if (el.is("linearGradient") || el.is("radialGradient")) {
            String id = el.attr("id");
            if (!id.isEmpty()) grads.put(id, el);
        }
        for (XmlElement c : el.children) {
            if (!c.isText()) collectPaints(c, grads);
        }
    }

    private static void resolvePaint(String id, Player pl, Map<String, XmlElement> grads) {
        XmlElement g = grads.get(id);
        for (int hop = 0; hop < 8 && g != null; hop++) {
            double r = 0;
            double gr = 0;
            double b = 0;
            double a = 0;
            int n = 0;
            for (XmlElement s : g.childrenNamed("stop")) {
                int c = parseColor(prop(s, "stop-color"), pl, 0xFF000000);
                double op = number(prop(s, "stop-opacity"), 1);
                r += (c >> 16) & 0xFF;
                gr += (c >> 8) & 0xFF;
                b += c & 0xFF;
                a += op;
                n++;
            }
            if (n > 0) {
                int color = (int) (0xFF000000L | (Math.round(r / n) << 16) | (Math.round(gr / n) << 8) | Math.round(b / n));
                pl.paints.put(id, withAlpha(color, a / n));
                return;
            }
            String href = g.attr("href");
            if (href.length() < 2 || href.charAt(0) != '#') return;
            g = grads.get(href.substring(1));
        }
    }

    private static void paint(Player pl, Path local, Matrix m, Style st) {
        Path path = local.transformed(m.a, m.b, m.c, m.d, m.e, m.f);
        int fill = withAlpha(st.fill, st.fillOpacity * st.opacity);
        if (((fill >> 24) & 0xFF) != 0) pl.dev.fillPath(path, fill, st.fillRule);
        int stroke = withAlpha(st.stroke, st.strokeOpacity * st.opacity);
        if (((stroke >> 24) & 0xFF) != 0 && st.strokeWidth > 0) {
            ShapeRenderer.stroke(pl.dev, path, st.strokeWidth * m.scale(), stroke, Device.LINE_SOLID);
        }
    }

    private static void drawElement(Player pl, XmlElement el, Matrix parent, Style inherited, double vbw, double vbh) {
        if (++pl.count > MAX_ELEMENTS) return;
        if (el.is("defs") || el.is("clipPath") || el.is("mask") || el.is("pattern") || el.is("symbol")
                || el.is("linearGradient") || el.is("radialGradient") || el.is("style") || el.is("title")
                || el.is("desc") || el.is("metadata") || el.is("text") || el.is("filter") || el.is("marker")) {
            return;
        }
        if (prop(el, "display").equals("none") || prop(el, "visibility").equals("hidden")) return;
        Style st = inherited.copy();
        String v;
        if (!(v = prop(el, "fill")).isEmpty()) st.fill = parseColor(v, pl, st.fill);
        if (!(v = prop(el, "stroke")).isEmpty()) st.stroke = parseColor(v, pl, st.stroke);
        if (!(v = prop(el, "stroke-width")).isEmpty()) st.strokeWidth = length(v, st.strokeWidth, Math.sqrt(vbw * vbh));
        if (!(v = prop(el, "fill-opacity")).isEmpty()) st.fillOpacity = number(v, 1);
        if (!(v = prop(el, "stroke-opacity")).isEmpty()) st.strokeOpacity = number(v, 1);
        if (!(v = prop(el, "opacity")).isEmpty()) st.opacity *= number(v, 1);
        if (!(v = prop(el, "fill-rule")).isEmpty()) {
            st.fillRule = v.equals("evenodd") ? Rasterizer.EVEN_ODD : Rasterizer.NONZERO;
        }
        Matrix m = parent;
        String tf = el.attr("transform");
        if (!tf.isEmpty()) m = m.times(parseTransform(tf));

        if (el.is("g") || el.is("svg") || el.is("a") || el.is("switch")) {
            if (el.is("svg")) {
                Matrix t = new Matrix();
                t.e = length(el.attr("x"), 0);
                t.f = length(el.attr("y"), 0);
                m = m.times(t);
            }
            for (XmlElement c : el.children) {
                if (!c.isText()) drawElement(pl, c, m, st, vbw, vbh);
            }
            return;
        }
        Path path = new Path();
        if (el.is("rect")) {
            double x = length(el.attr("x"), 0, vbw);
            double y = length(el.attr("y"), 0, vbh);
            double w = length(el.attr("width"), 0, vbw);
            double h = length(el.attr("height"), 0, vbh);
            if (w <= 0 || h <= 0) return;
            double rx = length(el.attr("rx"), -1, vbw);
            double ry = length(el.attr("ry"), -1, vbh);
            if (rx < 0) rx = ry;
            if (ry < 0) ry = rx;
            rx = Math.min(Math.max(0.0, rx), w / 2);
            ry = Math.min(Math.max(0.0, ry), h / 2);
            if (rx > 0 && ry > 0) {
                final double k = 0.5522847498;
                path.moveTo(x + rx, y);
                path.lineTo(x + w - rx, y);
                path.cubicTo(x + w - rx + k * rx, y, x + w, y + ry - k * ry, x + w, y + ry);
                path.lineTo(x + w, y + h - ry);
                path.cubicTo(x + w, y + h - ry + k * ry, x + w - rx + k * rx, y + h, x + w - rx, y + h);
                path.lineTo(x + rx, y + h);
                path.cubicTo(x + rx - k * rx, y + h, x, y + h - ry + k * ry, x, y + h - ry);
                path.lineTo(x, y + ry);
                path.cubicTo(x, y + ry - k * ry, x + rx - k * rx, y, x + rx, y);
                path.close();
            } else {
                path.moveTo(x, y);
                path.lineTo(x + w, y);
                path.lineTo(x + w, y + h);
                path.lineTo(x, y + h);
                path.close();
            }
        } else if (el.is("circle")) {
            double r = length(el.attr("r"), 0, Math.sqrt(vbw * vbh));
            if (r <= 0) return;
            addEllipse(path, length(el.attr("cx"), 0, vbw), length(el.attr("cy"), 0, vbh), r, r);
        } else if (el.is("ellipse")) {
            double rx = length(el.attr("rx"), 0, vbw);
            double ry = length(el.attr("ry"), 0, vbh);
            if (rx <= 0 || ry <= 0) return;
            addEllipse(path, length(el.attr("cx"), 0, vbw), length(el.attr("cy"), 0, vbh), rx, ry);
        } else if (el.is("line")) {
            path.moveTo(length(el.attr("x1"), 0, vbw), length(el.attr("y1"), 0, vbh));
            path.lineTo(length(el.attr("x2"), 0, vbw), length(el.attr("y2"), 0, vbh));
            st.fill = 0;
        } else if (el.is("polyline") || el.is("polygon")) {
            NumberReader nr = new NumberReader(el.attr("points"));
            boolean first = true;
            while (nr.hasNumber()) {
                double x = nr.next();
                if (!nr.hasNumber()) break;
                double y = nr.next();
                if (first) path.moveTo(x, y);
                else path.lineTo(x, y);
                first = false;
            }
            if (first) return;
            if (el.is("polygon")) path.close();
        } else if (el.is("path")) {
            path = parsePathData(el.attr("d"));
        } else {
            return;
        }
        paint(pl, path, m, st);
    }

    private static XmlElement findSvg(XmlElement el, int depth) {
        if (el.is("svg")) return el;
        if (depth > 4) return null;
        for (XmlElement c : el.children) {
            if (c.isText()) continue;
            XmlElement s = findSvg(c, depth + 1);
            if (s != null) return s;
        }
        return null;
    }

    /** [한글] 앞부분에 &lt;svg 가 있고 '&lt;' 로 시작하는 글이면 SVG 로 본다. */
    public static boolean isSvg(ByteList data) {
        int i = 0;
        if (data.size() >= 3 && data.get(0) == 0xEF && data.get(1) == 0xBB && data.get(2) == 0xBF) i = 3;
        while (i < data.size() && (data.get(i) == ' ' || data.get(i) == '\t' || data.get(i) == '\r' || data.get(i) == '\n')) i++;
        if (i >= data.size() || data.get(i) != '<') return false;
        int end = Math.min(data.size(), 4096);
        StringBuilder head = new StringBuilder();
        for (int k = i; k < end; k++) head.append((char) data.get(k));
        return head.indexOf("<svg") >= 0;
    }

    /** [한글] viewBox(없으면 width/height)를 상자에 가운데 맞춰 같은 비율로 넣는다. */
    public static void play(Device dev, ByteList data, double x, double y, double w, double h) {
        XmlElement root;
        try {
            root = XmlParser.parseSalvage(data, new boolean[1]);
        } catch (RuntimeException ex) {
            return;
        }
        if (root == null) return;
        XmlElement svg = findSvg(root, 0);
        if (svg == null) return;
        double vbx = 0;
        double vby = 0;
        double vbw = 0;
        double vbh = 0;
        String vb = svg.attr("viewBox");
        if (!vb.isEmpty()) {
            NumberReader nr = new NumberReader(vb);
            vbx = nr.next();
            vby = nr.next();
            vbw = nr.next();
            vbh = nr.next();
        }
        if (vbw <= 0 || vbh <= 0) {
            vbw = length(svg.attr("width"), 0);
            vbh = length(svg.attr("height"), 0);
            vbx = 0;
            vby = 0;
        }
        if (vbw <= 0 || vbh <= 0 || w <= 0 || h <= 0) return;
        Player pl = new Player(dev);
        Map<String, XmlElement> grads = new TreeMap<>();
        collectPaints(svg, grads);
        for (String id : grads.keySet()) resolvePaint(id, pl, grads);
        double s = Math.min(w / vbw, h / vbh);
        if (svg.attr("preserveAspectRatio").startsWith("none")) s = 0;
        Matrix m = new Matrix();
        if (s > 0) {
            m.a = s;
            m.d = s;
            m.e = x + (w - vbw * s) / 2 - vbx * s;
            m.f = y + (h - vbh * s) / 2 - vby * s;
        } else {
            m.a = w / vbw;
            m.d = h / vbh;
            m.e = x - vbx * m.a;
            m.f = y - vby * m.d;
        }
        Style st = new Style();
        for (XmlElement c : svg.children) {
            if (!c.isText()) drawElement(pl, c, m, st, vbw, vbh);
        }
    }
}
