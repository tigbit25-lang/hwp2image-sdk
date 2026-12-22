// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.codec;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.io.ByteReader;
import hwpimg.raster.Bitmap;
import hwpimg.util.ByteList;
import hwpimg.util.DoubleList;
import hwpimg.util.IntList;
import hwpimg.util.Lists;

import java.util.ArrayList;

/**
 * [한글] JPEG 그림 읽기 (기본/점진, CMYK 포함).
 *
 * JPEG decoder written from ITU-T T.81: baseline and extended sequential
 * (8-bit) and progressive Huffman coding, any sampling factors, restart
 * intervals, greyscale, YCbCr, and Adobe CMYK/YCCK. Arithmetic coding and
 * 12-bit lossless modes are not supported.
 */
public final class JpegDecoder {
    private static final int[] ZIGZAG = {0, 1, 8, 16, 9, 2, 3, 10, 17, 24, 32, 25, 18, 11, 4, 5, 12, 19, 26, 33, 40,
            48, 41, 34, 27, 20, 13, 6, 7, 14, 21, 28, 35, 42, 49, 56, 57, 50, 43, 36, 29, 22, 15, 23, 30, 37, 44, 51,
            58, 59, 52, 45, 38, 31, 39, 46, 53, 60, 61, 54, 47, 55, 62, 63};
    private static final long MAX_COEFFICIENTS = 64L * 1024 * 1024;

    private static final DoubleList COS_TABLE = makeCosTable();

    private static class Huffman {
        public boolean defined = false;
        // Canonical decoding tables (T.81 F.2.2.3).
        public int[] maxCode = new int[18];
        public int[] valPtr = new int[17];
        public int[] minCode = new int[17];
        public IntList values = new IntList();
        // 9-bit fast lookup: (length << 8) | value, or 0 when the code is longer.
        public IntList fast = new IntList();

        public void build(int[] counts, IntList symbols) {
            values = symbols.copy();
            fast.assign(512, 0);
            int code = 0;
            int k = 0;
            for (int len = 1; len <= 16; len++) {
                valPtr[len] = k;
                minCode[len] = code;
                code += counts[len - 1];
                k += counts[len - 1];
                maxCode[len] = counts[len - 1] > 0 ? code - 1 : -1;
                code <<= 1;
            }
            maxCode[17] = 0x7FFFFFFF;
            // Fill the fast table.
            code = 0;
            k = 0;
            for (int len = 1; len <= 9; len++) {
                for (int i = 0; i < counts[len - 1]; i++, k++) {
                    int c = (minCode[len] + i) << (9 - len);
                    int n = 1 << (9 - len);
                    for (int j = 0; j < n; j++) {
                        fast.set(c + j, (len << 8) | values.get(k));
                    }
                }
            }
            defined = true;
        }
    }

    private static class Component {
        public int id = 0;
        public int h = 1;
        public int v = 1;
        public int tq = 0;
        public int blocksPerLine = 0; // padded to whole MCUs
        public int blocksPerColumn = 0;
        public int usedBlocksPerLine = 0; // ceil(componentWidth / 8)
        public int usedBlocksPerColumn = 0;
        public IntList coefs = new IntList(); // natural order, blocksPerLine * blocksPerColumn * 64
        public int dcTable = 0;
        public int acTable = 0;
        public int pred = 0;
        public ByteList pixels = new ByteList(); // blocksPerLine*8 wide
    }

    private static class BitReader {
        private ByteList data;
        private long pos;
        private int buffer = 0;
        private int count = 0;
        private boolean markerHit = false;

        public BitReader(ByteList d, long pos) {
            data = d;
            this.pos = pos;
        }

        public int bit() {
            if (count == 0) {
                fill();
            }
            count--;
            return (buffer >> count) & 1;
        }

        public int bits(int n) {
            int v = 0;
            for (int i = 0; i < n; i++) {
                v = (v << 1) | bit();
            }
            return v;
        }

        public int peek9() {
            while (count < 9) {
                fillByte();
            }
            return (buffer >> (count - 9)) & 0x1FF;
        }

        public void skip(int n) { count -= n; }

        /** Value of `n` bits as a signed DCT magnitude (T.81 F.2.2.1 EXTEND). */
        public int receiveExtend(int n) {
            if (n == 0) return 0;
            int v = bits(n);
            if (v < 1 << (n - 1)) {
                v = v - (1 << n) + 1;
            }
            return v;
        }

        public int decode(Huffman h) {
            if (!h.defined) {
                throw corrupt("missing Huffman table");
            }
            int f = h.fast.get(peek9());
            if (f != 0) {
                skip(f >> 8);
                return f & 0xFF;
            }
            int code = 0;
            for (int len = 1; len <= 16; len++) {
                code = (code << 1) | bit();
                if (h.maxCode[len] >= 0 && code <= h.maxCode[len]) {
                    int idx = h.valPtr[len] + code - h.minCode[len];
                    if (idx < 0 || idx >= h.values.size()) {
                        throw corrupt("bad Huffman code");
                    }
                    return h.values.get(idx);
                }
            }
            throw corrupt("bad Huffman code");
        }

        /** Discards buffered bits and skips the next RSTn marker. */
        public void restart() {
            count = 0;
            buffer = 0;
            markerHit = false;
            while (pos + 1 < (long) data.size()) {
                int b = data.get((int) pos) & 0xFF;
                int m = data.get((int) (pos + 1)) & 0xFF;
                if (b == 0xFF && m >= 0xD0 && m <= 0xD7) {
                    pos += 2;
                    return;
                }
                if (b == 0xFF && m != 0 && m != 0xFF) return; // some other marker: leave it
                pos++;
            }
        }

        /** Position of the first byte not consumed (the next marker after the scan). */
        public long endOfScan() {
            long p = pos;
            while (p + 1 < (long) data.size()) {
                if ((data.get((int) p) & 0xFF) == 0xFF) {
                    int m = data.get((int) (p + 1)) & 0xFF;
                    if (m != 0 && !(m >= 0xD0 && m <= 0xD7) && m != 0xFF) return p;
                }
                p++;
            }
            return (long) data.size();
        }

        private void fillByte() {
            int b = 0;
            if (!markerHit && pos < (long) data.size()) {
                b = data.get((int) pos) & 0xFF;
                if (b == 0xFF) {
                    int next = pos + 1 < (long) data.size() ? data.get((int) (pos + 1)) & 0xFF : 0;
                    if (next == 0) {
                        pos += 2;
                    } else {
                        markerHit = true; // marker: feed zero bits from here on
                        b = 0;
                    }
                } else {
                    pos++;
                }
            }
            buffer = ((buffer << 8) | b) & 0xFFFFFF;
            count += 8;
        }

        private void fill() { fillByte(); }
    }

    private static class Frame {
        public boolean progressive = false;
        public int width = 0;
        public int height = 0;
        public int hMax = 1;
        public int vMax = 1;
        public int mcusPerLine = 0;
        public int mcusPerColumn = 0;
        public ArrayList<Component> components = new ArrayList<>();
    }

    private static class ScanDecoder {
        public int eobrun = 0;
        private Frame f;
        private Huffman[] dc;
        private Huffman[] ac;
        private ArrayList<IntList> qt;
        private int[] block = new int[64];

        public ScanDecoder(Frame frame, Huffman[] dc, Huffman[] ac, ArrayList<IntList> qt) {
            f = frame;
            this.dc = dc;
            this.ac = ac;
            this.qt = qt;
        }

        public void decodeBlock(BitReader r, Component c, int blockRow, int blockCol, int ss, int se, int ah,
                int al) {
            if (blockRow >= c.blocksPerColumn || blockCol >= c.blocksPerLine) return;
            if (!f.progressive) {
                // Sequential: decode into a scratch block and transform it straight away.
                for (int i = 0; i < 64; i++) {
                    block[i] = 0;
                }
                int[] z = block;
                int t = r.decode(dc[c.dcTable]);
                int diff = t == 0 ? 0 : r.receiveExtend(t);
                c.pred += diff;
                z[0] = c.pred;
                int k = 1;
                while (k < 64) {
                    int rs = r.decode(ac[c.acTable]);
                    int s = rs & 15;
                    int run = rs >> 4;
                    if (s == 0) {
                        if (run < 15) break;
                        k += 16;
                        continue;
                    }
                    k += run;
                    if (k > 63) break;
                    z[ZIGZAG[k]] = r.receiveExtend(s);
                    k++;
                }
                int stride = c.blocksPerLine * 8;
                idctBlock(block, 0, qt.get(c.tq).a, c.pixels.a, blockRow * 8 * stride + blockCol * 8, stride);
                return;
            }
            int base = (blockRow * c.blocksPerLine + blockCol) * 64;
            int[] z = c.coefs.a;
            if (ss == 0) { // DC scans
                if (ah == 0) {
                    int t = r.decode(dc[c.dcTable]);
                    int diff = t == 0 ? 0 : r.receiveExtend(t);
                    c.pred += diff;
                    z[base + 0] = c.pred * (1 << al);
                } else if (r.bit() != 0) {
                    z[base + 0] |= 1 << al;
                }
                return;
            }
            if (ah == 0) { // AC first
                if (eobrun > 0) {
                    eobrun--;
                    return;
                }
                int k = ss;
                while (k <= se) {
                    int rs = r.decode(ac[c.acTable]);
                    int s = rs & 15;
                    int run = rs >> 4;
                    if (s == 0) {
                        if (run < 15) {
                            eobrun = (1 << run) - 1;
                            if (run > 0) {
                                eobrun += r.bits(run);
                            }
                            break;
                        }
                        k += 16;
                        continue;
                    }
                    k += run;
                    if (k > 63) break;
                    z[base + ZIGZAG[k]] = r.receiveExtend(s) * (1 << al);
                    k++;
                }
                return;
            }
            // AC refinement (T.81 G.1.2.3).
            int p1 = 1 << al;
            int m1 = -1 * (1 << al);
            int k = ss;
            if (eobrun <= 0) {
                for (; k <= se; ) {
                    int rs = r.decode(ac[c.acTable]);
                    int s = rs & 15;
                    int run = rs >> 4;
                    int value = 0;
                    if (s == 0) {
                        if (run < 15) {
                            eobrun = 1 << run;
                            if (run > 0) {
                                eobrun += r.bits(run);
                            }
                            break;
                        }
                    } else {
                        value = r.bit() != 0 ? p1 : m1;
                    }
                    while (k <= se) {
                        int idx = ZIGZAG[k];
                        if (z[base + idx] != 0) {
                            if (r.bit() != 0 && (z[base + idx] & p1) == 0) {
                                z[base + idx] += z[base + idx] >= 0 ? p1 : m1;
                            }
                        } else {
                            if (run == 0) {
                                if (value != 0) {
                                    z[base + idx] = value;
                                }
                                k++;
                                break;
                            }
                            run--;
                        }
                        k++;
                    }
                }
            }
            if (eobrun > 0) {
                for (; k <= se; k++) {
                    int idx = ZIGZAG[k];
                    if (z[base + idx] != 0 && r.bit() != 0 && (z[base + idx] & p1) == 0) {
                        z[base + idx] += z[base + idx] >= 0 ? p1 : m1;
                    }
                }
                eobrun--;
            }
        }
    }

    /**
     * Where one output column or row reads a subsampled component: the two neighbouring
     * samples and the weight of the second, worked out once per line instead of per pixel.
     */
    private static class SamplePos {
        public int i0;
        public int i1;
        public double f;

        public SamplePos() {}

        public SamplePos(int i0, int i1, double f) {
            this.i0 = i0;
            this.i1 = i1;
            this.f = f;
        }
    }

    private static HwpException corrupt(String what) {
        return new HwpException(ErrorCode.CORRUPT_FILE, "JPEG: " + what);
    }

    /** cosTable[x][u] of the inverse DCT. */
    private static DoubleList makeCosTable() {
        DoubleList table = new DoubleList(64);
        for (int x = 0; x < 8; x++) {
            for (int u = 0; u < 8; u++) {
                double cu = u == 0 ? Math.sqrt(0.5) : 1.0;
                table.set(x * 8 + u, cu * Math.cos((2 * x + 1) * u * 3.14159265358979323846 / 16));
            }
        }
        return table;
    }

    private static void idctBlock(int[] in, int inAt, int[] q, byte[] out, int outAt, int stride) {
        double[] cosines = COS_TABLE.a;
        double[] tmp = new double[64];
        double[] deq = new double[64];
        boolean acZero = true;
        for (int i = 0; i < 64; i++) {
            deq[i] = (double) in[inAt + i] * q[i];
            if (i > 0 && in[inAt + i] != 0) {
                acZero = false;
            }
        }
        if (acZero) {
            // DC only (most blocks of smooth areas): every sample is the same. The sum below
            // would add only exact zeros, so this gives the identical value.
            double s = cosines[0] * (cosines[0] * deq[0] / 2);
            double v = s / 2 + 128;
            int p = v < 0 ? 0 : (int) (v + 0.5);
            int px = (p > 255 ? 255 : p) & 0xFF;
            for (int y = 0; y < 8; y++) {
                for (int x = 0; x < 8; x++) {
                    out[outAt + y * stride + x] = (byte) px;
                }
            }
            return;
        }
        for (int y = 0; y < 8; y++) { // rows: transform along u
            boolean rowZero = true;
            for (int u = 0; u < 8; u++) {
                rowZero = rowZero && in[inAt + y * 8 + u] == 0;
            }
            if (rowZero) {
                for (int x = 0; x < 8; x++) {
                    tmp[y * 8 + x] = 0;
                }
                continue;
            }
            for (int x = 0; x < 8; x++) {
                double s = 0;
                for (int u = 0; u < 8; u++) {
                    s += cosines[x * 8 + u] * deq[y * 8 + u];
                }
                tmp[y * 8 + x] = s / 2;
            }
        }
        for (int x = 0; x < 8; x++) { // columns: transform along v
            for (int y = 0; y < 8; y++) {
                double s = 0;
                for (int v = 0; v < 8; v++) {
                    s += cosines[y * 8 + v] * tmp[v * 8 + x];
                }
                // Same as lround() for every value that survives the clamp, without the call.
                double v = s / 2 + 128;
                int p = v < 0 ? 0 : (int) (v + 0.5);
                out[outAt + y * stride + x] = (byte) (p < 0 ? 0 : p > 255 ? 255 : p);
            }
        }
    }

    // Sample of a component at full-resolution pixel (x, y). Subsampled planes are
    // interpolated linearly between sample centres (like libjpeg's "fancy" upsampling).
    private static int clamp255(double v) {
        // Same as lround() then clamping, without the library call.
        if (v < 0) return 0;
        int i = (int) (v + 0.5);
        return i > 255 ? 255 : i;
    }

    private static ArrayList<SamplePos> samplePositions(int outSize, int factor, int maxFactor, int compSize) {
        ArrayList<SamplePos> pos = Lists.filled(outSize, SamplePos::new);
        for (int x = 0; x < outSize; x++) {
            double s = (x + 0.5) * factor / maxFactor - 0.5;
            if (s < 0) {
                s = 0;
            }
            int i0 = (int) s;
            pos.set(x, new SamplePos(i0, i0 + 1 < compSize ? i0 + 1 : i0, s - i0));
        }
        return pos;
    }

    /** One output row of component c, bilinear between the nearest samples. */
    private static void sampleRow(Frame f, Component c, ArrayList<SamplePos> xs, SamplePos ys, int y, int[] row) {
        int stride = c.blocksPerLine * 8;
        if (c.h == f.hMax && c.v == f.vMax) {
            byte[] src = c.pixels.a;
            int at = y * stride;
            for (int x = 0; x < f.width; x++) {
                row[x] = src[at + x] & 0xFF;
            }
            return;
        }
        byte[] px = c.pixels.a;
        int r0 = ys.i0 * stride;
        int r1 = ys.i1 * stride;
        double fy = ys.f;
        for (int x = 0; x < f.width; x++) {
            SamplePos p = xs.get(x);
            double fx = p.f;
            double a = px[r0 + p.i0] & 0xFF;
            double b = px[r0 + p.i1] & 0xFF;
            double d = px[r1 + p.i0] & 0xFF;
            double e = px[r1 + p.i1] & 0xFF;
            double v = (a * (1 - fx) + b * fx) * (1 - fy) + (d * (1 - fx) + e * fx) * fy;
            row[x] = (int) (v + 0.5);
        }
    }

    // namespace
    public static boolean isJpeg(ByteList d) {
        return d.size() >= 3 && (d.get(0) & 0xFF) == 0xFF && (d.get(1) & 0xFF) == 0xD8 && (d.get(2) & 0xFF) == 0xFF;
    }

    /**
     * PDF colour space ("/DeviceGray" or "/DeviceRGB") under which a PDF reader's DCTDecode
     * filter shows this file exactly as decode() does, or an empty string when the file
     * must be re-encoded instead (CMYK, 12-bit, or colour-transform flags a reader reads
     * differently).
     */
    public static String pdfColorSpace(ByteList data) {
        if (!isJpeg(data)) return "";
        long size = (long) data.size();
        long p = 2;
        boolean jfif = false;
        int adobeTransform = -1;
        int precision = 0;
        int components = 0;
        boolean rgbIds = false;
        while (p + 4 <= size) {
            if ((data.get((int) p) & 0xFF) != 0xFF) return "";
            int marker = data.get((int) (p + 1)) & 0xFF;
            if (marker == 0xFF) {
                p++;
                continue;
            }
            p += 2;
            if (marker == 0xDA || marker == 0xD9) break; // SOS: the header part is over
            if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) continue;
            int len = ByteReader.u16beAt(data, p);
            long seg = p + 2;
            if (len < 2 || p + len > size) return "";
            if (marker == 0xE0 && len >= 7 && data.get((int) seg) == 'J' && data.get((int) (seg + 1)) == 'F') {
                jfif = true;
            } else if (marker == 0xEE && len >= 14 && data.get((int) seg) == 'A'
                    && data.get((int) (seg + 1)) == 'd') {
                adobeTransform = ByteReader.u8At(data, seg + 11);
            } else if (marker == 0xC0 || marker == 0xC1 || marker == 0xC2) {
                if (len < 8) return "";
                precision = ByteReader.u8At(data, seg);
                components = ByteReader.u8At(data, seg + 5);
                if (components == 3 && len >= 8 + 9) {
                    rgbIds = ByteReader.u8At(data, seg + 6) == 'R' && ByteReader.u8At(data, seg + 9) == 'G'
                            && ByteReader.u8At(data, seg + 12) == 'B';
                }
            } else if (marker >= 0xC3 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC) {
                return ""; // lossless or arithmetic coding
            }
            p += len;
        }
        if (precision != 8) return "";
        if (components == 1) return "/DeviceGray";
        if (components != 3) return "";
        // decode() converts YCbCr when JFIF says so, else by the Adobe flag, else unless the
        // component ids spell RGB. A PDF reader follows the Adobe flag and otherwise converts.
        boolean ours = jfif ? true : adobeTransform >= 0 ? adobeTransform != 0 : !rgbIds;
        boolean reader = adobeTransform >= 0 ? adobeTransform != 0 : true;
        return (ours ? 1 : 0) == (reader ? 1 : 0) ? "/DeviceRGB" : "";
    }

    public static Bitmap decode(ByteList data) {
        if (!isJpeg(data)) {
            throw new HwpException(ErrorCode.UNSUPPORTED_FORMAT, "Not a JPEG image");
        }
        Frame frame = new Frame();
        boolean haveFrame = false;
        ArrayList<IntList> qt = Lists.filled(4, () -> new IntList(64, 1));
        Huffman[] dc = Lists.fill(new Huffman[4], Huffman::new);
        Huffman[] ac = Lists.fill(new Huffman[4], Huffman::new);
        int restartInterval = 0;
        int adobeTransform = -1;
        boolean jfif = false;
        long p = 2;
        long size = (long) data.size();
        while (p + 4 <= size) {
            if ((data.get((int) p) & 0xFF) != 0xFF) {
                p++;
                continue;
            }
            int marker = data.get((int) (p + 1)) & 0xFF;
            if (marker == 0xFF) {
                p++;
                continue;
            }
            p += 2;
            if (marker == 0xD9) break; // EOI
            if (marker == 0x01 || (marker >= 0xD0 && marker <= 0xD7)) continue;
            int len = ByteReader.u16beAt(data, p);
            long seg = p + 2;
            long end = p + len;
            if (len < 2 || end > size) {
                throw corrupt("segment runs past the end");
            }
            if (marker == 0xDB) { // DQT
                long q = seg;
                while (q < end) {
                    int pq = ByteReader.u8At(data, q) >> 4;
                    int tq = ByteReader.u8At(data, q) & 15;
                    q++;
                    if (tq > 3) {
                        throw corrupt("bad quantization table id");
                    }
                    for (int i = 0; i < 64; i++) {
                        int v = pq == 0 ? ByteReader.u8At(data, q + i) : ByteReader.u16beAt(data, q + 2L * i);
                        qt.get(tq).set(ZIGZAG[i], v);
                    }
                    q += pq == 0 ? 64 : 128;
                }
            } else if (marker == 0xC4) { // DHT
                long q = seg;
                while (q < end) {
                    int tc = ByteReader.u8At(data, q) >> 4;
                    int th = ByteReader.u8At(data, q) & 15;
                    q++;
                    int[] counts = new int[16];
                    int total = 0;
                    for (int i = 0; i < 16; i++) {
                        counts[i] = ByteReader.u8At(data, q + i);
                        total += counts[i];
                    }
                    q += 16;
                    if (th > 3 || total > 256) {
                        throw corrupt("bad Huffman table");
                    }
                    IntList symbols = new IntList(total);
                    for (int i = 0; i < total; i++) {
                        symbols.set(i, ByteReader.u8At(data, q + i));
                    }
                    q += total;
                    (tc == 0 ? dc[th] : ac[th]).build(counts, symbols);
                }
            } else if (marker == 0xDD) { // DRI
                restartInterval = ByteReader.u16beAt(data, seg);
            } else if (marker == 0xE0) { // APP0 JFIF
                if (len >= 7 && data.get((int) seg) == 'J' && data.get((int) (seg + 1)) == 'F') {
                    jfif = true;
                }
            } else if (marker == 0xEE) { // APP14 Adobe
                if (len >= 14 && data.get((int) seg) == 'A' && data.get((int) (seg + 1)) == 'd') {
                    adobeTransform = ByteReader.u8At(data, seg + 11);
                }
            } else if (marker == 0xC0 || marker == 0xC1 || marker == 0xC2) { // SOF
                if (ByteReader.u8At(data, seg) != 8) {
                    throw new HwpException(ErrorCode.UNSUPPORTED, "JPEG: only 8-bit samples are supported");
                }
                frame.progressive = marker == 0xC2;
                frame.height = ByteReader.u16beAt(data, seg + 1);
                frame.width = ByteReader.u16beAt(data, seg + 3);
                int n = ByteReader.u8At(data, seg + 5);
                if (frame.width <= 0 || frame.height <= 0 || n <= 0 || n > 4) {
                    throw corrupt("bad frame header");
                }
                if ((long) frame.width * frame.height > Bitmap.MAX_PIXELS) {
                    throw new HwpException(ErrorCode.UNSUPPORTED, "JPEG image size is out of range");
                }
                frame.components.clear();
                for (int i = 0; i < n; i++) {
                    Component c = new Component();
                    c.id = ByteReader.u8At(data, seg + 6 + 3L * i);
                    int hv = ByteReader.u8At(data, seg + 7 + 3L * i);
                    c.h = hv >> 4;
                    c.v = hv & 15;
                    c.tq = ByteReader.u8At(data, seg + 8 + 3L * i) & 3;
                    if (c.h < 1 || c.h > 4 || c.v < 1 || c.v > 4) {
                        throw corrupt("bad sampling factors");
                    }
                    frame.hMax = Math.max(frame.hMax, c.h);
                    frame.vMax = Math.max(frame.vMax, c.v);
                    frame.components.add(c);
                }
                frame.mcusPerLine = (frame.width + 8 * frame.hMax - 1) / (8 * frame.hMax);
                frame.mcusPerColumn = (frame.height + 8 * frame.vMax - 1) / (8 * frame.vMax);
                long totalCoefs = 0;
                for (Component c : frame.components) {
                    int cw = (frame.width * c.h + frame.hMax - 1) / frame.hMax;
                    int ch = (frame.height * c.v + frame.vMax - 1) / frame.vMax;
                    c.usedBlocksPerLine = (cw + 7) / 8;
                    c.usedBlocksPerColumn = (ch + 7) / 8;
                    c.blocksPerLine = frame.mcusPerLine * c.h;
                    c.blocksPerColumn = frame.mcusPerColumn * c.v;
                    totalCoefs += (long) c.blocksPerLine * c.blocksPerColumn * 64;
                }
                // Progressive images keep every coefficient until the last scan; sequential
                // images are transformed block by block straight into the sample planes.
                if (totalCoefs > (frame.progressive ? MAX_COEFFICIENTS : 4 * MAX_COEFFICIENTS)) {
                    throw new HwpException(ErrorCode.UNSUPPORTED, "JPEG image is too large");
                }
                for (Component c : frame.components) {
                    int count = c.blocksPerLine * c.blocksPerColumn * 64;
                    if (frame.progressive) {
                        c.coefs.assign(count, 0);
                    }
                    c.pixels.assign(count, 0);
                }
                haveFrame = true;
            } else if (marker >= 0xC3 && marker <= 0xCF && marker != 0xC4 && marker != 0xC8 && marker != 0xCC) {
                throw new HwpException(ErrorCode.UNSUPPORTED,
                        "JPEG: lossless and arithmetic coding are not supported");
            } else if (marker == 0xDA) { // SOS
                if (!haveFrame) {
                    throw corrupt("scan before frame header");
                }
                int ns = ByteReader.u8At(data, seg);
                ArrayList<Component> comps = new ArrayList<>();
                for (int i = 0; i < ns; i++) {
                    int cid = ByteReader.u8At(data, seg + 1 + 2L * i);
                    int tables = ByteReader.u8At(data, seg + 2 + 2L * i);
                    Component found = null;
                    for (Component c : frame.components) {
                        if (c.id == cid) {
                            found = c;
                        }
                    }
                    if (found == null) {
                        throw corrupt("scan names an unknown component");
                    }
                    found.dcTable = (tables >> 4) & 3;
                    found.acTable = tables & 3;
                    comps.add(found);
                }
                long q = seg + 1 + 2L * ns;
                int ss = ByteReader.u8At(data, q);
                int se = ByteReader.u8At(data, q + 1);
                int ah = ByteReader.u8At(data, q + 2) >> 4;
                int al = ByteReader.u8At(data, q + 2) & 15;
                if (!frame.progressive) {
                    ss = 0;
                    se = 63;
                    ah = 0;
                    al = 0;
                }
                if (ss > 63 || se > 63 || ss > se) {
                    throw corrupt("bad spectral selection");
                }
                BitReader r = new BitReader(data, end);
                ScanDecoder dec = new ScanDecoder(frame, dc, ac, qt);
                for (Component c : comps) {
                    c.pred = 0;
                }
                int restartCount = 0;
                try {
                    if (comps.size() == 1) {
                        Component c = comps.get(0);
                        for (int by = 0; by < c.usedBlocksPerColumn; by++) {
                            for (int bx = 0; bx < c.usedBlocksPerLine; bx++) {
                                if (restartInterval > 0 && restartCount == restartInterval) {
                                    r.restart();
                                    restartCount = 0;
                                    c.pred = 0;
                                    dec.eobrun = 0;
                                }
                                dec.decodeBlock(r, c, by, bx, ss, se, ah, al);
                                restartCount++;
                            }
                        }
                    } else {
                        for (int my = 0; my < frame.mcusPerColumn; my++) {
                            for (int mx = 0; mx < frame.mcusPerLine; mx++) {
                                if (restartInterval > 0 && restartCount == restartInterval) {
                                    r.restart();
                                    restartCount = 0;
                                    for (Component c : comps) {
                                        c.pred = 0;
                                    }
                                    dec.eobrun = 0;
                                }
                                for (Component c : comps) {
                                    for (int v = 0; v < c.v; v++) {
                                        for (int h = 0; h < c.h; h++) {
                                            dec.decodeBlock(r, c, my * c.v + v, mx * c.h + h, ss, se, ah, al);
                                        }
                                    }
                                }
                                restartCount++;
                            }
                        }
                    }
                } catch (RuntimeException e) {
                    // Damaged entropy data: keep what was decoded so far.
                }
                p = r.endOfScan();
                continue;
            }
            p = end;
        }
        if (!haveFrame) {
            throw corrupt("no frame header");
        }
        // Progressive: inverse DCT of the accumulated coefficients.
        for (Component c : frame.components) {
            if (!frame.progressive) break;
            int stride = c.blocksPerLine * 8;
            IntList q = qt.get(c.tq);
            for (int by = 0; by < c.blocksPerColumn; by++) {
                for (int bx = 0; bx < c.blocksPerLine; bx++) {
                    int base = (by * c.blocksPerLine + bx) * 64;
                    idctBlock(c.coefs.a, base, q.a, c.pixels.a, by * 8 * stride + bx * 8, stride);
                }
            }
            c.coefs.clear();
        }
        Bitmap out = new Bitmap(frame.width, frame.height, 0);
        int n = frame.components.size();
        // Colour space as libjpeg decides it: JFIF means YCbCr, then the Adobe flag,
        // then component ids 'R','G','B' mean RGB.
        boolean transformYcc = false;
        if (n == 3) {
            if (jfif) {
                transformYcc = true;
            } else if (adobeTransform >= 0) {
                transformYcc = adobeTransform != 0;
            } else {
                transformYcc = !(frame.components.get(0).id == 'R' && frame.components.get(1).id == 'G'
                        && frame.components.get(2).id == 'B');
            }
        } else if (n == 4) {
            transformYcc = adobeTransform == 2;
        }
        // Sampling positions of each component, worked out once.
        ArrayList<ArrayList<SamplePos>> colPos = Lists.filled(n, () -> new ArrayList<>());
        ArrayList<ArrayList<SamplePos>> rowPos = Lists.filled(n, () -> new ArrayList<>());
        for (int i = 0; i < n; i++) {
            Component c = frame.components.get(i);
            int cw = (frame.width * c.h + frame.hMax - 1) / frame.hMax;
            int ch = (frame.height * c.v + frame.vMax - 1) / frame.vMax;
            colPos.set(i, samplePositions(frame.width, c.h, frame.hMax, cw));
            rowPos.set(i, samplePositions(frame.height, c.v, frame.vMax, ch));
        }
        ArrayList<IntList> rows = Lists.filled(n, () -> new IntList(frame.width));
        IntList pixels = out.editPixels();
        for (int y = 0; y < frame.height; y++) {
            for (int i = 0; i < n; i++) {
                sampleRow(frame, frame.components.get(i), colPos.get(i), rowPos.get(i).get(y), y, rows.get(i).a);
            }
            int dst = y * frame.width;
            for (int x = 0; x < frame.width; x++) {
                int[] s = {0, 0, 0, 0};
                for (int i = 0; i < n; i++) {
                    s[i] = rows.get(i).get(x);
                }
                int r = 0;
                int g = 0;
                int b = 0;
                if (n == 1 || n == 2) {
                    r = g = b = s[0];
                } else {
                    if (transformYcc) {
                        double yy = s[0];
                        double cb = s[1] - 128.0;
                        double cr = s[2] - 128.0;
                        r = clamp255(yy + 1.402 * cr);
                        g = clamp255(yy - 0.344136 * cb - 0.714136 * cr);
                        b = clamp255(yy + 1.772 * cb);
                    } else {
                        r = s[0];
                        g = s[1];
                        b = s[2];
                    }
                    if (n == 4) {
                        // Adobe (Photoshop) CMYK is stored inverted. YCCK decodes to 255 - stored value.
                        int k = s[3];
                        if (transformYcc) {
                            r = (255 - r) * k / 255;
                            g = (255 - g) * k / 255;
                            b = (255 - b) * k / 255;
                        } else if (adobeTransform >= 0) {
                            r = r * k / 255;
                            g = g * k / 255;
                            b = b * k / 255;
                        } else {
                            r = (255 - r) * (255 - k) / 255;
                            g = (255 - g) * (255 - k) / 255;
                            b = (255 - b) * (255 - k) / 255;
                        }
                    }
                }
                pixels.set(dst + x, Bitmap.argb(255, r, g, b));
            }
        }
        return out;
    }

    private JpegDecoder() {}
}
