// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.font.FontSet
//
// [한글] 한 글꼴 이름에 대한 글꼴 묶음 (없는 글자는 다음 글꼴로).
//
// The font chosen for a face name and style, followed by fallback fonts that
// are tried, in order, for characters the first font does not have.
#pragma once

#include "hwpimg/font/FontFace.h"

#include <cstdint>
#include <vector>

namespace hwpimg {
namespace font {

class FontSet {
public:
    explicit FontSet(std::vector<FontFace> faces) : faces_(std::move(faces)) {}

    const std::vector<FontFace>& faces() const { return faces_; }
    const FontFace& primary() const { return faces_[0]; }

    /// Index into faces() of the first font with a glyph for `codePoint`
    /// (0 when none has one: the primary font's .notdef is drawn).
    /// `glyph` receives the glyph index.
    int32_t find(int32_t codePoint, int32_t& glyph) const;

    /// True when one of the fonts has its own glyph for `codePoint`.
    bool hasGlyph(int32_t codePoint) const;

    /// A ballot box drawn from a white square because no font has it: 1 when a check mark
    /// goes over the square, 2 when a cross does, else 0.
    int32_t markOver(int32_t codePoint) const;

    /// Unicode look-alike of a symbol-font character (Wingdings layout at U+F000-F0FF) used as
    /// a bullet, or 0 when it is not one of the common bullet shapes.
    static int32_t symbolLookAlike(int32_t codePoint);

    /// Hangul syllable shown inside a square for Hancom's boxed part-of-speech marks in the
    /// private use area (U+F00C3 and others), or 0 when `codePoint` is not one of them.
    static int32_t boxedSyllable(int32_t codePoint);
    /// [한글] 한컴 사용자 영역의 도장 표시. 한컴 2024는 원 안에 "인"을 그린다 (유니코드 ㊞ U+329E 는 한자 印 이다).
    /// Hancom's seal mark: the syllable "in" inside a circle.
    static constexpr int32_t SEAL_MARK = 0xF012B;
    /// [한글] 원 안에 "우"를 그리는 우편번호 표시. The postcode mark: the syllable "u" inside a circle.
    static constexpr int32_t CIRCLED_WOO = 0xF0095;
    /// [한글] 네모가 아니라 원 안에 그리는 표시인지. True for the marks drawn in a circle, not a square.
    static bool inCircle(int32_t codePoint) { return codePoint == SEAL_MARK || codePoint == CIRCLED_WOO; }

    /// [한글] 글꼴에 없어 SymbolShapes 의 도형으로 그릴 글자인지.
    /// True when `codePoint` is drawn as a shape because no font has it.
    bool drawsShape(int32_t codePoint) const;

    /// True when `codePoint` is drawn as a boxed syllable because no font has its glyph.
    bool drawsBoxed(int32_t codePoint) const;

    /// [한글] 글꼴에 없는 작은 검은 삼각형(▸ ◂ ▴ ▾)을 도형으로 그릴 때의 방향 (0 오른쪽, 1 왼쪽, 2 위, 3 아래).
    /// 그 밖에는 -1. Direction of a small black triangle drawn as a shape because no font has it.
    int32_t smallTriangle(int32_t codePoint) const;

private:
    std::vector<FontFace> faces_;
};

} // namespace font
} // namespace hwpimg
