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
    double scaleX = 1.0;         // 장평
    double spacing = 0;          // 자간, HWPUNIT added after each character
    double baselineShift = 0;    // HWPUNIT, positive moves the glyph down
    int32_t color = 0;           // ARGB
    bool underline = false;
    bool underlineAbove = false;
    int32_t underlineColor = 0;
    bool strike = false;
    int32_t strikeColor = 0;
    int32_t shadeColor = 0;      // ARGB, alpha 0 = none
    int32_t metrics = -1;        // HancomMetrics font index, -1 = use the font's own advances
};

} // namespace render
} // namespace hwpimg
