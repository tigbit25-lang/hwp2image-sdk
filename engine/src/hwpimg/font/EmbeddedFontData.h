// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.font.EmbeddedFontData (fonts stored as jar resources)
//
// Fonts compiled into the library. The implementation file is generated at
// build time by tools/fontembed from the files in fonts/ (raw DEFLATE data).
#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace hwpimg {
namespace font {

class EmbeddedFontData {
public:
    static int32_t count();
    /// File name without folder, e.g. "NanumGothic-Regular.ttf".
    static std::string name(int32_t index);
    /// Raw DEFLATE stream of the font file.
    static std::vector<uint8_t> compressed(int32_t index);
    /// Size of the font file after inflating.
    static int32_t originalSize(int32_t index);
};

} // namespace font
} // namespace hwpimg
