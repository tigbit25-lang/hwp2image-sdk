// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.hwp3;

import hwpimg.io.Cp949;
import hwpimg.util.ByteList;

/**
 * [한글] 조합형 한글 코드를 유니코드로 바꾼다.
 *
 * HWP 3.x stores text as 16-bit "hchar" codes: KSSM johab (상용조합형) Hangul with the
 * top bit set, johab-coded symbols and hanja (converted to KS X 1001 and decoded with
 * the CP949 table), and Hancom's private 0x0080-0x7FFF area for symbols and hanja laid
 * out by KS X 1001 rows.
 */
public final class Johab {
    // Index tables of the 5-bit johab fields (-1 = filler or invalid).
    private static final int[] CHO = {(byte) -1, (byte) -1, (byte) 0, (byte) 1, (byte) 2, (byte) 3, (byte) 4,
            (byte) 5, (byte) 6, (byte) 7, (byte) 8, (byte) 9, (byte) 10, (byte) 11, (byte) 12, (byte) 13, (byte) 14,
            (byte) 15, (byte) 16, (byte) 17, (byte) 18, (byte) -1, (byte) -1, (byte) -1, (byte) -1, (byte) -1,
            (byte) -1, (byte) -1, (byte) -1, (byte) -1, (byte) -1, (byte) -1};
    private static final int[] JUNG = {(byte) -1, (byte) -1, (byte) -1, (byte) 0, (byte) 1, (byte) 2, (byte) 3,
            (byte) 4, (byte) -1, (byte) -1, (byte) 5, (byte) 6, (byte) 7, (byte) 8, (byte) 9, (byte) 10, (byte) -1,
            (byte) -1, (byte) 11, (byte) 12, (byte) 13, (byte) 14, (byte) 15, (byte) 16, (byte) -1, (byte) -1,
            (byte) 17, (byte) 18, (byte) 19, (byte) 20, (byte) -1, (byte) -1};
    private static final int[] JONG = {(byte) -1, (byte) 0, (byte) 1, (byte) 2, (byte) 3, (byte) 4, (byte) 5,
            (byte) 6, (byte) 7, (byte) 8, (byte) 9, (byte) 10, (byte) 11, (byte) 12, (byte) 13, (byte) 14, (byte) 15,
            (byte) 16, (byte) -1, (byte) 17, (byte) 18, (byte) 19, (byte) 20, (byte) 21, (byte) 22, (byte) 23,
            (byte) 24, (byte) 25, (byte) 26, (byte) 27, (byte) -1, (byte) -1};

    // Box-drawing pieces for Hancom's line characters 0x3013-0x305F: seven sets of eleven in
    // the order ┌ ┬ ┐ ├ ┼ ┤ └ ┴ ┘ ─ │ (thin, heavy, double; the rest drawn thin).
    private static final String LINE_THIN = "┌┬┐├┼┤└┴┘─│";
    private static final String LINE_HEAVY = "┏┳┓┣╋┫┗┻┛━┃";
    private static final String LINE_DOUBLE = "╔╦╗╠╬╣╚╩╝═║";

    // Private codes confirmed against Hancom's own conversions of the same documents.
    private static final Pair[] PRIVATE = {new Pair(0x0081 & 0xFFFF, 0x201C & 0xFFFF),
            new Pair(0x0082 & 0xFFFF, 0x201D & 0xFFFF), new Pair(0x0083 & 0xFFFF, 0x2018 & 0xFFFF),
            new Pair(0x0084 & 0xFFFF, 0x2019 & 0xFFFF), new Pair(0x0480 & 0xFFFF, 0x02D0 & 0xFFFF),
            new Pair(0x048A & 0xFFFF, 0x02DA & 0xFFFF), new Pair(0x1F2E & 0xFFFF, 0x306E & 0xFFFF),
            new Pair(0x2010 & 0xFFFF, 0x2010 & 0xFFFF), new Pair(0x2013 & 0xFFFF, 0x2013 & 0xFFFF),
            new Pair(0x2014 & 0xFFFF, 0x2014 & 0xFFFF), new Pair(0x2015 & 0xFFFF, 0x2015 & 0xFFFF),
            new Pair(0x2022 & 0xFFFF, 0x2022 & 0xFFFF), new Pair(0x2024 & 0xFFFF, 0x30FB & 0xFFFF),
            new Pair(0x203B & 0xFFFF, 0x203B & 0xFFFF), new Pair(0x2051 & 0xFFFF, 0x00B1 & 0xFFFF),
            new Pair(0x2053 & 0xFFFF, 0x00D7 & 0xFFFF), new Pair(0x2058 & 0xFFFF, 0x25B3 & 0xFFFF),
            new Pair(0x205A & 0xFFFF, 0x25CB & 0xFFFF), new Pair(0x2103 & 0xFFFF, 0x2103 & 0xFFFF),
            new Pair(0x2113 & 0xFFFF, 0x2113 & 0xFFFF), new Pair(0x2190 & 0xFFFF, 0x2190 & 0xFFFF),
            new Pair(0x2191 & 0xFFFF, 0x2191 & 0xFFFF), new Pair(0x2192 & 0xFFFF, 0x2192 & 0xFFFF),
            new Pair(0x2193 & 0xFFFF, 0x2193 & 0xFFFF), new Pair(0x21B3 & 0xFFFF, 0x21B3 & 0xFFFF),
            new Pair(0x2219 & 0xFFFF, 0x2219 & 0xFFFF), new Pair(0x2223 & 0xFFFF, 0x2223 & 0xFFFF),
            new Pair(0x223C & 0xFFFF, 0x223C & 0xFFFF), new Pair(0x22C5 & 0xFFFF, 0x22C5 & 0xFFFF),
            new Pair(0x2BCE & 0xFFFF, 0x0000 & 0xFFFF), new Pair(0x2C21 & 0xFFFF, 0x24D0 & 0xFFFF),
            new Pair(0x2C22 & 0xFFFF, 0x24D1 & 0xFFFF), new Pair(0x2C23 & 0xFFFF, 0x24D2 & 0xFFFF),
            new Pair(0x2C24 & 0xFFFF, 0x24D3 & 0xFFFF), new Pair(0x2C25 & 0xFFFF, 0x24D4 & 0xFFFF),
            new Pair(0x2C26 & 0xFFFF, 0x24D5 & 0xFFFF), new Pair(0x2C40 & 0xFFFF, 0x3260 & 0xFFFF),
            new Pair(0x2C41 & 0xFFFF, 0x3261 & 0xFFFF), new Pair(0x2C42 & 0xFFFF, 0x3262 & 0xFFFF),
            new Pair(0x2E00 & 0xFFFF, 0x24EA & 0xFFFF), new Pair(0x2E01 & 0xFFFF, 0x2460 & 0xFFFF),
            new Pair(0x2E02 & 0xFFFF, 0x2461 & 0xFFFF), new Pair(0x2E03 & 0xFFFF, 0x2462 & 0xFFFF),
            new Pair(0x2E04 & 0xFFFF, 0x2463 & 0xFFFF), new Pair(0x2E05 & 0xFFFF, 0x2464 & 0xFFFF),
            new Pair(0x2E06 & 0xFFFF, 0x2465 & 0xFFFF), new Pair(0x2E07 & 0xFFFF, 0x2466 & 0xFFFF),
            new Pair(0x2E0A & 0xFFFF, 0x2460 & 0xFFFF), new Pair(0x2E0B & 0xFFFF, 0x2461 & 0xFFFF),
            new Pair(0x2E0D & 0xFFFF, 0x2463 & 0xFFFF), new Pair(0x2E0E & 0xFFFF, 0x2464 & 0xFFFF),
            new Pair(0x2E0F & 0xFFFF, 0x2465 & 0xFFFF), new Pair(0x2E10 & 0xFFFF, 0x2466 & 0xFFFF),
            new Pair(0x2E11 & 0xFFFF, 0x2467 & 0xFFFF), new Pair(0x2E12 & 0xFFFF, 0x2468 & 0xFFFF),
            new Pair(0x2F00 & 0xFFFF, 0x25A1 & 0xFFFF), new Pair(0x2F06 & 0xFFFF, 0x25A0 & 0xFFFF),
            new Pair(0x2F08 & 0xFFFF, 0x25AA & 0xFFFF), new Pair(0x2F11 & 0xFFFF, 0x25E6 & 0xFFFF),
            new Pair(0x2F14 & 0xFFFF, 0x25E6 & 0xFFFF), new Pair(0x2F17 & 0xFFFF, 0x2022 & 0xFFFF),
            new Pair(0x2F66 & 0xFFFF, 0x25B6 & 0xFFFF), new Pair(0x2F67 & 0xFFFF, 0x25B8 & 0xFFFF),
            new Pair(0x3048 & 0xFFFF, 0x2550 & 0xFFFF), new Pair(0x3062 & 0xFFFF, 0x201C & 0xFFFF),
            new Pair(0x3063 & 0xFFFF, 0x201D & 0xFFFF), new Pair(0x3066 & 0xFFFF, 0x2027 & 0xFFFF),
            new Pair(0x3067 & 0xFFFF, 0x2018 & 0xFFFF), new Pair(0x3068 & 0xFFFF, 0x2019 & 0xFFFF),
            new Pair(0x309B & 0xFFFF, 0xFF62 & 0xFFFF), new Pair(0x309D & 0xFFFF, 0xFF63 & 0xFFFF),
            new Pair(0x30BB & 0xFFFF, 0x300E & 0xFFFF), new Pair(0x30BD & 0xFFFF, 0x300F & 0xFFFF),
            new Pair(0x3151 & 0xFFFF, 0x2027 & 0xFFFF), new Pair(0x3157 & 0xFFFF, 0x2027 & 0xFFFF),
            new Pair(0x32B0 & 0xFFFF, 0xFF70 & 0xFFFF), new Pair(0x3366 & 0xFFFF, 0x25A1 & 0xFFFF),
            new Pair(0x3404 & 0xFFFF, 0x2024 & 0xFFFF), new Pair(0x37ED & 0xFFFF, 0x2550 & 0xFFFF)};

    private static final String CHO_COMPAT = "ㄱㄲㄴㄷㄸㄹㅁㅂㅃㅅㅆㅇㅈㅉㅊㅋㅌㅍㅎ";
    private static final String COMPANY = "한글과컴퓨터";

    private static class Pair {
        public int code;
        public int unicode;

        public Pair() {}

        public Pair(int code, int unicode) {
            this.code = code;
            this.unicode = unicode;
        }
    }

    /** Hancom shows a few KS X 1001 codes with different Unicode characters. */
    private static char hancomVariant(char c) {
        if (c == 0x223C) return (char) 0xFF5E; // ∼ -> ～
        if (c == 0x2299) return (char) 0x25C9; // ⊙ -> ◉
        return c;
    }

    private static char ksc(int row, int cell) {
        if (row < 0xA1 || row > 0xFE || cell < 0xA1 || cell > 0xFE) return (char) 0;
        char c = Cp949.map(row, cell);
        return (char) (c == 0 ? 0 : hancomVariant(c));
    }

    /** Johab double-byte symbol (lead 0xD9-0xDE) or hanja (0xE0-0xF9) to KS X 1001. */
    private static char johabSymbol(int ch) {
        int lead = (ch >> 8) & 0xFF;
        int trail = ch & 0xFF;
        int row = 0;
        if (lead >= 0xD9 && lead <= 0xDE) {
            row = (lead - 0xD9) * 2 + 0x21;
        } else if (lead >= 0xE0 && lead <= 0xF9) {
            row = (lead - 0xE0) * 2 + 0x4A;
        } else {
            return (char) 0;
        }
        int col = 0;
        if (trail >= 0x31 && trail <= 0x7E) {
            col = trail - 0x31 + 0x21;
        } else if (trail >= 0x91 && trail <= 0xA0) {
            col = trail - 0x91 + 0x6F;
        } else if (trail >= 0xA1 && trail <= 0xFE) {
            row++;
            col = trail - 0xA1 + 0x21;
        } else {
            return (char) 0;
        }
        return ksc(row + 0x80, col + 0x80);
    }

    /**
     * Appends the UTF-16 text of one hchar to `out`. Returns false (and appends nothing)
     * for codes with no known mapping. Syllables with arae-a become old Hangul jamo.
     */
    // namespace
    public static boolean decode(int ch, StringBuilder out) {
        ch &= 0xFFFF;
        if (ch < 0x80) {
            out.append((char) ch);
            return true;
        }
        if (ch >= 0x8000) {
            int ci = (ch >> 10) & 0x1F;
            int vi = (ch >> 5) & 0x1F;
            int ti = ch & 0x1F;
            int cho = CHO[ci];
            int jong = JONG[ti];
            if (vi == 30 && jong >= 0 && (cho >= 0 || ci == 1)) {
                // Arae-a (old Hangul vowel): no precomposed syllable, so write conjoining jamo.
                if (cho >= 0) {
                    out.append((char) (0x1100 + cho));
                }
                out.append((char) 0x119E);
                if (jong > 0) {
                    out.append((char) (0x11A7 + jong));
                }
                return true;
            }
            int jung = JUNG[vi];
            if (cho >= 0 && jung >= 0 && jong >= 0) {
                out.append((char) (0xAC00 + (cho * 21 + jung) * 28 + jong));
                return true;
            }
            // Lone jamo (filler in two of the three fields) map to the compatibility jamo.
            if (cho < 0 || jung < 0) {
                if (cho >= 0 && ci >= 2 && vi == 2 && ti == 1) {
                    out.append(CHO_COMPAT.charAt(cho));
                    return true;
                }
                if (ci == 1 && jung >= 0 && ti == 1) {
                    out.append((char) (0x314F + jung));
                    return true;
                }
            }
            char c = johabSymbol(ch);
            if (c != 0) {
                out.append(c);
                return true;
            }
            return false;
        }
        // Hancom private area.
        if (ch >= 0x00A0 && ch <= 0x00FF) {
            out.append((char) ch); // Latin-1 stored as is
            return true;
        }
        if (ch >= 0x3590 && ch <= 0x3599) {
            out.append((char) (0x2160 + ch - 0x3590)); // Ⅰ..Ⅹ
            return true;
        }
        if (ch >= 0x36E7 && ch <= 0x36F0) {
            out.append((char) (0x2460 + ch - 0x36E7)); // ①..⑩
            return true;
        }
        if (ch >= 0x37C0 && ch <= 0x37C5) { // 한글과컴퓨터
            out.append(COMPANY.charAt(ch - 0x37C0));
            return true;
        }
        for (Pair p : PRIVATE) {
            if (p.code == ch) {
                if (p.unicode == 0) {
                    out.append("(인)"); // seal mark "(인)"
                } else {
                    out.append((char) p.unicode);
                }
                return true;
            }
        }
        if (ch >= 0x3013 && ch <= 0x305F) {
            int index = ch - 0x3013;
            int set = index / 11;
            String table = set == 1 ? LINE_HEAVY : set == 2 ? LINE_DOUBLE : LINE_THIN;
            out.append(table.charAt(index % 11));
            return true;
        }
        if (ch >= 0x3401) {
            // Symbols: KS X 1001 rows 0xA1-0xAC laid out 96 codes per row.
            int idx = ch - 0x3401;
            int row = 0xA1 + idx / 96;
            if (row <= 0xAC) {
                char c = ksc(row, 0xA1 + idx % 96);
                if (c != 0) {
                    out.append(c);
                    return true;
                }
            }
        }
        if (ch >= 0x4000) {
            // Hanja: KS X 1001 rows 0xCA-0xFD laid out 94 codes per row.
            int idx = ch - 0x4000;
            int row = 0xCA + idx / 94;
            if (row <= 0xFD) {
                char c = ksc(row, 0xA1 + idx % 94);
                if (c != 0) {
                    out.append(c);
                    return true;
                }
            }
        }
        return false;
    }

    /** kchar string: ASCII bytes and big-endian johab pairs, NUL terminated. */
    public static String decodeKchar(ByteList data, int from, int length) {
        StringBuilder out = new StringBuilder();
        for (int i = 0; i < length; i++) {
            int b = data.get(from + i);
            if (b == 0) break;
            if (b < 0x80) {
                out.append((char) b);
            } else if (i + 1 < length) {
                if (!decode((b << 8) | data.get(from + i + 1), out)) {
                    out.append('?');
                }
                i++;
            }
        }
        return out.toString();
    }

    /** hchar array (little-endian 16-bit codes), NUL terminated. */
    public static String decodeHchar(ByteList data, int from, int length) {
        StringBuilder out = new StringBuilder();
        for (int i = 0; i + 1 < length; i += 2) {
            int ch = data.get(from + i) | (data.get(from + i + 1) << 8);
            if (ch == 0) break;
            decode(ch, out);
        }
        return out.toString();
    }

    private Johab() {}
}
