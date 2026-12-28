// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.io;

import hwpimg.util.ByteList;
import hwpimg.util.IntList;
import hwpimg.util.LongList;

import java.util.Arrays;

/**
 * [한글] Deflate 압축.
 *
 * DEFLATE (RFC 1951) compressor written from the specification: LZ77 with hash
 * chains and per-block dynamic Huffman codes (stored blocks when that is smaller).
 * Used by the PNG, TIFF-free paths and PDF FlateDecode streams.
 */
public final class Deflate {
    private static final int WINDOW_SIZE = 32768;
    private static final int WINDOW_MASK = WINDOW_SIZE - 1;
    private static final int HASH_BITS = 15;
    private static final int HASH_SIZE = 1 << HASH_BITS;
    private static final int MIN_MATCH = 3;
    private static final int MAX_MATCH = 258;
    private static final int BLOCK_SYMBOLS = 1 << 16; // symbols collected before a block is emitted
    private static final int[] LENGTH_BASE = {3, 4, 5, 6, 7, 8, 9, 10, 11, 13, 15, 17, 19, 23, 27, 31, 35, 43, 51, 59,
            67, 83, 99, 115, 131, 163, 195, 227, 258};
    private static final int[] LENGTH_EXTRA = {0, 0, 0, 0, 0, 0, 0, 0, 1, 1, 1, 1, 2, 2, 2, 2, 3, 3, 3, 3, 4, 4, 4, 4,
            5, 5, 5, 5, 0};
    private static final int[] DIST_BASE = {1, 2, 3, 4, 5, 7, 9, 13, 17, 25, 33, 49, 65, 97, 129, 193, 257, 385, 513,
            769, 1025, 1537, 2049, 3073, 4097, 6145, 8193, 12289, 16385, 24577};
    private static final int[] DIST_EXTRA = {0, 0, 0, 0, 1, 1, 2, 2, 3, 3, 4, 4, 5, 5, 6, 6, 7, 7, 8, 8, 9, 9, 10, 10,
            11, 11, 12, 12, 13, 13};
    private static final int[] CODE_LENGTH_ORDER = {16, 17, 18, 0, 8, 7, 9, 6, 10, 5, 11, 4, 12, 3, 13, 2, 14, 1, 15};

    private interface PickFn {
        int call();
    }

    /**
     * [한글] 길이·거리를 코드 번호로 바꾸는 표. 거리는 256 이하면 거리 자체로, 넘으면 128 단위로 나눈 값으로 찾는다
     * (그 구간의 코드는 모두 128의 배수에서 바뀐다).
     */
    private static class CodeTables {
        public int[] length = new int[MAX_MATCH + 1];
        public int[] nearDist = new int[257];
        public int[] farDist = new int[257];

        public CodeTables() {
            for (int len = 0; len <= MAX_MATCH; len++) {
                int i = 28;
                while (i > 0 && LENGTH_BASE[i] > len) {
                    i--;
                }
                length[len] = i;
            }
            for (int d = 0; d <= 256; d++) {
                nearDist[d] = search(d);
            }
            for (int k = 0; k <= 256; k++) {
                farDist[k] = search(k * 128 + 1);
            }
        }

        private static int search(int dist) {
            int i = 29;
            while (i > 0 && DIST_BASE[i] > dist) {
                i--;
            }
            return i;
        }
    }

    private static final CodeTables CODE_TABLES = new CodeTables();

    /** Bits lowest first. reserve() makes room before writing, finish() cuts what was not used. */
    private static class BitWriter {
        private ByteList out;
        private int size;
        private long acc;
        private int count;

        public BitWriter(ByteList out) {
            this.out = out;
            size = out.size();
            acc = 0;
            count = 0;
        }

        /** Makes room for `bytes` more bytes of output. */
        public void reserve(long bytes) {
            long need = size + bytes + 16;
            if (out.size() < need) {
                out.resize((int) Math.min(Integer.MAX_VALUE - 16, Math.max(need, out.size() + (long) out.size() / 2)));
            }
        }

        /** Writes up to 16 bits; reserve() must have made room. */
        public void write(int value, int bits) {
            acc |= (long) (value & ((1 << bits) - 1)) << count;
            count += bits;
            if (count >= 32) {
                byte[] p = out.a;
                int v = (int) acc;
                p[size] = (byte) v;
                p[size + 1] = (byte) (v >> 8);
                p[size + 2] = (byte) (v >> 16);
                p[size + 3] = (byte) (v >> 24);
                size += 4;
                acc >>= 32;
                count -= 32;
            }
        }

        public void alignToByte() {
            while (count > 0) {
                out.set(size++, (int) (acc & 0xFF));
                acc >>= 8;
                count -= 8;
            }
            acc = 0;
            count = 0;
        }

        /** Copies whole bytes; the output must be byte-aligned. */
        public void bytes(ByteList in, int from, int length) {
            System.arraycopy(in.a, from, out.a, size, length);
            size += length;
        }

        public void finish() {
            alignToByte();
            out.resize(size);
        }
    }

    private static class Compressor {
        private ByteList in;
        private BitWriter bits;
        private int[] head = new int[HASH_SIZE];
        private int[] prev = new int[WINDOW_SIZE];
        private int[] symLit = new int[BLOCK_SYMBOLS];
        private int[] symLen = new int[BLOCK_SYMBOLS];
        private int[] symDist = new int[BLOCK_SYMBOLS];
        private int count = 0; // symbols collected for the current block
        private int maxChain;
        private int niceLength;

        public Compressor(ByteList in, int level, ByteList out) {
            this.in = in;
            bits = new BitWriter(out);
            Arrays.fill(head, -1);
            Arrays.fill(prev, -1);
            if (level < 1) {
                level = 1;
            }
            if (level > 9) {
                level = 9;
            }
            maxChain = level <= 3 ? 8 << level : level <= 6 ? 32 << (level - 3) : 256 << (level - 6);
            niceLength = level <= 3 ? 16 : level <= 6 ? 128 : MAX_MATCH;
        }

        public void run() {
            byte[] in = this.in.a;
            int[] prev = this.prev;
            int n = this.in.size();
            int pos = 0;
            int blockStart = 0;
            while (pos < n) {
                int bestLen = 0;
                int bestDist = 0;
                if (pos + MIN_MATCH <= n) {
                    int cand = head[hashOf(threeBytes(in, pos))];
                    int chain = maxChain;
                    int limit = Math.max(-1, pos - WINDOW_SIZE);
                    int maxLen = Math.min(MAX_MATCH, n - pos);
                    byte first = in[pos];
                    byte next = in[pos]; // the byte a longer match must reach
                    while (cand > limit && chain-- > 0) {
                        if (in[cand + bestLen] == next && in[cand] == first) {
                            int len = matchLength(in, cand, pos, maxLen);
                            if (len > bestLen) {
                                bestLen = len;
                                bestDist = pos - cand;
                                if (len >= niceLength || len >= maxLen) break;
                                next = in[pos + bestLen];
                            }
                        }
                        cand = prev[cand & WINDOW_MASK];
                    }
                }
                if (bestLen >= MIN_MATCH) {
                    symLit[count] = 257 + lengthCode(bestLen);
                    symLen[count] = bestLen;
                    symDist[count] = bestDist;
                    insert(pos, bestLen);
                    pos += bestLen;
                } else {
                    symLit[count] = in[pos] & 0xFF;
                    symLen[count] = 0;
                    symDist[count] = 0;
                    insert(pos, 1);
                    pos++;
                }
                count++;
                if (count >= BLOCK_SYMBOLS) {
                    emitBlock(blockStart, pos, pos >= n);
                    blockStart = pos;
                }
            }
            if (count > 0 || n == 0) {
                emitBlock(blockStart, pos, true);
            }
            bits.finish();
        }

        private static int matchLength(byte[] in, int a, int b, int maxLen) {
            int len = 0;
            while (len < maxLen && in[a + len] == in[b + len]) {
                len++;
            }
            return len;
        }

        private static int threeBytes(byte[] in, int p) {
            return ((in[p] & 0xFF) << 16) | ((in[p + 1] & 0xFF) << 8) | (in[p + 2] & 0xFF);
        }

        private static int hashOf(int v) {
            return (int) ((((long) v * 2654435761L) >> (32 - HASH_BITS)) & (HASH_SIZE - 1));
        }

        /** Puts `length` positions from p in front of their hash chains; the three bytes slide along. */
        private void insert(int p, int length) {
            int end = Math.min(p + length, in.size() - MIN_MATCH + 1);
            if (p >= end) return;
            byte[] in = this.in.a;
            int[] head = this.head;
            int[] prev = this.prev;
            int v = threeBytes(in, p);
            for (;;) {
                int h = hashOf(v);
                prev[p & WINDOW_MASK] = head[h];
                // A run of one byte value (blank paper): every position follows the one before it in the chain.
                if (in[p] == in[p + 1] && in[p + 1] == in[p + 2]) {
                    int last = p + matchLength(in, p + 2, p + 3, end - 1 - p);
                    for (; p < last; p++) {
                        prev[(p + 1) & WINDOW_MASK] = p;
                    }
                }
                head[h] = p;
                p++;
                if (p >= end) return;
                v = ((v << 8) & 0xFFFFFF) | (in[p + 2] & 0xFF);
            }
        }

        private void emitBlock(int start, int end, boolean last) {
            LongList litFreq = new LongList(286, 0);
            LongList distFreq = new LongList(30, 0);
            for (int i = 0; i < count; i++) {
                litFreq.a[symLit[i]]++;
                if (symLen[i] > 0) {
                    distFreq.a[distCode(symDist[i])]++;
                }
            }
            litFreq.set(256, 1); // end of block
            IntList litLen = buildLengths(litFreq, 15);
            IntList distLen = buildLengths(distFreq, 15);
            // A distance tree needs at least one code; give two codes so every decoder accepts it.
            int nonZero = 0;
            for (int k2 = 0; k2 < distLen.size(); k2++) {
                int l = distLen.get(k2);
                if (l > 0) {
                    nonZero++;
                }
            }
            if (nonZero == 0) {
                distLen.set(0, 1);
                distLen.set(1, 1);
            } else if (nonZero == 1) {
                if (distLen.get(0) == 0) {
                    distLen.set(0, 1);
                } else {
                    distLen.set(1, 1);
                }
            }
            int hlit = 286;
            while (hlit > 257 && litLen.get(hlit - 1) == 0) {
                hlit--;
            }
            int hdist = 30;
            while (hdist > 1 && distLen.get(hdist - 1) == 0) {
                hdist--;
            }
            // Run-length encode the code lengths (symbols 16, 17, 18).
            IntList all = new IntList();
            for (int i = 0; i < hlit; i++) {
                all.add(litLen.get(i));
            }
            for (int i = 0; i < hdist; i++) {
                all.add(distLen.get(i));
            }
            IntList rleSym = new IntList();
            IntList rleExtra = new IntList();
            int i = 0;
            while (i < all.size()) {
                int v = all.get(i);
                int run = 1;
                while (i + run < all.size() && all.get(i + run) == v) {
                    run++;
                }
                if (v == 0 && run >= 3) {
                    int r = Math.min(run, 138);
                    if (r <= 10) {
                        rleSym.add(17);
                        rleExtra.add(r - 3);
                    } else {
                        rleSym.add(18);
                        rleExtra.add(r - 11);
                    }
                    i += r;
                } else if (v != 0 && run >= 4) {
                    rleSym.add(v);
                    rleExtra.add(0);
                    int r = Math.min(run - 1, 6);
                    rleSym.add(16);
                    rleExtra.add(r - 3);
                    i += r + 1;
                } else {
                    rleSym.add(v);
                    rleExtra.add(0);
                    i++;
                }
            }
            LongList clFreq = new LongList(19, 0);
            for (int k2 = 0; k2 < rleSym.size(); k2++) {
                int s = rleSym.get(k2);
                clFreq.a[s]++;
            }
            IntList clLen = buildLengths(clFreq, 7);
            int hclen = 19;
            while (hclen > 4 && clLen.get(CODE_LENGTH_ORDER[hclen - 1]) == 0) {
                hclen--;
            }
            // Cost of the dynamic block in bits versus a stored block.
            long dynBits = 3 + 5 + 5 + 4 + 3L * hclen;
            for (int k = 0; k < rleSym.size(); k++) {
                int s = rleSym.get(k);
                dynBits += clLen.get(s) + (s == 16 ? 2 : s == 17 ? 3 : s == 18 ? 7 : 0);
            }
            for (int k = 0; k < count; k++) {
                dynBits += litLen.get(symLit[k]);
                if (symLen[k] > 0) {
                    dynBits += LENGTH_EXTRA[symLit[k] - 257];
                    int dc = distCode(symDist[k]);
                    dynBits += distLen.get(dc) + DIST_EXTRA[dc];
                }
            }
            dynBits += litLen.get(256);
            long storedBits = ((long) (end - start) + 5 * ((end - start) / 65535 + 1)) * 8 + 8;
            if (storedBits < dynBits) {
                writeStored(start, end, last);
            } else {
                IntList litCode = buildCodes(litLen);
                IntList distCodes = buildCodes(distLen);
                IntList clCode = buildCodes(clLen);
                bits.reserve(dynBits / 8 + 1);
                bits.write(last ? 1 : 0, 1);
                bits.write(2, 2);
                bits.write(hlit - 257, 5);
                bits.write(hdist - 1, 5);
                bits.write(hclen - 4, 4);
                for (int k = 0; k < hclen; k++) {
                    bits.write(clLen.get(CODE_LENGTH_ORDER[k]), 3);
                }
                for (int k = 0; k < rleSym.size(); k++) {
                    int s = rleSym.get(k);
                    bits.write(clCode.get(s), clLen.get(s));
                    if (s == 16) {
                        bits.write(rleExtra.get(k), 2);
                    } else if (s == 17) {
                        bits.write(rleExtra.get(k), 3);
                    } else if (s == 18) {
                        bits.write(rleExtra.get(k), 7);
                    }
                }
                int[] literalCode = litCode.a;
                int[] literalLength = litLen.a;
                for (int k = 0; k < count; k++) {
                    int s = symLit[k];
                    bits.write(literalCode[s], literalLength[s]);
                    if (symLen[k] > 0) {
                        int lc = s - 257;
                        bits.write(symLen[k] - LENGTH_BASE[lc], LENGTH_EXTRA[lc]);
                        int dc = distCode(symDist[k]);
                        bits.write(distCodes.get(dc), distLen.get(dc));
                        bits.write(symDist[k] - DIST_BASE[dc], DIST_EXTRA[dc]);
                    }
                }
                bits.write(litCode.get(256), litLen.get(256));
            }
            count = 0;
        }

        private void writeStored(int start, int end, boolean last) {
            int pos = start;
            do {
                int len = Math.min(65535, end - pos);
                boolean finalValue = last && pos + len >= end;
                bits.reserve((long) len + 8);
                bits.write(finalValue ? 1 : 0, 1);
                bits.write(0, 2);
                bits.alignToByte();
                bits.write(len, 16);
                bits.write(~len & 0xFFFF, 16);
                bits.alignToByte();
                bits.bytes(in, pos, len);
                pos += len;
            } while (pos < end);
        }
    }

    private static int lengthCode(int len) {
        return CODE_TABLES.length[len];
    }

    private static int distCode(int dist) {
        return dist <= 256 ? CODE_TABLES.nearDist[dist] : CODE_TABLES.farDist[(dist - 1) >> 7];
    }

    /** Builds length-limited Huffman code lengths for `freq` (zero-frequency symbols get length 0). */
    private static IntList buildLengths(LongList freq, int limit) {
        int n = freq.size();
        IntList lengths = new IntList(n, 0);
        IntList used = new IntList();
        for (int i = 0; i < n; i++) {
            if (freq.get(i) > 0) {
                used.add(i);
            }
        }
        if (used.isEmpty()) return lengths;
        if (used.size() == 1) {
            lengths.set(used.get(0), 1);
            return lengths;
        }
        // Standard Huffman tree over the used symbols (two-queue method on sorted leaves).
        used.sort((a, b) -> freq.get(a) != freq.get(b) ? freq.get(a) < freq.get(b) : a < b);
        int leaves = used.size();
        LongList weight = new LongList(2 * leaves, 0);
        IntList parent = new IntList(2 * leaves, -1);
        for (int i = 0; i < leaves; i++) {
            weight.set(i, freq.get(used.get(i)));
        }
        int[] leafPos = {0};
        int[] nodePos = {leaves};
        int[] nodeEnd = {leaves};
        PickFn pick = () -> {
            if (leafPos[0] < leaves && (nodePos[0] >= nodeEnd[0]
                    || weight.get(leafPos[0]) <= weight.get(nodePos[0]))) {
                return leafPos[0]++;
            }
            return nodePos[0]++;
        };
        for (int k = 0; k < leaves - 1; k++) {
            int a = pick.call();
            int b = pick.call();
            weight.set(nodeEnd[0], weight.get(a) + weight.get(b));
            parent.set(a, nodeEnd[0]);
            parent.set(b, nodeEnd[0]);
            nodeEnd[0]++;
        }
        // Depth of each leaf.
        IntList depth = new IntList(nodeEnd[0], 0);
        for (int i = nodeEnd[0] - 2; i >= 0; i--) {
            depth.set(i, depth.get(parent.get(i)) + 1);
        }
        // Enforce the length limit (same idea as zlib/miniz): clamp, then repair the Kraft sum.
        IntList blCount = new IntList(33, 0);
        for (int i = 0; i < leaves; i++) {
            blCount.a[Math.min(depth.get(i), 32)]++;
        }
        for (int i = limit + 1; i <= 32; i++) {
            blCount.a[limit] += blCount.get(i);
            blCount.set(i, 0);
        }
        long total = 0;
        for (int i = 1; i <= limit; i++) {
            total += (long) blCount.get(i) << (limit - i);
        }
        while (total > 1L << limit) {
            blCount.a[limit]--;
            for (int i = limit - 1; i > 0; i--) {
                if (blCount.get(i) != 0) {
                    blCount.a[i]--;
                    blCount.a[i + 1] += 2;
                    break;
                }
            }
            total--;
        }
        // Most frequent symbols get the shortest codes (used[] is ascending by frequency).
        int idx = leaves - 1;
        for (int len = 1; len <= limit; len++) {
            for (int c = 0; c < blCount.get(len); c++) {
                lengths.set(used.get(idx--), len);
            }
        }
        return lengths;
    }

    /** Canonical codes, bit-reversed for LSB-first output. */
    private static IntList buildCodes(IntList lengths) {
        IntList blCount = new IntList(16, 0);
        for (int k = 0; k < lengths.size(); k++) {
            int l = lengths.get(k);
            blCount.a[l]++;
        }
        blCount.set(0, 0);
        IntList next = new IntList(16, 0);
        int code = 0;
        for (int bits = 1; bits < 16; bits++) {
            code = (code + blCount.get(bits - 1)) << 1;
            next.set(bits, code);
        }
        IntList codes = new IntList(lengths.size(), 0);
        for (int i = 0; i < lengths.size(); i++) {
            int len = lengths.get(i);
            if (len == 0) continue;
            int c = next.a[len]++;
            int rev = 0;
            for (int b = 0; b < len; b++) {
                rev = (rev << 1) | (c & 1);
                c >>= 1;
            }
            codes.set(i, rev);
        }
        return codes;
    }

    /** level 1 (fast) .. 9 (best). 6 is a good default. */
    public static ByteList deflateRaw(ByteList input, int level) {
        ByteList out = new ByteList();
        Compressor c = new Compressor(input, level, out);
        c.run();
        return out;
    }

    /** zlib stream (RFC 1950): header + DEFLATE + Adler-32. */
    public static ByteList deflateZlib(ByteList input, int level) {
        ByteList out = new ByteList();
        out.add(0x78);
        out.add(0x9C); // default compression flag; (0x78 << 8 | 0x9C) % 31 == 0
        Compressor c = new Compressor(input, level, out);
        c.run();
        long a = Checksum.adler32(input, 0, input.size());
        out.add((int) ((a >> 24) & 0xFF) & 0xFF);
        out.add((int) ((a >> 16) & 0xFF) & 0xFF);
        out.add((int) ((a >> 8) & 0xFF) & 0xFF);
        out.add((int) (a & 0xFF) & 0xFF);
        return out;
    }

    private Deflate() {}
}
