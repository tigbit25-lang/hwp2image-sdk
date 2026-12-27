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
// [한글] 내장 글꼴: 빌드할 때 DLL 에 넣은 글꼴(나눔명조, 나눔고딕, 예비 글꼴)을 처음 쓸 때 풀어 읽는다. 읽기 상태(잠금, 읽은 글꼴, 시도 여부).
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

// [한글] 역할(명조/고딕 x 보통/굵게, 예비, 비슷한 글꼴)별 글꼴 파일 이름.
std::string EmbeddedFonts::fileName(int32_t role) {
    switch (role) {
        case SERIF_REGULAR: return "NanumMyeongjo-Regular.ttf";
        case SERIF_BOLD: return "NanumMyeongjo-Bold.ttf";
        case SANS_REGULAR: return "NanumGothic-Regular.ttf";
        case SANS_BOLD: return "NanumGothic-Bold.ttf";
        case FALLBACK: return "NotoSerifKR-Fallback.ttf";
        case GOTHIC_REGULAR: return "HwpSubGothic-Regular.ttf";
        case GOTHIC_BOLD: return "HwpSubGothic-Bold.ttf";
        case HEADLINE: return "HwpSubHeadline.ttf";
        case ARIAL_REGULAR: return "HwpSubArial-Regular.ttf";
        case ARIAL_BOLD: return "HwpSubArial-Bold.ttf";
        case TIMES_REGULAR: return "HwpSubTimes-Regular.ttf";
        case TIMES_BOLD: return "HwpSubTimes-Bold.ttf";
        case CALIBRI_REGULAR: return "HwpSubCalibri-Regular.ttf";
        case CALIBRI_BOLD: return "HwpSubCalibri-Bold.ttf";
        case COURIER_REGULAR: return "HwpSubCourier-Regular.ttf";
        case COURIER_BOLD: return "HwpSubCourier-Bold.ttf";
        default: return "";
    }
}

// [한글] 역할의 글꼴. 한 번만 압축을 풀고 읽는다. 내장되지 않았거나 읽기에 실패하면 nullptr.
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
