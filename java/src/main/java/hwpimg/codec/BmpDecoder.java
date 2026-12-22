// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.codec;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.raster.Bitmap;
import hwpimg.util.ByteList;
import hwpimg.util.IntList;

/**
 * [한글] BMP 그림 읽기.
 *
 * Windows bitmap decoder: OS/2 and Windows headers, 1/4/8/16/24/32 bits per
 * pixel, RLE4/RLE8 and BITFIELDS, bottom-up and top-down rows. Accepts a file
 * with or without the 14-byte BITMAPFILEHEADER (packed DIB).
 */
public final class BmpDecoder {
    private interface PutFn {
        void call(int x, int row, int argb);
    }

    private interface PalFn {
        int call(int i);
    }

    private static int u16(ByteList d, long o) {
        if (o < 0 || o + 2 > (long) d.size()) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "BMP is truncated");
        }
        return (d.get((int) o) & 0xFF) | ((d.get((int) (o + 1)) & 0xFF) << 8);
    }

    private static long u32(ByteList d, long o) {
        return (long) u16(d, o) | ((long) u16(d, o + 2) << 16);
    }

    private static int i32(ByteList d, long o) {
        long v = u32(d, o);
        return (int) (v >= 0x80000000L ? v - 0x100000000L : v);
    }

    private static int byteAt(ByteList d, long o) {
        if (o < 0 || o >= (long) d.size()) return 0;
        return d.get((int) o) & 0xFF;
    }

    // Extracts a channel described by a BITFIELDS mask and scales it to 0..255.
    private static int channel(long pixel, long mask) {
        if (mask == 0) return -1;
        int shift = 0;
        while (((mask >> shift) & 1) == 0) {
            shift++;
        }
        long m = mask >> shift;
        long v = (pixel >> shift) & m;
        return (int) (v * 255 / m);
    }

    private static boolean isDibHeaderSize(long s) {
        return s == 12 || s == 40 || s == 52 || s == 56 || s == 64 || s == 108 || s == 124;
    }

    // namespace
    public static boolean isBmp(ByteList d) {
        if (d.size() >= 18 && d.get(0) == 'B' && d.get(1) == 'M') return true;
        return d.size() >= 16 && isDibHeaderSize(u32(d, 0));
    }

    public static Bitmap decode(ByteList d) {
        if (!isBmp(d)) {
            throw new HwpException(ErrorCode.UNSUPPORTED_FORMAT, "Not a BMP image");
        }
        long dib = d.get(0) == 'B' && d.get(1) == 'M' ? 14 : 0;
        long headerSize = u32(d, dib);
        int[] width = {0};
        int[] height = {0};
        int bpp = 0;
        int compression = 0;
        long colorsUsed = 0;
        long[] masks = {0, 0, 0, 0};
        if (headerSize == 12) {
            width[0] = u16(d, dib + 4);
            height[0] = u16(d, dib + 6);
            bpp = u16(d, dib + 10);
        } else {
            width[0] = i32(d, dib + 4);
            height[0] = i32(d, dib + 8);
            bpp = u16(d, dib + 14);
            compression = (int) u32(d, dib + 16);
            colorsUsed = u32(d, dib + 32);
            if (compression == 3 || compression == 6) {
                long m = headerSize >= 52 ? dib + 40 : dib + headerSize;
                masks[0] = u32(d, m);
                masks[1] = u32(d, m + 4);
                masks[2] = u32(d, m + 8);
                if (headerSize >= 56 || compression == 6) {
                    masks[3] = u32(d, m + 12);
                }
            }
        }
        boolean topDown = height[0] < 0;
        if (topDown) {
            height[0] = -height[0];
        }
        if (width[0] <= 0 || height[0] <= 0 || (long) width[0] * height[0] > Bitmap.MAX_PIXELS) {
            throw new HwpException(ErrorCode.UNSUPPORTED, "BMP image size is out of range");
        }
        if (compression == 4 || compression == 5) {
            throw new HwpException(ErrorCode.UNSUPPORTED, "BMP with embedded JPEG/PNG is not supported");
        }
        // Palette.
        long paletteOffset = dib + headerSize + (compression == 3 && headerSize == 40 ? 12 : 0);
        int entry = headerSize == 12 ? 3 : 4;
        IntList palette = new IntList();
        if (bpp <= 8) {
            long count = colorsUsed > 0 && colorsUsed <= 256 ? colorsUsed : 1L << bpp;
            for (long i = 0; i < count; i++) {
                long o = paletteOffset + i * entry;
                palette.add(Bitmap.argb(255, byteAt(d, o + 2), byteAt(d, o + 1), byteAt(d, o)));
            }
        }
        long pixels = dib == 14 ? u32(d, 10) : paletteOffset + (long) palette.size() * entry;
        Bitmap out = new Bitmap(width[0], height[0], Bitmap.argb(255, 0, 0, 0));
        PutFn put = (x, row, argb) -> {
            if (x < 0 || x >= width[0] || row < 0 || row >= height[0]) return;
            out.set(x, topDown ? row : height[0] - 1 - row, argb);
        };
        PalFn pal = i -> i < palette.size() ? palette.get(i) : Bitmap.argb(255, 0, 0, 0);
        if (compression == 1 || compression == 2) { // RLE8 / RLE4, rows bottom-up
            long p = pixels;
            int x = 0;
            int row = 0;
            boolean rle4 = compression == 2;
            while (p + 1 < (long) d.size() && row < height[0]) {
                int count = byteAt(d, p);
                int value = byteAt(d, p + 1);
                p += 2;
                if (count > 0) {
                    for (int i = 0; i < count; i++) {
                        int idx = rle4 ? (i & 1) == 0 ? value >> 4 : value & 15 : value;
                        put.call(x++, row, pal.call(idx));
                    }
                } else if (value == 0) {
                    x = 0;
                    row++;
                } else if (value == 1) {
                    break;
                } else if (value == 2) {
                    x += byteAt(d, p);
                    row += byteAt(d, p + 1);
                    p += 2;
                } else {
                    int n = value;
                    for (int i = 0; i < n; i++) {
                        int idx = rle4 ? (i & 1) == 0 ? byteAt(d, p + i / 2) >> 4 : byteAt(d, p + i / 2) & 15
                                : byteAt(d, p + i);
                        put.call(x++, row, pal.call(idx));
                    }
                    int bytes = rle4 ? (n + 1) / 2 : n;
                    p += bytes + (bytes & 1);
                }
            }
            return out;
        }
        long stride = ((long) width[0] * bpp + 31) / 32 * 4;
        boolean useAlpha = false;
        for (int row = 0; row < height[0]; row++) {
            long r = pixels + stride * row;
            for (int x = 0; x < width[0]; x++) {
                int argb = 0;
                if (bpp <= 8) {
                    long bit = (long) x * bpp;
                    int byteValue = byteAt(d, r + bit / 8);
                    int idx = (byteValue >> (8 - bpp - (int) (bit % 8))) & ((1 << bpp) - 1);
                    argb = pal.call(idx);
                } else if (bpp == 24) {
                    long o = r + 3L * x;
                    argb = Bitmap.argb(255, byteAt(d, o + 2), byteAt(d, o + 1), byteAt(d, o));
                } else if (bpp == 16) {
                    long v = byteAt(d, r + 2L * x) | (byteAt(d, r + 2L * x + 1) << 8);
                    if (compression == 3) {
                        argb = Bitmap.argb(255, channel(v, masks[0]), channel(v, masks[1]), channel(v, masks[2]));
                    } else {
                        argb = Bitmap.argb(255, (int) (((v >> 10) & 31) * 255 / 31),
                                (int) (((v >> 5) & 31) * 255 / 31), (int) ((v & 31) * 255 / 31));
                    }
                } else if (bpp == 32) {
                    long o = r + 4L * x;
                    long v = byteAt(d, o) | (byteAt(d, o + 1) << 8) | (byteAt(d, o + 2) << 16)
                            | ((long) byteAt(d, o + 3) << 24);
                    if (compression == 3 || compression == 6) {
                        int a = channel(v, masks[3]);
                        argb = Bitmap.argb(a < 0 ? 255 : a, channel(v, masks[0]), channel(v, masks[1]),
                                channel(v, masks[2]));
                        if (a > 0) {
                            useAlpha = true;
                        }
                    } else {
                        // BI_RGB has no alpha channel: the fourth byte is ignored, as Windows does.
                        argb = Bitmap.argb(255, byteAt(d, o + 2), byteAt(d, o + 1), byteAt(d, o));
                    }
                } else {
                    throw new HwpException(ErrorCode.UNSUPPORTED, "BMP bit depth is not supported");
                }
                put.call(x, row, argb);
            }
        }
        // 32-bit BI_RGB files usually leave the alpha byte at 0: treat them as opaque.
        if (bpp == 32 && !useAlpha) { // also BITFIELDS files whose alpha is all zero
            for (int k = 0; k < out.editPixels().size(); k++) {
                out.editPixels().a[k] = Bitmap.argb(255, (out.editPixels().a[k] >> 16) & 0xFF,
                        (out.editPixels().a[k] >> 8) & 0xFF, out.editPixels().a[k] & 0xFF);
            }
        }
        return out;
    }

    private BmpDecoder() {}
}
