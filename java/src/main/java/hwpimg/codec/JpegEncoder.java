// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.codec;

import hwpimg.raster.Bitmap;
import hwpimg.util.ByteList;
import hwpimg.util.DoubleList;
import hwpimg.util.IntList;

/**
 * [한글] JPEG 저장.
 *
 * Baseline JPEG (ITU-T T.81) with JFIF header, standard Huffman tables (Annex K)
 * and IJG-style quality scaling. Chroma is subsampled 2x2 below quality 90 and
 * kept at full resolution from 90 up, which keeps small text sharp.
 */
public final class JpegEncoder {
    private static final int[] ZIGZAG = {0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40,
            48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
            58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
    private static final int[] STD_LUMA_Q = {16, 11, 10, 16, 24, 40, 51, 61, 12, 12, 14, 19, 26, 58, 60, 55, 14, 13,
            16, 24, 40, 57, 69, 56, 14, 17, 22, 29, 51, 87, 80, 62, 18, 22, 37, 56, 68, 109, 103, 77, 24, 35, 55, 64,
            81, 104, 113, 92, 49, 64, 78, 87, 103, 121, 120, 101, 72, 92, 95, 98, 112, 100, 103, 99};
    private static final int[] STD_CHROMA_Q = {17, 18, 24, 47, 99, 99, 99, 99, 18, 21, 26, 66, 99, 99, 99, 99, 24, 26,
            56, 99, 99, 99, 99, 99, 47, 66, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99,
            99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99, 99};

    // Annex K.3 standard Huffman tables: code counts per length 1..16, then symbols.
    private static final int[] DC_LUMA_BITS = {0, 1, 5, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0, 0, 0};
    private static final int[] DC_LUMA_VALS = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
    private static final int[] DC_CHROMA_BITS = {0, 3, 1, 1, 1, 1, 1, 1, 1, 1, 1, 0, 0, 0, 0, 0};
    private static final int[] DC_CHROMA_VALS = {0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11};
    private static final int[] AC_LUMA_BITS = {0, 2, 1, 3, 3, 2, 4, 3, 5, 5, 4, 4, 0, 0, 1, 0x7d};
    private static final int[] AC_LUMA_VALS = {0x01, 0x02, 0x03, 0x00, 0x04, 0x11, 0x05, 0x12, 0x21, 0x31, 0x41, 0x06,
            0x13, 0x51, 0x61, 0x07, 0x22, 0x71, 0x14, 0x32, 0x81, 0x91, 0xa1, 0x08, 0x23, 0x42, 0xb1, 0xc1, 0x15,
            0x52, 0xd1, 0xf0, 0x24, 0x33, 0x62, 0x72, 0x82, 0x09, 0x0a, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x25, 0x26,
            0x27, 0x28, 0x29, 0x2a, 0x34, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48,
            0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69,
            0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x83, 0x84, 0x85, 0x86, 0x87, 0x88, 0x89, 0x8a,
            0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9,
            0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8,
            0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe1, 0xe2, 0xe3, 0xe4, 0xe5, 0xe6,
            0xe7, 0xe8, 0xe9, 0xea, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa};
    private static final int[] AC_CHROMA_BITS = {0, 2, 1, 2, 4, 4, 3, 4, 7, 5, 4, 4, 0, 1, 2, 0x77};
    private static final int[] AC_CHROMA_VALS = {0x00, 0x01, 0x02, 0x03, 0x11, 0x04, 0x05, 0x21, 0x31, 0x06, 0x12,
            0x41, 0x51, 0x07, 0x61, 0x71, 0x13, 0x22, 0x32, 0x81, 0x08, 0x14, 0x42, 0x91, 0xa1, 0xb1, 0xc1, 0x09,
            0x23, 0x33, 0x52, 0xf0, 0x15, 0x62, 0x72, 0xd1, 0x0a, 0x16, 0x24, 0x34, 0xe1, 0x25, 0xf1, 0x17, 0x18,
            0x19, 0x1a, 0x26, 0x27, 0x28, 0x29, 0x2a, 0x35, 0x36, 0x37, 0x38, 0x39, 0x3a, 0x43, 0x44, 0x45, 0x46,
            0x47, 0x48, 0x49, 0x4a, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x63, 0x64, 0x65, 0x66, 0x67,
            0x68, 0x69, 0x6a, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x82, 0x83, 0x84, 0x85, 0x86, 0x87,
            0x88, 0x89, 0x8a, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97, 0x98, 0x99, 0x9a, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6,
            0xa7, 0xa8, 0xa9, 0xaa, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xc2, 0xc3, 0xc4, 0xc5,
            0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xe2, 0xe3, 0xe4,
            0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6, 0xf7, 0xf8, 0xf9, 0xfa};
    private static final double[] AAN_SCALE = {1.0, 1.387039845, 1.306562965, 1.175875602, 1.0, 0.785694958,
            0.541196100, 0.275899379};

    private static class HuffTable {
        public int[] code = new int[256];
        public int[] size = new int[256];

        public HuffTable(int[] bits, int[] vals) {
            for (int i = 0; i < 256; i++) {
                code[i] = 0;
                size[i] = 0;
            }
            int c = 0;
            int k = 0;
            for (int len = 1; len <= 16; len++) {
                for (int i = 0; i < bits[len - 1]; i++) {
                    code[vals[k]] = c;
                    size[vals[k]] = len;
                    c++;
                    k++;
                }
                c <<= 1;
            }
        }
    }

    private static class BitWriter {
        private ByteWriter out;
        private long acc;
        private int count;

        public BitWriter(ByteWriter out) {
            this.out = out;
            acc = 0;
            count = 0;
        }

        public void write(int code, int size) {
            acc = (acc << size) | (code & ((1 << size) - 1));
            count += size;
            while (count >= 8) {
                int b = (int) ((acc >> (count - 8)) & 0xFF);
                out.u8(b);
                if (b == 0xFF) {
                    out.u8(0); // byte stuffing
                }
                count -= 8;
            }
            acc &= (1L << count) - 1;
        }

        public void flush() {
            if (count > 0) {
                write(0x7F, 7); // pad with 1-bits
            }
            count = 0;
            acc = 0;
        }
    }

    private static void scaleTable(int[] base, int quality, int[] out) {
        int scale = quality < 50 ? 5000 / quality : 200 - quality * 2;
        for (int i = 0; i < 64; i++) {
            int v = (base[i] * scale + 50) / 100;
            out[i] = v < 1 ? 1 : v > 255 ? 255 : v;
        }
    }

    /** AAN forward DCT on an 8x8 block in place (values centred on 0). */
    private static void fdct(double[] d) {
        for (int pass = 0; pass < 2; pass++) {
            for (int i = 0; i < 8; i++) {
                // Rows first (pass 0), then columns (pass 1).
                int at = pass == 0 ? i * 8 : i;
                int st = pass == 0 ? 1 : 8;
                double t0 = d[at] + d[at + 7 * st];
                double t7 = d[at] - d[at + 7 * st];
                double t1 = d[at + 1 * st] + d[at + 6 * st];
                double t6 = d[at + 1 * st] - d[at + 6 * st];
                double t2 = d[at + 2 * st] + d[at + 5 * st];
                double t5 = d[at + 2 * st] - d[at + 5 * st];
                double t3 = d[at + 3 * st] + d[at + 4 * st];
                double t4 = d[at + 3 * st] - d[at + 4 * st];
                double t10 = t0 + t3;
                double t13 = t0 - t3;
                double t11 = t1 + t2;
                double t12 = t1 - t2;
                d[at] = t10 + t11;
                d[at + 4 * st] = t10 - t11;
                double z1 = (t12 + t13) * 0.707106781;
                d[at + 2 * st] = t13 + z1;
                d[at + 6 * st] = t13 - z1;
                t10 = t4 + t5;
                t11 = t5 + t6;
                t12 = t6 + t7;
                double z5 = (t10 - t12) * 0.382683433;
                double z2 = 0.541196100 * t10 + z5;
                double z4 = 1.306562965 * t12 + z5;
                double z3 = t11 * 0.707106781;
                double z11 = t7 + z3;
                double z13 = t7 - z3;
                d[at + 5 * st] = z13 + z2;
                d[at + 3 * st] = z13 - z2;
                d[at + 1 * st] = z11 + z4;
                d[at + 7 * st] = z11 - z4;
            }
        }
    }

    private static void divisors(int[] q, double[] out) {
        for (int r = 0; r < 8; r++) {
            for (int c = 0; c < 8; c++) {
                out[r * 8 + c] = 1.0 / (q[r * 8 + c] * AAN_SCALE[r] * AAN_SCALE[c] * 8.0);
            }
        }
    }

    private static int bitLength(int v) {
        int a = v < 0 ? -v : v;
        int n = 0;
        while (a > 0) {
            n++;
            a >>= 1;
        }
        return n;
    }

    /** Nearest integer, halves away from zero. */
    private static int roundAway(double v) { return (int) (v < 0 ? v - 0.5 : v + 0.5); }

    private static void encodeDc(BitWriter bw, int value, int[] prevDc, HuffTable dc) {
        int diff = value - prevDc[0];
        prevDc[0] = value;
        int n = bitLength(diff);
        bw.write(dc.code[n], dc.size[n]);
        if (n > 0) {
            bw.write(diff < 0 ? diff - 1 : diff, n);
        }
    }

    /** A block whose samples are all `v`: its DCT is exactly 64 v followed by zeros. */
    private static void encodeFlatBlock(BitWriter bw, double v, double[] div, int[] prevDc, HuffTable dc,
            HuffTable ac) {
        encodeDc(bw, roundAway(v * 64.0 * div[0]), prevDc, dc);
        bw.write(ac.code[0], ac.size[0]); // EOB
    }

    /** Whether size x size pixels from (x, y) lie inside the picture and have one colour (blank paper). */
    private static boolean uniform(int[] px, int w, int h, int x, int y, int size) {
        if (x + size > w || y + size > h) return false;
        int first = px[y * w + x];
        for (int r = 0; r < size; r++) {
            int row = (y + r) * w + x;
            for (int c = 0; c < size; c++) {
                if (px[row + c] != first) return false;
            }
        }
        return true;
    }

    private static void encodeBlock(BitWriter bw, double[] block, double[] div, int[] prevDc, HuffTable dc,
            HuffTable ac) {
        fdct(block);
        int[] q = new int[64];
        for (int i = 0; i < 64; i++) {
            q[i] = roundAway(block[i] * div[i]);
        }
        encodeDc(bw, q[0], prevDc, dc);
        int run = 0;
        for (int k = 1; k < 64; k++) {
            int v = q[ZIGZAG[k]];
            if (v == 0) {
                run++;
                continue;
            }
            while (run > 15) {
                bw.write(ac.code[0xF0], ac.size[0xF0]);
                run -= 16;
            }
            int s = bitLength(v);
            int sym = (run << 4) | s;
            bw.write(ac.code[sym], ac.size[sym]);
            bw.write(v < 0 ? v - 1 : v, s);
            run = 0;
        }
        if (run > 0) {
            bw.write(ac.code[0], ac.size[0]); // EOB
        }
    }

    private static void writeDht(ByteWriter w, int cls, int id, int[] bits, int[] vals) {
        int count = 0;
        for (int i = 0; i < 16; i++) {
            count += bits[i];
        }
        w.u16be(0xFFC4);
        w.u16be(2 + 1 + 16 + count);
        w.u8((cls << 4) | id);
        for (int i = 0; i < 16; i++) {
            w.u8(bits[i]);
        }
        for (int i = 0; i < count; i++) {
            w.u8(vals[i]);
        }
    }

    /** quality 1..100. Transparent pixels are composited over white. */
    public static ByteList encode(Bitmap bmp, int quality, int dpi) {
        if (quality < 1) {
            quality = 1;
        }
        if (quality > 100) {
            quality = 100;
        }
        boolean subsample = quality < 90;
        int w = bmp.width();
        int h = bmp.height();
        int[] qLuma = new int[64];
        int[] qChroma = new int[64];
        scaleTable(STD_LUMA_Q, quality, qLuma);
        scaleTable(STD_CHROMA_Q, quality, qChroma);
        double[] dLuma = new double[64];
        double[] dChroma = new double[64];
        divisors(qLuma, dLuma);
        divisors(qChroma, dChroma);
        ByteWriter out = new ByteWriter();
        out.u16be(0xFFD8); // SOI
        // APP0 JFIF
        out.u16be(0xFFE0);
        out.u16be(16);
        out.ascii("JFIF");
        out.u8(0);
        out.u8(1);
        out.u8(1);
        out.u8(dpi > 0 ? 1 : 0);
        out.u16be(dpi > 0 ? dpi : 1);
        out.u16be(dpi > 0 ? dpi : 1);
        out.u8(0);
        out.u8(0);
        // DQT (zig-zag order)
        out.u16be(0xFFDB);
        out.u16be(2 + 65 * 2);
        out.u8(0);
        for (int i = 0; i < 64; i++) {
            out.u8(qLuma[ZIGZAG[i]]);
        }
        out.u8(1);
        for (int i = 0; i < 64; i++) {
            out.u8(qChroma[ZIGZAG[i]]);
        }
        // SOF0
        out.u16be(0xFFC0);
        out.u16be(17);
        out.u8(8);
        out.u16be(h);
        out.u16be(w);
        out.u8(3);
        out.u8(1);
        out.u8(subsample ? 0x22 : 0x11);
        out.u8(0);
        out.u8(2);
        out.u8(0x11);
        out.u8(1);
        out.u8(3);
        out.u8(0x11);
        out.u8(1);
        writeDht(out, 0, 0, DC_LUMA_BITS, DC_LUMA_VALS);
        writeDht(out, 1, 0, AC_LUMA_BITS, AC_LUMA_VALS);
        writeDht(out, 0, 1, DC_CHROMA_BITS, DC_CHROMA_VALS);
        writeDht(out, 1, 1, AC_CHROMA_BITS, AC_CHROMA_VALS);
        // SOS
        out.u16be(0xFFDA);
        out.u16be(12);
        out.u8(3);
        out.u8(1);
        out.u8(0x00);
        out.u8(2);
        out.u8(0x11);
        out.u8(3);
        out.u8(0x11);
        out.u8(0);
        out.u8(63);
        out.u8(0);
        HuffTable dcL = new HuffTable(DC_LUMA_BITS, DC_LUMA_VALS);
        HuffTable acL = new HuffTable(AC_LUMA_BITS, AC_LUMA_VALS);
        HuffTable dcC = new HuffTable(DC_CHROMA_BITS, DC_CHROMA_VALS);
        HuffTable acC = new HuffTable(AC_CHROMA_BITS, AC_CHROMA_VALS);
        BitWriter bw = new BitWriter(out);
        IntList px = bmp.pixels();
        int mcu = subsample ? 16 : 8;
        int[] prevY = {0};
        int[] prevCb = {0};
        int[] prevCr = {0};
        DoubleList Y = new DoubleList(mcu * mcu);
        DoubleList Cb = new DoubleList(mcu * mcu);
        DoubleList Cr = new DoubleList(mcu * mcu);
        double[] block = new double[64];
        for (int my = 0; my < h; my += mcu) {
            for (int mx = 0; mx < w; mx += mcu) {
                int first = px.get(my * w + mx);
                if (((first >> 24) & 0xFF) == 0xFF && uniform(px.a, w, h, mx, my, mcu)) {
                    int r = (first >> 16) & 0xFF;
                    int g = (first >> 8) & 0xFF;
                    int b = first & 0xFF;
                    double cb = -0.168736 * r - 0.331264 * g + 0.5 * b;
                    double cr = 0.5 * r - 0.418688 * g - 0.081312 * b;
                    if (subsample) { // the same rounding as averaging four samples
                        cb = (cb + cb + cb + cb) * 0.25;
                        cr = (cr + cr + cr + cr) * 0.25;
                    }
                    for (int k = 0; k < (subsample ? 4 : 1); k++) {
                        encodeFlatBlock(bw, 0.299 * r + 0.587 * g + 0.114 * b - 128.0, dLuma, prevY, dcL, acL);
                    }
                    encodeFlatBlock(bw, cb, dChroma, prevCb, dcC, acC);
                    encodeFlatBlock(bw, cr, dChroma, prevCr, dcC, acC);
                    continue;
                }
                for (int yy = 0; yy < mcu; yy++) {
                    int sy = my + yy < h ? my + yy : h - 1; // replicate edge pixels
                    for (int xx = 0; xx < mcu; xx++) {
                        int sx = mx + xx < w ? mx + xx : w - 1;
                        int p = px.get(sy * w + sx);
                        int a = (p >> 24) & 0xFF;
                        int r = (p >> 16) & 0xFF;
                        int g = (p >> 8) & 0xFF;
                        int b = p & 0xFF;
                        if (a != 0xFF) { // composite over white
                            r = (r * a + 255 * (255 - a) + 127) / 255;
                            g = (g * a + 255 * (255 - a) + 127) / 255;
                            b = (b * a + 255 * (255 - a) + 127) / 255;
                        }
                        int i = yy * mcu + xx;
                        Y.set(i, 0.299 * r + 0.587 * g + 0.114 * b - 128.0);
                        Cb.set(i, -0.168736 * r - 0.331264 * g + 0.5 * b);
                        Cr.set(i, 0.5 * r - 0.418688 * g - 0.081312 * b);
                    }
                }
                int blocks = subsample ? 2 : 1;
                for (int by = 0; by < blocks; by++) {
                    for (int bx = 0; bx < blocks; bx++) {
                        for (int i = 0; i < 64; i++) {
                            block[i] = Y.get((by * 8 + i / 8) * mcu + bx * 8 + i % 8);
                        }
                        encodeBlock(bw, block, dLuma, prevY, dcL, acL);
                    }
                }
                for (int comp = 0; comp < 2; comp++) {
                    DoubleList src = comp == 0 ? Cb : Cr;
                    for (int i = 0; i < 64; i++) {
                        int r = i / 8;
                        int c = i % 8;
                        if (subsample) {
                            int o = r * 2 * mcu + c * 2;
                            block[i] = (src.get(o) + src.get(o + 1) + src.get(o + mcu) + src.get(o + mcu + 1)) * 0.25;
                        } else {
                            block[i] = src.get(r * mcu + c);
                        }
                    }
                    if (comp == 0) {
                        encodeBlock(bw, block, dChroma, prevCb, dcC, acC);
                    } else {
                        encodeBlock(bw, block, dChroma, prevCr, dcC, acC);
                    }
                }
            }
        }
        bw.flush();
        out.u16be(0xFFD9); // EOI
        return out.take();
    }

    private JpegEncoder() {}
}
