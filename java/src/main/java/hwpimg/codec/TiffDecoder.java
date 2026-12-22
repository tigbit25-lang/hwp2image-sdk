// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.codec;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.io.Inflate;
import hwpimg.raster.Bitmap;
import hwpimg.util.ByteList;
import hwpimg.util.IntList;
import hwpimg.util.Lists;
import hwpimg.util.LongList;

import java.util.ArrayList;
import java.util.Map;
import java.util.TreeMap;

/**
 * [한글] TIFF 그림 읽기.
 *
 * TIFF decoder (first image): little/big endian, strips and tiles, no
 * compression, LZW, PackBits and Deflate, horizontal predictor, bilevel,
 * greyscale, palette, RGB(A) and CMYK, 1 to 16 bits per sample, chunky or
 * planar data. CCITT fax and JPEG compression are not supported.
 */
public final class TiffDecoder {
    private interface ResetFn {
        void call();
    }

    private interface TagFn {
        long call(int id, long def);
    }

    private static class Reader {
        private ByteList d;
        private boolean little;

        public Reader(ByteList d, boolean little) {
            this.d = d;
            this.little = little;
        }

        public int u8(long o) {
            if (o < 0 || o >= (long) d.size()) {
                throw new HwpException(ErrorCode.CORRUPT_FILE, "TIFF is truncated");
            }
            return d.get((int) o) & 0xFF;
        }

        public int u16(long o) { return little ? u8(o) | (u8(o + 1) << 8) : (u8(o) << 8) | u8(o + 1); }

        public long u32(long o) {
            long a = u16(o);
            long b = u16(o + 2);
            return little ? a | (b << 16) : (a << 16) | b;
        }
    }

    // Values of one IFD entry as integers (types BYTE, SHORT, LONG).
    private static LongList values(Reader r, long entry) {
        int type = r.u16(entry + 2);
        long count = r.u32(entry + 4);
        int size = type == 1 || type == 2 || type == 6 || type == 7 ? 1 : type == 3 || type == 8 ? 2 : type == 4
                || type == 9 ? 4 : 0;
        LongList out = new LongList();
        if (size == 0 || count <= 0 || count > 1 << 24) return out;
        long at = count * size <= 4 ? entry + 8 : r.u32(entry + 8);
        for (long i = 0; i < count; i++) {
            long o = at + i * size;
            out.add(size == 1 ? r.u8(o) : size == 2 ? r.u16(o) : r.u32(o));
        }
        return out;
    }

    private static ByteList unLzw(ByteList in, long expected) {
        ByteList out = new ByteList();
        ArrayList<ByteList> table = new ArrayList<>();
        ResetFn reset = () -> {
            table.clear();
            for (int i = 0; i < 256; i++) {
                table.add(new ByteList(1, i & 0xFF));
            }
            table.add(new ByteList()); // 256 clear
            table.add(new ByteList()); // 257 end
        };
        reset.call();
        long bitPos = 0;
        long total = (long) in.size() * 8;
        int width = 9;
        int prev = -1;
        while (bitPos + width <= total && (long) out.size() < expected) {
            int code = 0;
            for (int i = 0; i < width; i++) {
                long b = bitPos + i;
                code = (code << 1) | ((in.get((int) (b >> 3)) >> (7 - (b & 7))) & 1);
            }
            bitPos += width;
            if (code == 257) break;
            if (code == 256) {
                reset.call();
                width = 9;
                prev = -1;
                continue;
            }
            ByteList entry = new ByteList();
            if (code < table.size()) {
                entry = table.get(code).copy();
                if (prev >= 0) {
                    ByteList add = table.get(prev).copy();
                    add.add(entry.get(0));
                    table.add(add);
                }
            } else {
                if (prev < 0) break;
                entry = table.get(prev).copy();
                entry.add(entry.get(0));
                table.add(entry.copy());
            }
            out.addAll(entry);
            prev = code;
            int next = table.size();
            if (next + 1 >= 512 && width == 9) {
                width = 10;
            } else if (next + 1 >= 1024 && width == 10) {
                width = 11;
            } else if (next + 1 >= 2048 && width == 11) {
                width = 12;
            }
        }
        return out;
    }

    private static ByteList unPackBits(ByteList in, long expected) {
        ByteList out = new ByteList();
        int p = 0;
        while (p < in.size() && (long) out.size() < expected) {
            int n = in.get(p++) & 0xFF;
            if (n < 128) {
                for (int i = 0; i <= n && p < in.size(); i++) {
                    out.add(in.get(p++));
                }
            } else if (n > 128) {
                if (p >= in.size()) break;
                int v = in.get(p++);
                for (int i = 0; i < 257 - n; i++) {
                    out.add(v);
                }
            }
        }
        return out;
    }

    private static int sample(ByteList buf, long rowStart, long index, int bits) {
        if (bits == 8) {
            long o = rowStart + index;
            return o < (long) buf.size() ? buf.get((int) o) & 0xFF : 0;
        }
        if (bits == 16) {
            long o = rowStart + 2 * index; // byte order already normalised to big-endian high byte first
            return o < (long) buf.size() ? buf.get((int) o) & 0xFF : 0;
        }
        long bit = index * bits;
        long o = rowStart + bit / 8;
        if (o >= (long) buf.size()) return 0;
        int byteValue = buf.get((int) o) & 0xFF;
        int v = (byteValue >> (8 - bits - (int) (bit % 8))) & ((1 << bits) - 1);
        return v * 255 / ((1 << bits) - 1);
    }

    // namespace
    public static boolean isTiff(ByteList d) {
        return d.size() >= 8 && ((d.get(0) == 'I' && d.get(1) == 'I' && d.get(2) == 42 && d.get(3) == 0)
                || (d.get(0) == 'M' && d.get(1) == 'M' && d.get(2) == 0 && d.get(3) == 42));
    }

    public static Bitmap decode(ByteList d) {
        if (!isTiff(d)) {
            throw new HwpException(ErrorCode.UNSUPPORTED_FORMAT, "Not a TIFF image");
        }
        boolean little = d.get(0) == 'I';
        Reader r = new Reader(d, little);
        long ifd = r.u32(4);
        int n = r.u16(ifd);
        Map<Integer, LongList> tags = new TreeMap<>();
        for (int i = 0; i < n; i++) {
            long e = ifd + 2 + 12L * i;
            tags.put(r.u16(e), values(r, e));
        }
        TagFn tag = (id, def) -> {
            LongList it = tags.get(id);
            return it == null || it.isEmpty() ? def : it.get(0);
        };
        long width = tag.call(256, 0);
        long height = tag.call(257, 0);
        int bits = (int) tag.call(258, 1);
        int compression = (int) tag.call(259, 1);
        int photometric = (int) tag.call(262, 1);
        int spp = (int) tag.call(277, 1);
        long rowsPerStrip = tag.call(278, height);
        int planar = (int) tag.call(284, 1);
        int predictor = (int) tag.call(317, 1);
        int extra = (int) tag.call(338, 0);
        if (width <= 0 || height <= 0 || width * height > Bitmap.MAX_PIXELS) {
            throw new HwpException(ErrorCode.UNSUPPORTED, "TIFF image size is out of range");
        }
        if (compression != 1 && compression != 5 && compression != 32773 && compression != 8
                && compression != 32946) {
            throw new HwpException(ErrorCode.UNSUPPORTED, "TIFF compression is not supported");
        }
        if (bits != 1 && bits != 2 && bits != 4 && bits != 8 && bits != 16) {
            throw new HwpException(ErrorCode.UNSUPPORTED, "TIFF bit depth is not supported");
        }
        boolean tiled = (tags.containsKey(322) ? 1 : 0) != 0;
        long tileW = tiled ? tag.call(322, width) : width;
        long tileH = tiled ? tag.call(323, height) : rowsPerStrip;
        if (tileW <= 0 || tileH <= 0) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "TIFF tile size is invalid");
        }
        LongList offsets = (tiled ? tags.computeIfAbsent(324, k -> new LongList())
                : tags.computeIfAbsent(273, k -> new LongList())).copy();
        LongList counts = (tiled ? tags.computeIfAbsent(325, k -> new LongList())
                : tags.computeIfAbsent(279, k -> new LongList())).copy();
        int planes = planar == 2 ? spp : 1;
        int chunkSpp = planar == 2 ? 1 : spp;
        long tilesAcross = (width + tileW - 1) / tileW;
        long tilesDown = (height + tileH - 1) / tileH;
        long rowBytes = (tileW * chunkSpp * bits + 7) / 8;
        // Full image buffer per plane, rows of width * chunkSpp samples.
        long imgRowBytes = (width * chunkSpp * bits + 7) / 8;
        ArrayList<ByteList> planesData = Lists.filled(planes, () -> new ByteList((int) (imgRowBytes * height), 0));
        for (int pl = 0; pl < planes; pl++) {
            for (long ty = 0; ty < tilesDown; ty++) {
                for (long tx = 0; tx < tilesAcross; tx++) {
                    int idx = (int) (pl * tilesAcross * tilesDown + ty * tilesAcross + tx);
                    if (idx >= offsets.size()) continue;
                    long off = offsets.get(idx);
                    long cnt = idx < counts.size() ? counts.get(idx) : (long) d.size() - off;
                    if (off < 0 || off >= (long) d.size()) continue;
                    if (off + cnt > (long) d.size()) {
                        cnt = (long) d.size() - off;
                    }
                    ByteList raw = d.sub((int) off, (int) off + (int) cnt);
                    long rows = tiled ? tileH : Math.min(tileH, height - ty * tileH);
                    long expected = rowBytes * rows;
                    ByteList chunk = new ByteList();
                    if (compression == 1) {
                        chunk = raw.copy();
                    } else if (compression == 5) {
                        chunk = unLzw(raw, expected);
                    } else if (compression == 32773) {
                        chunk = unPackBits(raw, expected);
                    } else {
                        chunk = Inflate.inflateZlib(raw);
                    }
                    chunk.resize((int) expected, 0);
                    if (bits == 16 && little) {
                        for (int i = 0; i + 1 < chunk.size(); i += 2) {
                            int swap = chunk.get(i);
                            chunk.set(i, chunk.get(i + 1));
                            chunk.set(i + 1, swap);
                        }
                    }
                    if (predictor == 2 && bits == 8) {
                        for (long y = 0; y < rows; y++) {
                            for (long x = chunkSpp; x < tileW * chunkSpp; x++) {
                                int o = (int) (y * rowBytes + x);
                                chunk.set(o, (chunk.get(o) + chunk.get(o - chunkSpp)) & 0xFF);
                            }
                        }
                    }
                    // Copy into the image buffer (byte-aligned rows; bit depths < 8 only occur untiled).
                    for (long y = 0; y < rows; y++) {
                        long iy = ty * tileH + y;
                        if (iy >= height) break;
                        long xBytes = tx * tileW * chunkSpp * bits / 8;
                        long copy = Math.min(rowBytes, imgRowBytes - xBytes);
                        for (long b = 0; b < copy; b++) {
                            planesData.get(pl).set((int) (iy * imgRowBytes + xBytes + b),
                                    chunk.get((int) (y * rowBytes + b)));
                        }
                    }
                }
            }
        }
        IntList palette = new IntList();
        if (photometric == 3) {
            LongList cm = tags.computeIfAbsent(320, k -> new LongList());
            long entries = (long) cm.size() / 3;
            for (long i = 0; i < entries; i++) {
                palette.add(Bitmap.argb(255, (int) (cm.get((int) i) >> 8), (int) (cm.get((int) (entries + i)) >> 8),
                        (int) (cm.get((int) (2 * entries + i)) >> 8)));
            }
        }
        Bitmap out = new Bitmap((int) width, (int) height, 0);
        for (long y = 0; y < height; y++) {
            for (long x = 0; x < width; x++) {
                int[] s = {0, 0, 0, 0, 255};
                for (int c = 0; c < spp && c < 5; c++) {
                    if (planar == 2) {
                        s[c] = sample(planesData.get(c), y * imgRowBytes, x, bits);
                    } else {
                        s[c] = sample(planesData.get(0), y * imgRowBytes, x * spp + c, bits);
                    }
                }
                int argb = 0;
                if (photometric == 3) {
                    long bit = x * bits;
                    long o = y * imgRowBytes + bit / 8;
                    int byteValue = planesData.get(0).get((int) o) & 0xFF;
                    int i = bits == 8 ? byteValue : (byteValue >> (8 - bits - (int) (bit % 8))) & ((1 << bits) - 1);
                    argb = i < palette.size() ? palette.get(i) : Bitmap.argb(255, 0, 0, 0);
                } else if (photometric == 0 || photometric == 1) {
                    int g = photometric == 0 ? 255 - s[0] : s[0];
                    int a = spp >= 2 ? s[1] : 255;
                    argb = Bitmap.argb(a, g, g, g);
                } else if (photometric == 5 && spp >= 4) {
                    int k = s[3];
                    argb = Bitmap.argb(255, (255 - s[0]) * (255 - k) / 255, (255 - s[1]) * (255 - k) / 255,
                            (255 - s[2]) * (255 - k) / 255);
                } else {
                    int a = spp >= 4 ? s[3] : 255;
                    int rr = s[0];
                    int gg = s[1];
                    int bb = s[2];
                    if (spp >= 4 && extra == 1 && a > 0 && a < 255) { // associated (premultiplied) alpha
                        rr = Math.min(255, rr * 255 / a);
                        gg = Math.min(255, gg * 255 / a);
                        bb = Math.min(255, bb * 255 / a);
                    }
                    argb = Bitmap.argb(a, rr, gg, bb);
                }
                out.set((int) x, (int) y, argb);
            }
        }
        return out;
    }

    private TiffDecoder() {}
}
