// Java mapping: hwpimg.font.FontSet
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

private:
    std::vector<FontFace> faces_;
};

} // namespace font
} // namespace hwpimg
