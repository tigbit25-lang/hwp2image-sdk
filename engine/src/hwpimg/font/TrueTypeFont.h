// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.font.TrueTypeFont
//
// [한글] TrueType/OpenType 글꼴 읽기.
//
// Reader for TrueType outline fonts (.ttf) and collections (.ttc), written
// from the OpenType specification. Reads the tables needed for rendering:
// head, maxp, hhea, hmtx, OS/2, name, cmap (formats 4 and 12), loca and glyf
// (simple and composite glyphs). Hinting instructions are ignored. Fonts with
// CFF outlines (.otf) are rejected with ErrorCode::Unsupported.
#pragma once

#include "hwpimg/raster/Path.h"

#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace hwpimg {
namespace font {

class TrueTypeFont {
public:
    /// Number of faces in the file: 1 for .ttf, N for .ttc, 0 when not a TrueType font.
    static int32_t faceCount(const std::vector<uint8_t>& data);

    /// Parses face `faceIndex`. The buffer is shared, not copied.
    static std::shared_ptr<TrueTypeFont> load(const std::shared_ptr<const std::vector<uint8_t>>& data,
                                              int32_t faceIndex);

    /// Family names in every language the font lists (name IDs 1 and 16), e.g. "Batang" and "바탕".
    const std::vector<std::u16string>& familyNames() const { return familyNames_; }
    /// Full face names (name ID 4).
    const std::vector<std::u16string>& fullNames() const { return fullNames_; }

    bool isBold() const { return bold_; }
    bool isItalic() const { return italic_; }
    int32_t weightClass() const { return weightClass_; }

    int32_t unitsPerEm() const { return unitsPerEm_; }
    /// Typographic metrics in font units (descender is negative).
    int32_t ascender() const { return ascender_; }
    int32_t descender() const { return descender_; }
    int32_t lineGap() const { return lineGap_; }
    int32_t numGlyphs() const { return numGlyphs_; }

    /// Glyph for a Unicode code point, 0 (.notdef) when the font has none.
    int32_t glyphIndex(int32_t codePoint) const;
    bool hasGlyph(int32_t codePoint) const { return glyphIndex(codePoint) != 0; }
    /// Horizontal advance in font units.
    int32_t advanceWidth(int32_t glyph) const;

    /// Appends the glyph outline in font units (y axis up) to `out`.
    void appendOutline(int32_t glyph, raster::Path& out) const;

    // --- Raw access for embedding the font in PDF output ---
    /// The whole font file (all faces of a collection).
    const std::vector<uint8_t>& data() const { return *data_; }
    /// Offset of a table of this face in data(), -1 when absent.
    int64_t table(const char* tag, int64_t& length) const { return findTable(base_, tag, length); }
    /// Byte range of a glyph's outline in data(); false for an empty glyph.
    bool glyphBytes(int32_t glyph, int64_t& start, int64_t& end) const { return glyphRange(glyph, start, end); }
    /// Glyphs a composite glyph is built from (none for a simple glyph).
    void components(int32_t glyph, std::vector<int32_t>& out) const;
    /// OS/2 fsType embedding permissions (0 = installable).
    int32_t embeddingFlags() const { return fsType_; }

    /// Reads family (IDs 1, 16) and full (ID 4) names from a 'name' table at
    /// data[offset, offset + length). Shared with FontInfoReader.
    static void parseNames(const std::vector<uint8_t>& data, int64_t offset, int64_t length,
                           std::vector<std::u16string>& familyNames, std::vector<std::u16string>& fullNames);

private:
    TrueTypeFont() = default;

    int64_t findTable(int64_t fontOffset, const char* tag, int64_t& length) const;
    void selectCmap(int64_t offset, int64_t length);
    bool glyphRange(int32_t glyph, int64_t& start, int64_t& end) const;
    void appendGlyph(int32_t glyph, double a, double b, double c, double d, double e, double f,
                     int32_t depth, raster::Path& out) const;

    std::shared_ptr<const std::vector<uint8_t>> data_;
    int64_t base_ = 0;
    int32_t fsType_ = 0;
    std::vector<std::u16string> familyNames_;
    std::vector<std::u16string> fullNames_;
    bool bold_ = false;
    bool italic_ = false;
    int32_t weightClass_ = 400;
    int32_t unitsPerEm_ = 1000;
    int32_t ascender_ = 0;
    int32_t descender_ = 0;
    int32_t lineGap_ = 0;
    int32_t numGlyphs_ = 0;
    int32_t numHMetrics_ = 0;
    int32_t locaFormat_ = 0;
    int64_t hmtx_ = 0;
    int64_t loca_ = 0;
    int64_t locaLength_ = 0;
    int64_t glyf_ = 0;
    int64_t glyfLength_ = 0;
    int64_t cmap_ = -1;  // offset of the chosen cmap subtable
    int32_t cmapFormat_ = 0;
    bool symbolCmap_ = false;
};

} // namespace font
} // namespace hwpimg
