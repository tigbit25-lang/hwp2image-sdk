// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/font/FontSet.h"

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
        case SEAL_MARK: return 0xC778;  // "in" in a circle (seal mark)
        default: return 0;
    }
}

// [한글] 품사 표시를 직접 그려야 하는지 (글꼴에 그 글자가 없을 때).
bool FontSet::drawsBoxed(int32_t codePoint) const {
    return boxedSyllable(codePoint) != 0 && !hasGlyph(codePoint);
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
    for (size_t i = 0; i < faces_.size(); i++) {
        int32_t g = faces_[i].font().glyphIndex(codePoint);
        if (g != 0) {
            glyph = g;
            return static_cast<int32_t>(i);
        }
    }
    for (const auto& pair : LOOK_ALIKES) {
        if (pair[0] == codePoint) return find(pair[1], glyph);
    }
    if (int32_t alike = symbolLookAlike(codePoint)) return find(alike, glyph);
    glyph = 0;
    return 0;
}

} // namespace font
} // namespace hwpimg
