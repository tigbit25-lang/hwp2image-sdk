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
 * [한글] PCX 그림 읽기.
 *
 * ZSoft PCX decoder: RLE encoding, 1-bit, 4-plane EGA, 8-bit palette and 24-bit.
 */
public final class PcxDecoder {
    private static int at(ByteList d, long o) {
        return o >= 0 && o < (long) d.size() ? d.get((int) o) & 0xFF : 0;
    }

    private static int u16(ByteList d, long o) { return at(d, o) | (at(d, o + 1) << 8); }

    public static boolean isPcx(ByteList d) {
        return d.size() > 128 && (d.get(0) & 0xFF) == 0x0A && (d.get(1) & 0xFF) <= 5 && (d.get(2) & 0xFF) == 1;
    }

    public static Bitmap decode(ByteList d) {
        if (!isPcx(d)) {
            throw new HwpException(ErrorCode.UNSUPPORTED_FORMAT, "Not a PCX image");
        }
        int bits = at(d, 3);
        int width = u16(d, 8) - u16(d, 4) + 1;
        int height = u16(d, 10) - u16(d, 6) + 1;
        int planes = at(d, 65);
        int bytesPerLine = u16(d, 66);
        if (width <= 0 || height <= 0 || (long) width * height > Bitmap.MAX_PIXELS || bytesPerLine <= 0) {
            throw new HwpException(ErrorCode.UNSUPPORTED, "PCX image size is out of range");
        }
        long scan = (long) bytesPerLine * planes;
        ByteList buf = new ByteList((int) (scan * height), 0);
        long p = 128;
        long o = 0;
        while (o < (long) buf.size() && p < (long) d.size()) {
            int b = at(d, p++);
            int run = 1;
            if ((b & 0xC0) == 0xC0) {
                run = b & 0x3F;
                b = at(d, p++);
            }
            for (int i = 0; i < run && o < (long) buf.size(); i++) {
                buf.set((int) o++, b & 0xFF);
            }
        }
        IntList pal = new IntList(256, Bitmap.argb(255, 0, 0, 0));
        if (bits == 8 && planes == 1 && d.size() >= 769 && at(d, (long) d.size() - 769) == 12) {
            long base = (long) d.size() - 768;
            for (int i = 0; i < 256; i++) {
                pal.set(i, Bitmap.argb(255, at(d, base + 3 * i), at(d, base + 3 * i + 1), at(d, base + 3 * i + 2)));
            }
        } else {
            for (int i = 0; i < 16; i++) {
                pal.set(i, Bitmap.argb(255, at(d, 16 + 3 * i), at(d, 17 + 3 * i), at(d, 18 + 3 * i)));
            }
            if (bits == 1 && planes == 1) {
                pal.set(0, Bitmap.argb(255, 0, 0, 0));
                pal.set(1, Bitmap.argb(255, 255, 255, 255));
            }
        }
        Bitmap out = new Bitmap(width, height, 0);
        for (int y = 0; y < height; y++) {
            int row = (int) (y * scan);
            for (int x = 0; x < width; x++) {
                int argb = 0;
                if (bits == 8 && planes >= 3) {
                    argb = Bitmap.argb(255, buf.get(row + x) & 0xFF, buf.get(row + bytesPerLine + x) & 0xFF,
                            buf.get(row + 2 * bytesPerLine + x) & 0xFF);
                } else if (bits == 8) {
                    argb = pal.get(buf.get(row + x) & 0xFF);
                } else if (bits == 1) {
                    int idx = 0;
                    for (int pl = 0; pl < planes; pl++) {
                        int bit = (buf.get(row + pl * bytesPerLine + x / 8) >> (7 - x % 8)) & 1;
                        idx |= bit << pl;
                    }
                    argb = pal.get(idx);
                } else {
                    throw new HwpException(ErrorCode.UNSUPPORTED, "PCX bit depth is not supported");
                }
                out.set(x, y, argb);
            }
        }
        return out;
    }

    private PcxDecoder() {}
}
