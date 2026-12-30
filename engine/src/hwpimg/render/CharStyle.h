// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.render.CharStyle
//
// [한글] 글자 모양을 그리기용으로 풀어 놓은 값.
//
// Resolved character formatting for one CharShape and language slot: the
// font set, size and spacing in HWPUNIT, and colours as ARGB.
#pragma once

#include "hwpimg/font/FontSet.h"

#include <cstdint>
#include <memory>

namespace hwpimg {
namespace render {

class CharStyle {
public:
    std::shared_ptr<font::FontSet> fonts;
    double size = 1000;          // HWPUNIT (= 1/100 pt)
    double lineSize = 1000;      // [한글] 상대 크기를 곱하기 전 크기. 줄 높이와 기준선은 이 크기로 잡힌다. Size before the relative size.
    double scaleX = 1.0;         // 장평
    double spacing = 0;          // 자간 비율 (글자 폭에 곱해 더함, -0.5..0.5)
    bool fontSpace = false;      // 글꼴에 어울리는 빈칸 (false 면 빈칸은 글자 크기의 절반 폭)
    double baselineShift = 0;    // HWPUNIT, positive moves the glyph down
    int32_t color = 0;           // ARGB
    bool underline = false;
    bool underlineAbove = false;
    int32_t underlineColor = 0;
    int32_t underlineShape = 1;  // Device::LINE_*, or 12 and 13 for one and two waves
    bool strike = false;
    int32_t strikeShape = 1;
    int32_t strikeColor = 0;
    int32_t outline = 0;         // 외곽선 종류: Device::LINE_*, 0 없음 (굵은 실선은 outlineThick)
    bool outlineThick = false;
    int32_t shadow = 0;          // 그림자: 0 없음, 1 비연속, 2 연속
    int32_t shadowColor = 0;
    double shadowX = 0;          // HWPUNIT, right and down
    double shadowY = 0;
    int32_t relief = 0;          // 1 양각, -1 음각
    int32_t shadeColor = 0;      // ARGB, alpha 0 = none
    int32_t emphasis = 0;        // 강조점 종류 (HWP 글자 모양 비트 21-24): 0 없음, 1 점, 2 고리, 3 ˇ, 4 물결, 5 옆점, 6 쌍점, ...
    double ascent = 0.86;        // [한글] 글꼴 어센트 (글자 크기 배수). '위쪽' 세로 정렬 문단에서 쓴다. Em ascent of the face.
    bool bold = false;
    // [한글] metrics 가 이 글꼴 자신의 폭 표인지. Whether metrics is the face's own table.
    bool ownWidths = false;
    int32_t metrics = -1;        // HancomMetrics font index, -1 = use the font's own advances
};

} // namespace render
} // namespace hwpimg
