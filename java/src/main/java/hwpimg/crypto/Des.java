// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.crypto;

import hwpimg.util.ByteList;

/**
 * [한글] DES 복호화 (옛 암호 문서용).
 *
 * DES block cipher (FIPS 46-3), written from the specification. Used for HWP 3.x password
 * documents, which encrypt the compressed body with DES in ECB mode.
 */
public final class Des {
    // Bit positions count from 1 at the most significant bit, as in FIPS 46-3.
    private static final byte[] IP = {(byte) 58, (byte) 50, (byte) 42, (byte) 34, (byte) 26, (byte) 18, (byte) 10,
            (byte) 2, (byte) 60, (byte) 52, (byte) 44, (byte) 36, (byte) 28, (byte) 20, (byte) 12, (byte) 4,
            (byte) 62, (byte) 54, (byte) 46, (byte) 38, (byte) 30, (byte) 22, (byte) 14, (byte) 6, (byte) 64,
            (byte) 56, (byte) 48, (byte) 40, (byte) 32, (byte) 24, (byte) 16, (byte) 8, (byte) 57, (byte) 49,
            (byte) 41, (byte) 33, (byte) 25, (byte) 17, (byte) 9, (byte) 1, (byte) 59, (byte) 51, (byte) 43,
            (byte) 35, (byte) 27, (byte) 19, (byte) 11, (byte) 3, (byte) 61, (byte) 53, (byte) 45, (byte) 37,
            (byte) 29, (byte) 21, (byte) 13, (byte) 5, (byte) 63, (byte) 55, (byte) 47, (byte) 39, (byte) 31,
            (byte) 23, (byte) 15, (byte) 7};
    private static final byte[] FP = {(byte) 40, (byte) 8, (byte) 48, (byte) 16, (byte) 56, (byte) 24, (byte) 64,
            (byte) 32, (byte) 39, (byte) 7, (byte) 47, (byte) 15, (byte) 55, (byte) 23, (byte) 63, (byte) 31,
            (byte) 38, (byte) 6, (byte) 46, (byte) 14, (byte) 54, (byte) 22, (byte) 62, (byte) 30, (byte) 37,
            (byte) 5, (byte) 45, (byte) 13, (byte) 53, (byte) 21, (byte) 61, (byte) 29, (byte) 36, (byte) 4,
            (byte) 44, (byte) 12, (byte) 52, (byte) 20, (byte) 60, (byte) 28, (byte) 35, (byte) 3, (byte) 43,
            (byte) 11, (byte) 51, (byte) 19, (byte) 59, (byte) 27, (byte) 34, (byte) 2, (byte) 42, (byte) 10,
            (byte) 50, (byte) 18, (byte) 58, (byte) 26, (byte) 33, (byte) 1, (byte) 41, (byte) 9, (byte) 49,
            (byte) 17, (byte) 57, (byte) 25};
    private static final byte[] E = {(byte) 32, (byte) 1, (byte) 2, (byte) 3, (byte) 4, (byte) 5, (byte) 4, (byte) 5,
            (byte) 6, (byte) 7, (byte) 8, (byte) 9, (byte) 8, (byte) 9, (byte) 10, (byte) 11, (byte) 12, (byte) 13,
            (byte) 12, (byte) 13, (byte) 14, (byte) 15, (byte) 16, (byte) 17, (byte) 16, (byte) 17, (byte) 18,
            (byte) 19, (byte) 20, (byte) 21, (byte) 20, (byte) 21, (byte) 22, (byte) 23, (byte) 24, (byte) 25,
            (byte) 24, (byte) 25, (byte) 26, (byte) 27, (byte) 28, (byte) 29, (byte) 28, (byte) 29, (byte) 30,
            (byte) 31, (byte) 32, (byte) 1};
    private static final byte[] P = {(byte) 16, (byte) 7, (byte) 20, (byte) 21, (byte) 29, (byte) 12, (byte) 28,
            (byte) 17, (byte) 1, (byte) 15, (byte) 23, (byte) 26, (byte) 5, (byte) 18, (byte) 31, (byte) 10, (byte) 2,
            (byte) 8, (byte) 24, (byte) 14, (byte) 32, (byte) 27, (byte) 3, (byte) 9, (byte) 19, (byte) 13, (byte) 30,
            (byte) 6, (byte) 22, (byte) 11, (byte) 4, (byte) 25};
    private static final byte[] PC1 = {(byte) 57, (byte) 49, (byte) 41, (byte) 33, (byte) 25, (byte) 17, (byte) 9,
            (byte) 1, (byte) 58, (byte) 50, (byte) 42, (byte) 34, (byte) 26, (byte) 18, (byte) 10, (byte) 2,
            (byte) 59, (byte) 51, (byte) 43, (byte) 35, (byte) 27, (byte) 19, (byte) 11, (byte) 3, (byte) 60,
            (byte) 52, (byte) 44, (byte) 36, (byte) 63, (byte) 55, (byte) 47, (byte) 39, (byte) 31, (byte) 23,
            (byte) 15, (byte) 7, (byte) 62, (byte) 54, (byte) 46, (byte) 38, (byte) 30, (byte) 22, (byte) 14,
            (byte) 6, (byte) 61, (byte) 53, (byte) 45, (byte) 37, (byte) 29, (byte) 21, (byte) 13, (byte) 5,
            (byte) 28, (byte) 20, (byte) 12, (byte) 4};
    private static final byte[] PC2 = {(byte) 14, (byte) 17, (byte) 11, (byte) 24, (byte) 1, (byte) 5, (byte) 3,
            (byte) 28, (byte) 15, (byte) 6, (byte) 21, (byte) 10, (byte) 23, (byte) 19, (byte) 12, (byte) 4,
            (byte) 26, (byte) 8, (byte) 16, (byte) 7, (byte) 27, (byte) 20, (byte) 13, (byte) 2, (byte) 41, (byte) 52,
            (byte) 31, (byte) 37, (byte) 47, (byte) 55, (byte) 30, (byte) 40, (byte) 51, (byte) 45, (byte) 33,
            (byte) 48, (byte) 44, (byte) 49, (byte) 39, (byte) 56, (byte) 34, (byte) 53, (byte) 46, (byte) 42,
            (byte) 50, (byte) 36, (byte) 29, (byte) 32};
    private static final byte[] SHIFTS = {(byte) 1, (byte) 1, (byte) 2, (byte) 2, (byte) 2, (byte) 2, (byte) 2,
            (byte) 2, (byte) 1, (byte) 2, (byte) 2, (byte) 2, (byte) 2, (byte) 2, (byte) 2, (byte) 1};
    private static final byte[][] SBOX = {{(byte) 14, (byte) 4, (byte) 13, (byte) 1, (byte) 2, (byte) 15, (byte) 11,
            (byte) 8, (byte) 3, (byte) 10, (byte) 6, (byte) 12, (byte) 5, (byte) 9, (byte) 0, (byte) 7, (byte) 0,
            (byte) 15, (byte) 7, (byte) 4, (byte) 14, (byte) 2, (byte) 13, (byte) 1, (byte) 10, (byte) 6, (byte) 12,
            (byte) 11, (byte) 9, (byte) 5, (byte) 3, (byte) 8, (byte) 4, (byte) 1, (byte) 14, (byte) 8, (byte) 13,
            (byte) 6, (byte) 2, (byte) 11, (byte) 15, (byte) 12, (byte) 9, (byte) 7, (byte) 3, (byte) 10, (byte) 5,
            (byte) 0, (byte) 15, (byte) 12, (byte) 8, (byte) 2, (byte) 4, (byte) 9, (byte) 1, (byte) 7, (byte) 5,
            (byte) 11, (byte) 3, (byte) 14, (byte) 10, (byte) 0, (byte) 6, (byte) 13}, {(byte) 15, (byte) 1, (byte) 8,
            (byte) 14, (byte) 6, (byte) 11, (byte) 3, (byte) 4, (byte) 9, (byte) 7, (byte) 2, (byte) 13, (byte) 12,
            (byte) 0, (byte) 5, (byte) 10, (byte) 3, (byte) 13, (byte) 4, (byte) 7, (byte) 15, (byte) 2, (byte) 8,
            (byte) 14, (byte) 12, (byte) 0, (byte) 1, (byte) 10, (byte) 6, (byte) 9, (byte) 11, (byte) 5, (byte) 0,
            (byte) 14, (byte) 7, (byte) 11, (byte) 10, (byte) 4, (byte) 13, (byte) 1, (byte) 5, (byte) 8, (byte) 12,
            (byte) 6, (byte) 9, (byte) 3, (byte) 2, (byte) 15, (byte) 13, (byte) 8, (byte) 10, (byte) 1, (byte) 3,
            (byte) 15, (byte) 4, (byte) 2, (byte) 11, (byte) 6, (byte) 7, (byte) 12, (byte) 0, (byte) 5, (byte) 14,
            (byte) 9}, {(byte) 10, (byte) 0, (byte) 9, (byte) 14, (byte) 6, (byte) 3, (byte) 15, (byte) 5, (byte) 1,
            (byte) 13, (byte) 12, (byte) 7, (byte) 11, (byte) 4, (byte) 2, (byte) 8, (byte) 13, (byte) 7, (byte) 0,
            (byte) 9, (byte) 3, (byte) 4, (byte) 6, (byte) 10, (byte) 2, (byte) 8, (byte) 5, (byte) 14, (byte) 12,
            (byte) 11, (byte) 15, (byte) 1, (byte) 13, (byte) 6, (byte) 4, (byte) 9, (byte) 8, (byte) 15, (byte) 3,
            (byte) 0, (byte) 11, (byte) 1, (byte) 2, (byte) 12, (byte) 5, (byte) 10, (byte) 14, (byte) 7, (byte) 1,
            (byte) 10, (byte) 13, (byte) 0, (byte) 6, (byte) 9, (byte) 8, (byte) 7, (byte) 4, (byte) 15, (byte) 14,
            (byte) 3, (byte) 11, (byte) 5, (byte) 2, (byte) 12}, {(byte) 7, (byte) 13, (byte) 14, (byte) 3, (byte) 0,
            (byte) 6, (byte) 9, (byte) 10, (byte) 1, (byte) 2, (byte) 8, (byte) 5, (byte) 11, (byte) 12, (byte) 4,
            (byte) 15, (byte) 13, (byte) 8, (byte) 11, (byte) 5, (byte) 6, (byte) 15, (byte) 0, (byte) 3, (byte) 4,
            (byte) 7, (byte) 2, (byte) 12, (byte) 1, (byte) 10, (byte) 14, (byte) 9, (byte) 10, (byte) 6, (byte) 9,
            (byte) 0, (byte) 12, (byte) 11, (byte) 7, (byte) 13, (byte) 15, (byte) 1, (byte) 3, (byte) 14, (byte) 5,
            (byte) 2, (byte) 8, (byte) 4, (byte) 3, (byte) 15, (byte) 0, (byte) 6, (byte) 10, (byte) 1, (byte) 13,
            (byte) 8, (byte) 9, (byte) 4, (byte) 5, (byte) 11, (byte) 12, (byte) 7, (byte) 2, (byte) 14},
            {(byte) 2, (byte) 12, (byte) 4, (byte) 1, (byte) 7, (byte) 10, (byte) 11, (byte) 6, (byte) 8, (byte) 5,
            (byte) 3, (byte) 15, (byte) 13, (byte) 0, (byte) 14, (byte) 9, (byte) 14, (byte) 11, (byte) 2, (byte) 12,
            (byte) 4, (byte) 7, (byte) 13, (byte) 1, (byte) 5, (byte) 0, (byte) 15, (byte) 10, (byte) 3, (byte) 9,
            (byte) 8, (byte) 6, (byte) 4, (byte) 2, (byte) 1, (byte) 11, (byte) 10, (byte) 13, (byte) 7, (byte) 8,
            (byte) 15, (byte) 9, (byte) 12, (byte) 5, (byte) 6, (byte) 3, (byte) 0, (byte) 14, (byte) 11, (byte) 8,
            (byte) 12, (byte) 7, (byte) 1, (byte) 14, (byte) 2, (byte) 13, (byte) 6, (byte) 15, (byte) 0, (byte) 9,
            (byte) 10, (byte) 4, (byte) 5, (byte) 3}, {(byte) 12, (byte) 1, (byte) 10, (byte) 15, (byte) 9, (byte) 2,
            (byte) 6, (byte) 8, (byte) 0, (byte) 13, (byte) 3, (byte) 4, (byte) 14, (byte) 7, (byte) 5, (byte) 11,
            (byte) 10, (byte) 15, (byte) 4, (byte) 2, (byte) 7, (byte) 12, (byte) 9, (byte) 5, (byte) 6, (byte) 1,
            (byte) 13, (byte) 14, (byte) 0, (byte) 11, (byte) 3, (byte) 8, (byte) 9, (byte) 14, (byte) 15, (byte) 5,
            (byte) 2, (byte) 8, (byte) 12, (byte) 3, (byte) 7, (byte) 0, (byte) 4, (byte) 10, (byte) 1, (byte) 13,
            (byte) 11, (byte) 6, (byte) 4, (byte) 3, (byte) 2, (byte) 12, (byte) 9, (byte) 5, (byte) 15, (byte) 10,
            (byte) 11, (byte) 14, (byte) 1, (byte) 7, (byte) 6, (byte) 0, (byte) 8, (byte) 13},
            {(byte) 4, (byte) 11, (byte) 2, (byte) 14, (byte) 15, (byte) 0, (byte) 8, (byte) 13, (byte) 3, (byte) 12,
            (byte) 9, (byte) 7, (byte) 5, (byte) 10, (byte) 6, (byte) 1, (byte) 13, (byte) 0, (byte) 11, (byte) 7,
            (byte) 4, (byte) 9, (byte) 1, (byte) 10, (byte) 14, (byte) 3, (byte) 5, (byte) 12, (byte) 2, (byte) 15,
            (byte) 8, (byte) 6, (byte) 1, (byte) 4, (byte) 11, (byte) 13, (byte) 12, (byte) 3, (byte) 7, (byte) 14,
            (byte) 10, (byte) 15, (byte) 6, (byte) 8, (byte) 0, (byte) 5, (byte) 9, (byte) 2, (byte) 6, (byte) 11,
            (byte) 13, (byte) 8, (byte) 1, (byte) 4, (byte) 10, (byte) 7, (byte) 9, (byte) 5, (byte) 0, (byte) 15,
            (byte) 14, (byte) 2, (byte) 3, (byte) 12}, {(byte) 13, (byte) 2, (byte) 8, (byte) 4, (byte) 6, (byte) 15,
            (byte) 11, (byte) 1, (byte) 10, (byte) 9, (byte) 3, (byte) 14, (byte) 5, (byte) 0, (byte) 12, (byte) 7,
            (byte) 1, (byte) 15, (byte) 13, (byte) 8, (byte) 10, (byte) 3, (byte) 7, (byte) 4, (byte) 12, (byte) 5,
            (byte) 6, (byte) 11, (byte) 0, (byte) 14, (byte) 9, (byte) 2, (byte) 7, (byte) 11, (byte) 4, (byte) 1,
            (byte) 9, (byte) 12, (byte) 14, (byte) 2, (byte) 0, (byte) 6, (byte) 10, (byte) 13, (byte) 15, (byte) 3,
            (byte) 5, (byte) 8, (byte) 2, (byte) 1, (byte) 14, (byte) 7, (byte) 4, (byte) 10, (byte) 8, (byte) 13,
            (byte) 15, (byte) 12, (byte) 9, (byte) 0, (byte) 3, (byte) 5, (byte) 6, (byte) 11}};

    private long[] subkeys = new long[16];

    /** Picks bits of `in` (a `width`-bit value) in the order of `table`. */
    private static long permute(long in, int width, byte[] table, int count) {
        long out = 0;
        for (int i = 0; i < count; i++) {
            out = (out << 1) | ((in >>> width - (table[i] & 0xFF)) & 1);
        }
        return out;
    }

    private static int feistel(int r, long subkey) {
        long x = permute(r & 0xFFFFFFFFL, 32, E, 48) ^ subkey;
        int s = 0;
        for (int i = 0; i < 8; i++) {
            int six = (int) ((x >>> 42 - 6 * i) & 0x3F);
            int row = ((six & 0x20) >> 4) | (six & 1);
            int col = (six >> 1) & 0xF;
            s = (s << 4) | (SBOX[i][row * 16 + col] & 0xFF);
        }
        return (int) permute(s & 0xFFFFFFFFL, 32, P, 32);
    }

    /** `key` holds 8 bytes; the low bit of each byte (parity) is ignored. */
    // namespace
    public Des(byte[] key) {
        long k = 0;
        for (int i = 0; i < 8; i++) {
            k = (k << 8) | (key[i] & 0xFF);
        }
        long cd = permute(k, 64, PC1, 56);
        int c = (int) (cd >>> 28) & 0x0FFFFFFF;
        int d = (int) cd & 0x0FFFFFFF;
        for (int round = 0; round < 16; round++) {
            for (int s = 0; s < (SHIFTS[round] & 0xFF); s++) {
                c = ((c << 1) | (c >>> 27)) & 0x0FFFFFFF;
                d = ((d << 1) | (d >>> 27)) & 0x0FFFFFFF;
            }
            subkeys[round] = permute(((c & 0xFFFFFFFFL) << 28) | (d & 0xFFFFFFFFL), 56, PC2, 48);
        }
    }

    private void crypt(byte[] block, int at, boolean decrypt) {
        long v = 0;
        for (int i = 0; i < 8; i++) {
            v = (v << 8) | (block[at + i] & 0xFF);
        }
        v = permute(v, 64, IP, 64);
        int l = (int) (v >>> 32);
        int r = (int) v;
        for (int round = 0; round < 16; round++) {
            int next = l ^ feistel(r, subkeys[decrypt ? 15 - round : round]);
            l = r;
            r = next;
        }
        v = permute(((r & 0xFFFFFFFFL) << 32) | (l & 0xFFFFFFFFL), 64, FP, 64);
        for (int i = 7; i >= 0; i--) {
            block[at + i] = (byte) ((int) (v & 0xFF));
            v >>>= 8;
        }
    }

    /** Encrypts or decrypts 8 bytes in place. */
    public void encryptBlock(byte[] block, int at) { crypt(block, at, false); }

    public void decryptBlock(byte[] block, int at) { crypt(block, at, true); }

    /** ECB decryption in place of every whole 8-byte block from `offset`. */
    public void decryptEcb(ByteList data, int offset) {
        for (int i = offset; i + 8 <= data.size(); i += 8) {
            crypt(data.a, i, true);
        }
    }
}
