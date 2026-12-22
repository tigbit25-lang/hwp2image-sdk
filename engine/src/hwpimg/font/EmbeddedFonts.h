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
    static constexpr int32_t ROLE_COUNT = 5;

    /// File name used for each role.
    static std::string fileName(int32_t role);

    /// The font for `role`, or null when the library was built without it.
    static std::shared_ptr<TrueTypeFont> get(int32_t role);
};

} // namespace font
} // namespace hwpimg
