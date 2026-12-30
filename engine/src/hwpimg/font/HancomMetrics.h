// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.font.HancomMetrics
//
// [한글] 한컴오피스가 쓰는 글자 너비 표 (줄 나눔을 한컴과 맞추기 위해).
//
// Advance widths of the fonts Hancom Office lays documents out with. The
// embedded fallback fonts are narrower than these, so lines broken with them
// hold more text than Hancom's and page counts drift. Widths come from the
// generated table in HancomMetricsData.h.
#pragma once

#include <cstdint>
#include <string>

namespace hwpimg {
namespace font {

class HancomMetrics {
public:
    // Font index for an HWP face name, or -1 when the face is not known.
    static int32_t find(const std::u16string& face);
    // Advance of the code point in 1/1000 em, or -1 when the table has none.
    static int32_t width(int32_t font, int32_t codePoint);
    // Same for a face of a document: type 1 TrueType, 2 Hancom's own HFT, 0 unknown.
    static int32_t find(const std::u16string& face, int32_t type, const std::u16string& substitute);
    // Extra advance (1/1000 em) of a bold character.
    static int32_t boldExtra(int32_t font, int32_t codePoint);
    // [한글] 이름 그대로의 폭 표가 있는 글꼴인지 (한컴바탕으로 대신하는 글꼴과 옛 한컴 글꼴은 아님).
    // True for a face with a width table of its own, not one set in a stand-in.
    static bool ownWidths(const std::u16string& face, int32_t font);
    // True for the shared entry of Hancom's old HFT faces (한양신명조, 신명 계열 등).
    static bool oldHancomFont(int32_t font);
};

} // namespace font
} // namespace hwpimg
