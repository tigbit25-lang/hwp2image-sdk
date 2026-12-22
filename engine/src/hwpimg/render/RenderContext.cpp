// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/render/RenderContext.h"

#include "hwpimg/font/FontSet.h"
#include "hwpimg/font/HancomMetrics.h"

#include "hwpimg/metafile/EmfPlayer.h"
#include "hwpimg/metafile/OlePreview.h"
#include "hwpimg/metafile/VtChart.h"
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
const int64_t MAX_CACHED_PIXELS = 64LL * 1024 * 1024;
}

int32_t RenderContext::objectNumber(const model::Control& control) {
    if (!objectNumbersReady_) {
        objectNumbersReady_ = true;
        int32_t next[3] = {1, 1, 1};  // picture, table, equation
        for (const model::Section& sec : doc_.sections) countObjectNumbers(sec.paragraphs, next);
    }
    auto it = objectNumbers_.find(&control);
    return it != objectNumbers_.end() ? it->second : 1;
}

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

RenderContext::RenderContext(const model::Document& doc, font::FontManager& fonts) : doc_(doc), fonts_(fonts) {
    if (!doc.sections.empty()) {
        footnoteShape = doc.sections[0].footnoteShape;
        endnoteShape = doc.sections[0].endnoteShape;
    }
}

int32_t RenderContext::langOf(int32_t c) {
    if ((c >= 0xAC00 && c <= 0xD7A3) || (c >= 0x1100 && c <= 0x11FF) || (c >= 0x3130 && c <= 0x318F) ||
        (c >= 0xA960 && c <= 0xA97F) || (c >= 0xD7B0 && c <= 0xD7FF)) {
        return model::LANG_HANGUL;
    }
    if ((c >= 0x4E00 && c <= 0x9FFF) || (c >= 0x3400 && c <= 0x4DBF) || (c >= 0xF900 && c <= 0xFAFF) || c >= 0x20000) {
        return model::LANG_HANJA;
    }
    if ((c >= 0x3040 && c <= 0x30FF) || (c >= 0x31F0 && c <= 0x31FF)) return model::LANG_JAPANESE;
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

int32_t RenderContext::colorRef(int32_t c) {
    if (c == -1) return 0;
    int32_t r = c & 0xFF;
    int32_t g = (c >> 8) & 0xFF;
    int32_t b = (c >> 16) & 0xFF;
    return raster::Bitmap::argb(255, r, g, b);
}

const CharStyle& RenderContext::style(int32_t charShapeId, int32_t lang) {
    if (lang < 0 || lang >= model::LANG_COUNT) lang = model::LANG_OTHER;
    int64_t key = (static_cast<int64_t>(charShapeId) << 4) | lang;
    auto it = styles_.find(key);
    if (it != styles_.end()) return it->second;

    const model::DocInfo& info = doc_.docInfo;
    model::CharShape cs;
    if (charShapeId >= 0 && charShapeId < static_cast<int32_t>(info.charShapes.size())) {
        cs = info.charShapes[static_cast<size_t>(charShapeId)];
    }
    CharStyle s;
    std::u16string face;
    const std::vector<model::FaceName>& faces = info.faceNames[lang];
    int32_t faceId = cs.faceIds[lang];
    if (faceId >= 0 && faceId < static_cast<int32_t>(faces.size())) face = faces[static_cast<size_t>(faceId)].name;
    if (face.empty() && !info.faceNames[model::LANG_HANGUL].empty()) {
        int32_t hid = cs.faceIds[model::LANG_HANGUL];
        const std::vector<model::FaceName>& hf = info.faceNames[model::LANG_HANGUL];
        if (hid >= 0 && hid < static_cast<int32_t>(hf.size())) face = hf[static_cast<size_t>(hid)].name;
    }
    s.fonts = fonts_.resolve(face, cs.bold(), cs.italic());
    s.metrics = font::HancomMetrics::find(face, cs.bold());
    double rel = cs.relSizes[lang] > 0 ? cs.relSizes[lang] / 100.0 : 1.0;
    s.size = (cs.baseSize > 0 ? cs.baseSize : 1000) * rel;
    s.scaleX = cs.ratios[lang] > 0 ? cs.ratios[lang] / 100.0 : 1.0;
    s.spacing = s.size * cs.spacings[lang] / 100.0;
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
    s.shadeColor = colorRef(cs.shadeColor);
    if (cs.shadeColor == -1 || cs.shadeColor == 0xFFFFFF) s.shadeColor = 0;
    return styles_.emplace(key, s).first->second;
}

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
                        font::HancomMetrics::find(hf[static_cast<size_t>(hid)].name, cs.bold()));
                }
            }
            it = hftSpace_.emplace(charShapeId, hft).first;
        }
        if (it->second) lang = model::LANG_HANGUL;
    }
    return style(charShapeId, lang);
}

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

bool RenderContext::tallInlineObject(const model::Paragraph& para) {
    int32_t tallest = 0;
    for (const model::LineSeg& s : para.lineSegs) tallest = std::max(tallest, s.lineHeight);
    for (const auto& c : para.controls) {
        if (!model::isObjectKind(c->kind())) continue;
        const model::ObjectPlacement* pl = LineLayout::placementOf(*c);
        if (pl != nullptr && pl->treatAsChar() && pl->height > tallest * 2 + 2000) return true;
    }
    return false;
}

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
    for (size_t j = 0; j < segs.size(); j++) {
        int32_t from = segs[j].textStart;
        int32_t to = j + 1 < segs.size() ? segs[j + 1].textStart : n;
        if (from < 0 || from > n || to < from) return false;
        if (segs[j].segmentWidth <= 0) continue;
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

const std::vector<model::LineSeg>& RenderContext::lineSegs(const model::Paragraph& para, double width) {
    if (!para.lineSegs.empty()) {
        auto u = usable_.find(&para);
        if (u == usable_.end()) u = usable_.emplace(&para, storedLinesUsable(para, doc_.docInfo)).first;
        if (u->second) return para.lineSegs;
    }
    auto it = brokenLines_.find(&para);
    if (it != brokenLines_.end()) return it->second;
    return brokenLines_.emplace(&para, LineBreaker::breakLines(*this, para, width)).first->second;
}

bool RenderContext::synthesized(const model::Paragraph& para) const {
    if (para.lineSegs.empty()) return true;
    auto u = usable_.find(&para);
    if (u != usable_.end()) return !u->second;
    return !storedLinesUsable(para, doc_.docInfo);
}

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

std::u16string RenderContext::formatParaHead(const model::ParaHead* levels, int32_t levelCount, int32_t level,
                                             const int32_t* counters) {
    const std::u16string& f = levels[level].format;
    std::u16string out;
    for (size_t i = 0; i < f.size(); i++) {
        char16_t c = f[i];
        if (c == u'^' && i + 1 < f.size()) {
            char16_t d = f[i + 1];
            int32_t l = -1;
            if (d == u'N' || d == u'n') l = level;
            else if (d >= u'1' && d <= u'9') l = d - u'1';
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

const CharStyle& RenderContext::paraHeadStyle(const model::Paragraph& para, const ParaHeadText& head) {
    int32_t shape = head.head != nullptr && head.head->charShapeId >= 0 &&
                            head.head->charShapeId < static_cast<int32_t>(doc_.docInfo.charShapes.size())
                        ? head.head->charShapeId
                        : para.charShapeAt(0);
    return style(shape, head.text.empty() ? static_cast<int32_t>(model::LANG_LATIN) : langOf(head.text[0]));
}

double RenderContext::paraHeadWidth(const model::Paragraph& para, const ParaHeadText& head) {
    const CharStyle& st = paraHeadStyle(para, head);
    double w = 0;
    for (char16_t c : head.text) w += LineLayout::advance(st, c, st.size);
    if (head.head == nullptr) return w;
    w += head.head->widthAdjust;
    w += head.head->textOffsetPercent ? st.size * head.head->textOffset / 100.0 : head.head->textOffset;
    return std::max(0.0, w);
}

char16_t RenderContext::bulletChar(char16_t c) {
    // Bullets from a symbol font (Wingdings layout in the private use area).
    if (c >= 0xF000 && c <= 0xF0FF) {
        int32_t alike = font::FontSet::symbolLookAlike(c);
        return static_cast<char16_t>(alike != 0 ? alike : 0x2022);
    }
    if (c == 0xAD) return u'-';  // soft hyphen used as a dash bullet
    return c;
}

std::u16string RenderContext::formatNumber(int32_t value, int32_t format) {
    std::u16string out;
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
    if ((format == 12 || format == 13 || format == 14 || format == 16) && value < 100) {
        static const char16_t hangul[10] = {0, u'\uC77C', u'\uC774', u'\uC0BC', u'\uC0AC', u'\uC624', u'\uC721', u'\uCE60', u'\uD314', u'\uAD6C'};
        static const char16_t hanja[10] = {0, u'\u4E00', u'\u4E8C', u'\u4E09', u'\u56DB', u'\u4E94', u'\u516D', u'\u4E03', u'\u516B', u'\u4E5D'};
        if ((format == 14 || format == 16) && value <= 10) {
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
    if (format == 15 && value <= 20) {
        out.push_back(static_cast<char16_t>(0x2460 + value - 1));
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

std::shared_ptr<const std::vector<uint8_t>> RenderContext::metafile(int32_t binDataId) {
    auto it = metafiles_.find(binDataId);
    if (it != metafiles_.end()) return it->second;
    std::shared_ptr<const std::vector<uint8_t>> result;
    const model::BinDataItem* item = doc_.findBinData(binDataId);
    if (item != nullptr && !item->data.empty()) {
        if (metafile::WmfPlayer::isWmf(item->data) || metafile::EmfPlayer::isEmf(item->data)) {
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

} // namespace render
} // namespace hwpimg
