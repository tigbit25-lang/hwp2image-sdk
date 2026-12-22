// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.crypto;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.util.ByteList;

/**
 * [한글] AES 복호화 (암호 문서용).
 *
 * AES block cipher (FIPS-197) with 128- and 256-bit keys, written from the
 * specification. Used for HWP distribution documents (AES-128 ECB), HWP 5.0
 * password documents (AES-128 CFB-1) and HWPX password packages (AES-256 CBC).
 */
public final class Aes {
    private static final Tables T = new Tables();

    private int rounds = 10;
    private int[] enc = new int[60];
    private int[] dec = new int[60];

    private static class Tables {
        public byte[] sbox = new byte[256];
        public byte[] inv = new byte[256];
        public int[][] te = new int[4][256]; // SubBytes + MixColumns per row, for fast encryption

        public Tables() {
            // Build the S-box from the multiplicative inverse in GF(2^8) and the affine map.
            int p = 1;
            int q = 1;
            do {
                p = (p ^ (p << 1) ^ ((p & 0x80) != 0 ? 0x1B : 0)) & 0xFF;
                q = (q ^ (q << 1)) & 0xFF;
                q = (q ^ (q << 2)) & 0xFF;
                q = (q ^ (q << 4)) & 0xFF;
                if ((q & 0x80) != 0) {
                    q = (q ^ 0x09) & 0xFF;
                }
                int x = (q ^ rotl(q, 1) ^ rotl(q, 2) ^ rotl(q, 3) ^ rotl(q, 4)) & 0xFF;
                sbox[p] = (byte) (x ^ 0x63);
            } while (p != 1);
            sbox[0] = (byte) 0x63;
            for (int i = 0; i < 256; i++) {
                inv[sbox[i] & 0xFF] = (byte) i;
            }
            for (int i = 0; i < 256; i++) {
                int v = sbox[i] & 0xFF;
                int v2 = ((v << 1) ^ ((v & 0x80) != 0 ? 0x1B : 0)) & 0xFF;
                int v3 = (v2 ^ v) & 0xFF;
                int w = (v2 << 24) | (v << 16) | (v << 8) | v3;
                for (int r = 0; r < 4; r++) {
                    te[r][i] = w;
                    w = (w >>> 8) | (w << 24);
                }
            }
        }

        public static int rotl(int v, int s) { return ((v << s) | (v >> (8 - s))) & 0xFF; }
    }

    private static Tables tables() { return T; }
    private static int xtime(int v) { return ((v << 1) ^ ((v & 0x80) != 0 ? 0x1B : 0)) & 0xFF; }

    private static int mul(int a, int b) {
        int r = 0;
        while (b != 0) {
            if ((b & 1) != 0) {
                r = (r ^ a) & 0xFF;
            }
            a = xtime(a);
            b = b >> 1 & 0xFF;
        }
        return r;
    }

    private static int subWord(int w) {
        byte[] s = tables().sbox;
        return ((s[(w >>> 24) & 0xFF] & 0xFF) << 24) | ((s[(w >>> 16) & 0xFF] & 0xFF) << 16)
                | ((s[(w >>> 8) & 0xFF] & 0xFF) << 8) | (s[w & 0xFF] & 0xFF);
    }

    private static void addRoundKey(byte[] st, int at, int[] k, int from) {
        for (int c = 0; c < 4; c++) {
            st[at + c * 4] ^= k[from + c] >>> 24 & 0xFF;
            st[at + c * 4 + 1] ^= k[from + c] >>> 16 & 0xFF;
            st[at + c * 4 + 2] ^= k[from + c] >>> 8 & 0xFF;
            st[at + c * 4 + 3] ^= k[from + c] & 0xFF;
        }
    }

    /** `key` must hold 16 or 32 bytes. */
    // namespace
    public Aes(ByteList key) {
        int nk = key.size() / 4;
        if (key.size() != 16 && key.size() != 32) {
            throw new HwpException(ErrorCode.INVALID_ARGUMENT, "AES key size");
        }
        rounds = nk + 6;
        int total = 4 * (rounds + 1);
        for (int i = 0; i < nk; i++) {
            enc[i] = (key.get(4 * i) << 24) | (key.get(4 * i + 1) << 16) | (key.get(4 * i + 2) << 8)
                    | key.get(4 * i + 3);
        }
        int rcon = 1;
        for (int i = nk; i < total; i++) {
            int t = enc[i - 1];
            if (i % nk == 0) {
                t = subWord((t << 8) | (t >>> 24)) ^ (rcon << 24);
                rcon = xtime(rcon);
            } else if (nk > 6 && i % nk == 4) {
                t = subWord(t);
            }
            enc[i] = enc[i - nk] ^ t;
        }
        // The decryption schedule is the encryption schedule in reverse round order.
        for (int r = 0; r <= rounds; r++) {
            for (int c = 0; c < 4; c++) {
                dec[r * 4 + c] = enc[(rounds - r) * 4 + c];
            }
        }
    }

    /** Encrypts or decrypts 16 bytes in place at `block[offset]`. */
    public void encryptBlock(byte[] st, int at) {
        Tables t = tables();
        // Columns as big-endian words; each round is four table lookups per column.
        int[] c = new int[4];
        for (int i = 0; i < 4; i++) {
            c[i] = (((st[at + i * 4] & 0xFF) << 24) | ((st[at + i * 4 + 1] & 0xFF) << 16)
                    | ((st[at + i * 4 + 2] & 0xFF) << 8) | (st[at + i * 4 + 3] & 0xFF)) ^ enc[i];
        }
        for (int round = 1; round < rounds; round++) {
            int[] n = new int[4];
            for (int i = 0; i < 4; i++) {
                n[i] = t.te[0][c[i] >>> 24] ^ t.te[1][(c[(i + 1) & 3] >>> 16) & 0xFF] ^ t.te[2][(c[(i
                        + 2) & 3] >>> 8) & 0xFF] ^ t.te[3][c[(i + 3) & 3] & 0xFF] ^ enc[round * 4 + i];
            }
            for (int i = 0; i < 4; i++) {
                c[i] = n[i];
            }
        }
        byte[] s = t.sbox;
        for (int i = 0; i < 4; i++) {
            int k = enc[rounds * 4 + i];
            st[at + i * 4] = (byte) (((s[c[i] >>> 24] & 0xFF) ^ (k >>> 24)));
            st[at + i * 4 + 1] = (byte) (((s[(c[(i + 1) & 3] >>> 16) & 0xFF] & 0xFF) ^ (k >>> 16)));
            st[at + i * 4 + 2] = (byte) (((s[(c[(i + 2) & 3] >>> 8) & 0xFF] & 0xFF) ^ (k >>> 8)));
            st[at + i * 4 + 3] = (byte) (((s[c[(i + 3) & 3] & 0xFF] & 0xFF) ^ k));
        }
    }

    public void decryptBlock(byte[] st, int at) {
        byte[] inv = tables().inv;
        addRoundKey(st, at, dec, 0);
        for (int round = 1; round <= rounds; round++) {
            byte[] t = new byte[16];
            // InvShiftRows + InvSubBytes
            for (int c = 0; c < 4; c++) {
                for (int r = 0; r < 4; r++) {
                    t[(c + r) % 4 * 4 + r] = (byte) (inv[st[at + c * 4 + r] & 0xFF]);
                }
            }
            for (int i = 0; i < 16; i++) {
                st[at + i] = (byte) t[i];
            }
            addRoundKey(st, at, dec, round * 4);
            if (round != rounds) {
                for (int c = 0; c < 4; c++) {
                    int a0 = st[at + c * 4] & 0xFF;
                    int a1 = st[at + c * 4 + 1] & 0xFF;
                    int a2 = st[at + c * 4 + 2] & 0xFF;
                    int a3 = st[at + c * 4 + 3] & 0xFF;
                    st[at + c * 4] = (byte) ((mul(a0, 14) ^ mul(a1, 11) ^ mul(a2, 13) ^ mul(a3, 9)));
                    st[at + c * 4 + 1] = (byte) ((mul(a0, 9) ^ mul(a1, 14) ^ mul(a2, 11) ^ mul(a3, 13)));
                    st[at + c * 4 + 2] = (byte) ((mul(a0, 13) ^ mul(a1, 9) ^ mul(a2, 14) ^ mul(a3, 11)));
                    st[at + c * 4 + 3] = (byte) ((mul(a0, 11) ^ mul(a1, 13) ^ mul(a2, 9) ^ mul(a3, 14)));
                }
            }
        }
    }

    /** ECB decryption; a trailing partial block is zero padded, as Hancom writes it. */
    public static ByteList decryptEcb(ByteList key, ByteList data, int offset) {
        Aes aes = new Aes(key);
        int n = offset < data.size() ? data.size() - offset : 0;
        ByteList out = new ByteList((n + 15) / 16 * 16, 0);
        for (int i = 0; i < n; i++) {
            out.set(i, data.get(offset + i));
        }
        for (int i = 0; i < out.size(); i += 16) {
            aes.decryptBlock(out.a, i);
        }
        return out;
    }

    /** CBC decryption without padding removal. `data.size()` must be a multiple of 16. */
    public static ByteList decryptCbc(ByteList key, ByteList iv, ByteList data) {
        if (iv.size() != 16 || data.size() % 16 != 0) {
            throw new HwpException(ErrorCode.CORRUPT_FILE, "AES-CBC data size");
        }
        Aes aes = new Aes(key);
        ByteList out = data.copy();
        byte[] prev = new byte[16];
        for (int i = 0; i < 16; i++) {
            prev[i] = (byte) iv.get(i);
        }
        for (int i = 0; i < out.size(); i += 16) {
            byte[] cur = new byte[16];
            for (int j = 0; j < 16; j++) {
                cur[j] = (byte) out.get(i + j);
            }
            aes.decryptBlock(out.a, i);
            for (int j = 0; j < 16; j++) {
                out.a[i + j] ^= prev[j] & 0xFF;
                prev[j] = (byte) cur[j];
            }
        }
        return out;
    }
}
