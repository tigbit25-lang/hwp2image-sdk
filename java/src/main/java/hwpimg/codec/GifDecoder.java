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
 * [한글] GIF 그림 읽기 (첫 장면).
 *
 * GIF87a/89a decoder (first frame): global/local colour tables, transparency
 * from the graphic control extension, interlacing and LZW decompression.
 */
public final class GifDecoder {
    private static int at(ByteList d, long o) {
        if (o < 0 || o >= (long) d.size()) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "GIF is truncated");
        }
        return d.get((int) o) & 0xFF;
    }

    private static IntList readTable(ByteList d, long o, int count) {
        IntList t = new IntList();
        for (int i = 0; i < count; i++) {
            t.add(Bitmap.argb(255, at(d, o + 3L * i), at(d, o + 3L * i + 1), at(d, o + 3L * i + 2)));
        }
        return t;
    }

    // LZW decoding of the concatenated sub-blocks (GIF89a appendix F).
    private static IntList lzw(ByteList data, int minCodeSize, long expected) {
        IntList out = new IntList();
        if (minCodeSize < 2 || minCodeSize > 11) return out;
        int clear = 1 << minCodeSize;
        int eoi = clear + 1;
        IntList prefix = new IntList(4096, 0);
        IntList suffix = new IntList(4096, 0);
        IntList length = new IntList(4096, 0);
        for (int i = 0; i < clear; i++) {
            suffix.set(i, i);
            length.set(i, 1);
        }
        int codeSize = minCodeSize + 1;
        int next = clear + 2;
        int prev = -1;
        long bitPos = 0;
        long totalBits = (long) data.size() * 8;
        IntList stack = new IntList(4096);
        while (bitPos + codeSize <= totalBits && (long) out.size() < expected) {
            int code = 0;
            for (int i = 0; i < codeSize; i++) {
                long b = bitPos + i;
                code |= ((data.get((int) (b >> 3)) >> (b & 7)) & 1) << i;
            }
            bitPos += codeSize;
            if (code == clear) {
                codeSize = minCodeSize + 1;
                next = clear + 2;
                prev = -1;
                continue;
            }
            if (code == eoi) break;
            int cur = code;
            int firstChar = 0;
            int sp = 0;
            if (prev < 0) {
                if (code >= clear) break;
                out.add(code);
                prev = code;
                continue;
            }
            if (code >= next) { // KwKwK case
                if (code != next) break;
                cur = prev;
            }
            while (cur >= clear && sp < 4095) {
                stack.set(sp++, suffix.get(cur));
                cur = prefix.get(cur);
            }
            stack.set(sp++, cur);
            firstChar = cur;
            while (sp > 0) {
                out.add(stack.get(--sp));
            }
            if (code >= next) {
                out.add(firstChar);
            }
            if (next < 4096) {
                prefix.set(next, prev);
                suffix.set(next, firstChar);
                next++;
                if (next == 1 << codeSize && codeSize < 12) {
                    codeSize++;
                }
            }
            prev = code;
        }
        return out;
    }

    // namespace
    public static boolean isGif(ByteList d) {
        return d.size() >= 6 && d.get(0) == 'G' && d.get(1) == 'I' && d.get(2) == 'F' && d.get(3) == '8'
                && (d.get(4) == '7' || d.get(4) == '9') && d.get(5) == 'a';
    }

    public static Bitmap decode(ByteList d) {
        if (!isGif(d)) {
            throw new HwpException(ErrorCode.UNSUPPORTED_FORMAT, "Not a GIF image");
        }
        int screenW = at(d, 6) | (at(d, 7) << 8);
        int screenH = at(d, 8) | (at(d, 9) << 8);
        int flags = at(d, 10);
        long p = 13;
        IntList global = new IntList();
        if ((flags & 0x80) != 0) {
            int n = 2 << (flags & 7);
            global = readTable(d, p, n);
            p += 3L * n;
        }
        int transparent = -1;
        while (p < (long) d.size()) {
            int block = at(d, p++);
            if (block == 0x21) { // extension
                int label = at(d, p++);
                if (label == 0xF9 && at(d, p) >= 4) {
                    if ((at(d, p + 1) & 1) != 0) {
                        transparent = at(d, p + 4);
                    }
                }
                while (true) {
                    int len = at(d, p++);
                    if (len == 0) break;
                    p += len;
                }
            } else if (block == 0x2C) { // image descriptor
                int left = at(d, p) | (at(d, p + 1) << 8);
                int top = at(d, p + 2) | (at(d, p + 3) << 8);
                int w = at(d, p + 4) | (at(d, p + 5) << 8);
                int h = at(d, p + 6) | (at(d, p + 7) << 8);
                int f = at(d, p + 8);
                p += 9;
                IntList table = global.copy();
                if ((f & 0x80) != 0) {
                    int n = 2 << (f & 7);
                    table = readTable(d, p, n);
                    p += 3L * n;
                }
                if (screenW <= 0 || screenH <= 0) {
                    screenW = left + w;
                    screenH = top + h;
                }
                if ((long) screenW * screenH > Bitmap.MAX_PIXELS || w <= 0 || h <= 0) {
                    throw new HwpException(ErrorCode.UNSUPPORTED, "GIF image size is out of range");
                }
                int minCode = at(d, p++);
                ByteList packed = new ByteList();
                while (p < (long) d.size()) {
                    int len = at(d, p++);
                    if (len == 0) break;
                    for (int i = 0; i < len && p + i < (long) d.size(); i++) {
                        packed.add(d.get((int) (p + i)));
                    }
                    p += len;
                }
                IntList idx = lzw(packed, minCode, (long) w * h);
                Bitmap out = new Bitmap(screenW, screenH, 0);
                boolean interlaced = (f & 0x40) != 0;
                IntList rowOrder = new IntList();
                if (interlaced) {
                    int[] starts = {0, 4, 2, 1};
                    int[] steps = {8, 8, 4, 2};
                    for (int pass = 0; pass < 4; pass++) {
                        for (int y = starts[pass]; y < h; y += steps[pass]) {
                            rowOrder.add(y);
                        }
                    }
                } else {
                    for (int y = 0; y < h; y++) {
                        rowOrder.add(y);
                    }
                }
                for (int i = 0; i < idx.size(); i++) {
                    int row = rowOrder.get(i / w);
                    int x = i % w;
                    int c = idx.get(i);
                    if (c == transparent) continue;
                    int px = left + x;
                    int py = top + row;
                    if (px < screenW && py < screenH && c < table.size()) {
                        out.set(px, py, table.get(c));
                    }
                }
                return out;
            } else if (block == 0x3B) {
                break;
            } else {
                break;
            }
        }
        throw new HwpException(ErrorCode.CORRUPT_FILE, "GIF has no image");
    }

    private GifDecoder() {}
}
