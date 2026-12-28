// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.font.EmbeddedFonts
//
// [한글] DLL 에 넣은 대체 글꼴.
//
// Process-wide, lazily inflated copies of the fonts built into the library.
// Shared by every document so the data is decompressed only once.
#pragma once

#include "hwpimg/font/TrueTypeFont.h"

#include <cstdint>
#include <memory>
#include <string>

namespace hwpimg {
namespace font {

class EmbeddedFonts {
public:
    static constexpr int32_t SERIF_REGULAR = 0;
    static constexpr int32_t SERIF_BOLD = 1;
    static constexpr int32_t SANS_REGULAR = 2;
    static constexpr int32_t SANS_BOLD = 3;
    static constexpr int32_t FALLBACK = 4;  // Hanja and symbols missing from the others
    // [한글] 배포할 수 없는 글꼴을 대신하는 비슷한 오픈소스 글꼴 (글자와 숫자만, 기호는 위의 글꼴에서 찾는다).
    // Open-source look-alikes of fonts that cannot be shipped (letters and digits only).
    static constexpr int32_t GOTHIC_REGULAR = 5;    // 돋움, 굴림, 중고딕 ...
    static constexpr int32_t GOTHIC_BOLD = 6;
    static constexpr int32_t HEADLINE = 7;          // HY헤드라인M, HY견고딕 ...
    static constexpr int32_t ARIAL_REGULAR = 8;     // the four Latin families: bold is regular + 1
    static constexpr int32_t ARIAL_BOLD = 9;
    static constexpr int32_t TIMES_REGULAR = 10;
    static constexpr int32_t TIMES_BOLD = 11;
    static constexpr int32_t CALIBRI_REGULAR = 12;
    static constexpr int32_t CALIBRI_BOLD = 13;
    static constexpr int32_t COURIER_REGULAR = 14;
    static constexpr int32_t COURIER_BOLD = 15;
    static constexpr int32_t ROLE_COUNT = 16;

    /// File name used for each role.
    static std::string fileName(int32_t role);

    /// True when the library was built with the font for `role` (it is not loaded to find out).
    static bool available(int32_t role);

    /// Whether the font for `role` is a bold one, without loading it.
    static bool isBold(int32_t role);

    /// The font for `role`, or null when the library was built without it.
    static std::shared_ptr<TrueTypeFont> get(int32_t role);
};

} // namespace font
} // namespace hwpimg
