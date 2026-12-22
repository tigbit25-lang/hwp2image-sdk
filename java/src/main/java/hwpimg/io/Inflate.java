// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.io;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.util.ByteList;
import hwpimg.util.IntList;

/**
 * [한글] Deflate 압축 풀기 (손상된 자료도 가능한 만큼).
 *
 * DEFLATE (RFC 1951) decoder written from the specification, so the engine
 * needs no zlib. HWP 5.0 streams and HWPX (ZIP) entries use raw DEFLATE;
 * PNG images embedded in documents use the zlib wrapper (RFC 1950).
 */
public final class Inflate {
    /** Upper bound for decompressed output, protects against zip bombs (256 MiB). */
    public static final int MAX_OUTPUT = 256 * 1024 * 1024;
    private static final int MAX_BITS = 15;
    private static final int[] LENGTH_BASE = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59,
            67, 83, 99, 115, 131, 163, 195, 227, 258};
    private static final int[] LENGTH_EXTRA = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4,
            5, 5, 5, 5, 0};
    private static final int[] DIST_BASE = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513,
            769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    private static final int[] DIST_EXTRA = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10,
            11, 11, 12, 12, 13, 13};
    private static final int[] CODE_LENGTH_ORDER = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};

    /** Canonical Huffman table: count[len] codes per length, symbols sorted by code. */
    private static class Huffman {
        public static final int FAST_BITS = 9;

        public IntList count;
        public IntList symbol = new IntList();
        /**
         * Codes of up to FAST_BITS bits, indexed by the next FAST_BITS input bits (first bit
         * lowest): symbol &lt;&lt; 4 | code length, or 0 for longer codes.
         */
        public IntList fast = new IntList();

        public Huffman() { count = new IntList(MAX_BITS + 1, 0); }

        public void build(IntList lengths, int n) {
            count.assign(MAX_BITS + 1, 0);
            symbol.assign(n, 0);
            for (int i = 0; i < n; i++) {
                count.a[lengths.get(i)]++;
            }
            buildFast(lengths, n);
            IntList offs = new IntList(MAX_BITS + 1, 0);
            for (int len = 1; len < MAX_BITS; len++) {
                offs.set(len + 1, offs.get(len) + count.get(len));
            }
            for (int i = 0; i < n; i++) {
                if (lengths.get(i) != 0) {
                    symbol.set(offs.a[lengths.get(i)]++, i);
                }
            }
        }

        private void buildFast(IntList lengths, int n) {
            fast.assign(1 << FAST_BITS, 0);
            // Canonical codes (RFC 1951 3.2.2), then each short code in every table slot whose
            // low bits are the code read first-bit-first.
            IntList next = new IntList(MAX_BITS + 2, 0);
            int code = 0;
            int prevCount = 0; // codes of the previous length (count[0] counts unused symbols)
            for (int len = 1; len <= MAX_BITS; len++) {
                code = (code + prevCount) << 1;
                next.set(len, code);
                prevCount = count.get(len);
            }
            for (int i = 0; i < n; i++) {
                int len = lengths.get(i);
                if (len == 0) continue;
                int c = next.a[len]++;
                if (len > FAST_BITS) continue;
                int rev = 0;
                for (int b = 0; b < len; b++) {
                    rev |= ((c >> b) & 1) << (len - 1 - b);
                }
                for (int k = rev; k < 1 << FAST_BITS; k += 1 << len) {
                    fast.set(k, (i << 4) | len);
                }
            }
        }
    }

    private static class Decoder {
        private ByteList in;
        private int pos;
        private int end;
        private ByteList out;
        private int bitBuf;
        private int bitCnt;
        private Huffman fixedLen = new Huffman();
        private Huffman fixedDist = new Huffman();

        public Decoder(ByteList in, int offset, int length, ByteList out) {
            this.in = in;
            pos = offset;
            end = offset + length;
            this.out = out;
            bitBuf = 0;
            bitCnt = 0;
        }

        public void run() {
            int last = 0;
            do {
                last = bits(1);
                int type = bits(2);
                if (type == 0) {
                    stored();
                } else if (type == 1) {
                    fixedBlock();
                } else if (type == 2) {
                    dynamicBlock();
                } else {
                    throw new HwpException(ErrorCode.CORRUPT_FILE, "Invalid DEFLATE block type");
                }
            } while (last == 0);
        }

        public int position() { return pos - bitCnt / 8; }

        private int bits(int need) {
            int val = bitBuf;
            while (bitCnt < need) {
                if (pos >= end) {
                    throw new HwpException(ErrorCode.CORRUPT_FILE, "DEFLATE stream truncated");
                }
                val |= (in.get(pos++) & 0xFF) << bitCnt;
                bitCnt += 8;
            }
            bitBuf = val >>> need; // Java: val >>> need
            bitCnt -= need;
            return val & ((1 << need) - 1);
        }

        private void stored() {
            pos -= bitCnt / 8; // whole bytes read ahead by the table lookup go back to the input
            bitBuf = 0;
            bitCnt = 0;
            if (pos + 4 > end) {
                throw new HwpException(ErrorCode.CORRUPT_FILE, "DEFLATE stored block truncated");
            }
            int len = (in.get(pos) & 0xFF) | ((in.get(pos + 1) & 0xFF) << 8);
            int nlen = (in.get(pos + 2) & 0xFF) | ((in.get(pos + 3) & 0xFF) << 8);
            pos += 4;
            if (len != (~nlen & 0xFFFF)) {
                throw new HwpException(ErrorCode.CORRUPT_FILE, "DEFLATE stored length mismatch");
            }
            if (pos + len > end) {
                throw new HwpException(ErrorCode.CORRUPT_FILE, "DEFLATE stored block truncated");
            }
            ensureRoom(len);
            out.addRange(in, pos, pos + len);
            pos += len;
        }

        private int decode(Huffman h) {
            // Table lookup for short codes when enough bits are at hand.
            while (bitCnt < Huffman.FAST_BITS && pos < end) {
                bitBuf |= (in.get(pos++) & 0xFF) << bitCnt;
                bitCnt += 8;
            }
            if (!h.fast.isEmpty()) {
                int e = h.fast.get(bitBuf & ((1 << Huffman.FAST_BITS) - 1));
                int len = e & 15;
                if (len != 0 && len <= bitCnt) {
                    bitBuf = bitBuf >>> len;
                    bitCnt -= len;
                    return e >> 4;
                }
            }
            int code = 0;
            int first = 0;
            int index = 0;
            for (int len = 1; len <= MAX_BITS; len++) {
                code |= bits(1);
                int cnt = h.count.get(len);
                if (code - cnt < first) {
                    return h.symbol.get(index + (code - first));
                }
                index += cnt;
                first += cnt;
                first <<= 1;
                code <<= 1;
            }
            throw new HwpException(ErrorCode.CORRUPT_FILE, "Invalid Huffman code");
        }

        private void ensureRoom(int add) {
            if ((long) out.size() + add > Inflate.MAX_OUTPUT) {
                throw new HwpException(ErrorCode.CORRUPT_FILE, "Decompressed data too large");
            }
        }

        private void codes(Huffman lencode, Huffman distcode) {
            for (;;) {
                int sym = decode(lencode);
                if (sym < 256) {
                    ensureRoom(1);
                    out.add(sym & 0xFF);
                } else if (sym == 256) {
                    return;
                } else {
                    sym -= 257;
                    if (sym >= 29) {
                        throw new HwpException(ErrorCode.CORRUPT_FILE, "Invalid DEFLATE length symbol");
                    }
                    int len = LENGTH_BASE[sym] + bits(LENGTH_EXTRA[sym]);
                    int dsym = decode(distcode);
                    if (dsym >= 30) {
                        throw new HwpException(ErrorCode.CORRUPT_FILE, "Invalid DEFLATE distance symbol");
                    }
                    int dist = DIST_BASE[dsym] + bits(DIST_EXTRA[dsym]);
                    int size = out.size();
                    if (dist > size) {
                        throw new HwpException(ErrorCode.CORRUPT_FILE, "DEFLATE distance too far back");
                    }
                    ensureRoom(len);
                    int from = size - dist;
                    for (int i = 0; i < len; i++) {
                        out.add(out.get(from + i));
                    }
                }
            }
        }

        private void fixedBlock() {
            if (fixedLen.symbol.isEmpty()) {
                IntList lengths = new IntList(288, 0);
                for (int i = 0; i < 144; i++) {
                    lengths.set(i, 8);
                }
                for (int i = 144; i < 256; i++) {
                    lengths.set(i, 9);
                }
                for (int i = 256; i < 280; i++) {
                    lengths.set(i, 7);
                }
                for (int i = 280; i < 288; i++) {
                    lengths.set(i, 8);
                }
                fixedLen.build(lengths, 288);
                IntList dl = new IntList(30, 5);
                fixedDist.build(dl, 30);
            }
            codes(fixedLen, fixedDist);
        }

        private void dynamicBlock() {
            int nlen = bits(5) + 257;
            int ndist = bits(5) + 1;
            int ncode = bits(4) + 4;
            if (nlen > 286 || ndist > 30) {
                throw new HwpException(ErrorCode.CORRUPT_FILE, "Invalid DEFLATE dynamic header");
            }
            IntList lengths = new IntList(320, 0);
            for (int i = 0; i < ncode; i++) {
                lengths.set(CODE_LENGTH_ORDER[i], bits(3));
            }
            Huffman lencode = new Huffman();
            lencode.build(lengths, 19);
            int index = 0;
            lengths.fill(0);
            while (index < nlen + ndist) {
                int sym = decode(lencode);
                if (sym < 16) {
                    lengths.set(index++, sym);
                } else {
                    int len = 0;
                    int repeat = 0;
                    if (sym == 16) {
                        if (index == 0) {
                            throw new HwpException(ErrorCode.CORRUPT_FILE, "DEFLATE repeat with no previous length");
                        }
                        len = lengths.get(index - 1);
                        repeat = 3 + bits(2);
                    } else if (sym == 17) {
                        repeat = 3 + bits(3);
                    } else {
                        repeat = 11 + bits(7);
                    }
                    if (index + repeat > nlen + ndist) {
                        throw new HwpException(ErrorCode.CORRUPT_FILE, "DEFLATE too many lengths");
                    }
                    while (repeat-- > 0) {
                        lengths.set(index++, len);
                    }
                }
            }
            IntList litLengths = lengths.sub(0, nlen);
            IntList distLengths = lengths.sub(nlen, nlen + ndist);
            Huffman lit = new Huffman();
            lit.build(litLengths, nlen);
            Huffman dist = new Huffman();
            dist.build(distLengths, ndist);
            codes(lit, dist);
        }
    }

    /** Decompresses a raw DEFLATE stream. `expectedSize` (if &gt; 0) is a capacity hint. */
    // namespace
    public static ByteList inflateRaw(ByteList input, int offset, int length, int expectedSize) {
        if (offset < 0 || length < 0 || (long) offset + length > (long) input.size()) {
            throw new HwpException(ErrorCode.INVALID_ARGUMENT, "Inflate range out of bounds");
        }
        ByteList out = new ByteList();
        Decoder d = new Decoder(input, offset, length, out);
        d.run();
        return out;
    }

    public static ByteList inflateRaw(ByteList input) {
        return inflateRaw(input, 0, input.size(), 0);
    }

    /**
     * Decompresses as much of a damaged raw DEFLATE stream as it can: the output up to the first
     * error. `complete` tells whether the whole stream decoded.
     */
    public static ByteList inflateRawSalvage(ByteList input, boolean[] complete) {
        return inflateRawSalvage(input, 0, input.size(), complete);
    }

    public static ByteList inflateRawSalvage(ByteList input, int offset, int length, boolean[] complete) {
        ByteList out = new ByteList();
        if (offset < 0 || length <= 0 || (long) offset + length > (long) input.size()) {
            complete[0] = false;
            return out;
        }
        Decoder d = new Decoder(input, offset, length, out);
        complete[0] = true;
        try {
            d.run();
        } catch (RuntimeException e) {
            complete[0] = false; // keep what was decoded before the damage
        }
        return out;
    }

    /** Decompresses a zlib stream (2-byte header + DEFLATE + Adler-32). */
    public static ByteList inflateZlib(ByteList input) {
        if (input.size() < 6) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "zlib stream too short");
        }
        int cmf = input.get(0) & 0xFF;
        int flg = input.get(1) & 0xFF;
        if ((cmf & 0x0F) != 8 || ((cmf << 8) | flg) % 31 != 0 || (flg & 0x20) != 0) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "Invalid zlib header");
        }
        return inflateRaw(input, 2, input.size() - 2, 0);
    }

    private Inflate() {}
}
