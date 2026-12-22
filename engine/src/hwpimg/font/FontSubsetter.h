// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.font.FontSubsetter
//
// [한글] 벡터 PDF 에 넣을 글꼴에서 쓴 글자만 남긴다.
//
// Builds a stand-alone TrueType font holding only the outlines of the glyphs a
// document uses, for embedding in PDF output. Glyph numbers are kept (unused
// glyphs become empty), so a PDF can address glyphs by their original index.
// Written from the OpenType specification.
#pragma once

#include "hwpimg/font/TrueTypeFont.h"

#include <cstdint>
#include <set>
#include <vector>

namespace hwpimg {
namespace font {

class FontSubsetter {
public:
    /// Font file with the outlines of `glyphs` (and the glyphs composites use) plus glyph 0.
    static std::vector<uint8_t> subset(const TrueTypeFont& font, const std::set<int32_t>& glyphs);
};

} // namespace font
} // namespace hwpimg
