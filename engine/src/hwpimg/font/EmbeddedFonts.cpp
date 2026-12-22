// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/font/EmbeddedFonts.h"

#include "hwpimg/font/EmbeddedFontData.h"
#include "hwpimg/io/Inflate.h"

#include <mutex>
#include <vector>

namespace hwpimg {
namespace font {

namespace {
std::mutex& loadLock() {
    static std::mutex m;
    return m;
}

std::vector<std::shared_ptr<TrueTypeFont>>& loaded() {
    static std::vector<std::shared_ptr<TrueTypeFont>> fonts(EmbeddedFonts::ROLE_COUNT);
    return fonts;
}

std::vector<bool>& attempted() {
    static std::vector<bool> flags(EmbeddedFonts::ROLE_COUNT, false);
    return flags;
}
} // namespace

std::string EmbeddedFonts::fileName(int32_t role) {
    switch (role) {
        case SERIF_REGULAR: return "NanumMyeongjo-Regular.ttf";
        case SERIF_BOLD: return "NanumMyeongjo-Bold.ttf";
        case SANS_REGULAR: return "NanumGothic-Regular.ttf";
        case SANS_BOLD: return "NanumGothic-Bold.ttf";
        case FALLBACK: return "NotoSerifKR-Fallback.ttf";
        default: return "";
    }
}

std::shared_ptr<TrueTypeFont> EmbeddedFonts::get(int32_t role) {
    if (role < 0 || role >= ROLE_COUNT) return nullptr;
    std::lock_guard<std::mutex> guard(loadLock());
    if (attempted()[role]) return loaded()[role];
    attempted()[role] = true;
    std::string want = fileName(role);
    for (int32_t i = 0; i < EmbeddedFontData::count(); i++) {
        if (EmbeddedFontData::name(i) != want) continue;
        std::vector<uint8_t> packed = EmbeddedFontData::compressed(i);
        auto data = std::make_shared<std::vector<uint8_t>>(
            io::Inflate::inflateRaw(packed, 0, static_cast<int32_t>(packed.size()),
                                    EmbeddedFontData::originalSize(i)));
        loaded()[role] = TrueTypeFont::load(data, 0);
        break;
    }
    return loaded()[role];
}

} // namespace font
} // namespace hwpimg
