// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.codec;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.raster.Bitmap;
import hwpimg.util.ByteList;
import hwpimg.util.IntList;
import hwpimg.util.LongList;

import java.util.ArrayList;
import java.util.Arrays;

/**
 * [한글] 여러 쪽 TIFF 저장 (LZW/PackBits 압축).
 *
 * Baseline TIFF 6.0 writer, little-endian, 8-bit RGB, one IFD per page.
 * Compression: none, LZW (with horizontal predictor) or PackBits.
 * Pages are encoded as they are added, so only one page bitmap is in memory.
 */
public final class TiffWriter {
    public static final int COMPRESSION_NONE = 0;
    public static final int COMPRESSION_LZW = 1;
    public static final int COMPRESSION_PACKBITS = 2;
    private static final int TYPE_SHORT = 3;
    private static final int TYPE_LONG = 4;
    private static final int TYPE_RATIONAL = 5;
    private static final int STRIP_TARGET_BYTES = 64 * 1024;

    private ByteWriter out = new ByteWriter();
    private int compression;
    private int dpi;
    private int nextIfdLinkPos; // where the previous IFD stores the next-IFD offset
    private IntList pageNumberPos = new IntList(); // positions of PageNumber values to patch

    private interface EmitFn {
        void call(int code);
    }

    private static class Entry {
        public int tag;
        public int type;
        public long count;
        public long value; // inline value or offset

        public Entry() {}

        public Entry(int tag, int type, long count, long value) {
            this.tag = tag;
            this.type = type;
            this.count = count;
            this.value = value;
        }
    }

    public TiffWriter(int compression, int dpi) {
        this.compression = compression;
        this.dpi = dpi > 0 ? dpi : 96;
        out.u8('I');
        out.u8('I');
        out.u16le(42);
        nextIfdLinkPos = out.size();
        out.u32le(0);
    }

    public void addPage(Bitmap bmp) { append(encodePage(bmp)); }

    /** Compresses a page without touching the file: may run on several threads at once. */
    public EncodedPage encodePage(Bitmap bmp) {
        int w = bmp.width();
        int h = bmp.height();
        int rowBytes = w * 3;
        int rowsPerStrip = STRIP_TARGET_BYTES / rowBytes;
        if (rowsPerStrip < 1) {
            rowsPerStrip = 1;
        }
        if (rowsPerStrip > h) {
            rowsPerStrip = h;
        }
        IntList px = bmp.pixels();
        EncodedPage page = new EncodedPage();
        page.width = w;
        page.height = h;
        page.rowsPerPart = rowsPerStrip;
        for (int y0 = 0; y0 < h; y0 += rowsPerStrip) {
            int rows = y0 + rowsPerStrip <= h ? rowsPerStrip : h - y0;
            ByteList raw = new ByteList();
            for (int y = y0; y < y0 + rows; y++) {
                int pr = 0;
                int pg = 0;
                int pb = 0;
                for (int x = 0; x < w; x++) {
                    int p = px.get(y * w + x);
                    int a = (p >> 24) & 0xFF;
                    int r = (p >> 16) & 0xFF;
                    int g = (p >> 8) & 0xFF;
                    int b = p & 0xFF;
                    if (a != 0xFF) {
                        r = (r * a + 255 * (255 - a) + 127) / 255;
                        g = (g * a + 255 * (255 - a) + 127) / 255;
                        b = (b * a + 255 * (255 - a) + 127) / 255;
                    }
                    if (compression == COMPRESSION_LZW) { // horizontal differencing (Predictor 2)
                        raw.add((r - pr) & 0xFF);
                        raw.add((g - pg) & 0xFF);
                        raw.add((b - pb) & 0xFF);
                        pr = r;
                        pg = g;
                        pb = b;
                    } else {
                        raw.add(r & 0xFF);
                        raw.add(g & 0xFF);
                        raw.add(b & 0xFF);
                    }
                }
            }
            ByteList data = new ByteList();
            if (compression == COMPRESSION_LZW) {
                data = lzw(raw);
            } else if (compression == COMPRESSION_PACKBITS) {
                data = packBits(raw, rowBytes);
            } else {
                data.swap(raw);
            }
            page.parts.add(data);
        }
        return page;
    }

    /** Adds a compressed page to the file, with its IFD. */
    public void append(EncodedPage page) {
        int w = page.width;
        int h = page.height;
        int rowsPerStrip = page.rowsPerPart;
        LongList stripOffsets = new LongList();
        LongList stripCounts = new LongList();
        for (ByteList data : page.parts) {
            if ((out.size() & 1) != 0) {
                out.u8(0); // keep word alignment
            }
            stripOffsets.add(out.size());
            stripCounts.add((long) data.size());
            out.bytes(data);
        }
        // Out-of-line values: BitsPerSample, resolutions, strip arrays.
        if ((out.size() & 1) != 0) {
            out.u8(0);
        }
        int bitsPos = out.size();
        out.u16le(8);
        out.u16le(8);
        out.u16le(8);
        int xresPos = out.size();
        out.u32le(dpi);
        out.u32le(1);
        int yresPos = out.size();
        out.u32le(dpi);
        out.u32le(1);
        int n = stripOffsets.size();
        long offsetsValue = stripOffsets.get(0);
        long countsValue = stripCounts.get(0);
        if (n > 1) {
            offsetsValue = out.size();
            for (int k = 0; k < stripOffsets.size(); k++) {
                long v = stripOffsets.get(k);
                out.u32le(v);
            }
            countsValue = out.size();
            for (int k = 0; k < stripCounts.size(); k++) {
                long v = stripCounts.get(k);
                out.u32le(v);
            }
        }
        int compressionTag = compression == COMPRESSION_LZW ? 5 : compression == COMPRESSION_PACKBITS ? 32773 : 1;
        ArrayList<Entry> entries = new ArrayList<>();
        entries.add(new Entry(254, TYPE_LONG, 1, 2)); // NewSubfileType: page of a multi-page document
        entries.add(new Entry(256, TYPE_LONG, 1, w));
        entries.add(new Entry(257, TYPE_LONG, 1, h));
        entries.add(new Entry(258, TYPE_SHORT, 3, bitsPos));
        entries.add(new Entry(259, TYPE_SHORT, 1, compressionTag));
        entries.add(new Entry(262, TYPE_SHORT, 1, 2)); // RGB
        entries.add(new Entry(273, TYPE_LONG, n, offsetsValue));
        entries.add(new Entry(277, TYPE_SHORT, 1, 3));
        entries.add(new Entry(278, TYPE_LONG, 1, rowsPerStrip));
        entries.add(new Entry(279, TYPE_LONG, n, countsValue));
        entries.add(new Entry(282, TYPE_RATIONAL, 1, xresPos));
        entries.add(new Entry(283, TYPE_RATIONAL, 1, yresPos));
        entries.add(new Entry(284, TYPE_SHORT, 1, 1)); // chunky
        entries.add(new Entry(296, TYPE_SHORT, 1, 2)); // inch
        entries.add(new Entry(297, TYPE_SHORT, 2, 0)); // PageNumber, patched in finish()
        if (compression == COMPRESSION_LZW) {
            entries.add(new Entry(317, TYPE_SHORT, 1, 2));
        }
        if ((out.size() & 1) != 0) {
            out.u8(0);
        }
        int ifdPos = out.size();
        out.patchU32le(nextIfdLinkPos, ifdPos);
        out.u16le(entries.size());
        for (Entry e : entries) {
            out.u16le(e.tag);
            out.u16le(e.type);
            out.u32le(e.count);
            if (e.tag == 297) {
                pageNumberPos.add(out.size());
                out.u32le(0);
            } else if (e.type == TYPE_SHORT && e.count == 1) {
                out.u16le((int) e.value);
                out.u16le(0);
            } else {
                out.u32le(e.value);
            }
        }
        nextIfdLinkPos = out.size();
        out.u32le(0);
    }

    /** Finishes the file and returns its bytes (fills the PageNumber tags). */
    public ByteList finish() {
        if (pageNumberPos.isEmpty()) {
            throw new HwpException(ErrorCode.INVALID_ARGUMENT, "TIFF needs at least one page");
        }
        int total = pageNumberPos.size();
        for (int i = 0; i < total; i++) {
            // Two SHORTs packed in the value field: page index, total pages.
            out.patchU32le(pageNumberPos.get(i), (long) i | ((long) total << 16));
        }
        return out.take();
    }

    public static ByteList lzw(ByteList data) {
        int CLEAR = 256;
        int EOI = 257;
        int HASH_BITS = 14; // four times the 4096 codes
        int HASH_SIZE = 1 << HASH_BITS;
        int[] hashKey = new int[HASH_SIZE];
        int[] hashCode = new int[HASH_SIZE];
        Arrays.fill(hashKey, -1);
        byte[] bytes = data.a;
        ByteList out = new ByteList();
        long[] acc = {0};
        int[] accBits = {0};
        int[] width = {9};
        int next = 258;
        EmitFn emit = (code) -> {
            acc[0] = (acc[0] << width[0]) | code;
            accBits[0] += width[0];
            while (accBits[0] >= 8) {
                out.add((int) ((acc[0] >> (accBits[0] - 8)) & 0xFF) & 0xFF);
                accBits[0] -= 8;
            }
            acc[0] &= (1L << accBits[0]) - 1;
        };
        emit.call(CLEAR);
        if (data.isEmpty()) {
            emit.call(EOI);
            if (accBits[0] > 0) {
                out.add((int) ((acc[0] << (8 - accBits[0])) & 0xFF) & 0xFF);
            }
            return out;
        }
        int prefix = data.get(0) & 0xFF;
        for (int i = 1; i < data.size(); i++) {
            int c = bytes[i] & 0xFF;
            int key = (prefix << 8) | c;
            int h = (int) (((long) key * 2654435761L >> (32 - HASH_BITS)) & (HASH_SIZE - 1));
            while (hashKey[h] != -1 && hashKey[h] != key) {
                h = (h + 1) & (HASH_SIZE - 1);
            }
            if (hashKey[h] == key) {
                prefix = hashCode[h];
                continue;
            }
            emit.call(prefix);
            hashKey[h] = key;
            hashCode[h] = next++;
            // Same width schedule as libtiff's encoder ("early change" seen from the decoder).
            if (next == 512) {
                width[0] = 10;
            } else if (next == 1024) {
                width[0] = 11;
            } else if (next == 2048) {
                width[0] = 12;
            } else if (next == 4094) {
                emit.call(CLEAR);
                Arrays.fill(hashKey, -1);
                next = 258;
                width[0] = 9;
            }
            prefix = c;
        }
        emit.call(prefix);
        emit.call(EOI);
        if (accBits[0] > 0) {
            out.add((int) ((acc[0] << (8 - accBits[0])) & 0xFF) & 0xFF);
        }
        return out;
    }

    public static ByteList packBits(ByteList data, int rowBytes) {
        ByteList out = new ByteList();
        // PackBits runs must not cross rows (TIFF 6.0 section 9).
        for (int row = 0; row < data.size(); row += rowBytes) {
            int end = row + rowBytes;
            if (end > data.size()) {
                end = data.size();
            }
            int i = row;
            while (i < end) {
                int run = 1;
                while (i + run < end && run < 128 && data.get(i + run) == data.get(i)) {
                    run++;
                }
                if (run >= 2) {
                    out.add(257 - run & 0xFF); // -(run-1)
                    out.add(data.get(i));
                    i += run;
                } else {
                    int lit = 1;
                    while (i + lit < end && lit < 128) {
                        if (i + lit + 1 < end && data.get(i + lit) == data.get(i + lit + 1)) break;
                        lit++;
                    }
                    out.add(lit - 1 & 0xFF);
                    out.addRange(data, i, (i + lit));
                    i += lit;
                }
            }
        }
        return out;
    }
}
