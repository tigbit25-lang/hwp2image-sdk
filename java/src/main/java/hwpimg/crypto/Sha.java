// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.crypto;

import hwpimg.util.ByteList;

/**
 * [한글] SHA 해시.
 *
 * SHA-1 and SHA-256 (FIPS 180-4), HMAC (RFC 2104) and PBKDF2 (RFC 8018),
 * written from the specifications for the password key derivations.
 */
public final class Sha {
    private static final int[] K256 = {0x428a2f98, 0x71374491, 0xb5c0fbcf, 0xe9b5dba5, 0x3956c25b, 0x59f111f1,
            0x923f82a4, 0xab1c5ed5, 0xd807aa98, 0x12835b01, 0x243185be, 0x550c7dc3, 0x72be5d74, 0x80deb1fe,
            0x9bdc06a7, 0xc19bf174, 0xe49b69c1, 0xefbe4786, 0x0fc19dc6, 0x240ca1cc, 0x2de92c6f, 0x4a7484aa,
            0x5cb0a9dc, 0x76f988da, 0x983e5152, 0xa831c66d, 0xb00327c8, 0xbf597fc7, 0xc6e00bf3, 0xd5a79147,
            0x06ca6351, 0x14292967, 0x27b70a85, 0x2e1b2138, 0x4d2c6dfc, 0x53380d13, 0x650a7354, 0x766a0abb,
            0x81c2c92e, 0x92722c85, 0xa2bfe8a1, 0xa81a664b, 0xc24b8b70, 0xc76c51a3, 0xd192e819, 0xd6990624,
            0xf40e3585, 0x106aa070, 0x19a4c116, 0x1e376c08, 0x2748774c, 0x34b0bcb5, 0x391c0cb3, 0x4ed8aa4a,
            0x5b9cca4f, 0x682e6ff3, 0x748f82ee, 0x78a5636f, 0x84c87814, 0x8cc70208, 0x90befffa, 0xa4506ceb,
            0xbef9a3f7, 0xc67178f2};

    public static final class Algorithm {
        public static final int SHA1 = 0;
        public static final int SHA256 = 1;

        private Algorithm() {}
    }

    private static int rotl(int v, int s) { return (v << s) | (v >>> 32 - s); }
    private static int rotr(int v, int s) { return (v >>> s) | (v << (32 - s)); }

    /** Pads the message to 64-byte blocks with the 64-bit big-endian bit length. */
    private static ByteList pad(ByteList data) {
        ByteList m = data.copy();
        long bits = (long) data.size() * 8;
        m.add(0x80);
        while (m.size() % 64 != 56) {
            m.add(0);
        }
        for (int i = 7; i >= 0; i--) {
            m.add((int) (bits >>> i * 8) & 0xFF);
        }
        return m;
    }

    private static int be32(ByteList m, int at) {
        return (m.get(at) << 24) | (m.get(at + 1) << 16) | (m.get(at + 2) << 8) | m.get(at + 3);
    }

    private static ByteList words(int[] h, int n) {
        ByteList out = new ByteList();
        for (int i = 0; i < n; i++) {
            out.add(h[i] >>> 24 & 0xFF);
            out.add(h[i] >>> 16 & 0xFF);
            out.add(h[i] >>> 8 & 0xFF);
            out.add(h[i] & 0xFF);
        }
        return out;
    }

    // namespace
    public static ByteList sha1(ByteList data) {
        ByteList m = pad(data);
        int[] h = {0x67452301, 0xEFCDAB89, 0x98BADCFE, 0x10325476, 0xC3D2E1F0};
        int[] w = new int[80];
        for (int blk = 0; blk < m.size(); blk += 64) {
            for (int i = 0; i < 16; i++) {
                w[i] = be32(m, blk + i * 4);
            }
            for (int i = 16; i < 80; i++) {
                w[i] = rotl(w[i - 3] ^ w[i - 8] ^ w[i - 14] ^ w[i - 16], 1);
            }
            int a = h[0];
            int b = h[1];
            int c = h[2];
            int d = h[3];
            int e = h[4];
            for (int i = 0; i < 80; i++) {
                int f = 0;
                int k = 0;
                if (i < 20) {
                    f = (b & c) | (~b & d);
                    k = 0x5A827999;
                } else if (i < 40) {
                    f = b ^ c ^ d;
                    k = 0x6ED9EBA1;
                } else if (i < 60) {
                    f = (b & c) | (b & d) | (c & d);
                    k = 0x8F1BBCDC;
                } else {
                    f = b ^ c ^ d;
                    k = 0xCA62C1D6;
                }
                int t = rotl(a, 5) + f + e + k + w[i];
                e = d;
                d = c;
                c = rotl(b, 30);
                b = a;
                a = t;
            }
            h[0] += a;
            h[1] += b;
            h[2] += c;
            h[3] += d;
            h[4] += e;
        }
        return words(h, 5);
    }

    public static ByteList sha256(ByteList data) {
        ByteList m = pad(data);
        int[] h = {0x6a09e667, 0xbb67ae85, 0x3c6ef372, 0xa54ff53a, 0x510e527f, 0x9b05688c, 0x1f83d9ab, 0x5be0cd19};
        int[] w = new int[64];
        for (int blk = 0; blk < m.size(); blk += 64) {
            for (int i = 0; i < 16; i++) {
                w[i] = be32(m, blk + i * 4);
            }
            for (int i = 16; i < 64; i++) {
                int s0 = rotr(w[i - 15], 7) ^ rotr(w[i - 15], 18) ^ (w[i - 15] >>> 3);
                int s1 = rotr(w[i - 2], 17) ^ rotr(w[i - 2], 19) ^ (w[i - 2] >>> 10);
                w[i] = w[i - 16] + s0 + w[i - 7] + s1;
            }
            int a = h[0];
            int b = h[1];
            int c = h[2];
            int d = h[3];
            int e = h[4];
            int f = h[5];
            int g = h[6];
            int hh = h[7];
            for (int i = 0; i < 64; i++) {
                int s1 = rotr(e, 6) ^ rotr(e, 11) ^ rotr(e, 25);
                int ch = (e & f) ^ (~e & g);
                int t1 = hh + s1 + ch + K256[i] + w[i];
                int s0 = rotr(a, 2) ^ rotr(a, 13) ^ rotr(a, 22);
                int maj = (a & b) ^ (a & c) ^ (b & c);
                int t2 = s0 + maj;
                hh = g;
                g = f;
                f = e;
                e = d + t1;
                d = c;
                c = b;
                b = a;
                a = t1 + t2;
            }
            h[0] += a;
            h[1] += b;
            h[2] += c;
            h[3] += d;
            h[4] += e;
            h[5] += f;
            h[6] += g;
            h[7] += hh;
        }
        return words(h, 8);
    }

    public static ByteList digest(int alg, ByteList data) {
        return alg == Algorithm.SHA1 ? sha1(data) : sha256(data);
    }

    public static ByteList hmac(int alg, ByteList key, ByteList data) {
        ByteList k = key.size() > 64 ? digest(alg, key) : key.copy();
        k.resize(64, 0);
        ByteList inner = new ByteList(64);
        ByteList outer = new ByteList(64);
        for (int i = 0; i < 64; i++) {
            inner.set(i, (k.get(i) ^ 0x36) & 0xFF);
            outer.set(i, (k.get(i) ^ 0x5C) & 0xFF);
        }
        inner.addAll(data);
        ByteList ih = digest(alg, inner);
        outer.addAll(ih);
        return digest(alg, outer);
    }

    public static ByteList pbkdf2(int alg, ByteList password, ByteList salt, int iterations, int keyLength) {
        ByteList out = new ByteList();
        for (int block = 1; out.size() < keyLength; block++) {
            ByteList s = salt.copy();
            s.add(block >>> 24 & 0xFF);
            s.add(block >>> 16 & 0xFF);
            s.add(block >>> 8 & 0xFF);
            s.add(block & 0xFF);
            ByteList u = hmac(alg, password, s);
            ByteList t = u.copy();
            for (int i = 1; i < iterations; i++) {
                u = hmac(alg, password, u);
                for (int j = 0; j < t.size(); j++) {
                    t.a[j] ^= u.get(j);
                }
            }
            out.addAll(t);
        }
        out.resize(keyLength);
        return out;
    }

    private Sha() {}
}
