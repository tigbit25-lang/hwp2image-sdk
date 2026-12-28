// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.io;

import hwpimg.util.ByteList;

/**
 * [한글] CRC32/Adler32.
 */
public final class Checksum {
    private static final CrcTable CRC_TABLE = new CrcTable();

    private static class CrcTable {
        public long[] v = new long[256];

        public CrcTable() {
            for (int n = 0; n < 256; n++) {
                long c = n;
                for (int k = 0; k < 8; k++) {
                    c = (c & 1) != 0 ? 0xEDB88320L ^ (c >> 1) : c >> 1;
                }
                v[n] = c;
            }
        }
    }

    /** CRC-32 (ISO-HDLC, as used by PNG and ZIP). Pass the previous value to continue a running CRC. */
    public static long crc32(ByteList data, int offset, int length, long previous) {
        long c = previous ^ 0xFFFFFFFFL;
        long[] table = CRC_TABLE.v;
        byte[] bytes = data.a;
        for (int i = 0; i < length; i++) {
            c = table[(int) ((c ^ bytes[offset + i]) & 0xFF)] ^ (c >> 8);
        }
        return c ^ 0xFFFFFFFFL;
    }

    /** Adler-32 (zlib). */
    public static long adler32(ByteList data, int offset, int length) {
        byte[] bytes = data.a;
        long a = 1;
        long b = 0;
        int NMAX = 5552; // largest n such that sums fit before the modulo
        int i = 0;
        while (i < length) {
            int end = i + NMAX < length ? i + NMAX : length;
            // [한글] 16바이트씩 묶어 더한다: b 는 a 의 누적합이므로 묶음 안의 바이트마다 남은 개수만큼 곱해 더하면 같다.
            for (; i + 16 <= end; i += 16) {
                int sum = 0;
                int weighted = 0;
                for (int j = 0; j < 16; j++) {
                    int v = bytes[offset + i + j] & 0xFF;
                    sum += v;
                    weighted += (16 - j) * v;
                }
                b += 16 * a + weighted;
                a += sum;
            }
            for (; i < end; i++) {
                a += bytes[offset + i] & 0xFF;
                b += a;
            }
            a %= 65521;
            b %= 65521;
        }
        return (b << 16) | a;
    }

    private Checksum() {}
}
