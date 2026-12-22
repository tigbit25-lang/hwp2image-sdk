// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.metafile;

import hwpimg.io.CfbReader;
import hwpimg.io.Cp949;
import hwpimg.util.ByteList;
import hwpimg.util.DoubleList;
import hwpimg.util.IntList;
import hwpimg.util.Lists;
import hwpimg.util.Str;
import hwpimg.xml.XmlElement;
import hwpimg.xml.XmlParser;

import java.util.ArrayList;
import java.util.Map;
import java.util.TreeMap;

/**
 * [한글] 차트 자료를 읽어 그림(WMF)으로 그린다.
 *
 * 미리보기 그림이 없는 옛 차트 개체(OLE 안의 "Contents" 스트림, VtChart 직렬화 형식)를
 * 읽어 간단한 차트 그림(WMF)을 만든다.
 *  - 한글 예전 버전이 넣은 차트에는 \x02OlePres000 미리보기가 없는 경우가 있다.
 *    그대로 두면 차트 자리가 빈칸으로 나와 내용이 빠진다.
 *  - 형식은 공개 문서가 없어, 저장된 값의 배열(데이터 표), 차트 종류 번호, 제목만 읽는다.
 *  - 그림은 막대(세로/가로), 꺾은선, 영역, 원형, 막대+꺾은선 혼합만 그리고,
 *    나머지 종류는 세로 막대로 대신 그린다. 축 눈금, 범례, 항목 이름을 함께 그린다.
 *  - 만든 WMF는 기존 WmfPlayer로 재생되므로 이미지와 벡터 PDF 모두 같은 경로로 나온다.
 */
public final class VtChart {
    /** 차트 종류 번호 (저장된 값 그대로). */
    public static final int BAR_3D = 0;
    public static final int BAR = 1;
    public static final int LINE_3D = 2;
    public static final int LINE = 3;
    public static final int AREA_3D = 4;
    public static final int AREA = 5;
    public static final int COMBINATION_3D = 8;
    public static final int COMBINATION = 9;
    public static final int HBAR_3D = 10;
    public static final int HBAR = 11;
    public static final int BAR_3D_CLUSTERED = 12;
    public static final int PIE_3D = 13;
    public static final int PIE = 14;
    /** 데이터 표 크기 한도 (손상된 파일 방어). */
    public static final int MAX_CELLS = 200000;
    /** 그릴 계열 수 한도. */
    public static final int MAX_SERIES = 64;
    private static final double NO_VALUE = Double.NaN;
    private static final int[] PALETTE = {0x5B7FD6, 0xFF8C2E, 0xA5A5A5, 0xFFC000, 0x4FA3D8, 0x70AD47, 0x264478,
            0x9E480E, 0x636363, 0x997300, 0x255E91, 0x43682B};
    private static final int PALETTE_SIZE = 12;

    private static final byte[] FACE = {(byte) 0xB1, (byte) 0xBC, (byte) 0xB8, (byte) 0xB2};

    private interface IdxFn {
        int call(String n);
    }

    private interface Put16Fn {
        void call(int v);
    }

    private interface CellFn {
        Cell call(int r, int col);
    }

    private interface LabelFn {
        String call(Cell cl);
    }

    private interface VposFn {
        double call(double v, Scale s);
    }

    private interface FlushFn {
        void call();
    }

    private static class Cell {
        public boolean text = false;
        public boolean present = false;
        public String s = "";
        public double v = NO_VALUE;
    }

    /** ---- WMF 작성 ---- */
    private static class WmfWriter {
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

    /** 축 눈금: [lo, hi]를 1, 2, 5 x 10^n 간격으로 나눈다. */
    private static class Scale {
        public double lo = 0;
        public double hi = 1;
        public double step = 1;
        public int decimals = 0;
    }

    /** 읽어 낸 차트. 문자열은 CP949 바이트 그대로 둔다 (WMF 글자 출력에 그대로 쓴다). */
    public static class Data {
        public int type = BAR;
        public String title = "";
        public ArrayList<String> categories = new ArrayList<>(); // 항목 이름 (가로축)
        public ArrayList<String> series = new ArrayList<>(); // 계열 이름 (범례)
        public ArrayList<DoubleList> values = new ArrayList<>(); // [계열][항목], 값이 없으면 NaN

        /** Takes over the values of another object. */
        public void assign(Data o) {
            type = o.type;
            title = o.title;
            categories = o.categories;
            series = o.series;
            values = o.values;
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

    private static double leDouble(ByteList d, int o) {
        if (o + 8 > d.size()) return NO_VALUE;
        long bits = 0;
        for (int i = 7; i >= 0; i--) {
            bits = (bits << 8) | d.get(o + i);
        }
        double v = Double.longBitsToDouble(bits);
        return Double.isFinite(v) ? v : NO_VALUE;
    }

    private static int find(ByteList d, String s, int from) { return Lists.indexOf(d, s, from); }

    // "Contents" 스트림 바이트. 차트가 아니면 빈 벡터.
    private static ByteList contents(ByteList data) {
        ByteList cfbData = new ByteList();
        if (CfbReader.isCfb(data)) {
            cfbData = data.copy();
        } else if (data.size() > 8) {
            ByteList rest = data.sub(4, data.size());
            if (CfbReader.isCfb(rest)) {
                cfbData = rest;
            }
        }
        if (cfbData.isEmpty()) return new ByteList();
        try {
            CfbReader cfb = new CfbReader(cfbData);
            if (!cfb.hasStream("Contents")) return new ByteList();
            ByteList c = cfb.readStream("Contents");
            if (find(c, Str.nul("VtChart"), 0) == -1) return new ByteList();
            return c;
        } catch (RuntimeException e) {
            return new ByteList();
        }
    }

    // 직렬화된 클래스 정의: [u32 번호][u16 이름 길이(끝 0 포함)][이름\0][u16 버전].
    // 이름 -> 번호 표를 만든다 (같은 이름은 처음 것).
    private static Map<String, Integer> classIndexes(ByteList c) {
        Map<String, Integer> out = new TreeMap<>();
        for (int i = 6; i + 3 < c.size(); i++) {
            if (c.get(i) != 'V' || c.get(i + 1) != 't') continue;
            int len = le16(c, i - 2);
            if (Integer.compareUnsigned(len, 3) < 0 || Integer.compareUnsigned(len, 40) > 0 || i + len > c.size()
                    || c.get(i + len - 1) != 0) {
                continue;
            }
            String name = Str.latin1(c, i, len - 1);
            boolean ok = true;
            for (int k = 0; k < name.length(); k++) {
                char ch = name.charAt(k);
                ok = ok && ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9'));
            }
            if (!ok) continue;
            if (!out.containsKey(name)) {
                out.put(name, le32(c, i - 6));
            }
            i += len - 1;
        }
        return out;
    }

    // p 위치에 클래스 정의(이름)가 있으면 건너뛴다.
    private static int skipClassDef(ByteList c, int p) {
        int len = le16(c, p);
        if (Integer.compareUnsigned(len, 3) >= 0 && Integer.compareUnsigned(len, 40) <= 0 && p + 2 + len
                + 2 <= c.size() && c.get(p + 2) == 'V' && c.get(p + 3) == 't' && c.get(p + 2 + len - 1) == 0) {
            return p + 2 + len + 2;
        }
        return p;
    }

    // 문자열 값: [u16 길이][CP949 바이트\0\0][UTF-16\0\0] 뒤에 1바이트. CP949 부분만 돌려준다.
    private static String readString(ByteList c, int[] p) {
        int n = le16(c, p[0]);
        int at = p[0] + 2;
        if (at + n > c.size()) {
            p[0] = c.size();
            return "";
        }
        int end = at;
        while (end < at + n && c.get(end) != 0) {
            end++;
        }
        String s = Str.latin1(c, at, end - at);
        p[0] = at + n + 1;
        return s;
    }

    // VtDataGrid 의 VtObject: [u16 행][u16 열] 다음에 행 우선 순서의 칸들.
    // 칸: 0xFFFFFFFF(빈 칸) 또는 [u32 개체 번호][u32 클래스 번호][값].
    // 칸 사이에는 VtValue 머리 [u32 VtValue][u32 VtObject] 가 끼어 있을 수 있다.
    private static boolean readGrid(ByteList c, Map<String, Integer> cls, int[] rows, int[] cols,
            ArrayList<Cell> cells) {
        IdxFn idx = (n) -> {
            Integer it = cls.get(n);
            return it == null ? 0xFFFFFFFF : it;
        };
        int strIdx = idx.call("VtString");
        int dblIdx = idx.call("VtDouble");
        int valIdx = idx.call("VtValue");
        int objIdx = idx.call("VtObject");
        int intIdx = idx.call("VtInteger");
        int grid = find(c, Str.nul("VtDataGrid"), 0);
        if (grid == -1) return false;
        int o = find(c, Str.nul("VtObject"), grid);
        if (o == -1) return false;
        int[] p = {o + 9 + 2};
        rows[0] = le16(c, p[0]);
        cols[0] = le16(c, p[0] + 2);
        p[0] += 4;
        if (rows[0] < 2 || cols[0] < 2 || (long) rows[0] * cols[0] > MAX_CELLS) return false;
        int total = rows[0] * cols[0];
        Lists.assign(cells, total, () -> new Cell());
        int k = 0;
        int guard = 0;
        while (k < total && p[0] + 4 <= c.size() && guard++ < MAX_CELLS * 4) {
            int v = le32(c, p[0]);
            if (v == 0xFFFFFFFF) {
                k++;
                p[0] += 4;
                continue;
            }
            if (v == valIdx) {
                int q = skipClassDef(c, p[0] + 4);
                if (le32(c, q) == objIdx) {
                    p[0] = q + 4;
                    continue;
                }
            }
            int type = le32(c, p[0] + 4);
            p[0] = skipClassDef(c, p[0] + 8);
            Cell cell = cells.get(k);
            if (type == strIdx) {
                cell.text = true;
                cell.present = true;
                cell.s = readString(c, p);
            } else if (type == dblIdx) {
                cell.present = true;
                cell.v = leDouble(c, p[0]);
                p[0] += 10;
            } else if (type == intIdx && p[0] + 4 <= c.size()) {
                // 정수 값: 부호 있는 32비트 하나 (오래된 차트는 정수로 저장하기도 한다).
                cell.present = true;
                cell.v = (double) le32(c, p[0]);
                p[0] += 4;
            } else {
                break;
            }
            k++;
        }
        return k > 0;
    }

    // 제목: VtChartTitle 부분의 문자열 중 글꼴 이름 다음 것.
    private static String readTitle(ByteList c, Map<String, Integer> cls) {
        Integer it = cls.get("VtString");
        if (it == null) return "";
        int t = find(c, Str.nul("VtChartTitle"), 0);
        int l = find(c, Str.nul("VtList"), t == -1 ? 0 : t);
        if (t == -1 || l == -1) return "";
        ArrayList<String> found = new ArrayList<>();
        for (int p = t; p + 6 < l; p++) {
            if (le32(c, p) != it) continue;
            int n = le16(c, p + 4);
            if (Integer.compareUnsigned(n, 4) < 0 || Integer.compareUnsigned(n, 400) > 0 || p + 6 + n > l
                    || c.get(p + 6 + n - 1) != 0 || c.get(p + 6 + n - 2) != 0) {
                continue;
            }
            int[] q = {p + 4};
            found.add(readString(c, q));
            p = q[0] - 1;
        }
        return found.size() >= 2 ? found.get(1) : "";
    }

    // RGB(0xRRGGBB) -> COLORREF(0x00BBGGRR)
    private static int ref(int rgb) {
        return ((rgb & 0xFF) << 16) | (rgb & 0xFF00) | ((rgb >> 16) & 0xFF);
    }

    private static int seriesColor(int i) { return ref(PALETTE[i % PALETTE_SIZE]); }

    // CP949 글자열의 대략 너비 (글자 크기 단위): 두 바이트 글자 1.0, 한 바이트 글자 0.55.
    private static double textWidth(String s) {
        double w = 0;
        for (int i = 0; i < s.length(); i++) {
            int b = s.charAt(i) & 0xFF;
            if (b >= 0x80) {
                w += 1.0;
                i++;
            } else {
                w += b == ' ' ? 0.3 : 0.55;
            }
        }
        return w;
    }

    private static String number(double v, int decimals) {
        String s = Str.fixed(v, decimals);
        if (s.equals("-0")) {
            s = "0";
        }
        return s;
    }

    private static Scale niceScale(double mn, double mx) {
        Scale s = new Scale();
        if (!(mx > mn)) {
            if (mn == 0 && mx == 0) {
                mx = 1;
            } else {
                double a = Math.abs(mx);
                mn = Math.min(0.0, mn);
                mx = mx + a * 0.1 + (a == 0 ? 1 : 0);
            }
        }
        double raw = (mx - mn) / 5.0;
        double mag = Math.pow(10.0, Math.floor(Math.log10(raw)));
        double f = raw / mag;
        double nf = f <= 1 ? 1 : f <= 2 ? 2 : f <= 5 ? 5 : 10;
        s.step = nf * mag;
        s.lo = Math.floor(mn / s.step + 1e-9) * s.step;
        s.hi = Math.ceil(mx / s.step - 1e-9) * s.step;
        if (s.hi <= s.lo) {
            s.hi = s.lo + s.step;
        }
        s.decimals = s.step >= 1 ? 0 : (int) Math.ceil(-Math.log10(s.step) - 1e-9);
        s.decimals = Math.max(0, Math.min(6, s.decimals));
        return s;
    }

    private static void range(Data d, int from, int to, double[] mn, double[] mx) {
        mn[0] = 0;
        mx[0] = 0;
        boolean any = false;
        for (int s = from; s < to && s < d.values.size(); s++) {
            DoubleList items = d.values.get(s);
            for (int k = 0; k < items.size(); k++) {
                double v = items.get(k);
                if (Double.isNaN(v)) continue;
                if (!any) {
                    mn[0] = mx[0] = v;
                }
                any = true;
                mn[0] = Math.min(mn[0], v);
                mx[0] = Math.max(mx[0], v);
            }
        }
        mn[0] = Math.min(mn[0], 0.0); // 막대는 0에서 시작
        if (mx[0] < 0) {
            mx[0] = 0;
        }
    }

    // ---- OOXML 차트 ----
    private static String utf8To16(String s) { return Str.bmpOnly(s); }

    // OOXML 글자 이스케이프 _xHHHH_ 풀기 (_x005F_ 는 밑줄 자체).
    private static String unescapeOoxml(String s) {
        StringBuilder out = new StringBuilder();
        for (int i = 0; i < s.length(); i++) {
            if (s.charAt(i) == '_' && i + 6 < s.length() && s.charAt(i + 1) == 'x' && s.charAt(i + 6) == '_') {
                int v = 0;
                boolean hex = true;
                for (int k = 2; k < 6; k++) {
                    char c = s.charAt(i + k);
                    int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A'
                            && c <= 'F' ? c - 'A' + 10 : -1;
                    if (d < 0) {
                        hex = false;
                    }
                    v = v * 16 + (d < 0 ? 0 : d);
                }
                if (hex) {
                    out.append((char) v);
                    i += 6;
                    continue;
                }
            }
            out.append(s.charAt(i));
        }
        return out.toString();
    }

    private static String cp949(String utf8) { return Cp949.encode(unescapeOoxml(utf8To16(utf8))); }

    // 값 목록: strLit/strCache/numLit/numCache 의 c:pt (idx 순).
    private static ArrayList<String> points(XmlElement el) {
        ArrayList<String> out = new ArrayList<>();
        if (el == null) return out;
        XmlElement holder = null;
        for (String n : new String[] {"strLit", "numLit", "strRef", "numRef", "multiLvlStrRef"}) {
            if ((holder = el.child(n)) != null) break;
        }
        if (holder == null) return out;
        for (String n : new String[] {"strCache", "numCache", "multiLvlStrCache"}) {
            XmlElement c = holder.child(n);
            if (c != null) {
                holder = c;
                break;
            }
        }
        int count = 0;
        XmlElement pc = holder.child("ptCount");
        if (pc != null) {
            count = pc.attrInt("val", 0);
        }
        ArrayList<XmlElement> pts = holder.childrenNamed("pt");
        if (pts.isEmpty()) {
            // 여러 단계 항목: 첫 단계(lvl)의 점들.
            XmlElement lvl = holder.child("lvl");
            if (lvl != null) {
                pts = lvl.childrenNamed("pt");
            }
        }
        count = Math.max(count, pts.size());
        count = Math.min(count, MAX_CELLS);
        Lists.assign(out, count, () -> "");
        for (int i = 0; i < pts.size(); i++) {
            int idx = pts.get(i).attrInt("idx", i);
            XmlElement v = pts.get(i).child("v");
            if (idx >= 0 && idx < count && v != null) {
                out.set(idx, v.allText());
            }
        }
        return out;
    }

    private static double toNumber(String s) {
        if (s.isEmpty()) return NO_VALUE;
        return Str.parseNumber(s, NO_VALUE);
    }

    private static String seriesName(XmlElement ser) {
        XmlElement tx = ser.child("tx");
        if (tx == null) return "";
        XmlElement v = tx.child("v");
        if (v != null) return v.allText();
        ArrayList<String> p = points(tx);
        if (!p.isEmpty()) return p.get(0);
        return tx.allText();
    }

    private static int ooxmlType(XmlElement chart) {
        String n = chart.localName();
        if (n.equals("barChart") || n.equals("bar3DChart")) {
            XmlElement dir = chart.child("barDir");
            boolean horizontal = dir != null && dir.attr("val", "").equals("bar");
            return horizontal ? HBAR : BAR;
        }
        if (n.equals("pieChart") || n.equals("pie3DChart") || n.equals("doughnutChart") || n.equals("ofPieChart")) {
            return PIE;
        }
        if (n.equals("areaChart") || n.equals("area3DChart")) return AREA;
        if (n.length() > 5 && Str.compare(n, n.length() - 5, 5, "Chart") == 0) return LINE;
        return -1;
    }

    /** HWPX 의 OOXML 차트 부분(c:chartSpace)에서 차트를 읽는다. 그릴 값이 없으면 false. */
    // namespace
    public static boolean parseOoxml(ByteList xmlBytes, Data out) {
        XmlElement root = null;
        try {
            boolean[] damaged = {false};
            root = XmlParser.parseSalvage(xmlBytes, damaged);
        } catch (RuntimeException e) {
            return false;
        }
        if (root == null) return false;
        XmlElement plot = root.find("plotArea");
        if (plot == null) return false;
        out.assign(new Data());
        // 차트 종류별 묶음: 막대가 먼저 오면 혼합(막대 + 꺾은선)으로 그린다.
        ArrayList<XmlElement> groups = new ArrayList<>();
        for (XmlElement c : plot.children) {
            if (!c.isText() && ooxmlType(c) >= 0) {
                groups.add(c);
            }
        }
        if (groups.isEmpty()) return false;
        out.type = ooxmlType(groups.get(0));
        if (groups.size() > 1 && out.type == BAR) {
            out.type = COMBINATION;
        }
        boolean anyValue = false;
        for (XmlElement g : groups) {
            boolean scatter = g.localName().equals("scatterChart") || g.localName().equals("bubbleChart");
            for (XmlElement ser : g.childrenNamed("ser")) {
                if (out.series.size() >= MAX_SERIES) break;
                ArrayList<String> cats = points(ser.child(scatter ? "xVal" : "cat"));
                ArrayList<String> vals = points(ser.child(scatter ? "yVal" : "val"));
                if (out.categories.isEmpty()) {
                    for (String c : cats) {
                        double x = scatter ? toNumber(c) : NO_VALUE;
                        out.categories.add(Double.isNaN(x) ? cp949(c) : number(x, x == Math.floor(x) ? 0 : 2));
                    }
                }
                DoubleList v = new DoubleList();
                for (String x : vals) {
                    v.add(toNumber(x));
                    anyValue = anyValue || !Double.isNaN(v.back());
                }
                out.series.add(cp949(seriesName(ser)));
                out.values.add(v);
            }
        }
        int n = 0;
        for (DoubleList v : out.values) {
            n = Math.max(n, v.size());
        }
        while (out.categories.size() < n) {
            out.categories.add(String.valueOf(out.categories.size() + 1));
        }
        for (DoubleList v : out.values) {
            v.resize(out.categories.size(), NO_VALUE);
        }
        // 제목: c:title 의 글자 (자동 제목이 지워진 경우는 없음).
        XmlElement chart = root.find("chart");
        XmlElement title = chart != null ? chart.child("title") : null;
        if (title != null) {
            String t = "";
            XmlElement tx = title.child("tx");
            if (tx != null) {
                t = tx.allText();
            }
            out.title = cp949(t);
        }
        return anyValue && !out.categories.isEmpty();
    }

    /** OLE 개체 바이트(앞 4바이트 길이가 붙어 있어도 됨)에서 차트를 읽는다. 차트가 아니면 false. */
    public static boolean parse(ByteList oleData, Data out) {
        ByteList c = contents(oleData);
        if (c.isEmpty()) return false;
        Map<String, Integer> cls = classIndexes(c);
        int[] rows = {0};
        int[] cols = {0};
        ArrayList<Cell> cells = new ArrayList<>();
        if (!readGrid(c, cls, rows, cols, cells)) return false;
        out.assign(new Data());
        int list = find(c, Str.nul("VtList"), 0);
        if (list != -1) {
            int t = le16(c, list + 7 + 32);
            out.type = Integer.compareUnsigned(t, 26) <= 0 ? t : BAR;
        }
        out.title = readTitle(c, cls);
        // 계열 방향: 저장 형식에서 방향 표시를 찾지 못했다. 데이터 칸이 적은 쪽을 계열로 본다
        // (한글이 만든 차트: 행=계열, 오래된 차트: 열=계열. 둘 다 계열 수가 항목 수보다 적다).
        int dataRows = rows[0] - 1;
        int dataCols = cols[0] - 1;
        boolean seriesInRows = dataRows < dataCols;
        int nSeries = seriesInRows ? dataRows : dataCols;
        int nCats = seriesInRows ? dataCols : dataRows;
        if (nSeries <= 0 || nCats <= 0) return false;
        nSeries = Math.min(nSeries, MAX_SERIES);
        CellFn cell = (r, col) -> cells.get(r * cols[0] + col);
        LabelFn label = (cl) -> {
            if (!cl.present) return "";
            if (cl.text) return cl.s;
            return Double.isNaN(cl.v) ? "" : number(cl.v, cl.v == Math.floor(cl.v) ? 0 : 2);
        };
        for (int c2 = 0; c2 < nCats; c2++) {
            out.categories.add(label.call(seriesInRows ? cell.call(0, c2 + 1) : cell.call(c2 + 1, 0)));
        }
        boolean anyValue = false;
        for (int s = 0; s < nSeries; s++) {
            out.series.add(label.call(seriesInRows ? cell.call(s + 1, 0) : cell.call(0, s + 1)));
            DoubleList vals = new DoubleList();
            for (int c2 = 0; c2 < nCats; c2++) {
                Cell v = seriesInRows ? cell.call(s + 1, c2 + 1) : cell.call(c2 + 1, s + 1);
                vals.add(v.present && !v.text ? v.v : NO_VALUE);
                anyValue = anyValue || !Double.isNaN(vals.back());
            }
            out.values.add(vals);
        }
        return anyValue;
    }

    /** parse + toWmf. 차트가 아니면 빈 벡터. */
    public static ByteList render(ByteList oleData, double width, double height) {
        Data d = new Data();
        if (!parse(oleData, d)) return new ByteList();
        return toWmf(d, width, height);
    }

    /** `width` x `height` (HWPUNIT) 상자에 맞춘 차트 WMF. 그릴 값이 없으면 빈 벡터. */
    public static ByteList toWmf(Data d, double width, double height) {
        if (width <= 0 || height <= 0 || d.values.isEmpty() || d.categories.isEmpty()) return new ByteList();
        // 논리 단위: HWPUNIT / unit (WMF 좌표는 16비트).
        double unit = Math.max(4.0, Math.max(width, height) / 30000.0);
        double W = Math.floor(width / unit);
        double H = Math.floor(height / unit);
        if (W < 20 || H < 20) return new ByteList();
        WmfWriter wmf = new WmfWriter((int) W, (int) H);
        int textColor = ref(0x404040);
        int gridColor = ref(0xD9D9D9);
        int axisColor = ref(0x868686);
        double fs = Math.min(900.0 / unit, H / 14.0); // 9pt
        double m = fs * 0.6;
        wmf.rect(0, 0, W, H, ref(0xFFFFFF), ref(0xBFBFBF));
        double top = m;
        double bottom = H - m;
        double left = m;
        double right = W - m;
        if (!d.title.isEmpty()) {
            double ts = fs * 1.3;
            wmf.text(W / 2, top + ts * 0.6, d.title, ts, textColor, 1, false);
            top += ts * 1.6;
        }
        boolean pie = d.type == PIE || d.type == PIE_3D;
        boolean hbar = d.type == HBAR || d.type == HBAR_3D;
        boolean combo = (d.type == COMBINATION || d.type == COMBINATION_3D) && d.values.size() > 1;
        boolean line = d.type == LINE || d.type == LINE_3D || (d.type >= 6 && d.type <= 7) || d.type == 16
                || d.type == 18;
        boolean area = d.type == AREA || d.type == AREA_3D;
        // 범례: 오른쪽. 원형은 항목, 그 밖은 계열 (계열이 둘 이상일 때).
        ArrayList<String> legend = pie ? d.categories : d.series;
        boolean showLegend = pie ? true : d.series.size() > 1;
        if (showLegend) {
            double lw = 0;
            int shown = 0;
            for (String s : legend) {
                lw = Math.max(lw, textWidth(s));
                if (++shown >= 30) break;
            }
            double boxW = Math.min(W * 0.35, fs * (lw + 2.2));
            double rowH = fs * 1.5;
            int n = Math.min(legend.size(), (int) Math.max(1.0, Math.floor((bottom - top) / rowH)));
            double y0 = (top + bottom) / 2 - rowH * (double) n / 2;
            double x0 = right - boxW;
            for (int i = 0; i < n; i++) {
                // 가로 막대는 범례도 아래에서 위로 (막대 순서와 같게).
                double row = hbar ? (double) (n - 1 - i) : (double) i;
                double cy = y0 + rowH * (row + 0.5);
                wmf.rect(x0, cy - fs * 0.35, x0 + fs * 0.7, cy + fs * 0.35, seriesColor(i), -1);
                wmf.text(x0 + fs * 1.1, cy, legend.get(i), fs, textColor, 0, false);
            }
            right = x0 - m;
        }
        if (pie) {
            // 첫 계열의 값으로 원형. 12시 방향에서 시계 방향.
            DoubleList v = d.values.get(0);
            double sum = 0;
            for (int k2 = 0; k2 < v.size(); k2++) {
                double x = v.get(k2);
                sum += Double.isNaN(x) || x < 0 ? 0 : x;
            }
            if (sum <= 0) return wmf.finish();
            double cx = (left + right) / 2;
            double cy = (top + bottom) / 2;
            double rad = Math.max(1.0, Math.min(right - left, bottom - top) / 2 - m);
            double PI = 3.14159265358979323846;
            double a = -PI / 2;
            for (int i = 0; i < v.size(); i++) {
                double x = Double.isNaN(v.get(i)) || v.get(i) < 0 ? 0 : v.get(i);
                if (x <= 0) continue;
                double sweep = 2 * PI * x / sum;
                DoubleList pts = DoubleList.values(cx, cy);
                int steps = Math.max(2, (int) Math.ceil(sweep / (PI / 90)));
                for (int k = 0; k <= steps; k++) {
                    double t = a + sweep * k / steps;
                    pts.add(cx + rad * Math.cos(t));
                    pts.add(cy + rad * Math.sin(t));
                }
                wmf.polygon(pts, seriesColor(i), ref(0xFFFFFF));
                a += sweep;
            }
            return wmf.finish();
        }
        // 값 축 눈금.
        double[] mn = {0};
        double[] mx = {0};
        range(d, 0, combo ? 1 : d.values.size(), mn, mx);
        Scale sc = niceScale(mn[0], mx[0]);
        Scale sc2 = new Scale();
        if (combo) {
            double[] mn2 = {0};
            double[] mx2 = {0};
            range(d, 1, d.values.size(), mn2, mx2);
            sc2 = niceScale(mn2[0], mx2[0]);
        }
        DoubleList ticks = new DoubleList();
        for (int k = 0; k <= 50 && sc.lo + sc.step * k <= sc.hi + sc.step * 1e-6; k++) {
            ticks.add(sc.lo + sc.step * k);
        }
        int nTicks = ticks.size();
        double valueLabelW = 0;
        for (int k2 = 0; k2 < ticks.size(); k2++) {
            double t = ticks.get(k2);
            valueLabelW = Math.max(valueLabelW, textWidth(number(t, sc.decimals)) * fs);
        }
        double catLabelW = 0;
        for (String s : d.categories) {
            catLabelW = Math.max(catLabelW, textWidth(s) * fs);
        }
        int nCats = d.categories.size();
        double[] px0 = {0};
        double[] py0 = {0};
        double[] px1 = {0};
        double[] py1 = {0}; // 그림 영역
        if (hbar) {
            px0[0] = left + Math.min(catLabelW, (right - left) * 0.35) + m;
            px1[0] = right - m;
            py0[0] = top + m;
            py1[0] = bottom - fs * 1.6;
        } else {
            px0[0] = left + valueLabelW + m;
            px1[0] = right - m;
            if (combo) {
                double w2 = 0;
                for (int k = 0; k <= 50 && sc2.lo + sc2.step * k <= sc2.hi + sc2.step * 1e-6; k++) {
                    w2 = Math.max(w2, textWidth(number(sc2.lo + sc2.step * k, sc2.decimals)) * fs);
                }
                px1[0] = right - w2 - m;
            }
            py0[0] = top + m;
            py1[0] = bottom - fs * 1.6;
        }
        if (px1[0] - px0[0] < fs || py1[0] - py0[0] < fs) return wmf.finish();
        // 값 -> 좌표
        VposFn vpos = (v, s) -> {
            double t = (v - s.lo) / (s.hi - s.lo);
            return hbar ? px0[0] + (px1[0] - px0[0]) * t : py1[0] - (py1[0] - py0[0]) * t;
        };
        // 눈금선과 값 이름표
        for (int i = 0; i < nTicks; i++) {
            double p = vpos.call(ticks.get(i), sc);
            String lab = number(ticks.get(i), sc.decimals);
            if (hbar) {
                wmf.polyline(DoubleList.values(p, py0[0], p, py1[0]), gridColor, 0);
                wmf.text(p, py1[0] + fs * 0.9, lab, fs, textColor, 1, false);
            } else {
                wmf.polyline(DoubleList.values(px0[0], p, px1[0], p), gridColor, 0);
                wmf.text(px0[0] - fs * 0.4, p, lab, fs, textColor, 2, false);
            }
        }
        if (combo) {
            for (int k = 0; k <= 50 && sc2.lo + sc2.step * k <= sc2.hi + sc2.step * 1e-6; k++) {
                wmf.text(px1[0] + fs * 0.4, vpos.call(sc2.lo + sc2.step * k, sc2), number(sc2.lo + sc2.step * k,
                        sc2.decimals), fs, textColor, 0, false);
            }
        }
        // 항목 축과 이름표 (겹치지 않게 건너뛴다)
        double band = (hbar ? py1[0] - py0[0] : px1[0] - px0[0]) / (double) nCats;
        double zero = vpos.call(Math.max(sc.lo, Math.min(sc.hi, 0.0)), sc);
        if (hbar) {
            wmf.polyline(DoubleList.values(zero, py0[0], zero, py1[0]), axisColor, 0);
        } else {
            wmf.polyline(DoubleList.values(px0[0], zero, px1[0], zero), axisColor, 0);
        }
        // 이름표는 앞 이름표와 겹치지 않을 때만 쓴다 (항목이 많으면 건너뛴다).
        double lastEnd = -1e18;
        for (int c = 0; c < nCats; c++) {
            if (d.categories.get(c).isEmpty()) continue;
            double mid = hbar ? py1[0] - band * ((double) c + 0.5) : px0[0] + band * ((double) c + 0.5);
            if (hbar) {
                // 아래에서 위로 쌓이므로 위쪽 끝을 비교한다.
                if (lastEnd > -1e17 && mid + fs * 0.6 > lastEnd - fs * 0.1) continue;
                wmf.text(px0[0] - fs * 0.4, mid, d.categories.get(c), fs, textColor, 2, false);
                lastEnd = mid - fs * 0.6;
            } else {
                double half = textWidth(d.categories.get(c)) * fs / 2;
                if (mid - half < lastEnd + fs * 0.3) continue;
                wmf.text(mid, py1[0] + fs * 0.9, d.categories.get(c), fs, textColor, 1, false);
                lastEnd = mid + half;
            }
        }
        // 계열
        int barSeries = line || area ? 0 : combo ? 1 : d.values.size();
        double gap = band * 0.2;
        double barW = barSeries > 0 ? (band - 2 * gap) / (double) barSeries : 0;
        {
            int[] s = {0};
            for (; s[0] < d.values.size(); s[0]++) {
                DoubleList v = d.values.get(s[0]);
                boolean asBar = s[0] < barSeries;
                Scale ss = combo && s[0] > 0 ? sc2 : sc;
                double base = vpos.call(Math.max(ss.lo, Math.min(ss.hi, 0.0)), ss);
                if (asBar) {
                    for (int c = 0; c < nCats && c < v.size(); c++) {
                        if (Double.isNaN(v.get(c))) continue;
                        // 가로 막대: 첫 항목이 맨 아래, 항목 안에서도 첫 계열이 아래 (한컴 차트와 같은 순서).
                        double a0 = hbar ? py1[0] - band * (double) c - gap - barW * (double) (s[0] + 1)
                                : px0[0] + band * (double) c + gap + barW * (double) s[0];
                        double p = vpos.call(Math.max(ss.lo, Math.min(ss.hi, v.get(c))), ss);
                        if (hbar) {
                            wmf.rect(Math.min(base, p), a0, Math.max(base, p), a0 + barW, seriesColor(s[0]), -1);
                        } else {
                            wmf.rect(a0, Math.min(base, p), a0 + barW, Math.max(base, p), seriesColor(s[0]), -1);
                        }
                    }
                    continue;
                }
                // 꺾은선 / 영역: 값이 없는 곳에서 끊는다.
                DoubleList pts = new DoubleList();
                FlushFn flush = () -> {
                    if (pts.size() >= 4) {
                        if (area) {
                            DoubleList poly = pts.copy();
                            poly.add(pts.get(pts.size() - 2));
                            poly.add(base);
                            poly.add(pts.get(0));
                            poly.add(base);
                            wmf.polygon(poly, seriesColor(s[0]), -1);
                        } else {
                            wmf.polyline(pts, seriesColor(s[0]), fs * 0.15);
                        }
                    }
                    pts.clear();
                };
                for (int c = 0; c < nCats && c < v.size(); c++) {
                    if (Double.isNaN(v.get(c))) {
                        flush.call();
                        continue;
                    }
                    double mid = hbar ? py1[0] - band * ((double) c + 0.5) : px0[0] + band * ((double) c + 0.5);
                    double p = vpos.call(Math.max(ss.lo, Math.min(ss.hi, v.get(c))), ss);
                    pts.add(hbar ? p : mid);
                    pts.add(hbar ? mid : p);
                }
                flush.call();
            }
        }
        return wmf.finish();
    }

    private VtChart() {}
}
