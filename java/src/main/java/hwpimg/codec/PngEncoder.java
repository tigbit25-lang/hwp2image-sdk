// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.codec;

import hwpimg.io.Checksum;
import hwpimg.io.Deflate;
import hwpimg.raster.Bitmap;
import hwpimg.util.ByteList;

import java.util.Arrays;

/**
 * [한글] PNG 저장.
 *
 * PNG writer (ISO/IEC 15948): 8-bit RGB, or RGBA when the bitmap has transparency.
 * Each row gets the adaptive filter with the smallest sum of absolute values.
 */
public final class PngEncoder {
    private static final int IDAT_CHUNK = 1 << 20;

    private static void writeChunk(ByteWriter w, String type, ByteList data, int offset, int length) {
        w.u32be(length);
        ByteList crcData = new ByteList();
        for (int i = 0; i < 4; i++) {
            crcData.add(type.charAt(i) & 0xFF);
        }
        crcData.addRange(data, offset, offset + length);
        w.bytes(crcData);
        w.u32be(Checksum.crc32(crcData, 0, crcData.size(), 0));
    }

    private static int paeth(int a, int b, int c) {
        int p = a + b - c;
        int pa = p > a ? p - a : a - p;
        int pb = p > b ? p - b : b - p;
        int pc = p > c ? p - c : c - p;
        if (pa <= pb && pa <= pc) return a;
        return pb <= pc ? b : c;
    }

    /** Byte value as the filter choice weighs it: the magnitude of the signed byte. */
    private static int cost(int v) {
        v &= 0xFF;
        return v < 128 ? v : 256 - v;
    }

    /** Pixels handled at a time; plain background is skipped in steps of this many. */
    private static final int SPAN = 16;

    private static boolean equalRange(int[] px, int a, int b, int count) {
        for (int i = 0; i < count; i++) {
            if (px[a + i] != px[b + i]) return false;
        }
        return true;
    }

    /** Bytes (R, G, B and A when wanted) of `count` pixels. */
    private static void unpack(int[] px, int from, int count, boolean withAlpha, byte[] out, int to) {
        for (int i = from; i < from + count; i++) {
            int p = px[i];
            out[to] = (byte) (p >> 16);
            out[to + 1] = (byte) (p >> 8);
            out[to + 2] = (byte) p;
            to += 3;
            if (withAlpha) {
                out[to++] = (byte) (p >> 24);
            }
        }
    }

    /** The bytes of a span with the pixel left of it, and the same place in the row above; outside is 0. */
    private static class SpanBytes {
        public byte[] cur = new byte[(SPAN + 1) * 4];
        public byte[] up = new byte[(SPAN + 1) * 4];

        public void load(int[] px, int row, int above, int x, int count, int bpp) {
            int lead = x > 0 ? 1 : 0;
            Arrays.fill(cur, (byte) 0);
            Arrays.fill(up, (byte) 0);
            unpack(px, row + x - lead, count + lead, bpp == 4, cur, (1 - lead) * bpp);
            if (above >= 0) {
                unpack(px, above + x - lead, count + lead, bpp == 4, up, (1 - lead) * bpp);
            }
        }
    }

    /**
     * Rows as filter-type byte + filtered samples (PNG / PDF predictor 15 layout).
     *
     * [한글] 위 행과 똑같은 행(빈 종이)은 바로 '위' 필터로 0만 남긴다. 글자가 있는 행도 대부분은 빈 바탕이므로, 왼쪽과
     * 위까지 모두 같은 색인 구간은 건너뛴다: 그런 구간은 '없음' 말고는 모든 필터의 결과가 0이다.
     */
    public static ByteList filterRows(Bitmap bmp, boolean withAlpha) {
        int w = bmp.width();
        int h = bmp.height();
        int bpp = withAlpha ? 4 : 3;
        int stride = w * bpp;
        ByteList result = new ByteList(Math.multiplyExact(stride + 1, h));
        byte[] out = result.a;
        int[] busy = new int[w / SPAN + 1]; // first pixel of each span that is not plain background
        int[] px = bmp.pixels().a;
        SpanBytes s = new SpanBytes();
        long[] sums = new long[5];
        for (int y = 0; y < h; y++) {
            int row = y * w;
            int above = y > 0 ? row - w : -1;
            int dst = y * (stride + 1);
            // Rows equal to the one above (blank paper, mostly) filter to zeros with Up.
            if (above >= 0 && equalRange(px, row, above, w)) {
                out[dst] = 2;
                continue;
            }
            Arrays.fill(sums, 0);
            int busyCount = 0;
            for (int x = 0; x < w; x += SPAN) {
                int n = Math.min(SPAN, w - x);
                if (x > 0 && above >= 0 && equalRange(px, row + x - 1, row + x, n)
                        && equalRange(px, row + x - 1, above + x - 1, n + 1)) {
                    int p = px[row + x];
                    int pixel = cost(p >> 16) + cost(p >> 8) + cost(p) + (withAlpha ? cost(p >> 24) : 0);
                    sums[0] += (long) pixel * n;
                    continue;
                }
                busy[busyCount++] = x;
                s.load(px, row, above, x, n, bpp);
                addCosts(s, (n + 1) * bpp, bpp, sums);
            }
            int bestType = 0;
            for (int t = 1; t < 5; t++) {
                if (sums[t] < sums[bestType]) {
                    bestType = t;
                }
            }
            out[dst] = (byte) bestType;
            if (bestType == 0) {
                unpack(px, row, w, withAlpha, out, dst + 1);
                continue;
            }
            for (int k = 0; k < busyCount; k++) {
                int x = busy[k];
                int n = Math.min(SPAN, w - x);
                s.load(px, row, above, x, n, bpp);
                // s.cur[bpp] is the first byte of pixel x.
                filterSpan(s, (n + 1) * bpp, bpp, bestType, out, dst + 1 + (x - 1) * bpp);
            }
        }
        return result;
    }

    /** Adds what each of the five filters would cost for the bytes of a span. */
    private static void addCosts(SpanBytes s, int end, int bpp, long[] sums) {
        byte[] cur = s.cur;
        byte[] up = s.up;
        int s0 = 0;
        int s1 = 0;
        int s2 = 0;
        int s3 = 0;
        int s4 = 0;
        for (int i = bpp; i < end; i++) {
            int c = cur[i] & 0xFF;
            int a = cur[i - bpp] & 0xFF;
            int b = up[i] & 0xFF;
            s0 += cost(c);
            s1 += cost(c - a);
            s2 += cost(c - b);
            s3 += cost(c - ((a + b) >> 1));
            s4 += cost(c - paeth(a, b, up[i - bpp] & 0xFF));
        }
        sums[0] += s0;
        sums[1] += s1;
        sums[2] += s2;
        sums[3] += s3;
        sums[4] += s4;
    }

    private static void filterSpan(SpanBytes s, int end, int bpp, int type, byte[] out, int to) {
        for (int i = bpp; i < end; i++) {
            int a = s.cur[i - bpp] & 0xFF;
            int b = s.up[i] & 0xFF;
            int guess = type == 1 ? a : type == 2 ? b : type == 3 ? (a + b) >> 1 : paeth(a, b, s.up[i - bpp] & 0xFF);
            out[to + i] = (byte) (s.cur[i] - guess);
        }
    }

    public static ByteList encode(Bitmap bmp, int dpi) {
        boolean alpha = !bmp.isOpaque();
        ByteWriter w = new ByteWriter();
        byte[] sig = {(byte) 0x89, (byte) 'P', (byte) 'N', (byte) 'G', (byte) 0x0D, (byte) 0x0A, (byte) 0x1A,
                (byte) 0x0A};
        for (int k = 0; k < sig.length; k++) {
            int b = sig[k] & 0xFF;
            w.u8(b);
        }
        ByteWriter ihdr = new ByteWriter();
        ihdr.u32be(bmp.width());
        ihdr.u32be(bmp.height());
        ihdr.u8(8); // bit depth
        ihdr.u8(alpha ? 6 : 2); // colour type: RGBA or RGB
        ihdr.u8(0);
        ihdr.u8(0);
        ihdr.u8(0);
        writeChunk(w, "IHDR", ihdr.data(), 0, ihdr.size());
        if (dpi > 0) {
            ByteWriter phys = new ByteWriter();
            long ppm = ((long) dpi * 10000 + 127) / 254; // pixels per metre
            phys.u32be(ppm);
            phys.u32be(ppm);
            phys.u8(1);
            writeChunk(w, "pHYs", phys.data(), 0, phys.size());
        }
        ByteList z = Deflate.deflateZlib(filterRows(bmp, alpha), 4);
        for (int off = 0; off < z.size(); off += IDAT_CHUNK) {
            int len = z.size() - off;
            if (len > IDAT_CHUNK) {
                len = IDAT_CHUNK;
            }
            writeChunk(w, "IDAT", z, off, len);
        }
        ByteList empty = new ByteList();
        writeChunk(w, "IEND", empty, 0, 0);
        return w.take();
    }

    private PngEncoder() {}
}
