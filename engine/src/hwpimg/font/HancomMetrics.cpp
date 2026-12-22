// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.font.HancomMetrics
#include "hwpimg/font/HancomMetrics.h"

#include "hwpimg/font/HancomMetricsData.h"

namespace hwpimg {
namespace font {

namespace {

std::u16string compact(const std::u16string& s) {
    std::u16string out;
    for (char16_t c : s) {
        if (c == u' ') continue;
        out.push_back(c >= u'A' && c <= u'Z' ? static_cast<char16_t>(c - u'A' + u'a') : c);
    }
    return out;
}

} // namespace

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

bool HancomMetrics::oldHancomFont(int32_t font) {
    return font >= 0 && font < hancom_metrics::FONT_COUNT &&
           std::u16string(hancom_metrics::FONT_NAMES[font]) == u"HFT";
}

int32_t HancomMetrics::width(int32_t font, int32_t codePoint) {
    if (font < 0 || font >= hancom_metrics::FONT_COUNT) return -1;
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
