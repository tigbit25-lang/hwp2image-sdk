// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.codec;

import hwpimg.io.Checksum;
import hwpimg.io.Deflate;
import hwpimg.raster.Bitmap;
import hwpimg.util.ByteList;
import hwpimg.util.IntList;
import hwpimg.util.Lists;

/**
 * [한글] PNG 저장.
 *
 * PNG writer (ISO/IEC 15948): 8-bit RGB, or RGBA when the bitmap has transparency.
 * Each row gets the adaptive filter with the smallest sum of absolute values.
 */
public final class PngEncoder {
    private static final int IDAT_CHUNK = 1 << 20;

    private interface CostFn {
        int call(int v);
    }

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

    /** Rows as filter-type byte + filtered samples (PNG / PDF predictor 15 layout). */
    // namespace
    public static ByteList filterRows(Bitmap bmp, boolean withAlpha) {
        int w = bmp.width();
        int h = bmp.height();
        int bpp = withAlpha ? 4 : 3;
        int stride = w * bpp;
        ByteList out = new ByteList();
        ByteList prev = new ByteList(stride, 0);
        ByteList cur = new ByteList(stride, 0);
        ByteList[] trial = Lists.fill(new ByteList[5], ByteList::new);
        for (ByteList t : trial) {
            t.assign(stride, 0);
        }
        IntList px = bmp.pixels();
        CostFn cost = v -> v < 128 ? v : 256 - v;
        for (int y = 0; y < h; y++) {
            int row = y * w;
            for (int x = 0; x < w; x++) {
                int p = px.get(row + x);
                int o = x * bpp;
                cur.set(o, p >> 16 & 0xFF);
                cur.set(o + 1, p >> 8 & 0xFF);
                cur.set(o + 2, p & 0xFF);
                if (withAlpha) {
                    cur.set(o + 3, p >> 24 & 0xFF);
                }
            }
            // Rows equal to the one above (blank paper, mostly) filter to zeros with Up.
            if (y > 0 && cur.equals(prev)) {
                out.add(2);
                out.addFill(stride, 0);
                continue;
            }
            byte[] c = cur.a;
            byte[] u = prev.a;
            long[] sums = {0, 0, 0, 0, 0};
            for (int i = 0; i < stride; i++) {
                int a = i >= bpp ? c[i - bpp] & 0xFF : 0;
                int b = u[i] & 0xFF;
                int d = i >= bpp ? u[i - bpp] & 0xFF : 0;
                int v0 = c[i] & 0xFF;
                int v1 = (c[i] & 0xFF) - a & 0xFF;
                int v2 = (c[i] & 0xFF) - b & 0xFF;
                int v3 = (c[i] & 0xFF) - ((a + b) >> 1) & 0xFF;
                int v4 = (c[i] & 0xFF) - paeth(a, b, d) & 0xFF;
                trial[0].set(i, v0);
                trial[1].set(i, v1);
                trial[2].set(i, v2);
                trial[3].set(i, v3);
                trial[4].set(i, v4);
                sums[0] += cost.call(v0);
                sums[1] += cost.call(v1);
                sums[2] += cost.call(v2);
                sums[3] += cost.call(v3);
                sums[4] += cost.call(v4);
            }
            int bestType = 0;
            for (int t = 1; t < 5; t++) {
                if (sums[t] < sums[bestType]) {
                    bestType = t;
                }
            }
            out.add(bestType & 0xFF);
            out.addAll(trial[bestType]);
            prev.swap(cur);
        }
        return out;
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
