// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.codec;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.io.ByteReader;
import hwpimg.io.Inflate;
import hwpimg.raster.Bitmap;
import hwpimg.util.ByteList;
import hwpimg.util.IntList;

/**
 * [한글] PNG 그림 읽기.
 *
 * PNG decoder written from the PNG specification: all colour types and bit
 * depths, palettes, tRNS transparency and Adam7 interlacing. 16-bit samples
 * are reduced to 8 bits. Ancillary chunks (gamma, colour profiles) are ignored.
 */
public final class PngDecoder {
    private static final int[] ADAM7_X0 = {0, 4, 0, 2, 0, 1, 0};
    private static final int[] ADAM7_Y0 = {0, 0, 4, 0, 2, 0, 1};
    private static final int[] ADAM7_DX = {8, 8, 4, 4, 2, 2, 1};
    private static final int[] ADAM7_DY = {8, 8, 8, 4, 4, 2, 2};

    private static class Header {
        public int width = 0;
        public int height = 0;
        public int depth = 8;
        public int colorType = 0;
        public int interlace = 0;
        public IntList palette = new IntList(); // ARGB
        public boolean hasKey = false;
        public int keyR = -1;
        public int keyG = -1;
        public int keyB = -1; // tRNS colour key (sample values)
    }

    private static int paeth(int a, int b, int c) {
        int p = a + b - c;
        int pa = Math.abs(p - a);
        int pb = Math.abs(p - b);
        int pc = Math.abs(p - c);
        if (pa <= pb && pa <= pc) return a;
        if (pb <= pc) return b;
        return c;
    }

    private static int channels(int colorType) {
        switch (colorType) {
            case 0:
                return 1;
            case 2:
                return 3;
            case 3:
                return 1;
            case 4:
                return 2;
            case 6:
                return 4;
            default:
                return 0;
        }
    }

    // Reconstructs filtered scanlines of one (sub)image in place. Returns bytes consumed.
    private static long unfilter(ByteList raw, long offset, int rowBytes, int rows, int bpp) {
        ByteList prev = new ByteList(rowBytes, 0);
        long p = offset;
        for (int y = 0; y < rows; y++) {
            if (p + 1 + rowBytes > (long) raw.size()) {
                throw new HwpException(ErrorCode.CORRUPT_FILE, "PNG image data is truncated");
            }
            int filter = raw.get((int) p) & 0xFF;
            int row = (int) (p + 1);
            for (int i = 0; i < rowBytes; i++) {
                int x = raw.get(row + i) & 0xFF;
                int a = i >= bpp ? raw.get(row + i - bpp) & 0xFF : 0;
                int b = prev.get(i) & 0xFF;
                int c = i >= bpp ? prev.get(i - bpp) & 0xFF : 0;
                switch (filter) {
                    case 0:
                        break;
                    case 1:
                        x += a;
                        break;
                    case 2:
                        x += b;
                        break;
                    case 3:
                        x += (a + b) >> 1;
                        break;
                    case 4:
                        x += paeth(a, b, c);
                        break;
                    default:
                        throw new HwpException(ErrorCode.CORRUPT_FILE, "PNG filter type is invalid");
                }
                raw.set(row + i, x & 0xFF);
            }
            for (int i = 0; i < rowBytes; i++) {
                prev.set(i, raw.get(row + i));
            }
            p += 1 + rowBytes;
        }
        return p - offset;
    }

    private static int sampleAt(ByteList raw, int row, int index, int depth) {
        if (depth == 8) return raw.get(row + index) & 0xFF;
        if (depth == 16) return raw.get(row + 2 * index) & 0xFF; // high byte
        int bitPos = index * depth;
        int byteValue = raw.get(row + (bitPos >> 3)) & 0xFF;
        int shift = 8 - depth - (bitPos & 7);
        return (byteValue >> shift) & ((1 << depth) - 1);
    }

    private static int sample16(ByteList raw, int row, int index) {
        return ((raw.get(row + 2 * index) & 0xFF) << 8) | (raw.get(row + 2 * index + 1) & 0xFF);
    }

    private static int scaleTo8(int v, int depth) {
        switch (depth) {
            case 1:
                return v * 255;
            case 2:
                return v * 85;
            case 4:
                return v * 17;
            default:
                return v;
        }
    }

    private static int pixelAt(Header h, ByteList raw, int row, int x) {
        int ch = channels(h.colorType);
        int d = h.depth;
        switch (h.colorType) {
            case 0:
                {
                    int s = sampleAt(raw, row, x, d);
                    int full = d == 16 ? sample16(raw, row, x) : s;
                    int g = scaleTo8(s, d);
                    int a = h.hasKey && full == h.keyR ? 0 : 255;
                    return Bitmap.argb(a, g, g, g);
                }
            case 2:
                {
                    int r = sampleAt(raw, row, x * ch, d);
                    int g = sampleAt(raw, row, x * ch + 1, d);
                    int b = sampleAt(raw, row, x * ch + 2, d);
                    int a = 255;
                    if (h.hasKey) {
                        int fr = d == 16 ? sample16(raw, row, x * ch) : r;
                        int fg = d == 16 ? sample16(raw, row, x * ch + 1) : g;
                        int fb = d == 16 ? sample16(raw, row, x * ch + 2) : b;
                        if (fr == h.keyR && fg == h.keyG && fb == h.keyB) {
                            a = 0;
                        }
                    }
                    return Bitmap.argb(a, r, g, b);
                }
            case 3:
                {
                    int i = sampleAt(raw, row, x, d);
                    if (i < h.palette.size()) return h.palette.get(i);
                    return Bitmap.argb(255, 0, 0, 0);
                }
            case 4:
                {
                    int g = sampleAt(raw, row, x * 2, d);
                    int a = sampleAt(raw, row, x * 2 + 1, d);
                    return Bitmap.argb(a, g, g, g);
                }
            default:
                {
                    return Bitmap.argb(sampleAt(raw, row, x * 4 + 3, d), sampleAt(raw, row, x * 4, d),
                            sampleAt(raw, row, x * 4 + 1, d), sampleAt(raw, row, x * 4 + 2, d));
                }
        }
    }

    // namespace
    public static boolean isPng(ByteList d) {
        return d.size() >= 8 && (d.get(0) & 0xFF) == 0x89 && d.get(1) == 'P' && d.get(2) == 'N' && d.get(3) == 'G'
                && d.get(4) == 0x0D && d.get(5) == 0x0A && d.get(6) == 0x1A && d.get(7) == 0x0A;
    }

    public static Bitmap decode(ByteList data) {
        if (!isPng(data)) {
            throw new HwpException(ErrorCode.UNSUPPORTED_FORMAT, "Not a PNG image");
        }
        Header h = new Header();
        ByteList idat = new ByteList();
        IntList alphas = new IntList();
        long p = 8;
        boolean seenHeader = false;
        while (p + 8 <= (long) data.size()) {
            long len = ByteReader.u32beAt(data, p);
            long type = ByteReader.u32beAt(data, p + 4);
            long body = p + 8;
            if (len < 0 || body + len > (long) data.size()) break; // truncated: use what we have
            if (type == 0x49484452L) { // IHDR
                if (len < 13) {
                    throw new HwpException(ErrorCode.CORRUPT_FILE, "PNG header is too short");
                }
                long w = ByteReader.u32beAt(data, body);
                long ht = ByteReader.u32beAt(data, body + 4);
                if (w <= 0 || ht <= 0 || w * ht > Bitmap.MAX_PIXELS) {
                    throw new HwpException(ErrorCode.UNSUPPORTED, "PNG image size is out of range");
                }
                h.width = (int) w;
                h.height = (int) ht;
                h.depth = ByteReader.u8At(data, body + 8);
                h.colorType = ByteReader.u8At(data, body + 9);
                h.interlace = ByteReader.u8At(data, body + 12);
                if (channels(h.colorType) == 0) {
                    throw new HwpException(ErrorCode.CORRUPT_FILE, "PNG colour type is invalid");
                }
                if (h.depth != 1 && h.depth != 2 && h.depth != 4 && h.depth != 8 && h.depth != 16) {
                    throw new HwpException(ErrorCode.CORRUPT_FILE, "PNG bit depth is invalid");
                }
                seenHeader = true;
            } else if (type == 0x504C5445L) { // PLTE
                for (long i = 0; i + 2 < len; i += 3) {
                    h.palette.add(Bitmap.argb(255, ByteReader.u8At(data, body + i),
                            ByteReader.u8At(data, body + i + 1), ByteReader.u8At(data, body + i + 2)));
                }
            } else if (type == 0x74524E53L) { // tRNS
                if (h.colorType == 3) {
                    for (long i = 0; i < len; i++) {
                        alphas.add(ByteReader.u8At(data, body + i));
                    }
                } else if (h.colorType == 0 && len >= 2) {
                    h.hasKey = true;
                    h.keyR = ByteReader.u16beAt(data, body);
                } else if (h.colorType == 2 && len >= 6) {
                    h.hasKey = true;
                    h.keyR = ByteReader.u16beAt(data, body);
                    h.keyG = ByteReader.u16beAt(data, body + 2);
                    h.keyB = ByteReader.u16beAt(data, body + 4);
                }
            } else if (type == 0x49444154L) { // IDAT
                idat.addRange(data, (int) body, (int) body + (int) len);
            } else if (type == 0x49454E44L) { // IEND
                break;
            }
            p = body + len + 4;
        }
        if (!seenHeader) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "PNG has no header");
        }
        for (int i = 0; i < alphas.size() && i < h.palette.size(); i++) {
            int c = h.palette.get(i);
            h.palette.set(i, Bitmap.argb(alphas.get(i), (c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF));
        }
        ByteList raw = Inflate.inflateZlib(idat);
        int bitsPerPixel = channels(h.colorType) * h.depth;
        int bpp = (bitsPerPixel + 7) / 8;
        Bitmap out = new Bitmap(h.width, h.height, 0);
        if (h.interlace == 0) {
            int rowBytes = (int) (((long) h.width * bitsPerPixel + 7) / 8);
            unfilter(raw, 0, rowBytes, h.height, bpp);
            for (int y = 0; y < h.height; y++) {
                int row = y * (rowBytes + 1) + 1;
                for (int x = 0; x < h.width; x++) {
                    out.set(x, y, pixelAt(h, raw, row, x));
                }
            }
            return out;
        }
        long offset = 0;
        for (int pass = 0; pass < 7; pass++) {
            int pw = (h.width - ADAM7_X0[pass] + ADAM7_DX[pass] - 1) / ADAM7_DX[pass];
            int ph = (h.height - ADAM7_Y0[pass] + ADAM7_DY[pass] - 1) / ADAM7_DY[pass];
            if (pw <= 0 || ph <= 0) continue;
            int rowBytes = (int) (((long) pw * bitsPerPixel + 7) / 8);
            unfilter(raw, offset, rowBytes, ph, bpp);
            for (int y = 0; y < ph; y++) {
                int row = (int) offset + y * (rowBytes + 1) + 1;
                for (int x = 0; x < pw; x++) {
                    out.set(ADAM7_X0[pass] + x * ADAM7_DX[pass], ADAM7_Y0[pass] + y * ADAM7_DY[pass],
                            pixelAt(h, raw, row, x));
                }
            }
            offset += (long) ph * (rowBytes + 1);
        }
        return out;
    }

    private PngDecoder() {}
}
