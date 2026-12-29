// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/font/FontSet.h"

#include "hwpimg/font/SymbolShapes.h"

namespace hwpimg {
namespace font {

namespace {
// Look-alike characters for symbols the bundled fonts lack: {missing, substitute}.
// [한글] 글꼴 묶음: 한 글자 모양에 쓸 글꼴을 우선순위대로 담고, 글자마다 그 글자를 가진 첫 글꼴을 쓴다.
// LOOK_ALIKES: 어떤 글꼴에도 없을 때 대신 쓸 비슷한 글자 (예: ✗ → ×).
const int32_t LOOK_ALIKES[][2] = {
    {0x2613, 0x00D7},  // SALTIRE -> MULTIPLICATION SIGN
    {0x2715, 0x00D7},  // MULTIPLICATION X
    {0x2716, 0x00D7},  // HEAVY MULTIPLICATION X
    {0x2717, 0x00D7},  // BALLOT X
    {0x2718, 0x00D7},  // HEAVY BALLOT X
    {0x2713, 0x221A},  // CHECK MARK -> SQUARE ROOT
    {0x2714, 0x221A},  // HEAVY CHECK MARK
    {0x2012, 0x2013},  // FIGURE DASH -> EN DASH
    {0x2E3A, 0x2014},  // TWO-EM DASH -> EM DASH
    {0x22C5, 0x00B7},  // DOT OPERATOR -> MIDDLE DOT
    {0x2219, 0x00B7},  // BULLET OPERATOR
    {0x2024, 0x00B7},  // ONE DOT LEADER (가운뎃점으로 씀) -> MIDDLE DOT
    // [한글] 한컴 2024 PDF 에서 가운뎃점과 같은 모양으로 그려지는 글자들.
    // Drawn like a middle dot in Hancom output.
    {0x0387, 0x00B7},  // GREEK ANO TELEIA
    {0x10101, 0x00B7}, // AEGEAN WORD SEPARATOR DOT
    {0xF85E, 0x00B7},  // Hancom private use: narrow middle dot
    {0x02BC, 0x2019},  // MODIFIER LETTER APOSTROPHE -> RIGHT SINGLE QUOTATION MARK
    {0x02BB, 0x2018},  // MODIFIER LETTER TURNED COMMA
    {0x02EE, 0x201D},  // MODIFIER LETTER DOUBLE APOSTROPHE
    {0x02DA, 0x00B0},  // RING ABOVE -> DEGREE SIGN
    {0x02DC, 0x007E},  // SMALL TILDE
    {0x2217, 0x002A},  // ASTERISK OPERATOR
    {0x2055, 0x002A},  // FLOWER PUNCTUATION MARK
    {0x27F7, 0x2194},  // LONG LEFT RIGHT ARROW
    {0x25BA, 0x25B6},  // BLACK RIGHT-POINTING POINTER
    {0x25C4, 0x25C0},  // BLACK LEFT-POINTING POINTER
    {0x2B58, 0x25A1},  // [한글] 한컴도 글꼴에 없는 글자로 보고 빈 네모를 그린다. HEAVY CIRCLE: Hancom draws a box
    {0x2772, 0x3014},  // LIGHT TORTOISE SHELL BRACKET ORNAMENTS -> TORTOISE SHELL BRACKETS
    {0x2773, 0x3015},
    // [한글] 한컴 사용자 영역의 원 숫자 0~9, 따옴표, 네모, 옛글자 "ᄒᆞᆫ".
    // Hancom private use: circled digits, quotation marks, a square, the old syllable of "Hangul".
    {0xF0288, 0x24EA},
    {0xF0289, 0x2460}, {0xF028A, 0x2461}, {0xF028B, 0x2462}, {0xF028C, 0x2463}, {0xF028D, 0x2464},
    {0xF028E, 0x2465}, {0xF028F, 0x2466}, {0xF0290, 0x2467}, {0xF0291, 0x2468},
    {0xF031C, 0x25A0},
    {0xF03FF, 0x25A1},
    {0xF0850, 0x2018}, {0xF0851, 0x2019}, {0xF0852, 0x201C}, {0xF0853, 0x201D},
    {0xF53A, 0xD754},
    // [한글] 한자 대체 글꼴에 없는 약자·간체·이체자는 같은 글자의 정자로 그린다.
    // Simplified and variant ideographs the fallback font lacks -> their standard forms.
    {0x5185, 0x5167}, {0x52A1, 0x52D9}, {0x55B6, 0x71DF}, {0x5897, 0x589E}, {0x5BFE, 0x5C0D},
    {0x5E81, 0x5EF3}, {0x67E5, 0x67FB}, {0x7E04, 0x7E69}, {0x8D38, 0x8CBF}, {0x9645, 0x969B},
    {0xF901, 0x66F4},
    {0x223C, 0x007E},  // TILDE OPERATOR -> TILDE
    {0x2218, 0x00B0},  // RING OPERATOR -> DEGREE SIGN
    {0x27E8, 0x3008},  // MATHEMATICAL ANGLE BRACKETS -> CJK ANGLE BRACKETS
    {0x27E9, 0x3009},
    {0x22F1, 0x2026},  // DOWN RIGHT DIAGONAL ELLIPSIS -> ELLIPSIS
    {0x274D, 0x25CB},  // SHADOWED WHITE CIRCLE -> WHITE CIRCLE
    {0x274F, 0x25A1},  // SHADOWED WHITE SQUARES -> WHITE SQUARE
    {0x2750, 0x25A1},
    {0x2751, 0x25A1},
    {0x2752, 0x25A1},
    {0x274E, 0x25A0},  // NEGATIVE SQUARED CROSS / shadowed black square -> BLACK SQUARE
    {0x2756, 0x25C6},  // BLACK DIAMOND MINUS WHITE X -> BLACK DIAMOND
    {0x27A2, 0x25B6},  // arrowheads -> BLACK RIGHT-POINTING TRIANGLE
    {0x27A4, 0x25B6},
    {0x2610, 0x25A1},  // BALLOT BOX -> WHITE SQUARE
    {0x2611, 0x25A1},  // BALLOT BOX WITH CHECK -> WHITE SQUARE (the check is drawn over it)
    {0x2612, 0x25A1},  // BALLOT BOX WITH X -> WHITE SQUARE (the cross is drawn over it)
    {0x2794, 0x2192},  // dingbat right arrows -> RIGHTWARDS ARROW
    {0x2798, 0x2198},
    {0x2799, 0x2192},
    {0x279A, 0x2197},
    {0x279B, 0x2192},
    {0x279C, 0x27A1},  // heavy round-tipped arrow: a heavy arrow first
    {0x279D, 0x2192},
    {0x279E, 0x2192},
    {0x279F, 0x2192},
    {0x27A0, 0x2192},
    {0x27A1, 0x2192},
    {0x27A5, 0x21B3},
    {0x27A6, 0x21B1},
    {0x27A7, 0x25B6},
    {0x27A8, 0x2192},
    {0x27A9, 0x21E8},
    {0x27AA, 0x21E8},
    {0x27AB, 0x2192},
    {0x27AC, 0x2192},
    {0x27AD, 0x21E8},
    {0x27AE, 0x21E8},
    {0x27AF, 0x21E8},
    {0x27B1, 0x21E8},
    {0x27B2, 0x2192},
    {0x27B3, 0x2192},
    {0x27B5, 0x2192},
    {0x27B8, 0x2192},
    {0x27BA, 0x2192},
    {0x27BB, 0x2192},
    {0x27BC, 0x2192},
    {0x27BD, 0x2192},
    {0x27BE, 0x21E8},
    {0x2B05, 0x2190},  // heavy arrows -> arrows
    {0x2B06, 0x2191},
    {0x2B07, 0x2193},
    {0x2764, 0x2665},  // HEAVY BLACK HEART -> BLACK HEART SUIT
    {0x2765, 0x2665},  // ROTATED HEAVY BLACK HEART BULLET
    {0x2763, 0x2665},  // HEAVY HEART EXCLAMATION MARK ORNAMENT
    {0xF003B, 0x2B07},  // Hancom private use: heavy down arrow
    {0xF0854, 0x300E},  // [한글] 한컴 반각 겹낫표 (폭은 HancomMetrics::width). Hancom half-width white corner brackets
    {0xF0855, 0x300F},
    // [한글] 작은 검은 삼각형(▸ ◂ ▴ ▾)은 내장 글꼴에 없어서 큰 검은 삼각형으로 그린다 (표 속 글머리표).
    {0x25B8, 0x25B6},  // BLACK RIGHT-POINTING SMALL TRIANGLE -> BLACK RIGHT-POINTING TRIANGLE
    {0x2023, 0x25B6},  // TRIANGULAR BULLET
    {0x25C2, 0x25C0},  // BLACK LEFT-POINTING SMALL TRIANGLE
    {0x25B4, 0x25B2},  // BLACK UP-POINTING SMALL TRIANGLE
    {0x25BE, 0x25BC},  // BLACK DOWN-POINTING SMALL TRIANGLE
};

// [한글] 글자 모양 전체가 기준선 위 0.5em 보다 높이 있는지.
// Whether the whole outline lies more than half an em above the baseline.
bool raised(const TrueTypeFont& font, int32_t glyph) {
    raster::Path outline;
    font.appendOutline(glyph, outline);
    std::vector<double> b;
    return outline.bounds(b) && b[1] > font.unitsPerEm() * 0.5;
}
}

// [한글] Wingdings 배치(U+F0xx)의 기호를 비슷한 일반 유니코드 기호로. 대응이 없으면 0.
int32_t FontSet::symbolLookAlike(int32_t codePoint) {
    if (codePoint < 0xF000 || codePoint > 0xF0FF) return 0;
    switch (codePoint & 0xFF) {
        case 0x6C: return 0x25CF;  // black circle
        case 0x6D: return 0x274D;  // shadowed white circle (white circle when no font has it)
        case 0xA1: return 0x25CB;  // white circle
        case 0x6E: return 0x25A0;  // black square
        case 0x6F: case 0x70: case 0x71: case 0x72: case 0xA8: return 0x25A1;  // white square
        case 0x75: case 0x76: case 0x77: return 0x25C6;  // black diamond
        case 0x9E: return 0x00B7;  // middle dot
        case 0x9F: return 0x2022;  // bullet
        case 0xA7: return 0x25AA;  // small black square
        case 0xD8: case 0xE0: case 0xE8: return 0x25B6;  // arrow heads
        case 0xE7: return 0x2B05;  // heavy arrows: left, up, down (plain arrows when no font has them)
        case 0xE9: return 0x2B06;
        case 0xEA: return 0x2B07;
        case 0xEF: return 0x21E6;  // white arrows: left, right, up, down
        case 0xF0: return 0x21E8;
        case 0xF1: return 0x21E7;
        case 0xF2: return 0x21E9;
        case 0xFC: return 0x2713;  // check mark
        case 0xFD: return 0x2612;  // ballot box with x
        case 0xFE: return 0x2611;  // ballot box with check
        default: return 0;
    }
}

// [한글] 한컴 사용자 영역의 네모 친 품사 표시(명, 부, 관, 접, 형)가 나타내는 음절. 아니면 0.
// 한 자리 네모 숫자(U+F02B1~U+F02B9, 문단 앞 번호)도 같은 모양으로 그린다.
int32_t FontSet::boxedSyllable(int32_t codePoint) {
    if (codePoint >= 0xF02B1 && codePoint <= 0xF02B9) return '1' + (codePoint - 0xF02B1);  // boxed digit
    switch (codePoint) {
        case 0xF00C3: return 0xBA85;  // noun
        case 0xF00CC: return 0xBD80;  // adverb
        case 0xF00E4: return 0xC804;  // determiner
        case 0xF00E5: return 0xC811;  // affix
        case 0xF00F0: return 0xD615;  // adjective
        case 0xF00BD: return 0xB300;  // [한글] 대
        case 0xF00C1: return 0xB05D;  // 끝
        case 0xF00DA: return 0xC608;  // 예
        case 0xF00E1: return 0xC778;  // 인
        case 0xF02B0: return '0';
        case CIRCLED_WOO: return 0xC6B0;  // "u" in a circle (postcode mark)
        case SEAL_MARK: return 0xC778;  // "in" in a circle (seal mark)
        default: return 0;
    }
}

// [한글] 품사 표시를 직접 그려야 하는지 (글꼴에 그 글자가 없을 때).
bool FontSet::drawsBoxed(int32_t codePoint) const {
    return boxedSyllable(codePoint) != 0 && !hasGlyph(codePoint);
}

// [한글] 글꼴에 없는 기호를 도형으로 그려야 하는지.
bool FontSet::drawsShape(int32_t codePoint) const {
    return SymbolShapes::has(codePoint) && !hasGlyph(codePoint);
}

// [한글] 묶음의 어느 글꼴이든 그 글자를 가지고 있는지.
bool FontSet::hasGlyph(int32_t codePoint) const {
    for (const FontFace& f : faces_) {
        if (f.font().glyphIndex(codePoint) != 0) return true;
    }
    return false;
}

// [한글] 글꼴에 없는 ☑/☒ 를 빈 상자 + 표시로 그려야 할 때의 표시 종류 (1 체크, 2 X). 아니면 0.
int32_t FontSet::markOver(int32_t codePoint) const {
    // Ballot boxes the fonts lack are drawn as a white square: the mark inside goes over it.
    int32_t base = codePoint;
    if (codePoint >= 0xF000 && codePoint <= 0xF0FF) {
        if (hasGlyph(codePoint)) return 0;
        base = symbolLookAlike(codePoint);
    }
    // [한글] ❍ 가 글꼴에 없거나 ○ 와 같은 글리프로만 있으면 ○ 위에 그림자를 그린다 (3).
    // A shadowed white circle drawn as a white circle gets its shadow drawn (3).
    if (base == 0x274D) {
        int32_t g1 = 0, g2 = 0;
        int32_t f1 = find(0x274D, g1);
        int32_t f2 = find(0x25CB, g2);
        return f1 == f2 && g1 == g2 && g1 != 0 ? 3 : 0;
    }
    if (base != 0x2611 && base != 0x2612) return 0;
    if (hasGlyph(base)) return 0;
    return base == 0x2611 ? 1 : 2;
}

// [한글] 작은 검은 삼각형은 내장 글꼴에 없어 큰 삼각형의 폭을 쓰되, 모양은 한컴 2024 처럼 작게 도형으로 그린다.
int32_t FontSet::smallTriangle(int32_t codePoint) const {
    int32_t dir = codePoint == 0x25B8 || codePoint == 0x2023 ? 0 : codePoint == 0x25C2 ? 1 : codePoint == 0x25B4 ? 2 : codePoint == 0x25BE ? 3 : -1;
    if (dir < 0 || hasGlyph(codePoint)) return -1;
    return dir;
}

// [한글] 그 글자를 가진 첫 글꼴의 번호와 글리프. 없으면 비슷한 글자로 다시 찾고,
// 그래도 없으면 글리프 0(그리지 않음)과 글꼴 0.
int32_t FontSet::find(int32_t codePoint, int32_t& glyph) const {
    // [한글] U+2027 은 한컴에서 좁은 칸의 가운뎃점이다. 대체 글꼴의 1em 짜리 모양을 쓰면 다음 글자에 겹친다.
    // U+2027 is a middle dot in a narrow cell; the fallback font's one-em glyph would run into the next one.
    if (codePoint == 0x2027 && hasGlyph(0xB7)) return find(0xB7, glyph);
    for (size_t i = 0; i < faces_.size(); i++) {
        int32_t g = faces_[i].font().glyphIndex(codePoint);
        // [한글] 내장 명조의 전각 물결표는 글자 위쪽에 떠 있다. 한컴은 가운데 높이에 그리므로 '~' 모양을 쓴다.
        // The serif face's full-width tilde floats above the text; Hancom draws it at mid height, like '~'.
        if (g != 0 && codePoint == 0xFF5E && raised(faces_[i].font(), g)) return find(0x7E, glyph);
        if (g != 0) {
            glyph = g;
            return static_cast<int32_t>(i);
        }
    }
    for (const auto& pair : LOOK_ALIKES) {
        if (pair[0] == codePoint) return find(pair[1], glyph);
    }
    if (int32_t alike = symbolLookAlike(codePoint)) return find(alike, glyph);
    // [한글] 짝을 잃은 서로게이트는 한컴처럼 빈 네모로 그린다. A lone surrogate is a white square, as in Hancom.
    if (codePoint >= 0xD800 && codePoint <= 0xDFFF) return find(0x25A1, glyph);
    glyph = 0;
    return 0;
}

} // namespace font
} // namespace hwpimg
