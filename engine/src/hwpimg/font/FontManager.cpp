// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/font/FontManager.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/font/EmbeddedFonts.h"

#include <cstdlib>
#include "hwpimg/io/FileUtil.h"

namespace hwpimg {
namespace font {

namespace {

bool endsWithIgnoreCase(const std::string& s, const char* suffix) {
    std::string suf(suffix);
    if (s.size() < suf.size()) return false;
    for (size_t i = 0; i < suf.size(); i++) {
        char a = s[s.size() - suf.size() + i];
        if (a >= 'A' && a <= 'Z') a = static_cast<char>(a - 'A' + 'a');
        if (a != suf[i]) return false;
    }
    return true;
}

bool contains(const std::u16string& s, const char16_t* part) {
    return s.find(part) != std::u16string::npos;
}

// Keywords (normalized) that mark a sans-serif face. Everything else is drawn
// with the serif font, which matches the HWP default 함초롬바탕.
const char16_t* const SANS_KEYWORDS[] = {
    u"고딕", u"돋움", u"굴림", u"헤드라인", u"그래픽", u"샘물", u"엽서", u"둥근", u"맑은", u"제목",
    u"gothic", u"dotum", u"gulim", u"sans", u"arial", u"helvetica", u"verdana", u"tahoma",
    u"segoe", u"calibri", u"malgun", u"consolas", u"courier",
};

// Faces drawn with heavy strokes: the embedded bold font stands in for them.
const char16_t* const HEAVY_KEYWORDS[] = {
    u"헤드라인", u"견고딕", u"견명조", u"태고딕", u"굵은", u"black", u"heavy", u"extrabold", u"bold",
};

} // namespace

FontManager::FontManager() {}

bool FontManager::isHeavy(const std::u16string& faceName) {
    std::u16string n = normalize(faceName);
    for (const char16_t* k : HEAVY_KEYWORDS) {
        if (contains(n, k)) return true;
    }
    return false;
}

std::u16string FontManager::normalize(const std::u16string& name) {
    std::u16string out;
    out.reserve(name.size());
    for (char16_t c : name) {
        if (c == u' ' || c == u'\t' || c == 0x3000) continue;
        if (c >= u'A' && c <= u'Z') c = static_cast<char16_t>(c - u'A' + u'a');
        out.push_back(c);
    }
    return out;
}

int32_t FontManager::classify(const std::u16string& faceName) {
    std::u16string n = normalize(faceName);
    for (const char16_t* k : SANS_KEYWORDS) {
        if (contains(n, k)) return CLASS_SANS;
    }
    return CLASS_SERIF;
}

void FontManager::addFace(Entry entry, const std::vector<std::u16string>& familyNames,
                          const std::vector<std::u16string>& fullNames, bool bold, bool italic) {
    for (const std::u16string& n : familyNames) entry.names.push_back(normalize(n));
    for (const std::u16string& n : fullNames) entry.names.push_back(normalize(n));
    entry.bold = bold;
    entry.italic = italic;
    entry.id = nextId_++;
    entries_.push_back(std::move(entry));
    sets_.clear();
}

int32_t FontManager::addFontDirectory(const std::string& dir) {
    int32_t added = 0;
    for (const std::string& path : io::FileUtil::listFiles(dir)) {
        if (!endsWithIgnoreCase(path, ".ttf") && !endsWithIgnoreCase(path, ".ttc")) continue;
        try {
            // Only names and style are read here; the font is loaded when first used.
            for (const FontFaceInfo& info : FontInfoReader::read(path)) {
                Entry e;
                e.path = path;
                e.faceIndex = info.faceIndex;
                std::lock_guard<std::mutex> guard(lock_);
                addFace(std::move(e), info.familyNames, info.fullNames, info.bold, info.italic);
                added++;
            }
        } catch (const HwpException&) {
            // Unreadable file: skip.
        }
    }
    return added;
}

int32_t FontManager::addSystemFonts() {
    int32_t added = 0;
    const char* dirs[2][2] = {{"WINDIR", "\\Fonts"}, {"LOCALAPPDATA", "\\Microsoft\\Windows\\Fonts"}};
    for (const auto& d : dirs) {
        const char* base = std::getenv(d[0]);
        if (base == nullptr || base[0] == 0) continue;
        try {
            added += addFontDirectory(std::string(base) + d[1]);
        } catch (const HwpException&) {
            // Missing or unreadable folder: skip.
        }
    }
    return added;
}

int32_t FontManager::addFontData(const std::shared_ptr<const std::vector<uint8_t>>& data) {
    if (!data) throw HwpException(ErrorCode::InvalidArgument, "Font data is null");
    int32_t faces = TrueTypeFont::faceCount(*data);
    if (faces == 0) throw HwpException(ErrorCode::UnsupportedFormat, "Not a TrueType font");
    int32_t added = 0;
    for (int32_t i = 0; i < faces; i++) {
        std::shared_ptr<TrueTypeFont> parsed = TrueTypeFont::load(data, i);
        Entry e;
        e.data = data;
        e.faceIndex = i;
        e.font = parsed;
        std::lock_guard<std::mutex> guard(lock_);
        addFace(std::move(e), parsed->familyNames(), parsed->fullNames(), parsed->isBold(), parsed->isItalic());
        added++;
    }
    return added;
}

std::shared_ptr<TrueTypeFont> FontManager::loadEntry(Entry& entry) {
    if (entry.font) return entry.font;
    try {
        std::shared_ptr<const std::vector<uint8_t>> data = entry.data;
        if (!data) data = std::make_shared<std::vector<uint8_t>>(io::FileUtil::readAll(entry.path));
        entry.font = TrueTypeFont::load(data, entry.faceIndex);
    } catch (const HwpException&) {
        entry.names.clear();  // never match it again
    }
    return entry.font;
}

FontManager::Entry* FontManager::findAdded(const std::u16string& normalized, bool bold, bool italic) {
    Entry* best = nullptr;
    int32_t bestScore = -1;
    for (Entry& e : entries_) {
        bool match = false;
        for (const std::u16string& n : e.names) {
            if (n == normalized) {
                match = true;
                break;
            }
        }
        if (!match) continue;
        int32_t score = (e.bold == bold ? 2 : 0) + (e.italic == italic ? 1 : 0);
        if (score > bestScore) {
            bestScore = score;
            best = &e;
        }
    }
    return best;
}

std::shared_ptr<FontSet> FontManager::resolve(const std::u16string& faceName, bool bold, bool italic) {
    std::u16string normalized = normalize(faceName);
    std::u16string key = normalized + (bold ? u"|b" : u"|") + (italic ? u"i" : u"");
    std::lock_guard<std::mutex> guard(lock_);
    auto it = sets_.find(key);
    if (it != sets_.end()) return it->second;

    std::vector<FontFace> faces;
    Entry* added = normalized.empty() ? nullptr : findAdded(normalized, bold, italic);
    if (added != nullptr) {
        std::shared_ptr<TrueTypeFont> f = loadEntry(*added);
        if (f) faces.push_back(FontFace(f, added->id, bold && !f->isBold(), italic && !f->isItalic()));
    }

    bool sans = classify(faceName) == CLASS_SANS;
    // A heavy face (HY헤드라인M ...) uses the embedded bold font without faking more weight.
    bool heavy = !bold && isHeavy(faceName);
    if (heavy) bold = true;
    int32_t order[4];
    if (sans) {
        order[0] = bold ? EmbeddedFonts::SANS_BOLD : EmbeddedFonts::SANS_REGULAR;
        order[1] = bold ? EmbeddedFonts::SANS_REGULAR : EmbeddedFonts::SANS_BOLD;
        order[2] = bold ? EmbeddedFonts::SERIF_BOLD : EmbeddedFonts::SERIF_REGULAR;
    } else {
        order[0] = bold ? EmbeddedFonts::SERIF_BOLD : EmbeddedFonts::SERIF_REGULAR;
        order[1] = bold ? EmbeddedFonts::SERIF_REGULAR : EmbeddedFonts::SERIF_BOLD;
        order[2] = bold ? EmbeddedFonts::SANS_BOLD : EmbeddedFonts::SANS_REGULAR;
    }
    order[3] = EmbeddedFonts::FALLBACK;
    for (int32_t role : order) {
        std::shared_ptr<TrueTypeFont> f = EmbeddedFonts::get(role);
        if (!f) continue;
        faces.push_back(FontFace(f, embeddedId(role), bold && !heavy && !f->isBold(), italic && !f->isItalic()));
    }
    // Last resort: any added font, so text is never invisible when the library
    // was built without embedded fonts.
    if (faces.empty()) {
        for (Entry& e : entries_) {
            std::shared_ptr<TrueTypeFont> f = loadEntry(e);
            if (f) {
                faces.push_back(FontFace(f, e.id, bold && !f->isBold(), italic && !f->isItalic()));
                break;
            }
        }
    }
    if (faces.empty()) {
        throw HwpException(ErrorCode::Unsupported, "No fonts available: built without embedded fonts and no font folder set");
    }
    std::shared_ptr<FontSet> set = std::make_shared<FontSet>(std::move(faces));
    sets_[key] = set;
    return set;
}

} // namespace font
} // namespace hwpimg
