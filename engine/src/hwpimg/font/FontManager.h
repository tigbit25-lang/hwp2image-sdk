// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.font.FontManager
//
// [한글] 글꼴 이름으로 설치된 글꼴이나 내장 글꼴을 찾는다.
//
// Chooses the font for a face name from the document. Fonts added from a
// folder or from memory win when their family name matches; otherwise the
// embedded fonts are used: Nanum Myeongjo for serif faces (바탕, 명조, 궁서,
// Times ...) and Nanum Gothic for sans faces (맑은 고딕, 함초롬돋움 ...). Faces with
// a closer open-source look-alike (돋움, 굴림, HY견고딕, Arial, Times New Roman ...)
// draw letters and digits with it first (see lookAlike).
// Every set ends with the embedded fallback font for Hanja and symbols.
#pragma once

#include "hwpimg/font/FontInfoReader.h"
#include "hwpimg/font/FontSet.h"
#include "hwpimg/font/GlyphCache.h"
#include "hwpimg/font/TrueTypeFont.h"

#include <cstdint>
#include <map>
#include <memory>
#include <mutex>
#include <string>
#include <vector>

namespace hwpimg {
namespace font {

class FontManager {
public:
    static constexpr int32_t CLASS_SERIF = 0;
    static constexpr int32_t CLASS_SANS = 1;

    FontManager();

    /// Indexes the .ttf/.ttc files in `dir` (not recursive). Returns the number of faces found.
    /// Files that cannot be read are skipped.
    int32_t addFontDirectory(const std::string& dir);

    /// Adds every face of a font file held in memory. Returns the number of faces added.
    int32_t addFontData(const std::shared_ptr<const std::vector<uint8_t>>& data);


    std::shared_ptr<FontSet> resolve(const std::u16string& faceName, bool bold, bool italic);

    GlyphCache& glyphCache() { return glyphCache_; }

    /// CLASS_SERIF or CLASS_SANS for a face name.
    static int32_t classify(const std::u16string& faceName);
    /// True for faces with heavy strokes (headline, black ...) that look bold without the bold attribute.
    static bool isHeavy(const std::u16string& faceName);
    /// Embedded look-alike (EmbeddedFonts role) for a face the SDK cannot ship, or -1 when the
    /// Nanum fonts are the closest match.
    static int32_t lookAlike(const std::u16string& faceName, bool bold);
    /// Lower-case ASCII letters and drop spaces, for name comparison.
    static std::u16string normalize(const std::u16string& name);

private:
    struct Entry {
        std::string path;                     // empty for memory fonts
        std::shared_ptr<const std::vector<uint8_t>> data;  // memory fonts
        int32_t faceIndex = 0;
        std::vector<std::u16string> names;    // normalized family and full names
        bool bold = false;
        bool italic = false;
        int32_t id = 0;
        std::shared_ptr<TrueTypeFont> font;   // loaded on first use
    };

    void addFace(Entry entry, const std::vector<std::u16string>& familyNames,
                 const std::vector<std::u16string>& fullNames, bool bold, bool italic);
    std::shared_ptr<TrueTypeFont> loadEntry(Entry& entry);
    Entry* findAdded(const std::u16string& normalized, bool bold, bool italic);
    static int32_t embeddedId(int32_t role) { return 1 + role; }

    std::mutex lock_;
    std::vector<Entry> entries_;
    std::map<std::u16string, std::shared_ptr<FontSet>> sets_;
    GlyphCache glyphCache_;
    int32_t nextId_ = 64;
};

} // namespace font
} // namespace hwpimg
