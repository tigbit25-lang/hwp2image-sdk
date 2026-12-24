// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.metafile;

import hwpimg.util.ByteList;
import hwpimg.util.DoubleList;
import hwpimg.util.IntList;

/**
 * [한글] 간단한 WMF 작성기 (차트 그림과 OLE 이름표 그림이 함께 쓴다). 단위는 1/1440 인치.
 * A small WMF writer shared by the chart renderer and the OLE package label.
 */
final class WmfWriter {
    // 글꼴 이름 "굴림" (CP949).
    private static final byte[] FACE = {(byte) 0xB1, (byte) 0xBC, (byte) 0xB8, (byte) 0xB2};

    private interface Put16Fn {
        void call(int v);
    }

    private int w;
    private int h;
    private ByteList body = new ByteList();
    private int maxRecord = 0;
    private int objects = 0;

    public WmfWriter(int w, int h) {
        this.w = w;
        this.h = h;
        record(0x0103, IntList.values(8)); // SETMAPMODE: MM_ANISOTROPIC
        record(0x020B, IntList.values(0, 0)); // SETWINDOWORG
        record(0x020C, IntList.values(h, w)); // SETWINDOWEXT
        record(0x0102, IntList.values(1)); // SETBKMODE: TRANSPARENT
    }

    public void rect(double x0, double y0, double x1, double y1, int fill, int line) {
        select(fill, line, 0);
        record(0x041B, IntList.values(r(y1), r(x1), r(y0), r(x0)));
        release();
    }

    public void polygon(DoubleList pts, int fill, int line) {
        select(fill, line, 0);
        points(0x0324, pts);
        release();
    }

    public void polyline(DoubleList pts, int color, double width) {
        select(-1, color, width);
        points(0x0325, pts);
        release();
    }

    /** align: 0 왼쪽, 1 가운데, 2 오른쪽. (x, y)는 글자 칸의 세로 가운데. */
    public void text(double x, double y, String s, double size, int color, int align, boolean bold) {
        if (s.isEmpty()) return;
        // 글꼴 이름 "굴림" (CP949), 32바이트.
        ByteList face = new ByteList(32, 0);
        for (int i = 0; i < 4; i++) {
            face.set(i, FACE[i] & 0xFF);
        }
        // LOGFONT16: 높이(음수 = 글자 크기), 너비, 기울기, 방향, 굵기, (기울임, 밑줄), (취소선, 문자 집합 129),
        // (출력 정밀도, 자르기 정밀도), (품질, 피치) + 글꼴 이름.
        IntList words = IntList.values(-r(size), 0, 0, 0, bold ? 700 : 400, 0, 129 << 8, 0, 0);
        for (int i = 0; i < 32; i += 2) {
            words.add(face.get(i) | (face.get(i + 1) << 8));
        }
        record(0x02FB, words); // CREATEFONTINDIRECT
        record(0x012D, IntList.values(0)); // SELECTOBJECT
        record(0x0209, IntList.values(color & 0xFFFF, (color >> 16) & 0xFFFF)); // SETTEXTCOLOR
        int ta = align == 1 ? 6 : align == 2 ? 2 : 0;
        record(0x012E, IntList.values(ta)); // SETTEXTALIGN (TA_TOP)
        IntList t = IntList.values(s.length());
        for (int i = 0; i < s.length(); i += 2) {
            int lo = s.charAt(i) & 0xFF;
            int hi = i + 1 < s.length() ? s.charAt(i + 1) & 0xFF : 0;
            t.add(lo | (hi << 8));
        }
        t.add(r(y - size * 0.55));
        t.add(r(x));
        record(0x0521, t); // TEXTOUT
        record(0x01F0, IntList.values(0)); // DELETEOBJECT
    }

    public ByteList finish() {
        record(0x0000, new IntList()); // EOF
        ByteList out = new ByteList();
        Put16Fn put16 = (v) -> {
            out.add(v & 0xFF);
            out.add((v >> 8) & 0xFF);
        };
        Put16Fn put32 = (v) -> {
            put16.call(v & 0xFFFF);
            put16.call(v >>> 16);
        };
        // 위치 지정 머리 (placeable header): 틀 = 창 전체.
        int[] head = {0xCDD7, 0x9AC6, 0, 0, 0, w, h, 1440, 0, 0};
        int sum = 0;
        for (int i = 0; i < 10; i++) {
            sum ^= head[i] & 0xFFFF;
        }
        for (int i = 0; i < 10; i++) {
            put16.call(head[i]);
        }
        put16.call(sum);
        put16.call(1);
        put16.call(9);
        put16.call(0x0300);
        put32.call(9 + body.size() / 2);
        put16.call(2);
        put32.call(maxRecord);
        put16.call(0);
        out.addAll(body);
        return out;
    }

    private static int r(double v) {
        double c = Math.max(-32000.0, Math.min(32000.0, v));
        return (int) Math.floor(c + 0.5);
    }

    private void record(int fn, IntList words) {
        int size = 3 + words.size();
        maxRecord = Math.max(maxRecord, size);
        for (int i = 0; i < 2; i++) {
            body.add((size >>> 8 * i) & 0xFF);
        }
        body.add((size >>> 16) & 0xFF);
        body.add((size >>> 24) & 0xFF);
        body.add(fn & 0xFF);
        body.add((fn >> 8) & 0xFF);
        for (int k = 0; k < words.size(); k++) {
            int v = words.get(k);
            body.add(v & 0xFF);
            body.add((v >> 8) & 0xFF);
        }
    }

    private void points(int fn, DoubleList pts) {
        int n = pts.size() / 2;
        if (n < 2) return;
        IntList w = IntList.values(n);
        for (int i = 0; i < n; i++) {
            w.add(r(pts.get(2 * i)));
            w.add(r(pts.get(2 * i + 1)));
        }
        record(fn, w);
    }

    // 펜(0번)과 붓(1번)을 만들어 고른다. fill/line < 0 이면 없음.
    private void select(int fill, int line, double width) {
        record(0x02FA, IntList.values(line < 0 ? 5 : 0, r(width), 0, line < 0 ? 0 : line & 0xFFFF, line < 0 ? 0
                : (line >> 16) & 0xFF));
        record(0x012D, IntList.values(0));
        record(0x02FC, IntList.values(fill < 0 ? 1 : 0, fill < 0 ? 0 : fill & 0xFFFF, fill < 0 ? 0
                : (fill >> 16) & 0xFF, 0));
        record(0x012D, IntList.values(1));
    }

    private void release() {
        record(0x01F0, IntList.values(0));
        record(0x01F0, IntList.values(1));
    }
}
