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

// [한글] 글꼴 관리: 글꼴 이름 → 글꼴 묶음(FontSet). 윈도우 글꼴은 쓰지 않고 내장 글꼴과 사용자가 추가한 글꼴만 쓴다.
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
// [한글] 이름에 이 낱말이 있으면 고딕(산세리프) 계열로 본다.
const char16_t* const SANS_KEYWORDS[] = {
    u"고딕", u"돋움", u"굴림", u"헤드라인", u"그래픽", u"샘물", u"엽서", u"둥근", u"맑은", u"제목",
    u"gothic", u"dotum", u"gulim", u"sans", u"arial", u"helvetica", u"verdana", u"tahoma",
    u"segoe", u"calibri", u"malgun", u"consolas", u"courier",
};

// Faces drawn with heavy strokes: the embedded bold font stands in for them.
// [한글] 이름에 이 낱말이 있으면 굵은 글꼴로 본다 (헤드라인 등).
const char16_t* const HEAVY_KEYWORDS[] = {
    u"헤드라인", u"견고딕", u"견명조", u"태고딕", u"굵은", u"black", u"heavy", u"extrabold", u"bold",
};

} // namespace

FontManager::FontManager() {}

// [한글] 굵은 계열 글꼴 이름인지.
bool FontManager::isHeavy(const std::u16string& faceName) {
    std::u16string n = normalize(faceName);
    for (const char16_t* k : HEAVY_KEYWORDS) {
        if (contains(n, k)) return true;
    }
    return false;
}

// [한글] 글꼴 이름 비교용: 공백 제거, 영문 소문자로.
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

// [한글] 글꼴 이름을 고딕(CLASS_SANS)/명조(CLASS_SERIF)로 나눈다. 모르는 이름은 명조.
int32_t FontManager::classify(const std::u16string& faceName) {
    std::u16string n = normalize(faceName);
    for (const char16_t* k : SANS_KEYWORDS) {
        if (contains(n, k)) return CLASS_SANS;
    }
    return CLASS_SERIF;
}

// [한글] 추가한 글꼴 하나를 계열 이름별로 등록한다.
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

// [한글] 폴더의 .ttf/.ttc 를 등록한다 (이름만 읽고 글꼴은 처음 쓸 때 읽음). 읽을 수 없는 파일은 건너뛴다. 등록한 글꼴 수를 돌려준다.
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

// [한글] 메모리의 글꼴 데이터를 등록한다. null 이면 InvalidArgument, 글꼴이 아니면 UnsupportedFormat.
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

// [한글] 등록된 글꼴을 처음 쓸 때 읽는다. 읽기에 실패하면 다시 찾히지 않게 이름을 지운다.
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

// [한글] 추가한 글꼴 중 이름이 같은 것을 찾는다. 굵게/기울임이 맞는 것을 우선한다.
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

// [한글] 글꼴 이름과 굵게/기울임으로 글꼴 묶음을 만든다 (캐시, 스레드 안전).
// 순서: 같은 이름의 추가 글꼴 → 내장 글꼴(이름이 고딕 계열이면 고딕 먼저, 아니면 명조 먼저) → 예비 글꼴.
// 글꼴에 굵게/기울임 모양이 없으면 가짜 굵게/기울임으로 그린다. 쓸 글꼴이 하나도 없으면 Unsupported.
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
