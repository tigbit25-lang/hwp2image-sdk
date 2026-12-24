// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/hwp3/Johab.h"

#include "hwpimg/io/Cp949.h"

namespace hwpimg {
namespace hwp3 {

namespace {

// Index tables of the 5-bit johab fields (-1 = filler or invalid).
// [한글] 조합형(상용 조합형, HWP 3.x hchar) → 유니코드. 2바이트: 1비트 표시 + 초성 5 + 중성 5 + 종성 5 비트.
// CHO/JUNG/JONG: 5비트 값 → 유니코드 자모 번호 (-1 은 채움/없음).
const int8_t CHO[32] = {-1, -1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16, 17, 18,
                        -1, -1, -1, -1, -1, -1, -1, -1, -1, -1, -1};
const int8_t JUNG[32] = {-1, -1, -1, 0, 1, 2, 3, 4, -1, -1, 5, 6, 7, 8, 9, 10,
                         -1, -1, 11, 12, 13, 14, 15, 16, -1, -1, 17, 18, 19, 20, -1, -1};
const int8_t JONG[32] = {-1, 0, 1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12, 13, 14, 15, 16,
                         -1, 17, 18, 19, 20, 21, 22, 23, 24, 25, 26, 27, -1, -1};

// Box-drawing pieces for Hancom's line characters 0x3013-0x305F: seven sets of eleven in
// the order ┌ ┬ ┐ ├ ┼ ┤ └ ┴ ┘ ─ │ (thin, heavy, double; the rest drawn thin).
// [한글] 괘선 문자 (가는/굵은/이중): 모서리, 가지, 가운데, 가로, 세로.
const char16_t LINE_THIN[11] = {0x250C, 0x252C, 0x2510, 0x251C, 0x253C, 0x2524, 0x2514, 0x2534, 0x2518, 0x2500, 0x2502};
const char16_t LINE_HEAVY[11] = {0x250F, 0x2533, 0x2513, 0x2523, 0x254B, 0x252B, 0x2517, 0x253B, 0x251B, 0x2501, 0x2503};
const char16_t LINE_DOUBLE[11] = {0x2554, 0x2566, 0x2557, 0x2560, 0x256C, 0x2563, 0x255A, 0x2569, 0x255D, 0x2550, 0x2551};

/// Hancom shows a few KS X 1001 codes with different Unicode characters.
// [한글] 한컴이 다른 모양으로 보여 주는 기호를 그 모양의 유니코드로.
char16_t hancomVariant(char16_t c) {
    if (c == 0x223C) return 0xFF5E;  // ∼ -> ～
    if (c == 0x2299) return 0x25C9;  // ⊙ -> ◉
    return c;
}

// [한글] KS X 1001 행·열 → 유니코드 (CP949 표 사용).
char16_t ksc(int32_t row, int32_t cell) {
    if (row < 0xA1 || row > 0xFE || cell < 0xA1 || cell > 0xFE) return 0;
    char16_t c = io::Cp949::map(row, cell);
    return c == 0 ? 0 : hancomVariant(c);
}

/// Johab double-byte symbol (lead 0xD9-0xDE) or hanja (0xE0-0xF9) to KS X 1001.
// [한글] 조합형 2바이트 기호(첫 바이트 0xD9~0xDE)나 한자(0xE0~0xF9)를 KS X 1001 위치로 옮겨 유니코드로.
char16_t johabSymbol(int32_t ch) {
    int32_t lead = (ch >> 8) & 0xFF;
    int32_t trail = ch & 0xFF;
    int32_t row;
    if (lead >= 0xD9 && lead <= 0xDE) row = (lead - 0xD9) * 2 + 0x21;
    else if (lead >= 0xE0 && lead <= 0xF9) row = (lead - 0xE0) * 2 + 0x4A;
    else return 0;
    int32_t col;
    if (trail >= 0x31 && trail <= 0x7E) col = trail - 0x31 + 0x21;
    else if (trail >= 0x91 && trail <= 0xA0) col = trail - 0x91 + 0x6F;
    else if (trail >= 0xA1 && trail <= 0xFE) {
        row++;
        col = trail - 0xA1 + 0x21;
    } else {
        return 0;
    }
    return ksc(row + 0x80, col + 0x80);
}

// [한글] 한컴 사용자 영역 글자 → 유니코드 대응.
struct Pair {
    uint16_t code;
    uint16_t unicode;
};

// Private codes confirmed against Hancom's own conversions of the same documents.
const Pair PRIVATE[] = {
    {0x0081, 0x201C}, {0x0082, 0x201D}, {0x0083, 0x2018}, {0x0084, 0x2019}, {0x0480, 0x02D0},
    {0x048A, 0x02DA}, {0x1F2E, 0x306E}, {0x2010, 0x2010}, {0x2013, 0x2013}, {0x2014, 0x2014},
    {0x2015, 0x2015}, {0x2022, 0x2022}, {0x2024, 0x30FB}, {0x203B, 0x203B}, {0x2051, 0x00B1},
    {0x2053, 0x00D7}, {0x2058, 0x25B3}, {0x205A, 0x25CB}, {0x2103, 0x2103}, {0x2113, 0x2113},
    {0x2190, 0x2190}, {0x2191, 0x2191}, {0x2192, 0x2192}, {0x2193, 0x2193}, {0x21B3, 0x21B3},
    {0x2219, 0x2219}, {0x2223, 0x2223}, {0x223C, 0x223C}, {0x22C5, 0x22C5},
    {0x2BCE, 0x0000}, {0x2C21, 0x24D0}, {0x2C22, 0x24D1}, {0x2C23, 0x24D2}, {0x2C24, 0x24D3},
    {0x2C25, 0x24D4}, {0x2C26, 0x24D5}, {0x2C40, 0x3260}, {0x2C41, 0x3261}, {0x2C42, 0x3262},
    {0x2E00, 0x24EA}, {0x2E01, 0x2460}, {0x2E02, 0x2461}, {0x2E03, 0x2462}, {0x2E04, 0x2463},
    {0x2E05, 0x2464}, {0x2E06, 0x2465}, {0x2E07, 0x2466}, {0x2E0A, 0x2460}, {0x2E0B, 0x2461},
    {0x2E0D, 0x2463}, {0x2E0E, 0x2464}, {0x2E0F, 0x2465}, {0x2E10, 0x2466}, {0x2E11, 0x2467},
    {0x2E12, 0x2468}, {0x2F00, 0x25A1}, {0x2F06, 0x25A0}, {0x2F08, 0x25AA}, {0x2F11, 0x25E6},
    {0x2F14, 0x25E6}, {0x2F17, 0x2022}, {0x2F66, 0x25B6}, {0x2F67, 0x25B8}, {0x3048, 0x2550},
    {0x3062, 0x201C}, {0x3063, 0x201D}, {0x3066, 0x2027}, {0x3067, 0x2018}, {0x3068, 0x2019},
    {0x309B, 0xFF62}, {0x309D, 0xFF63}, {0x30BB, 0x300E}, {0x30BD, 0x300F}, {0x3151, 0x2027},
    {0x3157, 0x2027}, {0x32B0, 0xFF70}, {0x3366, 0x25A1}, {0x3404, 0x2024}, {0x37ED, 0x2550},
};

} // namespace

// [한글] hchar 하나를 유니코드로 out 에 덧붙인다. ASCII, 완성형 음절(초·중·종성 조합 → U+AC00..),
// 자모 단독, 기호·한자, 한컴 사용자 영역을 처리한다. 알 수 없으면 false.
bool Johab::decode(int32_t ch, std::u16string& out) {
    ch &= 0xFFFF;
    if (ch < 0x80) {
        out.push_back(static_cast<char16_t>(ch));
        return true;
    }
    if (ch >= 0x8000) {
        int32_t ci = (ch >> 10) & 0x1F;
        int32_t vi = (ch >> 5) & 0x1F;
        int32_t ti = ch & 0x1F;
        int32_t cho = CHO[ci];
        int32_t jong = JONG[ti];
        if (vi == 30 && jong >= 0 && (cho >= 0 || ci == 1)) {
            // Arae-a (old Hangul vowel): no precomposed syllable, so write conjoining jamo.
            if (cho >= 0) out.push_back(static_cast<char16_t>(0x1100 + cho));
            out.push_back(0x119E);
            if (jong > 0) out.push_back(static_cast<char16_t>(0x11A7 + jong));
            return true;
        }
        int32_t jung = JUNG[vi];
        if (cho >= 0 && jung >= 0 && jong >= 0) {
            out.push_back(static_cast<char16_t>(0xAC00 + (cho * 21 + jung) * 28 + jong));
            return true;
        }
        // Lone jamo (filler in two of the three fields) map to the compatibility jamo.
        if (cho < 0 || jung < 0) {
            static const char16_t CHO_COMPAT[19] = {0x3131, 0x3132, 0x3134, 0x3137, 0x3138, 0x3139, 0x3141,
                                                    0x3142, 0x3143, 0x3145, 0x3146, 0x3147, 0x3148, 0x3149,
                                                    0x314A, 0x314B, 0x314C, 0x314D, 0x314E};
            if (cho >= 0 && ci >= 2 && vi == 2 && ti == 1) {
                out.push_back(CHO_COMPAT[cho]);
                return true;
            }
            if (ci == 1 && jung >= 0 && ti == 1) {
                out.push_back(static_cast<char16_t>(0x314F + jung));
                return true;
            }
        }
        char16_t c = johabSymbol(ch);
        if (c != 0) {
            out.push_back(c);
            return true;
        }
        return false;
    }
    // Hancom private area.
    if (ch >= 0x00A0 && ch <= 0x00FF) {
        out.push_back(static_cast<char16_t>(ch));  // Latin-1 stored as is
        return true;
    }
    if (ch >= 0x3590 && ch <= 0x3599) {
        out.push_back(static_cast<char16_t>(0x2160 + ch - 0x3590));  // Ⅰ..Ⅹ
        return true;
    }
    if (ch >= 0x36E7 && ch <= 0x36F0) {
        out.push_back(static_cast<char16_t>(0x2460 + ch - 0x36E7));  // ①..⑩
        return true;
    }
    if (ch >= 0x37C0 && ch <= 0x37C5) {
        static const char16_t COMPANY[6] = {0xD55C, 0xAE00, 0xACFC, 0xCEF4, 0xD4E8, 0xD130};  // 한글과컴퓨터
        out.push_back(COMPANY[ch - 0x37C0]);
        return true;
    }
    for (const Pair& p : PRIVATE) {
        if (p.code == ch) {
            if (p.unicode == 0) {
                out += u"(\uC778)";  // seal mark "(인)"
            } else {
                out.push_back(p.unicode);
            }
            return true;
        }
    }
    if (ch >= 0x3013 && ch <= 0x305F) {
        int32_t index = ch - 0x3013;
        int32_t set = index / 11;
        const char16_t* table = set == 1 ? LINE_HEAVY : (set == 2 ? LINE_DOUBLE : LINE_THIN);
        out.push_back(table[index % 11]);
        return true;
    }
    if (ch >= 0x3401) {
        // Symbols: KS X 1001 rows 0xA1-0xAC laid out 96 codes per row.
        int32_t idx = ch - 0x3401;
        int32_t row = 0xA1 + idx / 96;
        if (row <= 0xAC) {
            char16_t c = ksc(row, 0xA1 + idx % 96);
            if (c != 0) {
                out.push_back(c);
                return true;
            }
        }
    }
    if (ch >= 0x4000) {
        // Hanja: KS X 1001 rows 0xCA-0xFD laid out 94 codes per row.
        int32_t idx = ch - 0x4000;
        int32_t row = 0xCA + idx / 94;
        if (row <= 0xFD) {
            char16_t c = ksc(row, 0xA1 + idx % 94);
            if (c != 0) {
                out.push_back(c);
                return true;
            }
        }
    }
    return false;
}

// [한글] kchar 문자열 (ASCII 는 1바이트, 나머지는 빅엔디언 2바이트 조합형). NUL 에서 멈추고 모르는 글자는 '?'.
std::u16string Johab::decodeKchar(const uint8_t* data, size_t length) {
    std::u16string out;
    for (size_t i = 0; i < length; i++) {
        int32_t b = data[i];
        if (b == 0) break;
        if (b < 0x80) {
            out.push_back(static_cast<char16_t>(b));
        } else if (i + 1 < length) {
            if (!decode((b << 8) | data[i + 1], out)) out.push_back(u'?');
            i++;
        }
    }
    return out;
}

// [한글] hchar 문자열 (리틀엔디언 2바이트씩). 0 에서 멈춘다.
std::u16string Johab::decodeHchar(const uint8_t* data, size_t length) {
    std::u16string out;
    for (size_t i = 0; i + 1 < length; i += 2) {
        int32_t ch = data[i] | (data[i + 1] << 8);
        if (ch == 0) break;
        decode(ch, out);
    }
    return out;
}

} // namespace hwp3
} // namespace hwpimg
