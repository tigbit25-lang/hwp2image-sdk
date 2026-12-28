// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/font/EmbeddedFonts.h"

#include "hwpimg/font/EmbeddedFontData.h"
#include "hwpimg/io/Inflate.h"

#include <atomic>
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

// [한글] 읽기를 마친 역할. 켜져 있으면 loaded() 를 잠금 없이 읽어도 된다 (그 뒤로는 바뀌지 않는다).
std::atomic<bool>* ready() {
    static std::atomic<bool> flags[EmbeddedFonts::ROLE_COUNT] = {};
    return flags;
}

// [한글] 역할의 글꼴이 글꼴 데이터의 몇 번째인지. 내장되지 않았으면 -1.
int32_t dataIndex(int32_t role) {
    std::string want = EmbeddedFonts::fileName(role);
    for (int32_t i = 0; i < EmbeddedFontData::count(); i++) {
        if (EmbeddedFontData::name(i) == want) return i;
    }
    return -1;
}
} // namespace

// [한글] 내장되어 있는지. 글꼴을 읽지 않고 이름만 찾는다.
bool EmbeddedFonts::available(int32_t role) {
    return role >= 0 && role < ROLE_COUNT && dataIndex(role) >= 0;
}

// [한글] 굵은 글꼴인지. 글꼴 파일에 적힌 굵기와 같은 값을 미리 적어 두어, 읽지 않고도 가짜 굵게가 필요한지 안다.
bool EmbeddedFonts::isBold(int32_t role) {
    switch (role) {
        case SERIF_BOLD:
        case SANS_BOLD:
        case GOTHIC_BOLD:
        case ARIAL_BOLD:
        case TIMES_BOLD:
        case CALIBRI_BOLD:
        case COURIER_BOLD: return true;
        default: return false;
    }
}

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
    std::vector<std::shared_ptr<TrueTypeFont>>& fonts = loaded();
    if (ready()[role].load(std::memory_order_acquire)) return fonts[role];
    std::lock_guard<std::mutex> guard(loadLock());
    if (ready()[role].load(std::memory_order_relaxed)) return fonts[role];
    int32_t i = dataIndex(role);
    if (i >= 0) {
        std::vector<uint8_t> packed = EmbeddedFontData::compressed(i);
        auto data = std::make_shared<std::vector<uint8_t>>(
            io::Inflate::inflateRaw(packed, 0, static_cast<int32_t>(packed.size()),
                                    EmbeddedFontData::originalSize(i)));
        fonts[role] = TrueTypeFont::load(data, 0);
    }
    ready()[role].store(true, std::memory_order_release);
    return fonts[role];
}

} // namespace font
} // namespace hwpimg
