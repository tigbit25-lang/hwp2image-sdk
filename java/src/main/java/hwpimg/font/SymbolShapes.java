// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.font;

import hwpimg.raster.Path;

/**
 * [한글] 내장 글꼴에 없는 한컴 사용자 영역 기호와 기하 도형을 직접 그리는 표.
 *
 * Shapes and widths, measured in Hancom PDF output, of symbols no bundled font has.
 */
public final class SymbolShapes {
    // [한글] 도형 종류.
    private static final int RECT = 0;        // 채운 사각형
    private static final int FRAME = 1;       // 테두리 사각형 (t: 선 두께)
    private static final int DIAMOND = 2;     // 채운 마름모
    private static final int TRI_RIGHT = 3;   // 채운 삼각형
    private static final int TRI_UP = 4;
    private static final int TRI_DOWN = 5;
    private static final int DISC = 6;        // 채운 원
    private static final int RING = 7;        // 테두리 원
    private static final int LINES = 8;       // 괘선 조각 (parts: 1 왼쪽, 2 오른쪽, 4 위, 8 아래)
    private static final int DOTTED = 9;      // 점선 가로 괘선
    private static final int DOUBLE = 10;     // 이중 가로 괘선 (t: 아래 선 두께)
    private static final int KEY = 11;        // 모서리가 둥글고 오른쪽 아래가 두꺼운 네모 (parts: 1 가로 막대, 2 세로 막대)
    private static final int CORNER = 12;     // 모서리 선 (parts: 1 왼쪽 위, 2 오른쪽 아래)
    private static final int TURN_LEFT = 13;  // 왼쪽으로 도는 반원 화살표

    // [한글] 한컴 2020~2024 PDF의 글자에서 잰 값 (1000 단위, 세로는 기준선 위가 +).
    // {codePoint, kind, width, x0, y0, x1, y1, t, parts}
    private static final int[][] SHAPES = {
        {0x02D1, TRI_DOWN, 218, 42, 255, 169, 368, 0, 0},
        {0x2043, RECT, 200, 20, 300, 180, 415, 0, 0},
        {0x21B6, TURN_LEFT, 1000, 80, 160, 930, 640, 50, 0},
        {0x231C, CORNER, 970, 261, 400, 718, 850, 40, 1},
        {0x231F, CORNER, 970, 261, -108, 718, 338, 40, 2},
        {0x25AE, RECT, 890, 260, -30, 625, 745, 0, 0},
        {0x25FB, FRAME, 970, 241, 40, 735, 534, 45, 0},
        {0x25FC, RECT, 970, 237, 30, 747, 540, 0, 0},
        {0x25FD, FRAME, 970, 300, 89, 681, 469, 40, 0},
        {0x25FE, RECT, 970, 300, 89, 681, 469, 0, 0},
        {0x26AA, RING, 1373, 154, -192, 1215, 869, 70, 0},
        {0x26AB, DISC, 1373, 120, -225, 1253, 895, 0, 0},
        {0x2758, RECT, 970, 443, -94, 542, 757, 0, 0},
        {0x2759, RECT, 970, 373, -94, 612, 757, 0, 0},
        {0x275A, RECT, 1000, 319, -119, 694, 746, 0, 0},
        {0x2981, DISC, 1000, 386, 305, 602, 522, 0, 0},
        {0xF0A0, RECT, 240, 55, 270, 185, 400, 0, 0},
        {0xF02EA, FRAME, 1000, 270, 120, 730, 580, 35, 0},
        {0xF02EC, FRAME, 1000, 361, 208, 639, 486, 35, 1},
        {0xF02EE, DIAMOND, 1000, 183, 44, 817, 677, 0, 0},
        {0xF02EF, DIAMOND, 1000, 361, 208, 639, 486, 0, 0},
        {0xF02F2, TRI_UP, 1000, 380, 290, 620, 500, 0, 0},
        {0xF02FB, TRI_RIGHT, 970, 380, 193, 593, 443, 0, 0},
        {0xF02FC, TRI_RIGHT, 488, 10, 163, 469, 539, 0, 0},
        {0xF03A7, KEY, 1000, 44, -117, 972, 815, 28, 1},
        {0xF03A8, KEY, 1000, 44, -117, 972, 815, 28, 3},
        {0xF03C5, KEY, 1000, 37, -110, 973, 830, 28, 0},
        {0xF03DA, KEY, 1000, 28, -118, 982, 837, 28, 0},
        // 가는 괘선 조각
        {0xF0806, LINES, 500, 0, 0, 0, 0, 46, 2 | 8},
        {0xF0807, LINES, 500, 0, 0, 0, 0, 46, 1 | 2 | 8},
        {0xF0808, LINES, 500, 0, 0, 0, 0, 46, 1 | 8},
        {0xF0809, LINES, 500, 0, 0, 0, 0, 46, 2 | 4 | 8},
        {0xF080A, LINES, 500, 0, 0, 0, 0, 46, 1 | 2 | 4 | 8},
        {0xF080B, LINES, 500, 0, 0, 0, 0, 46, 1 | 4 | 8},
        {0xF080C, LINES, 500, 0, 0, 0, 0, 46, 2 | 4},
        {0xF080D, LINES, 500, 0, 0, 0, 0, 46, 1 | 2 | 4},
        {0xF080E, LINES, 500, 0, 0, 0, 0, 46, 1 | 4},
        {0xF080F, LINES, 500, 0, 0, 0, 0, 46, 1 | 2},
        {0xF0810, LINES, 500, 0, 0, 0, 0, 46, 4 | 8},
        // 굵은 괘선 조각
        {0xF0811, LINES, 500, 0, 0, 0, 0, 90, 2 | 8},
        {0xF0812, LINES, 500, 0, 0, 0, 0, 90, 1 | 2 | 8},
        {0xF0813, LINES, 500, 0, 0, 0, 0, 90, 1 | 8},
        {0xF0814, LINES, 500, 0, 0, 0, 0, 90, 2 | 4 | 8},
        {0xF0815, LINES, 500, 0, 0, 0, 0, 90, 1 | 2 | 4 | 8},
        {0xF0816, LINES, 500, 0, 0, 0, 0, 90, 1 | 4 | 8},
        {0xF0817, LINES, 500, 0, 0, 0, 0, 90, 2 | 4},
        {0xF0818, LINES, 500, 0, 0, 0, 0, 90, 1 | 2 | 4},
        {0xF0819, LINES, 500, 0, 0, 0, 0, 90, 1 | 4},
        {0xF081A, LINES, 500, 0, 0, 0, 0, 90, 1 | 2},
        {0xF081B, LINES, 500, 0, 0, 0, 0, 90, 4 | 8},
        {0xF081C, DOTTED, 500, 0, 304, 500, 340, 0, 0},
        {0xF0827, DOUBLE, 500, 0, 232, 500, 413, 40, 0},
        {0xF0832, DOUBLE, 500, 0, 195, 500, 413, 78, 0},
        {0xF0848, LINES, 500, 0, 0, 0, 0, 46, 1 | 2},
    };

    private static int[] find(int codePoint) {
        for (int[] s : SHAPES) {
            if (s[0] == codePoint) return s;
        }
        return null;
    }

    // 사각형. reverse 는 안쪽을 비울 때 쓰는 반대 방향.
    private static void rect(Path p, double x0, double y0, double x1, double y1, boolean reverse) {
        p.moveTo(x0, y0);
        if (reverse) {
            p.lineTo(x0, y1);
            p.lineTo(x1, y1);
            p.lineTo(x1, y0);
        } else {
            p.lineTo(x1, y0);
            p.lineTo(x1, y1);
            p.lineTo(x0, y1);
        }
        p.close();
    }

    // 타원. reverse 는 안쪽을 비울 때 쓰는 반대 방향.
    private static void ellipse(Path p, double cx, double cy, double rx, double ry, boolean reverse) {
        final double k = 0.5522847498307936;  // 사분원을 베지에 곡선으로 그리는 계수
        final double s = reverse ? -ry : ry;
        p.moveTo(cx + rx, cy);
        p.cubicTo(cx + rx, cy + s * k, cx + rx * k, cy + s, cx, cy + s);
        p.cubicTo(cx - rx * k, cy + s, cx - rx, cy + s * k, cx - rx, cy);
        p.cubicTo(cx - rx, cy - s * k, cx - rx * k, cy - s, cx, cy - s);
        p.cubicTo(cx + rx * k, cy - s, cx + rx, cy - s * k, cx + rx, cy);
        p.close();
    }

    // 모서리가 둥근 사각형.
    private static void roundRect(Path p, double x0, double y0, double x1, double y1, double rx, double ry, boolean reverse) {
        if (reverse) {
            p.moveTo(x0 + rx, y0);
            p.quadTo(x0, y0, x0, y0 + ry);
            p.lineTo(x0, y1 - ry);
            p.quadTo(x0, y1, x0 + rx, y1);
            p.lineTo(x1 - rx, y1);
            p.quadTo(x1, y1, x1, y1 - ry);
            p.lineTo(x1, y0 + ry);
            p.quadTo(x1, y0, x1 - rx, y0);
        } else {
            p.moveTo(x0 + rx, y0);
            p.lineTo(x1 - rx, y0);
            p.quadTo(x1, y0, x1, y0 + ry);
            p.lineTo(x1, y1 - ry);
            p.quadTo(x1, y1, x1 - rx, y1);
            p.lineTo(x0 + rx, y1);
            p.quadTo(x0, y1, x0, y1 - ry);
            p.lineTo(x0, y0 + ry);
            p.quadTo(x0, y0, x0 + rx, y0);
        }
        p.close();
    }

    /** [한글] 이 표에 있는 기호인지. True when `codePoint` has a shape here. */
    public static boolean has(int codePoint) {
        return find(codePoint) != null;
    }

    /** [한글] 글자 폭 (1000 단위). 표에 없으면 -1. Advance in 1/1000 em, or -1. */
    public static int width(int codePoint) {
        final int[] s = find(codePoint);
        return s == null ? -1 : s[2];
    }

    /** [한글] 기호의 채우기 패스 (NONZERO). 세로는 기준선에서 잰다. Fill path with the pen at `x` on `baseline`. */
    public static Path path(int codePoint, double x, double baseline, double em, double scaleX) {
        Path p = new Path();
        final int[] s = find(codePoint);
        if (s == null) return p;
        final double ux = em * scaleX / 1000.0;
        final double uy = em / 1000.0;
        final double x0 = x + s[3] * ux, x1 = x + s[5] * ux;
        final double y0 = baseline - s[6] * uy, y1 = baseline - s[4] * uy;  // 위, 아래
        final double tx = s[7] * ux, ty = s[7] * uy;
        final double cx = (x0 + x1) / 2, cy = (y0 + y1) / 2;
        switch (s[1]) {
            case RECT:
                rect(p, x0, y0, x1, y1, false);
                break;
            case FRAME:
                if (s[8] == 1) {  // 빈 마름모
                    p.moveTo(cx, y0); p.lineTo(x1, cy); p.lineTo(cx, y1); p.lineTo(x0, cy); p.close();
                    double ix = tx * 1.41, iy = ty * 1.41;
                    p.moveTo(cx, y0 + iy); p.lineTo(x0 + ix, cy); p.lineTo(cx, y1 - iy); p.lineTo(x1 - ix, cy); p.close();
                    break;
                }
                rect(p, x0, y0, x1, y1, false);
                rect(p, x0 + tx, y0 + ty, x1 - tx, y1 - ty, true);
                break;
            case DIAMOND:
                p.moveTo(cx, y0); p.lineTo(x1, cy); p.lineTo(cx, y1); p.lineTo(x0, cy); p.close();
                break;
            case TRI_RIGHT:
                p.moveTo(x0, y0); p.lineTo(x1, cy); p.lineTo(x0, y1); p.close();
                break;
            case TRI_UP:
                p.moveTo(cx, y0); p.lineTo(x1, y1); p.lineTo(x0, y1); p.close();
                break;
            case TRI_DOWN:
                p.moveTo(x0, y0); p.lineTo(x1, y0); p.lineTo(cx, y1); p.close();
                break;
            case DISC:
                ellipse(p, cx, cy, (x1 - x0) / 2, (y1 - y0) / 2, false);
                break;
            case RING:
                ellipse(p, cx, cy, (x1 - x0) / 2, (y1 - y0) / 2, false);
                ellipse(p, cx, cy, (x1 - x0) / 2 - tx, (y1 - y0) / 2 - ty, true);
                break;
            case LINES: {
                // 선은 글자 칸 끝까지 그어 이웃 글자와 이어진다. 가운데는 폭의 절반, 기준선 위 0.353em.
                final double mx = x + 250 * ux, my = baseline - 353 * uy;
                final double right = x + s[2] * ux;
                final double top = baseline - 860 * uy, bottom = baseline + 160 * uy;
                final boolean l = (s[8] & 1) != 0, r = (s[8] & 2) != 0;
                final boolean u = (s[8] & 4) != 0, d = (s[8] & 8) != 0;
                if (l || r) rect(p, l ? x : mx - tx / 2, my - ty / 2, r ? right : mx + tx / 2, my + ty / 2, false);
                if (u || d) rect(p, mx - tx / 2, u ? top : my - ty / 2, mx + tx / 2, d ? bottom : my + ty / 2, false);
                break;
            }
            case DOTTED: {
                final int dots = 7;
                final double step = (x1 - x0) / dots;
                for (int i = 0; i < dots; i++) rect(p, x0 + step * i + step * 0.25, y0, x0 + step * i + step * 0.75, y1, false);
                break;
            }
            case DOUBLE:
                rect(p, x0, y0, x1, y0 + 40 * uy, false);
                rect(p, x0, y1 - ty, x1, y1, false);
                break;
            case KEY: {
                final double rx = 90 * ux, ry = 90 * uy;
                roundRect(p, x0, y0, x1, y1, rx, ry, false);
                roundRect(p, x0 + tx, y0 + ty, x1 - tx * 2, y1 - ty * 2, rx, ry, true);
                final double mx = (x0 + x1 - tx) / 2, my = (y0 + y1 - ty) / 2;
                final double half = 270;
                if ((s[8] & 1) != 0) rect(p, mx - half * ux, my - 20 * uy, mx + half * ux, my + 20 * uy, false);
                if ((s[8] & 2) != 0) rect(p, mx - 20 * ux, my - half * uy, mx + 20 * ux, my + half * uy, false);
                break;
            }
            case CORNER:
                if (s[8] == 1) {
                    rect(p, x0, y0, x1, y0 + ty, false);
                    rect(p, x0, y0, x0 + tx, y1, false);
                } else {
                    rect(p, x0, y1 - ty, x1, y1, false);
                    rect(p, x1 - tx, y0, x1, y1, false);
                }
                break;
            default: {
                // 반원 호와 왼쪽 아래의 화살촉
                final double left = x0 + 150 * ux;
                final double rx = (x1 - left) / 2, ry = 330 * uy;
                final double ox = left + rx, oy = y0 + ry;
                final int steps = 24;
                final double PI = 3.14159265358979323846;
                for (int i = 0; i <= steps; i++) {
                    double a = PI + PI * i / steps;
                    double px = ox + rx * Math.cos(a), py = oy + ry * Math.sin(a);
                    if (i == 0) p.moveTo(px, py); else p.lineTo(px, py);
                }
                for (int i = steps; i >= 0; i--) {
                    double a = PI + PI * i / steps;
                    p.lineTo(ox + (rx - tx) * Math.cos(a), oy + (ry - ty) * Math.sin(a));
                }
                p.close();
                p.moveTo(x0, oy - 60 * uy);
                p.lineTo(x0 + 330 * ux, oy - 10 * uy);
                p.lineTo(left + 10 * ux, y1);
                p.close();
                break;
            }
        }
        return p;
    }

    private SymbolShapes() {}
}
