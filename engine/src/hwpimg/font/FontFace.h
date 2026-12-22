// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.font.FontFace
//
// [한글] 글꼴 한 개 (글리프와 너비).
//
// A loaded font plus the synthetic styles to apply when the requested weight
// or slant is missing (for example bold Hanja drawn from a regular-only font).
#pragma once

#include "hwpimg/font/TrueTypeFont.h"

#include <cstdint>
#include <memory>

namespace hwpimg {
namespace font {

class FontFace {
public:
    FontFace(std::shared_ptr<TrueTypeFont> font, int32_t id, bool syntheticBold, bool syntheticItalic)
        : font_(std::move(font)), id_(id), syntheticBold_(syntheticBold), syntheticItalic_(syntheticItalic) {}

    const TrueTypeFont& font() const { return *font_; }
    /// Identifies the underlying font in glyph cache keys.
    int32_t id() const { return id_; }
    bool syntheticBold() const { return syntheticBold_; }
    bool syntheticItalic() const { return syntheticItalic_; }

private:
    std::shared_ptr<TrueTypeFont> font_;
    int32_t id_;
    bool syntheticBold_;
    bool syntheticItalic_;
};

} // namespace font
} // namespace hwpimg
