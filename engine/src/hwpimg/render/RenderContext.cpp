// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/render/RenderContext.h"

#include <cmath>

#include "hwpimg/font/FontSet.h"
#include "hwpimg/font/TextPainter.h"
#include "hwpimg/font/HancomMetrics.h"

#include "hwpimg/metafile/EmfPlayer.h"
#include "hwpimg/metafile/OlePreview.h"
#include "hwpimg/metafile/VtChart.h"
#include "hwpimg/metafile/SvgPlayer.h"
#include "hwpimg/metafile/WmfPlayer.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/codec/ImageDecoder.h"
#include "hwpimg/codec/JpegDecoder.h"
#include "hwpimg/render/LineBreaker.h"
#include "hwpimg/render/LineLayout.h"

namespace hwpimg {
namespace render {

namespace {
// Decoded pictures kept in memory per document (pixels).
// [한글] 그림 캐시 상한 (화소 수). 넘으면 캐시를 비우고 다시 채운다 (큰 문서의 메모리 보호).
const int64_t MAX_CACHED_PIXELS = 64LL * 1024 * 1024;
}

// [한글] 그림/표/수식 자동 번호(AutoNumber, numberType 3~5) 컨트롤의 번호.
// 처음 불릴 때 문서 전체를 한 번 훑어 번호를 매기고, 찾지 못하면 1.
int32_t RenderContext::objectNumber(const model::Control& control) {
    if (!objectNumbersReady_) {
        objectNumbersReady_ = true;
        int32_t next[3] = {1, 1, 1};  // picture, table, equation
        for (const model::Section& sec : doc_.sections) countObjectNumbers(sec.paragraphs, next);
    }
    auto it = objectNumbers_.find(&control);
    return it != objectNumbers_.end() ? it->second : 1;
}

// [한글] 문단 목록을 재귀로 훑으며 종류별 번호를 매긴다. NewNumber 컨트롤은 그 종류의 다음 번호를 바꾼다.
void RenderContext::countObjectNumbers(const std::vector<model::Paragraph>& paras, int32_t* next) {
    for (const model::Paragraph& para : paras) {
        for (const auto& c : para.controls) {
            const auto* g = dynamic_cast<const model::GenericControl*>(c.get());
            if (g != nullptr && g->numberType >= 3 && g->numberType <= 5) {
                if (c->kind() == model::ControlKind::AutoNumber) {
                    objectNumbers_[c.get()] = next[g->numberType - 3]++;
                } else if (c->kind() == model::ControlKind::NewNumber) {
                    next[g->numberType - 3] = g->newNumber;
                }
            }
            for (const auto& list : c->lists) countObjectNumbers(list, next);
            for (const auto& child : c->children) {
                for (const auto& list : child->lists) countObjectNumbers(list, next);
            }
        }
    }
}

// [한글] 문서 하나를 그리는 동안 공유하는 상태와 캐시(글자 모양, 줄 나눔, 그림, 번호). 각주/미주 모양은 첫 구역 것을 쓴다.
RenderContext::RenderContext(const model::Document& doc, font::FontManager& fonts) : doc_(doc), fonts_(fonts) {
    if (!doc.sections.empty()) {
        footnoteShape = doc.sections[0].footnoteShape;
        endnoteShape = doc.sections[0].endnoteShape;
    }
}

// [한글] 글자의 언어 갈래(한글/영문/한자/일어/기호/기타). 한글 문서는 글자 모양에 언어별 글꼴·크기 비율을 따로 두므로
// 글자마다 이 갈래로 글꼴을 고른다.
int32_t RenderContext::langOf(int32_t c) {
    if ((c >= 0xAC00 && c <= 0xD7A3) || (c >= 0x1100 && c <= 0x11FF) || (c >= 0x3130 && c <= 0x318F) ||
        (c >= 0xA960 && c <= 0xA97F) || (c >= 0xD7B0 && c <= 0xD7FF)) {
        return model::LANG_HANGUL;
    }
    if ((c >= 0x4E00 && c <= 0x9FFF) || (c >= 0x3400 && c <= 0x4DBF) || (c >= 0xF900 && c <= 0xFAFF) || c >= 0x20000) {
        return model::LANG_HANJA;
    }
    if ((c >= 0x3040 && c <= 0x30FF) || (c >= 0x31F0 && c <= 0x31FF)) return model::LANG_JAPANESE;
    // [한글] 굽은 따옴표는 기호 글꼴이 아니라 영문 글꼴로 놓는다 (영문 글꼴이 HCI Poppy 인 글의 따옴표 폭이 기호 글꼴과
    // 관계없이 같다. 한컴 2018~2024 PDF 30여 개에서 확인).
    // Curly quotes are set in the Latin face, not the symbol one.
    if (c == 0x2018 || c == 0x2019 || c == 0x201C || c == 0x201D) return model::LANG_LATIN;
    if (c < 0x0250 || (c >= 0x1E00 && c <= 0x1EFF)) {
        // ASCII punctuation counts as Latin, except a few marks Korean fonts usually carry.
        return model::LANG_LATIN;
    }
    if ((c >= 0x2000 && c <= 0x2BFF) || (c >= 0x3000 && c <= 0x303F) || (c >= 0x3200 && c <= 0x33FF) ||
        (c >= 0xFF00 && c <= 0xFFEF) || (c >= 0x2E80 && c <= 0x2FFF) || (c >= 0xE000 && c <= 0xF8FF)) {
        return model::LANG_SYMBOL;
    }
    return model::LANG_OTHER;
}

// [한글] HWP 색(0x00BBGGRR, -1 은 없음)을 불투명 ARGB 로. -1 은 0(투명).
int32_t RenderContext::colorRef(int32_t c) {
    if (c == -1) return 0;
    int32_t r = c & 0xFF;
    int32_t g = (c >> 8) & 0xFF;
    int32_t b = (c >> 16) & 0xFF;
    return raster::Bitmap::argb(255, r, g, b);
}

// [한글] (글자 모양 ID, 언어) 의 실제 그리기 값: 글꼴 묶음, 한컴 글자 폭 표, 크기(기준 크기 x 상대 크기),
// 장평, 자간, 위치 오프셋, 위/아래 첨자, 색, 밑줄·취소선·음영. 결과는 캐시한다.
// 그 언어의 글꼴 이름이 비어 있으면 한글 글꼴 이름으로 대신한다.
const CharStyle& RenderContext::style(int32_t charShapeId, int32_t lang) {
    return style(charShapeId, lang, false);
}

const CharStyle& RenderContext::style(int32_t charShapeId, int32_t lang, bool ownFace) {
    if (lang < 0 || lang >= model::LANG_COUNT) lang = model::LANG_OTHER;
    int64_t key = (static_cast<int64_t>(charShapeId) << 5) | (ownFace ? 16 : 0) | lang;
    auto it = styles_.find(key);
    if (it != styles_.end()) return it->second;

    const model::DocInfo& info = doc_.docInfo;
    model::CharShape cs;
    if (charShapeId >= 0 && charShapeId < static_cast<int32_t>(info.charShapes.size())) {
        cs = info.charShapes[static_cast<size_t>(charShapeId)];
    }
    CharStyle s;
    std::u16string face;
    int32_t faceType = 0;
    std::u16string substitute;
    const std::vector<model::FaceName>& faces = info.faceNames[lang];
    int32_t faceId = cs.faceIds[lang];
    if (faceId >= 0 && faceId < static_cast<int32_t>(faces.size())) {
        const model::FaceName& fn = faces[static_cast<size_t>(faceId)];
        face = fn.name;
        faceType = fn.type;
        substitute = fn.substituteName;
        // [한글] 한컴 2024에 없는 옛 HCI 글꼴(HCI Poppy 등)은 문서가 대체 글꼴을 적어 두었으면 한컴이
        // 그 글꼴로 줄을 나누고 그린다 (한컴 2024 PDF에는 HCI 글꼴이 하나도 들어 있지 않고, 대체 글꼴
        // 너비로 글자 위치가 맞는다). 영문 갈래에만 쓴다(대체 글꼴은 한글이 없는 영문 글꼴일 수 있음).
        // 대체 글꼴이 없거나 너비 표에 없는 글꼴이면 전처럼 둔다.
        // 글꼴 종류가 한컴 글꼴(HFT)로 적혀 있으면 대체 글꼴이 있어도 HCI 글꼴의 폭 그대로다.
        // Old HCI faces recorded as TrueType use the substitute the document names; HFT ones keep their own widths.
        if (!ownFace && fn.type != 2 && lang == model::LANG_LATIN && face.compare(0, 4, u"HCI ") == 0 &&
            font::HancomMetrics::find(fn.substituteName) >= 0) {
            face = fn.substituteName;
            faceType = 0;
        }
    }
    if (face.empty() && !info.faceNames[model::LANG_HANGUL].empty()) {
        int32_t hid = cs.faceIds[model::LANG_HANGUL];
        const std::vector<model::FaceName>& hf = info.faceNames[model::LANG_HANGUL];
        if (hid >= 0 && hid < static_cast<int32_t>(hf.size())) face = hf[static_cast<size_t>(hid)].name;
    }
    s.fonts = fonts_.resolve(face, cs.bold(), cs.italic());
    s.metrics = font::HancomMetrics::find(face, faceType, substitute);
    s.ownWidths = font::HancomMetrics::ownWidths(face, s.metrics);
    s.bold = cs.bold();
    // [한글] 한컴 2024 PDF 에서 잰 어센트: 맑은 고딕과 함초롬 글꼴은 1.07, 휴먼명조 등 한컴 글꼴은 0.86.
    // Ascents measured in Hancom 2024 PDFs.
    if (face.find(u"\uB9D1\uC740") == 0 || face.find(u"\uD568\uCD08\uB86C") == 0 || face == u"Malgun Gothic") s.ascent = 1.07;
    double rel = cs.relSizes[lang] > 0 ? cs.relSizes[lang] / 100.0 : 1.0;
    s.lineSize = cs.baseSize > 0 ? cs.baseSize : 1000;
    s.size = s.lineSize * rel;
    s.scaleX = cs.ratios[lang] > 0 ? cs.ratios[lang] / 100.0 : 1.0;
    // [한글] 자간은 글자 크기가 아니라 그 글자 폭에 대한 비율이다 (한컴 2024: 빈칸·영문·숫자처럼 좁은
    // 글자는 같은 자간에서도 덜 줄고 덜 늘어난다).
    s.spacing = cs.spacings[lang] / 100.0;
    s.fontSpace = cs.useFontSpace();
    // Position offset: percent of the size, positive moves down.
    s.baselineShift = s.size * cs.offsets[lang] / 100.0;
    if (cs.superscript() || cs.subscript()) {
        double base = s.size;
        s.size *= 0.6;
        s.baselineShift += cs.superscript() ? -base * 0.35 : base * 0.15;
    }
    s.color = colorRef(cs.textColor);
    if ((s.color >> 24) == 0) s.color = raster::Bitmap::argb(255, 0, 0, 0);
    int32_t ul = cs.underlineType();
    s.underline = ul == 1 || ul == 3;
    s.underlineAbove = ul == 3;
    s.underlineColor = colorRef(cs.underlineColor);
    if ((s.underlineColor >> 24) == 0) s.underlineColor = s.color;
    s.strike = cs.strikeout() != 0;  // underline type 2 is unused (no line)
    s.strikeColor = colorRef(cs.strikeColor);
    if ((s.strikeColor >> 24) == 0) s.strikeColor = s.color;
    s.underlineShape = std::min(12, cs.underlineShape()) + 1;
    s.strikeShape = cs.strikeShape() + 1;
    // [한글] 외곽선(규격 표 35): 1 실선, 2 점선, 3 굵은 실선, 4 파선, 5 일점쇄선, 6 이점쇄선.
    static const int32_t OUTLINES[8] = {Device::LINE_NONE, Device::LINE_SOLID, Device::LINE_DOT, Device::LINE_SOLID,
                                        Device::LINE_DASH, Device::LINE_DASH_DOT, Device::LINE_DASH_DOT_DOT, Device::LINE_NONE};
    s.outline = OUTLINES[cs.outlineType()];
    s.outlineThick = cs.outlineType() == 3;
    s.shadow = cs.shadowType() <= 2 ? cs.shadowType() : 0;
    s.shadowColor = colorRef(cs.shadowColor);
    s.shadowX = s.size * cs.shadowX / 100.0;
    s.shadowY = s.size * cs.shadowY / 100.0;
    s.relief = cs.emboss() ? 1 : cs.engrave() ? -1 : 0;
    s.emphasis = cs.emphasisMark();
    s.shadeColor = colorRef(cs.shadeColor);
    if (cs.shadeColor == -1 || cs.shadeColor == 0xFFFFFF) s.shadeColor = 0;
    return styles_.emplace(key, s).first->second;
}

// [한글] 글자 하나에 맞는 스타일. 공백은 보통 영문 갈래지만, 한글 글꼴이 옛 한컴(HFT) 글꼴이면
// 한글 쪽 폭을 쓴다 (한컴이 그렇게 공백 폭을 잡는다).
const CharStyle& RenderContext::styleFor(int32_t charShapeId, int32_t codePoint) {
    int32_t lang = langOf(codePoint);
    if (codePoint == 0x20) {
        auto it = hftSpace_.find(charShapeId);
        if (it == hftSpace_.end()) {
            bool hft = false;
            const model::DocInfo& info = doc_.docInfo;
            if (charShapeId >= 0 && charShapeId < static_cast<int32_t>(info.charShapes.size())) {
                const model::CharShape& cs = info.charShapes[static_cast<size_t>(charShapeId)];
                int32_t hid = cs.faceIds[model::LANG_HANGUL];
                const std::vector<model::FaceName>& hf = info.faceNames[model::LANG_HANGUL];
                if (hid >= 0 && hid < static_cast<int32_t>(hf.size())) {
                    hft = font::HancomMetrics::oldHancomFont(
                        font::HancomMetrics::find(hf[static_cast<size_t>(hid)].name, hf[static_cast<size_t>(hid)].type,
                                                  hf[static_cast<size_t>(hid)].substituteName));
                }
            }
            it = hftSpace_.emplace(charShapeId, hft).first;
        }
        if (it->second) lang = model::LANG_HANGUL;
        // [한글] 공백은 옛 HCI 글꼴의 대체 글꼴로 바꾸지 않는다 (한컴 2024는 대체 글꼴이 영문 글꼴이어도 공백을
        // 반 칸 폭으로 둔다).
        return style(charShapeId, lang, true);
    }
    return style(charShapeId, lang);
}

// [한글] ID 로 문단 모양/테두리 채우기/탭 정의를 찾는다 (범위 밖이면 기본값 또는 nullptr).
const model::ParaShape& RenderContext::paraShape(int32_t id) const {
    const std::vector<model::ParaShape>& v = doc_.docInfo.paraShapes;
    if (id >= 0 && id < static_cast<int32_t>(v.size())) return v[static_cast<size_t>(id)];
    return defaultParaShape_;
}

const model::BorderFill* RenderContext::borderFill(int32_t id) const {
    const std::vector<model::BorderFill>& v = doc_.docInfo.borderFills;
    if (id >= 1 && id <= static_cast<int32_t>(v.size())) return &v[static_cast<size_t>(id - 1)];
    return nullptr;
}

const model::TabDef* RenderContext::tabDef(int32_t id) const {
    const std::vector<model::TabDef>& v = doc_.docInfo.tabDefs;
    if (id >= 0 && id < static_cast<int32_t>(v.size())) return &v[static_cast<size_t>(id)];
    return nullptr;
}

// [한글] 글자처럼 취급한 개체가 저장된 줄 높이보다 훨씬 큰지 (저장된 줄 정보가 개체 높이를 반영하지 못한 경우).
bool RenderContext::tallInlineObject(const model::Paragraph& para) {
    int32_t tallest = 0;
    for (const model::LineSeg& s : para.lineSegs) tallest = std::max(tallest, s.lineHeight);
    for (const auto& c : para.controls) {
        if (!model::isObjectKind(c->kind())) continue;
        const model::ObjectPlacement* pl = LineLayout::placementOf(*c);
        if (pl != nullptr && pl->treatAsChar() && pl->height > tallest * 1.5 + 500) return true;
    }
    return false;
}

// [한글] 파일에 저장된 줄 정보(LineSeg)를 그대로 써도 되는지 판단한다.
// 쓰지 않는 경우: 줄 정보가 없음, 다시 흘리기 표시, 강제 줄바꿈 수보다 줄이 적음, 큰 인라인 개체,
// 글자 위치가 범위를 벗어남, 또는 한 줄에 너비로는 들어갈 수 없을 만큼 글자가 많음(글자당 최소 크기의 1/3 로 어림).
// 이런 문서는 다른 프로그램이 만든 것이라 줄 정보가 맞지 않는 경우가 많아 직접 줄을 나눈다.
bool RenderContext::storedLinesUsable(const model::Paragraph& para, const model::DocInfo& info) {
    const std::vector<model::LineSeg>& segs = para.lineSegs;
    if (segs.empty() || para.reflow) return false;
    int32_t n = static_cast<int32_t>(para.text.size());
    int32_t breaks = 0;
    for (int32_t i = 0; i + 1 < n; i++) {
        if (para.text[static_cast<size_t>(i)] == u'\n') breaks++;
    }
    if (static_cast<int32_t>(segs.size()) < breaks + 1) return false;
    if (tallInlineObject(para)) return false;
    // [한글] 줄 너비를 거의 다 쓰는 글자처럼 놓인 표와 여러 글자가 한 줄에 저장돼 있으면, 글을 넣기 전의 줄 정보다 (표는 글
    // 다음 줄로 내려간다, issue8801의 한컴 PDF).
    // One stored line holding both text and an inline table about as wide as the line predates that text.
    if (segs.size() == 1 && segs[0].segmentWidth > 0) {
        int32_t before = 0;
        for (char16_t ch : para.text) before += ch > u' ' && ch != model::OBJECT_CHAR && ch != model::FIELD_CHAR ? 1 : 0;
        for (const auto& c : para.controls) {
            if (before < 5 || c->kind() != model::ControlKind::Table) continue;
            const model::ObjectPlacement* pl = LineLayout::placementOf(*c);
            if (pl != nullptr && pl->treatAsChar() && pl->width + before * 300.0 > segs[0].segmentWidth * 1.03) return false;
        }
    }
    for (size_t j = 0; j < segs.size(); j++) {
        int32_t from = segs[j].textStart;
        int32_t to = j + 1 < segs.size() ? segs[j + 1].textStart : n;
        if (from < 0 || from > n || to < from) return false;
        if (segs[j].segmentWidth <= 0) continue;
        // [한글] 글만 있는 문단의 두 줄이 같은 자리에 저장돼 있으면 (쪽이나 칸 맨 위가 아닌데) 줄 정보가 깨진 것이다.
        // 그대로 쓰면 두 줄이 겹쳐 찍힌다 (한컴 2020은 다시 나눠 차례로 놓는다).
        // Two lines of plain text stored at one place, away from the top of a page or cell, would print over each
        // other: Hancom lays such a paragraph out again.
        if (j > 0 && para.controls.empty() && segs[j].vertPos > 0 && segs[j].vertPos == segs[j - 1].vertPos && segs[j].lineHeight > 0 &&
            segs[j].columnStart == segs[j - 1].columnStart && from > segs[j - 1].textStart) {
            return false;
        }
        // Even narrow glyphs take about a third of the font size.
        int32_t chars = 0;
        for (int32_t i = from; i < to; i++) {
            char16_t ch = para.text[static_cast<size_t>(i)];
            if (ch > u' ' && ch != model::OBJECT_CHAR && ch != model::FIELD_CHAR) chars++;
        }
        int32_t cs = para.charShapeAt(from);
        double size = cs >= 0 && cs < static_cast<int32_t>(info.charShapes.size())
                          ? info.charShapes[static_cast<size_t>(cs)].baseSize : 1000;
        if (chars > 8 && chars * size * 0.3 > segs[j].segmentWidth * 2.0) return false;
    }
    return true;
}

// [한글] 문단의 줄 목록: 저장된 것을 쓸 수 있으면 그것을, 아니면 LineBreaker 로 직접 나눈 결과(캐시).
const std::vector<model::LineSeg>& RenderContext::lineSegs(const model::Paragraph& para, double width) {
    if (!para.lineSegs.empty()) {
        auto u = usable_.find(&para);
        if (u == usable_.end()) {
            bool ok = storedLinesUsable(para, doc_.docInfo);
            if (ok && (storedLinesDangling(para) || storedLinesTooWide(para))) ok = false;
            u = usable_.emplace(&para, ok).first;
        }
        if (u->second) {
            const int32_t line = lineBesidePageObject(para);
            if (line < 0) return para.lineSegs;
            auto fixed = brokenLines_.find(&para);
            if (fixed != brokenLines_.end()) return fixed->second;
            std::vector<model::LineSeg> copy = para.lineSegs;
            copy[static_cast<size_t>(line)].columnStart = copy[static_cast<size_t>(line) + 1].columnStart;
            copy[static_cast<size_t>(line)].segmentWidth = copy[static_cast<size_t>(line) + 1].segmentWidth;
            return brokenLines_.emplace(&para, std::move(copy)).first->second;
        }
    }
    auto it = brokenLines_.find(&para);
    if (it != brokenLines_.end()) return it->second;
    // [한글] 세로 위치만 낡아 버린 줄 정보(앞 표와 겹침)라도 줄 너비가 지금과 같으면 줄을 나눈 자리는 그대로
    // 맞다. 한컴처럼 그 자리를 지키고 줄 높이와 세로 위치만 새로 잰다 (우리 글자 폭으로 다시 나누면 줄 수가
    // 달라질 수 있다).
    // Stored lines dropped only for stale positions keep their breaks when the width still fits.
    if (discarded_.count(&para) != 0 && !para.lineSegs.empty() && storedLinesUsable(para, doc_.docInfo)) {
        const model::ParaShape& ps = paraShape(para.paraShapeId);
        double segWidth = width - ps.leftMargin - ps.rightMargin;
        bool sameWidth = true;
        for (const model::LineSeg& seg : para.lineSegs) {
            if (seg.segmentWidth > 0 && std::abs(seg.segmentWidth - segWidth) > 100) sameWidth = false;
        }
        if (sameWidth) {
            std::vector<int32_t> starts;
            for (const model::LineSeg& seg : para.lineSegs) starts.push_back(seg.textStart);
            return brokenLines_.emplace(&para, LineBreaker::breakLines(*this, para, width, &starts)).first->second;
        }
    }
    return brokenLines_.emplace(&para, LineBreaker::breakLines(*this, para, width)).first->second;
}

// [한글] 문단이 다음 쪽으로 넘어간 첫 줄에 쪽 기준으로 놓인 어울림 개체가 적혀 있으면, 저장된 그 줄의 너비는 개체를 놓기
// 전의 전체 너비다. 한컴은 다음 줄들처럼 개체 옆 너비에 놓는다. 그런 줄의 번호, 없으면 -1.
// The first line on a new page that holds the anchor of an object placed from the page with text around
// it: its stored width is the one before the object was placed. Hancom sets it beside the object like the
// lines after it. Returns that line, or -1.
int32_t RenderContext::lineBesidePageObject(const model::Paragraph& para) const {
    const std::vector<model::LineSeg>& segs = para.lineSegs;
    if (segs.size() < 3 || para.controls.empty()) return -1;
    std::vector<const model::Control*> objects;
    std::vector<const model::Control*> fields;
    for (size_t j = 1; j + 1 < segs.size(); j++) {
        if (segs[j].vertPos >= segs[j - 1].vertPos || segs[j + 1].vertPos <= segs[j].vertPos ||
            segs[j + 1].segmentWidth >= segs[j].segmentWidth * 0.9) {
            continue;
        }
        if (objects.empty()) LineLayout::inlineControls(para, objects, fields);
        size_t idx = 0;
        for (size_t k = 0; k < para.text.size() && static_cast<int32_t>(k) < segs[j + 1].textStart; k++) {
            if (para.text[k] != model::OBJECT_CHAR) continue;
            if (idx >= objects.size()) break;
            const model::ObjectPlacement* pl = LineLayout::placementOf(*objects[idx++]);
            if (static_cast<int32_t>(k) >= segs[j].textStart && pl != nullptr && !pl->treatAsChar() && pl->textWrap() == 0 &&
                (pl->vertRelTo() == 0 || pl->vertRelTo() == 1)) {
                return static_cast<int32_t>(j);
            }
        }
    }
    return -1;
}

// [한글] 저장된 줄 가운데 글이 끝난 자리에서 시작하는 빈 줄이 있는지 (앞 줄이 강제 줄바꿈으로 끝나지 않았는데).
// 글을 고친 뒤 줄 정보를 다시 만들지 않고 저장한 문서에서 나온다. 한컴 2024는 이런 문단의 줄을 다시 나눈다
// (그 앞 줄이 너비를 넘으면 마지막 글자들이 다음 줄로 내려간다). 줄 정보가 맞으면 넘쳐도 줄을 지키고 좁혀 찍는다.
// True when a stored line starts where the text ends without a line break before it (lines left
// from before an edit): Hancom 2024 breaks such a paragraph again. Paragraphs holding objects are
// not checked.
bool RenderContext::storedLinesDangling(const model::Paragraph& para) {
    const std::vector<model::LineSeg>& segs = para.lineSegs;
    int32_t n = static_cast<int32_t>(para.text.size());
    // 개체를 품은 문단은 개체 줄 뒤에 빈 줄을 두는 것이 정상 배치일 수 있어 보지 않는다.
    if (para.text.find(model::OBJECT_CHAR) != std::u16string::npos) return false;
    for (size_t j = 1; j < segs.size(); j++) {
        if (segs[j].textStart >= n && n > 0 && para.text[static_cast<size_t>(n - 1)] != u'\n') return true;
    }
    return false;
}

// [한글] 저장된 줄의 글이 빈칸을 '공백 최소값'까지 좁혀도 줄 너비를 12.5% 넘게 넘는지. 한컴 2024는 조금 넘치는 줄은 저장된
// 자리를 지켜 글자를 좁혀 찍고, 크게 넘치면 문단의 줄을 다시 나눈다 (PDF에서 잼: 1.11 배까지는 저장된 자리, 1.14 배
// 부터는 다시 나눔). 두세 글자만 들어가는 좁은 칸은 1.15 배여도 지키므로 열 글자보다 좁은 줄은 보지 않는다. 자기 폭 표가
// 없는 글꼴이 섞이거나(폭을 어림한 것이므로 저장된 줄을 믿는다) 옛한글 자모, 개체, 탭, 필드가 든 문단과 양쪽 정렬이 아닌 문단도 보지 않는다.
// True when a stored line's text is over 1.125 times its width even with its spaces at their minimum:
// Hancom 2024 squeezes a line a little over and breaks the paragraph again beyond that. Lines
// narrower than ten characters keep their breaks, and so do faces whose widths are only estimated.
static bool conjoiningJamo(char16_t c) {
    return (c >= 0x1100 && c <= 0x11FF) || (c >= 0xA960 && c <= 0xA97F) || (c >= 0xD7B0 && c <= 0xD7FF) || c == 0x302E || c == 0x302F;
}

bool RenderContext::storedLinesTooWide(const model::Paragraph& para) {
    const std::vector<model::LineSeg>& segs = para.lineSegs;
    if (segs.size() < 2 || !para.controls.empty() || verticalText || paraHead(para) != nullptr) return false;
    const model::ParaShape& ps = paraShape(para.paraShapeId);
    if (ps.align() != model::Align::Justify) return false;
    const double least = 1 - ps.minSpace() / 100.0;
    const int32_t n = static_cast<int32_t>(para.text.size());
    bool wide = false;
    for (size_t j = 0; j < segs.size(); j++) {
        int32_t from = segs[j].textStart;
        int32_t to = j + 1 < segs.size() ? segs[j + 1].textStart : n;
        while (to > from && para.text[static_cast<size_t>(to - 1)] <= u' ') to--;
        double used = 0;
        for (int32_t i = from; i < to; i++) {
            const char16_t c = para.text[static_cast<size_t>(i)];
            if (c < u' ' || c == model::OBJECT_CHAR || c == model::FIELD_CHAR || (c >= 0xD800 && c < 0xF900)) return false;
            const CharStyle& st = styleFor(para.charShapeAt(i), c);
            if (st.metrics < 0 || !st.ownWidths || conjoiningJamo(c)) return false;
            used += LineLayout::charWidth(st, c) * (c == u' ' ? least : 1.0);
        }
        const double avail = segs[j].segmentWidth;
        if (to > from && avail >= styleFor(para.charShapeAt(from), 0xAC00).size * 10 && used > avail * 1.125) wide = true;
    }
    return wide;
}

bool RenderContext::storedLinesFit(const model::Paragraph& para) {
    return !para.lineSegs.empty() && storedLinesUsable(para, doc_.docInfo) && !storedLinesDangling(para) && !storedLinesTooWide(para);
}

// [한글] 이 문단의 줄이 직접 나눈(합성한) 것인지. 쪽 나눔 규칙 일부가 이 구분에 따라 달라진다.
bool RenderContext::synthesized(const model::Paragraph& para) const {
    if (para.lineSegs.empty()) return true;
    auto u = usable_.find(&para);
    if (u != usable_.end()) return !u->second;
    return !storedLinesUsable(para, doc_.docInfo);
}

const model::ObjectPlacement* RenderContext::refitted(const model::Control& control) const {
    auto it = refitted_.find(&control);
    return it == refitted_.end() ? nullptr : &it->second;
}

const model::ObjectPlacement* RenderContext::keepRefitted(const model::Control& control, const model::ObjectPlacement& box,
                                                          double ascent) {
    if (ascent > 0) refittedAscents_[&control] = ascent;
    return &refitted_.emplace(&control, box).first->second;
}

double RenderContext::equationAscent(const model::EquationControl& eq) const {
    auto it = refittedAscents_.find(&eq);
    if (it != refittedAscents_.end()) return it->second;
    return eq.placement.height * (eq.baseline > 0 && eq.baseline <= 100 ? eq.baseline : 85) / 100.0;
}

// [한글] 문단 머리(개요 번호, 문단 번호, 글머리표) 글자. 처음 불릴 때 문서 전체 번호를 한 번에 센다.
// 머리가 없는 문단은 nullptr.
const RenderContext::ParaHeadText* RenderContext::paraHead(const model::Paragraph& para) {
    if (!paraHeadsReady_) {
        paraHeadsReady_ = true;
        for (const model::Section& sec : doc_.sections) {
            // A section that names no outline numbering numbers its outline paragraphs
            // 1., 1.1., 1.1.1. ... (as Hancom shows them).
            int32_t outline = sec.outlineNumberingId > 0 ? sec.outlineNumberingId : DEFAULT_OUTLINE;
            countParaHeads(sec.paragraphs, outline);
        }
        headCounters_.clear();
    }
    auto it = paraHeads_.find(&para);
    return it != paraHeads_.end() ? &it->second : nullptr;
}

// [한글] 구역이 개요 번호 모양을 지정하지 않았을 때 쓰는 기본 개요 번호 (1., 1.1., ...).
const model::Numbering& RenderContext::defaultOutline() {
    if (!defaultOutlineReady_) {
        defaultOutlineReady_ = true;
        const model::DocInfo& info = doc_.docInfo;
        for (int32_t l = 0; l < model::Numbering::LEVELS; l++) {
            model::ParaHead& h = defaultOutline_.levels[l];
            if (!info.numberings.empty()) h = info.numberings[0].levels[l];  // spacing and alignment
            h.format.clear();
            for (int32_t k = 0; k <= l; k++) {
                h.format += u'^';
                h.format += static_cast<char16_t>(u'1' + std::min(k, 8));
                h.format += u'.';
            }
            h.numberFormat = 0;
            h.start = 1;
        }
    }
    return defaultOutline_;
}

// [한글] 문단을 차례로 보며 수준별 번호 카운터를 올리고, 상위 수준이 바뀌면 하위 카운터를 다시 시작한다.
void RenderContext::countParaHeads(const std::vector<model::Paragraph>& paras, int32_t outlineId) {
    const model::DocInfo& info = doc_.docInfo;
    for (const model::Paragraph& para : paras) {
        const model::ParaShape& ps = paraShape(para.paraShapeId);
        int32_t type = ps.headingType();
        if (type == 3) {
            int32_t id = ps.numberingId;
            if (id >= 1 && id <= static_cast<int32_t>(info.bullets.size())) {
                const model::Bullet& b = info.bullets[static_cast<size_t>(id) - 1];
                ParaHeadText& h = paraHeads_[&para];
                h.text = std::u16string(1, bulletChar(b.bulletChar));
                h.symbolBullet = b.bulletChar >= 0xF000 && b.bulletChar <= 0xF0FF;
                h.head = &b.head;
            }
        } else if (type == 1 || type == 2) {
            int32_t id = type == 1 ? outlineId : ps.numberingId;
            if (id == DEFAULT_OUTLINE || (id >= 1 && id <= static_cast<int32_t>(info.numberings.size()))) {
                const model::Numbering& nb = id == DEFAULT_OUTLINE ? defaultOutline() : info.numberings[static_cast<size_t>(id) - 1];
                int32_t level = std::min(ps.headingLevel(), model::Numbering::LEVELS - 1);
                std::vector<int32_t>& counters = headCounters_[id];
                if (counters.empty()) counters.assign(model::Numbering::LEVELS, 0);
                counters[static_cast<size_t>(level)] = counters[static_cast<size_t>(level)] == 0
                                                           ? nb.levels[level].start
                                                           : counters[static_cast<size_t>(level)] + 1;
                for (int32_t l = level + 1; l < model::Numbering::LEVELS; l++) counters[static_cast<size_t>(l)] = 0;
                ParaHeadText& h = paraHeads_[&para];
                h.text = formatParaHead(nb.levels, model::Numbering::LEVELS, level, counters.data());
                h.head = &nb.levels[level];
            }
        }
        for (const auto& c : para.controls) {
            for (const auto& list : c->lists) countParaHeads(list, outlineId);
            for (const auto& child : c->children) {
                for (const auto& list : child->lists) countParaHeads(list, outlineId);
            }
        }
    }
}

// [한글] 번호 형식 문자열(^1, ^2 ... 자리표시)에 수준별 번호를 채워 머리 글자를 만든다.
std::u16string RenderContext::formatParaHead(const model::ParaHead* levels, int32_t levelCount, int32_t level,
                                             const int32_t* counters) {
    const std::u16string& f = levels[level].format;
    std::u16string out;
    for (size_t i = 0; i < f.size(); i++) {
        char16_t c = f[i];
        if (c == u'^' && i + 1 < f.size()) {
            char16_t d = f[i + 1];
            int32_t l = -1;
            if (d == u'N' || d == u'n') {
                // [한글] ^N 은 윗단계 번호를 모두 이어 쓴 번호다: 1수준 "7.", 2수준 "7.1." (한컴 2024).
                // ^N is the full number with every upper level, each followed by a period.
                for (int32_t k = 0; k <= level && k < levelCount; k++) {
                    int32_t value = counters[k] > 0 ? counters[k] : levels[k].start;
                    out += formatNumber(value, levels[k].numberFormat);
                    out += u'.';
                }
                i++;
                continue;
            }
            if (d >= u'1' && d <= u'9') l = d - u'1';
            if (l >= 0 && l < levelCount) {
                int32_t value = counters[l] > 0 ? counters[l] : levels[l].start;
                out += formatNumber(value, levels[l].numberFormat);
                i++;
                continue;
            }
        }
        out.push_back(c);
    }
    return out;
}

// [한글] 문단 머리 글자의 스타일 (머리에 지정한 글자 모양, 없으면 문단 첫 글자 모양).
const CharStyle& RenderContext::paraHeadStyle(const model::Paragraph& para, const ParaHeadText& head) {
    int32_t shape = head.head != nullptr && head.head->charShapeId >= 0 &&
                            head.head->charShapeId < static_cast<int32_t>(doc_.docInfo.charShapes.size())
                        ? head.head->charShapeId
                        : para.charShapeAt(0);
    return style(shape, head.text.empty() ? static_cast<int32_t>(model::LANG_LATIN) : langOf(head.text[0]));
}

// [한글] 문단 머리가 차지하는 너비 (글자 폭 + 머리 뒤 간격, 0 이상).
double RenderContext::paraHeadWidth(const model::Paragraph& para, const ParaHeadText& head) {
    const CharStyle& st = paraHeadStyle(para, head);
    double w = 0;
    for (char16_t c : head.text) w += LineLayout::advance(st, c, st.size);
    // [한글] 기호 글꼴(Wingdings)의 글머리표는 글자 모양과 관계없이 한 칸(1em)을 차지한다 (한컴 2024 PDF에서 잼).
    // A bullet from a symbol font takes a full em whatever its glyph.
    if (head.symbolBullet) w = st.size * st.scaleX;
    if (head.head == nullptr) return w;
    w += head.head->widthAdjust;
    w += head.head->textOffsetPercent ? st.size * head.head->textOffset / 100.0 : head.head->textOffset;
    return std::max(0.0, w);
}

// [한글] 기호 글꼴(Wingdings 배치)의 글머리표를 일반 유니코드 글자로 바꾼다. 대응이 없으면 '•'.
char16_t RenderContext::bulletChar(char16_t c) {
    // Bullets from a symbol font (Wingdings layout in the private use area).
    if (c >= 0xF000 && c <= 0xF0FF) {
        int32_t alike = font::FontSet::symbolLookAlike(c);
        return static_cast<char16_t>(alike != 0 ? alike : 0x2022);
    }
    if (c == 0x2022) return 0x25CF;  // [한글] '•' 글머리표는 한컴 2024가 '●'로 찍는다 (PDF)
    if (c == 0xAD) return u'-';  // soft hyphen used as a dash bullet
    return c;
}

// [한글] 번호 형식에 따라 숫자를 글자로: 아라비아, 원문자, 로마자(대/소), 영문자, 가나다, ㄱㄴㄷ,
// 원 안 글자, 일이삼, 한자 등. 범위를 벗어나면 아라비아 숫자로 쓴다.
std::u16string RenderContext::formatNumber(int32_t value, int32_t format) {
    std::u16string out;
    if (value == 0 && format == 0) return u"0";  // [한글] 0쪽부터 세는 문서
    if (value < 1) value = 1;
    if (format == 1 && value <= 20) {
        out.push_back(static_cast<char16_t>(0x2460 + value - 1));  // circled digits
        return out;
    }
    if ((format == 2 || format == 3) && value < 4000) {
        static const int32_t values[13] = {1000, 900, 500, 400, 100, 90, 50, 40, 10, 9, 5, 4, 1};
        static const char* upper[13] = {"M", "CM", "D", "CD", "C", "XC", "L", "XL", "X", "IX", "V", "IV", "I"};
        int32_t v = value;
        for (int32_t i = 0; i < 13; i++) {
            while (v >= values[i]) {
                for (const char* c = upper[i]; *c != 0; c++) {
                    out.push_back(static_cast<char16_t>(format == 2 ? *c : *c - 'A' + 'a'));
                }
                v -= values[i];
            }
        }
        return out;
    }
    if (format == 6 || format == 7) {
        if (value <= 26) {
            out.push_back(static_cast<char16_t>((format == 6 ? 0x24B6 : 0x24D0) + value - 1));
            return out;
        }
        format -= 2;
    }
    if (format == 8 || format == 9 || format == 10 || format == 11) {
        static const char16_t syllables[14] = {u'\uAC00', u'\uB098', u'\uB2E4', u'\uB77C', u'\uB9C8', u'\uBC14', u'\uC0AC',
                                               u'\uC544', u'\uC790', u'\uCC28', u'\uCE74', u'\uD0C0', u'\uD30C', u'\uD558'};
        static const char16_t jamo[14] = {u'\u3131', u'\u3134', u'\u3137', u'\u3139', u'\u3141', u'\u3142', u'\u3145',
                                          u'\u3147', u'\u3148', u'\u314A', u'\u314B', u'\u314C', u'\u314D', u'\u314E'};
        int32_t k = (value - 1) % 14;
        if (format == 9) out.push_back(static_cast<char16_t>(0x326E + k));       // circled syllable
        else if (format == 11) out.push_back(static_cast<char16_t>(0x3260 + k)); // circled jamo
        else out.push_back(format == 8 ? syllables[k] : jamo[k]);
        return out;
    }
    if (format == 15 || format == 16) {
        // [한글] 십간 (규격 표 134): 갑을병정무기경신임계 / 甲乙丙丁戊己庚辛壬癸. The ten heavenly stems.
        static const char16_t stems[2][10] = {
            {u'\uAC11', u'\uC744', u'\uBCD1', u'\uC815', u'\uBB34', u'\uAE30', u'\uACBD', u'\uC2E0', u'\uC784', u'\uACC4'},
            {u'\u7532', u'\u4E59', u'\u4E19', u'\u4E01', u'\u620A', u'\u5DF1', u'\u5E9A', u'\u8F9B', u'\u58EC', u'\u7678'}};
        out.push_back(stems[format - 15][(value - 1) % 10]);
        return out;
    }
    if ((format == 12 || format == 13 || format == 14) && value < 100) {
        static const char16_t hangul[10] = {0, u'\uC77C', u'\uC774', u'\uC0BC', u'\uC0AC', u'\uC624', u'\uC721', u'\uCE60', u'\uD314', u'\uAD6C'};
        static const char16_t hanja[10] = {0, u'\u4E00', u'\u4E8C', u'\u4E09', u'\u56DB', u'\u4E94', u'\u516D', u'\u4E03', u'\u516B', u'\u4E5D'};
        if (format == 14 && value <= 10) {
            out.push_back(static_cast<char16_t>(0x3280 + value - 1));  // circled ideograph
            return out;
        }
        const char16_t* digits = format == 12 ? hangul : hanja;
        char16_t ten = format == 12 ? u'\uC2ED' : u'\u5341';
        if (value >= 20) out.push_back(digits[value / 10]);
        if (value >= 10) out.push_back(ten);
        if (value % 10 != 0) out.push_back(digits[value % 10]);
        return out;
    }
    if (format == 4 || format == 5) {
        int32_t v = value;
        std::u16string rev;
        while (v > 0) {
            v--;
            rev.push_back(static_cast<char16_t>((format == 4 ? 'A' : 'a') + v % 26));
            v /= 26;
        }
        return std::u16string(rev.rbegin(), rev.rend());
    }
    std::string digits = std::to_string(value);
    for (char c : digits) out.push_back(static_cast<char16_t>(c));
    return out;
}

std::u16string RenderContext::formatNote(int32_t value, const model::NoteShape& shape) {
    std::u16string out;
    if (shape.prefix != 0) out.push_back(shape.prefix);
    if (value < 1) value = 1;
    if (shape.numberFormat == 0x80) {
        // [한글] 네 가지 기호가 차례로 나온다. 규격은 기호 이름을 적지 않아 흔히 쓰는 *, †, ‡, § 로 하고, 한 바퀴를
        // 돌 때마다 같은 기호를 하나씩 더 쓴다.
        // Four symbols in turn. The specification does not name them; the usual ones are used, doubled on each round.
        static const char16_t symbols[4] = {u'*', u'\u2020', u'\u2021', u'\u00A7'};
        out.append(static_cast<size_t>(std::min(10, (value - 1) / 4 + 1)), symbols[(value - 1) % 4]);
    } else if (shape.numberFormat == 0x81 && shape.userChar != 0) {
        out.append(static_cast<size_t>(std::min(20, value)), shape.userChar);
    } else {
        out += formatNumber(value, shape.numberFormat < 0x80 ? shape.numberFormat : 0);
    }
    if (shape.suffix != 0) out.push_back(shape.suffix);
    return out;
}

// [한글] 문단 목록의 각주·미주 컨트롤이 어느 구역 것인지 적어 둔다.
void RenderContext::findNotes(const std::vector<model::Paragraph>& paras, const model::Section& section, int32_t level) {
    if (level > 16) return;
    for (const model::Paragraph& para : paras) {
        for (const auto& c : para.controls) {
            if (c->kind() == model::ControlKind::Footnote || c->kind() == model::ControlKind::Endnote) noteSections_[c.get()] = &section;
            for (const auto& list : c->lists) findNotes(list, section, level + 1);
            for (const auto& child : c->children) {
                for (const auto& list : child->lists) findNotes(list, section, level + 1);
            }
        }
    }
}

const model::NoteShape& RenderContext::noteShapeOf(const model::Control& note) {
    if (!noteSectionsReady_) {
        noteSectionsReady_ = true;
        for (const model::Section& sec : doc_.sections) findNotes(sec.paragraphs, sec, 0);
    }
    const bool end = note.kind() == model::ControlKind::Endnote;
    auto it = noteSections_.find(&note);
    if (it == noteSections_.end()) return end ? endnoteShape : footnoteShape;
    return end ? it->second->endnoteShape : it->second->footnoteShape;
}

// [한글] BinData 그림을 풀어 비트맵으로 (캐시). OLE 개체면 그 안의 미리보기 그림을 쓴다.
// WMF/EMF 는 여기서 다루지 않는다 (metafile()). 풀 수 없으면 nullptr 이고 그림 자리는 비워 둔다.
// JPEG 는 원본 바이트를 붙여 두어 벡터 PDF 가 다시 압축하지 않고 그대로 넣게 한다.
std::shared_ptr<const raster::Bitmap> RenderContext::image(int32_t binDataId) {
    auto it = images_.find(binDataId);
    if (it != images_.end()) return it->second;
    std::shared_ptr<const raster::Bitmap> result;
    const model::BinDataItem* item = doc_.findBinData(binDataId);
    if (item != nullptr && !item->data.empty()) {
        const std::vector<uint8_t>* bytes = &item->data;
        std::vector<uint8_t> preview;
        if (!codec::ImageDecoder::canDecode(item->data) && metafile::OlePreview::isOle(item->data)) {
            // OLE object: its cached presentation may be a bitmap.
            preview = metafile::OlePreview::extract(item->data);
            bytes = &preview;
        }
        if (codec::ImageDecoder::canDecode(*bytes) && !metafile::WmfPlayer::isWmf(*bytes)
            && !metafile::EmfPlayer::isEmf(*bytes)) {
            try {
                std::unique_ptr<raster::Bitmap> bmp = codec::ImageDecoder::decode(*bytes);
                int64_t px = static_cast<int64_t>(bmp->width()) * bmp->height();
                if (imagePixels_ + px > MAX_CACHED_PIXELS) {
                    images_.clear();
                    imagePixels_ = 0;
                }
                imagePixels_ += px;
                // A vector PDF can embed the JPEG file itself instead of re-compressing pixels.
                if (!codec::JpegDecoder::pdfColorSpace(*bytes).empty()) {
                    bmp->setJpegSource(std::make_shared<const std::vector<uint8_t>>(*bytes));
                }
                result = std::shared_ptr<const raster::Bitmap>(bmp.release());
            } catch (const HwpException&) {
                result = nullptr;
            }
        }
    }
    images_[binDataId] = result;
    return result;
}

// [한글] BinData 가 WMF/EMF(또는 OLE 미리보기가 WMF/EMF)이면 그 바이트 (캐시). 아니면 nullptr.
std::shared_ptr<const std::vector<uint8_t>> RenderContext::metafile(int32_t binDataId) {
    auto it = metafiles_.find(binDataId);
    if (it != metafiles_.end()) return it->second;
    std::shared_ptr<const std::vector<uint8_t>> result;
    const model::BinDataItem* item = doc_.findBinData(binDataId);
    if (item != nullptr && !item->data.empty()) {
        // [한글] SVG 그림도 여기서 넘겨 벡터로 그린다.
        if (metafile::WmfPlayer::isWmf(item->data) || metafile::EmfPlayer::isEmf(item->data) ||
            metafile::SvgPlayer::isSvg(item->data)) {
            result = std::make_shared<const std::vector<uint8_t>>(item->data);
        } else if (metafile::OlePreview::isOle(item->data)) {
            std::vector<uint8_t> preview = metafile::OlePreview::extract(item->data);
            if (metafile::WmfPlayer::isWmf(preview) || metafile::EmfPlayer::isEmf(preview))
                result = std::make_shared<const std::vector<uint8_t>>(std::move(preview));
        }
    }
    metafiles_[binDataId] = result;
    return result;
}

// [한글] OLE 차트(VtChart)를 주어진 크기의 WMF 로 그려 둔다. 크기가 같으면 캐시를 쓴다.
std::shared_ptr<const std::vector<uint8_t>> RenderContext::chart(int32_t binDataId, double width, double height) {
    auto it = charts_.find(binDataId);
    if (it != charts_.end() && std::fabs(it->second.width - width) < 1 && std::fabs(it->second.height - height) < 1)
        return it->second.wmf;
    ChartEntry entry;
    entry.width = width;
    entry.height = height;
    const model::BinDataItem* item = doc_.findBinData(binDataId);
    if (item != nullptr && !item->data.empty() && metafile::OlePreview::isOle(item->data)) {
        std::vector<uint8_t> wmf = metafile::VtChart::render(item->data, width, height);
        if (!wmf.empty()) entry.wmf = std::make_shared<const std::vector<uint8_t>>(std::move(wmf));
    }
    charts_[binDataId] = entry;
    return entry.wmf;
}

// [한글] HWPX 의 OOXML 차트 XML 을 WMF 로 그려 둔다 (크기별 캐시).
std::shared_ptr<const std::vector<uint8_t>> RenderContext::ooxmlChart(
    const std::shared_ptr<const std::vector<uint8_t>>& xml, double width, double height) {
    if (!xml) return nullptr;
    auto it = ooxmlCharts_.find(xml.get());
    if (it != ooxmlCharts_.end() && std::fabs(it->second.width - width) < 1 && std::fabs(it->second.height - height) < 1)
        return it->second.wmf;
    ChartEntry entry;
    entry.width = width;
    entry.height = height;
    metafile::VtChart::Data data;
    if (metafile::VtChart::parseOoxml(*xml, data)) {
        std::vector<uint8_t> wmf = metafile::VtChart::toWmf(data, width, height);
        if (!wmf.empty()) entry.wmf = std::make_shared<const std::vector<uint8_t>>(std::move(wmf));
    }
    ooxmlCharts_[xml.get()] = entry;
    return entry.wmf;
}

// [한글] 표 칸 안의 표 목록: 문서의 모든 표(머리말·꼬리말·글상자 속 포함)를 따라가며, 칸 목록 안에서
// 만난 표를 모은다. A table met inside a cell list of another table is nested.
bool RenderContext::nestedInCell(const model::TableControl& table) {
    if (!nestedScanned_) {
        nestedScanned_ = true;
        std::vector<std::pair<const std::vector<model::Paragraph>*, bool>> todo;
        for (const model::Section& s : doc_.sections) todo.push_back({&s.paragraphs, false});
        while (!todo.empty()) {
            auto [list, inCell] = todo.back();
            todo.pop_back();
            for (const model::Paragraph& p : *list) {
                for (const auto& c : p.controls) {
                    const auto* t = dynamic_cast<const model::TableControl*>(c.get());
                    if (t != nullptr && inCell) nestedTables_.insert(t);
                    for (const auto& l : c->lists) todo.push_back({&l, t != nullptr || inCell});
                }
            }
        }
    }
    return nestedTables_.count(&table) != 0;
}

} // namespace render
} // namespace hwpimg

