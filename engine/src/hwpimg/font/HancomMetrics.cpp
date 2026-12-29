// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.font.HancomMetrics
#include "hwpimg/font/HancomMetrics.h"

#include "hwpimg/font/HancomMetricsData.h"

namespace hwpimg {
namespace font {

namespace {

// [한글] 한컴 글자 폭 표: 한글 2024 가 쓰는 글꼴들의 글자 폭(1000 단위)을 담아, 내장 글꼴로 그려도 줄 나눔과 쪽 수가 한글과 같게 한다. 이름 비교용으로 공백을 없애고 소문자로.
std::u16string compact(const std::u16string& s) {
    std::u16string out;
    for (char16_t c : s) {
        if (c == u' ') continue;
        out.push_back(c >= u'A' && c <= u'Z' ? static_cast<char16_t>(c - u'A' + u'a') : c);
    }
    return out;
}

} // namespace

// [한글] 글꼴 이름(별칭 포함)으로 폭 표 번호. 굵게 표가 따로 있으면 그것을. 그 밖의 한글 글꼴은 공통 한글 표, 모르면 -1.
int32_t HancomMetrics::find(const std::u16string& face, bool bold) {
    if (face.empty()) return -1;
    std::u16string key = compact(face);
    for (int32_t i = 0; i < hancom_metrics::ALIAS_COUNT; ++i) {
        if (compact(hancom_metrics::ALIAS_FACES[i]) != key) continue;
        if (bold && hancom_metrics::ALIAS_BOLD[i] >= 0) return hancom_metrics::ALIAS_BOLD[i];
        return hancom_metrics::ALIAS_REGULAR[i];
    }
    // Other Korean faces: Hancom gives their spaces half an em.
    bool korean = false;
    for (char16_t c : face) korean = korean || (c >= 0xAC00 && c <= 0xD7A3);
    if (korean) {
        for (int32_t i = 0; i < hancom_metrics::ALIAS_COUNT; ++i) {
            if (std::u16string(hancom_metrics::ALIAS_FACES[i]) == u"#KR") return hancom_metrics::ALIAS_REGULAR[i];
        }
    }
    return -1;
}

// [한글] 옛 한컴 HFT 글꼴의 폭 표인지 (공백 폭을 한글 쪽으로 잡는 글꼴).
bool HancomMetrics::oldHancomFont(int32_t font) {
    return font >= 0 && font < hancom_metrics::FONT_COUNT &&
           std::u16string(hancom_metrics::FONT_NAMES[font]) == u"HFT";
}

namespace {
const int32_t HUMAN_MYEONGJO = 17;  // 폭 표(HancomMetricsData.h)에서 휴먼명조의 번호
}

// [한글] 글자 폭 (1000 단위). 표에 없으면 -1 (그때는 내장 글꼴 폭을 씀).
int32_t HancomMetrics::width(int32_t font, int32_t codePoint) {
    // [한글] 한컴 사용자 영역의 반각 겹낫표(『 』)는 글꼴과 관계없이 반 칸이다.
    // Hancom's private-use half-width white corner brackets take half an em.
    if (codePoint == 0xF0854 || codePoint == 0xF0855) return 500;
    // [한글] 한컴 사용자 영역의 따옴표: 홑따옴표는 한 칸, 겹따옴표는 반 칸.
    // Hancom's private-use quotation marks: single ones a full em, double ones half an em.
    if (codePoint == 0xF0850 || codePoint == 0xF0851) return 1000;
    if (codePoint == 0xF0852 || codePoint == 0xF0853) return 500;
    if (font < 0 || font >= hancom_metrics::FONT_COUNT) return -1;
    // [한글] 옛 한컴 HFT 글꼴의 가운뎃점(U+00B7)은 표에 없어 내장 글꼴의 좁은 폭(약 0.29 em)을 썼다. 한컴 2024
    // PDF에서 이 글꼴의 가운뎃점 폭은 0.45 em 이다 (자간을 뺀 글자 위치 간격으로 잼). 좁은 폭에서는 앞뒤 글자에
    // 붙어 낮은 해상도에서 점이 보이지 않았다.
    // The middle dot of the old HFT faces is 0.45 em wide in Hancom 2024 output.
    if (codePoint == 0xB7 && oldHancomFont(font)) return 450;
    // [한글] 곱하기·나누기 표(× ÷)는 옛 한컴 글꼴과 휴먼명조 글에서 0.62 em 이다 (한컴 2024 PDF에서 잼).
    // Multiplication and division signs are 0.62 em wide in the old faces and HumanMyeongjo.
    if ((codePoint == 0xD7 || codePoint == 0xF7) && (oldHancomFont(font) || font == HUMAN_MYEONGJO)) return 620;
    int32_t lo = hancom_metrics::OFFSETS[font];
    int32_t hi = hancom_metrics::OFFSETS[font + 1] - 1;
    while (lo <= hi) {
        int32_t mid = (lo + hi) / 2;
        int32_t c = hancom_metrics::CODE_POINTS[mid];
        if (c == codePoint) return hancom_metrics::WIDTHS[mid];
        if (c < codePoint) lo = mid + 1; else hi = mid - 1;
    }
    if (codePoint >= 0xAC00 && codePoint <= 0xD7A3 && hancom_metrics::HANGUL_WIDTH[font] > 0) {
        return hancom_metrics::HANGUL_WIDTH[font];
    }
    return -1;
}

} // namespace font
} // namespace hwpimg
