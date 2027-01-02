// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/render/LineLayout.h"

#include "hwpimg/font/HancomMetrics.h"
#include "hwpimg/font/TextPainter.h"

#include <algorithm>
#include <cmath>

namespace hwpimg {
namespace render {

namespace {
// [한글] 한 줄 안의 글자 배치. 탭 정의가 없을 때 기본 탭 간격 4000 HWPUNIT.
const double DEFAULT_TAB = 4000.0;  // HWPUNIT between default tab stops


bool isSpace(int32_t cp) {
    return cp == 0x20 || cp == 0x3000 || cp == 0xA0;
}
} // namespace

// [한글] 문단의 컨트롤을 개체(표·그림·도형)와 필드(쪽 번호, 각주 등)로 나눠 텍스트 속 순서대로 담는다.
void LineLayout::inlineControls(const model::Paragraph& para, std::vector<const model::Control*>& objects,
                                std::vector<const model::Control*>& fields) {
    for (const auto& c : para.controls) {
        if (model::isObjectKind(c->kind())) objects.push_back(c.get());
        else if (model::isFieldControl(c->kind())) fields.push_back(c.get());
    }
}

// [한글] 개체 컨트롤의 배치 정보(크기, 위치, 글자처럼 취급 등). 배치가 없는 컨트롤은 nullptr.
const model::ObjectPlacement* LineLayout::placementOf(const model::Control& control) {
    switch (control.kind()) {
        case model::ControlKind::Table:
            return &static_cast<const model::TableControl&>(control).placement;
        case model::ControlKind::Picture:
            return &static_cast<const model::PictureControl&>(control).placement;
        default: {
            const auto* g = dynamic_cast<const model::GenericControl*>(&control);
            if (g != nullptr && g->hasPlacement) return &g->placement;
            return nullptr;
        }
    }
}

// [한글] 필드 컨트롤이 화면에 보일 글자: 각주/미주 번호 '1)', 겹침 글자, 쪽 번호, 전체 쪽 수,
// 그림/표/수식 번호, 각주/미주 번호(앞뒤 장식 포함). 알 수 없으면 빈 문자열.
std::u16string LineLayout::fieldText(RenderContext& ctx, const model::Control& control) {
    if (control.kind() == model::ControlKind::Footnote || control.kind() == model::ControlKind::Endnote) {
        auto it = ctx.noteNumbers.find(&control);
        int32_t n = it != ctx.noteNumbers.end() ? it->second : 1;
        return RenderContext::formatNote(n, ctx.noteShapeOf(control));
    }
    const auto* g = dynamic_cast<const model::GenericControl*>(&control);
    if (g == nullptr) return u"";
    if (control.kind() == model::ControlKind::Compose) return g->composeText;
    if (g->numberType == 0) return RenderContext::formatNumber(ctx.pageNumber, g->numberFormat);
    if (g->numberType == 6) return RenderContext::formatNumber(ctx.totalPages, g->numberFormat);
    if (g->numberType >= 3 && g->numberType <= 5 && control.kind() == model::ControlKind::AutoNumber) {
        return RenderContext::formatNumber(ctx.objectNumber(control), g->numberFormat);
    }
    if (g->numberType == 1 || g->numberType == 2) {
        model::NoteShape ns = g->numberType == 2 || ctx.inEndnote ? ctx.endnoteShape : ctx.footnoteShape;
        // [한글] 번호 컨트롤에 적힌 모양이 우선이고, 없으면(0) 구역의 각주 모양을 따른다.
        if (g->numberFormat != 0) ns.numberFormat = g->numberFormat;
        return RenderContext::formatNote(ctx.currentNote, ns);
    }
    return u"";
}

// [한글] 한글이 글자를 재는 단위 (HWPUNIT). The unit Hancom measures characters in.
static const double WIDTH_UNIT = 4;

// [한글] 글자 크기에 대한 글자 폭의 비율 (장평 앞): 한컴 글자 폭 표가 있으면 그것을, 없으면 내장 글꼴의 폭을 쓴다.
// Advance as a fraction of the font size, before the character scale.
static double widthRatio(const CharStyle& style, int32_t codePoint) {
    // [한글] 고정폭 빈칸(U+2007 로 읽음)은 글꼴과 관계없이 글자 크기의 1/4 폭이다. 한컴 2024 PDF 35개 문서에서
    // 앞뒤 글자의 간격으로 잰 값이다 (자간과 장평을 뺀 값).
    // A fixed-width space is a quarter of the font size wide, whatever the font.
    if (codePoint == 0x2007) return 0.25;
    // [한글] '글꼴에 어울리는 빈칸'을 끈 글자(기본)의 빈칸은 글꼴과 관계없이 글자 크기의 절반 폭이다
    // (한컴 2024: 맑은 고딕처럼 빈칸이 좁은 글꼴도 절반 폭으로 놓는다).
    // Without "use font space" a space is half the font size wide, whatever the font.
    // [한글] 묶음 빈칸(U+00A0)도 같다. / So is a non-breaking space.
    if ((codePoint == ' ' || codePoint == 0xA0) && !style.fontSpace) return 0.5;
    // [한글] 숨은 하이픈은 폭이 없다 (줄 끝에서만 '-' 를 그린다).
    if (codePoint == model::SOFT_HYPHEN) return 0;
    int32_t w = font::HancomMetrics::width(style.metrics, codePoint);
    if (w >= 0 && style.bold) w += font::HancomMetrics::boldExtra(style.metrics, codePoint);
    if (w >= 0) return w / 1000.0;
    return font::TextPainter::advance(*style.fonts, codePoint, 1000.0, 1.0) / 1000.0;
}

// [한글] 한글은 글자를 1/1800 인치(4 HWPUNIT) 단위로 잰다: 글자 크기와 거기에 장평을 곱한 값은 끝수를 버리고 글자 폭은 반올림한다.
// 함초롬바탕 10pt 의 한글은 970 이 아니라 972, 10.5pt 글자는 1050 이 아니라 1048 이다 (한컴 PDF의 글자 자리 약 14만 개에서 잼).
// Hancom measures characters in 1/1800 inch (4 HWPUNIT): the font size and its scaled width are cut down to whole units
// and the advance is rounded (measured on about 140,000 characters of its PDFs).
double LineLayout::advance(const CharStyle& style, int32_t codePoint, double size) {
    const double width = std::floor(style.scaleX * std::floor(size / WIDTH_UNIT + 1e-6) + 1e-6);
    // [한글] 글자 크기로 정해지는 빈칸(1/2, 1/4)은 끝수를 버린다. Spaces set as a share of the font size are cut down.
    const bool shareOfSize = codePoint == 0x2007 || ((codePoint == ' ' || codePoint == 0xA0) && !style.fontSpace);
    return std::floor(widthRatio(style, codePoint) * width + (shareOfSize ? 1e-6 : 0.5 + 1e-7)) * WIDTH_UNIT;
}

// [한글] 한컴이 사용자 영역 글자 조각으로 쓰는 10 이상의 원문자/네모 숫자를 숫자로 읽는다.
// frame: 1 원, 3 네모. 해당하지 않으면 -1.
int32_t LineLayout::circledNumber(const std::u16string& text, int32_t* frame) {
    // Hancom writes circled and boxed numbers past the Unicode set as overlapping private-use
    // digit pieces: circled tens U+F0288.., ones U+F0292..; boxed tens U+F02B9.., ones
    // U+F02C3..; three-digit circled hundreds U+F0490.., tens U+F049A.., ones U+F04A4...
    std::vector<int32_t> cps;
    for (size_t k = 0; k < text.size();) {
        int32_t units = 1;
        cps.push_back(font::TextPainter::codePointAt(text, k, units));
        k += static_cast<size_t>(units);
    }
    auto digit = [](int32_t cp, int32_t base) { return cp >= base && cp < base + 10 ? cp - base : -1; };
    // [한글] 한 자리 네모 숫자 1~9 는 U+F02B1~U+F02B9 한 글자 (문단 앞 번호로 쓰는 글자 겹치기).
    // A one-digit boxed number 1-9 is a single piece U+F02B1..U+F02B9.
    if (cps.size() == 1 && cps[0] >= 0xF02B1 && cps[0] <= 0xF02B9) {
        if (frame != nullptr) *frame = 3;
        return cps[0] - 0xF02B0;
    }
    if (cps.size() == 2) {
        int32_t t = digit(cps[0], 0xF0288), o = digit(cps[1], 0xF0292);
        if (t >= 0 && o >= 0) {
            if (frame != nullptr) *frame = 1;
            return t * 10 + o;
        }
        t = digit(cps[0], 0xF02B9);
        o = digit(cps[1], 0xF02C3);
        if (t >= 0 && o >= 0) {
            if (frame != nullptr) *frame = 3;
            return t * 10 + o;
        }
    } else if (cps.size() == 3) {
        int32_t h = digit(cps[0], 0xF0490), t = digit(cps[1], 0xF049A), o = digit(cps[2], 0xF04A4);
        if (h >= 0 && t >= 0 && o >= 0) {
            if (frame != nullptr) *frame = 1;
            return h * 100 + t * 10 + o;
        }
    }
    return -1;
}

// [한글] 겹침 글자의 폭 (composeWidth): 원문자와 틀 안에 펼친 글자는 전각 한 칸, 그 밖은 겹친 글자 중 가장 넓은 폭.
bool LineLayout::spreadInFrame(const model::GenericControl* compose) {
    if (compose == nullptr || !compose->composeSpread || compose->composeText.size() < 2) return false;
    if (compose->composeFrame != 1 && compose->composeFrame != 3) return false;
    for (char16_t c : compose->composeText) {
        if (c < 0x21 || (c >= 0xD800 && c < 0xF900)) return false;  // frame marks and private-use pieces
    }
    return true;
}

double LineLayout::composeWidth(RenderContext& ctx, int32_t charShapeId, const model::GenericControl& compose) {
    const std::u16string& text = compose.composeText;
    // A circled number takes a full-width cell.
    if (circledNumber(text) >= 0 || spreadInFrame(&compose)) return ctx.style(charShapeId, model::LANG_HANGUL).size;
    // Overlapping characters share one cell as wide as the widest of them.
    double w = 0;
    for (size_t k = 0; k < text.size();) {
        int32_t units = 1;
        int32_t cp = font::TextPainter::codePointAt(text, k, units);
        const CharStyle& st = ctx.styleFor(charShapeId, cp);
        w = std::max(w, charWidth(st, cp));
        k += static_cast<size_t>(units);
    }
    return w;
}

// [한글] 스타일의 크기로 잰 글자 폭.
double LineLayout::charWidth(const CharStyle& style, int32_t codePoint) {
    double w = advance(style, codePoint, style.size);
    // [한글] 자간은 글자 폭에 대한 비율이고, 같은 단위로 반올림한다 (반은 0에서 먼 쪽으로).
    // Letter spacing is a share of the advance, rounded to the same unit (halves away from zero).
    const double extra = w / WIDTH_UNIT * style.spacing;
    return w + std::round(extra + (extra < 0 ? -1e-7 : 1e-7)) * WIDTH_UNIT;
}

// [한글] 한 줄(LineSeg)의 글자와 개체를 가로로 배치해 항목 목록을 만든다.
// 정렬(양쪽/왼쪽/가운데/오른쪽/배분/나눔), 탭(정의된 탭과 기본 탭, 채움선), 자간, 들여쓰기·내어쓰기,
// 문단 머리, 필드 글자, 글자처럼 취급한 개체의 자리를 반영한다.
double LineLayout::firstIndent(RenderContext& ctx, const model::Paragraph& para, double width) {
    const double indent = std::max(0, ctx.paraShape(para.paraShapeId).indent);
    if (indent <= 0) return 0;
    const double size = ctx.style(para.charShapeAt(0), model::LANG_HANGUL).size;
    return width - indent < size * 1.2 ? 0 : indent;
}

double LineLayout::hangingIndent(RenderContext& ctx, const model::Paragraph& para, double width) {
    const double indent = std::max(0, -ctx.paraShape(para.paraShapeId).indent);
    if (indent <= 0) return 0;
    const double size = ctx.style(para.charShapeAt(0), model::LANG_HANGUL).size;
    return width - indent < size * 1.2 ? 0 : indent;
}

double LineLayout::tabEnd(const model::TabDef* tabs, double pen, double left, double width, double follow, bool lastTab,
                          int32_t& leader) {
    double stop = -1;
    int32_t type = 0;
    leader = 0;
    if (tabs != nullptr) {
        for (const model::TabStop& t : tabs->stops) {
            // [한글] 뒤따르는 글이 들어가지 않는 오른쪽·가운데 탭은 건너뛴다.
            // A right or centre stop without room for the text that follows is passed over.
            const double need = t.type == 1 || t.type == 3 ? follow : t.type == 2 ? follow / 2 : 0;
            if (t.position - left - need > pen + 1) {
                stop = std::min(static_cast<double>(t.position) - left, width);
                type = t.type;
                leader = t.leader;
                break;
            }
        }
        if (stop < 0 && tabs->autoTabRight && lastTab) {
            stop = width;
            type = 1;
        }
    }
    if (stop < 0) stop = (std::floor((pen + left) / DEFAULT_TAB) + 1) * DEFAULT_TAB - left;
    double next = stop;
    if (type == 1 || type == 3) next = stop - follow;
    else if (type == 2) next = std::min(stop - follow / 2, std::max(stop, width) - follow);
    return std::max(next, pen);
}

std::vector<LineLayout::Item> LineLayout::layout(RenderContext& ctx, const model::Paragraph& para,
                                                 const std::vector<model::LineSeg>& segs, int32_t segIndex,
                                                 double areaWidth) {
    std::vector<Item> items;
    if (segIndex < 0 || segIndex >= static_cast<int32_t>(segs.size())) return items;
    const model::LineSeg& seg = segs[static_cast<size_t>(segIndex)];
    int32_t textLen = static_cast<int32_t>(para.text.size());
    int32_t start = std::max(0, std::min(seg.textStart, textLen));
    int32_t end = segIndex + 1 < static_cast<int32_t>(segs.size()) ? segs[static_cast<size_t>(segIndex) + 1].textStart
                                                                     : textLen;
    end = std::max(start, std::min(end, textLen));
    const model::ParaShape& ps = ctx.paraShape(para.paraShapeId);
    bool firstLine = segIndex == 0;
    bool lastLine = segIndex + 1 == static_cast<int32_t>(segs.size());
    const double lineWidth = seg.segmentWidth > 0 ? seg.segmentWidth : areaWidth;
    double indentOff = firstLine ? firstIndent(ctx, para, lineWidth) : hangingIndent(ctx, para, lineWidth);
    const RenderContext::ParaHeadText* head = ctx.paraHead(para);
    if (!firstLine && head != nullptr && head->head != nullptr && head->head->autoIndent) {
        // Automatic hanging indent: later lines start under the text after the number.
        indentOff = std::max(indentOff, std::max(0, ps.indent) + ctx.paraHeadWidth(para, *head));
    }
    double width = seg.segmentWidth > 0 ? seg.segmentWidth : areaWidth;
    // [한글] 내어쓰기·들여쓰기가 줄 너비 이상이면(좁은 칸의 "9 / 월" 등) 한컴 2024는 그 줄을 들이지 않고 줄 너비
    // 안에 놓는다. 들이면 줄이 칸 밖으로 나가 잘려 보이지 않는다.
    // An indent as wide as the line or wider is not applied; the line would sit outside the cell.
    if (indentOff >= width) indentOff = 0;
    double avail = std::max(0.0, width - indentOff);

    std::vector<const model::Control*> objects;
    std::vector<const model::Control*> fields;
    inlineControls(para, objects, fields);
    size_t objIdx = 0;
    size_t fieldIdx = 0;
    for (int32_t k = 0; k < start; k++) {
        if (para.text[static_cast<size_t>(k)] == model::OBJECT_CHAR) objIdx++;
        else if (para.text[static_cast<size_t>(k)] == model::FIELD_CHAR) fieldIdx++;
    }

    // 1. Characters with natural widths.
    for (int32_t k = start; k < end;) {
        int32_t units = 1;
        int32_t cp = font::TextPainter::codePointAt(para.text, static_cast<size_t>(k), units);
        Item it;
        it.index = k;
        it.codePoint = cp;
        int32_t shapeId = para.charShapeAt(k);
        if (cp == '\t') {
            it.kind = TAB;
            it.style = &ctx.style(shapeId, model::LANG_LATIN);
        } else if (cp == '\n' || cp == '\r') {
            it.kind = BREAK;
            it.style = &ctx.style(shapeId, model::LANG_LATIN);
        } else if (cp == model::OBJECT_CHAR) {
            it.kind = OBJECT;
            it.style = &ctx.style(shapeId, model::LANG_LATIN);
            if (objIdx < objects.size()) {
                it.control = objects[objIdx];
                const model::ObjectPlacement* pl = ctx.refitted(*it.control);
                if (pl == nullptr) pl = placementOf(*it.control);
                if (pl != nullptr && pl->treatAsChar()) {
                    it.width = pl->width + pl->outerMargin[0] + pl->outerMargin[1];
                }
            }
            objIdx++;
        } else if (cp == model::FIELD_CHAR) {
            it.kind = FIELD;
            it.style = &ctx.style(shapeId, model::LANG_LATIN);
            if (fieldIdx < fields.size()) {
                it.control = fields[fieldIdx];
                it.fieldText = fieldText(ctx, *it.control);
                bool note = it.control->kind() == model::ControlKind::Footnote ||
                            it.control->kind() == model::ControlKind::Endnote;
                double size = it.style->size * (note ? NOTE_MARK_SIZE : 1.0);
                if (it.control->kind() == model::ControlKind::Compose) {
                    it.width = composeWidth(ctx, shapeId, static_cast<const model::GenericControl&>(*it.control));
                } else {
                    for (char16_t c : it.fieldText) {
                        it.width += advance(*it.style, c, size);
                    }
                }
            }
            fieldIdx++;
        } else {
            it.kind = CHAR;
            it.style = &ctx.styleFor(shapeId, cp);
            it.width = charWidth(*it.style, cp);
        }
        items.push_back(std::move(it));
        k += units;
    }

    // Paragraph number or bullet before the first line.
    if (firstLine && head != nullptr) {
        {
            Item it;
            it.kind = FIELD;
            it.index = start;
            it.style = &ctx.paraHeadStyle(para, *head);
            it.fieldText = head->text;
            it.width = ctx.paraHeadWidth(para, *head);
            items.insert(items.begin(), std::move(it));
        }
    }

    // 2. Pen positions with tab stops (measured from the segment's left edge).
    const model::TabDef* tabs = ctx.tabDef(ps.tabDefId);
    // [한글] 탭 자리는 줄의 왼쪽이 아니라 문단 왼쪽 여백이 시작하는 곳에서 재고, 줄 오른쪽 끝을 넘지 않는다.
    // Tab stops count from where the paragraph's left margin starts and never pass the end of the line.
    const double left = std::max(0, ps.leftMargin);
    double pen = indentOff;
    bool hasTab = false;
    for (size_t i = 0; i < items.size(); i++) {
        Item& it = items[i];
        it.x = pen;
        if (it.kind != TAB) {
            pen += it.width;
            continue;
        }
        hasTab = true;
        // Width of the text that follows, up to the next tab, for right/centre stops.
        double follow = 0;
        for (size_t j = i + 1; j < items.size() && items[j].kind != TAB; j++) follow += items[j].width;
        bool lastTab = true;
        for (size_t j = i + 1; j < items.size(); j++) {
            if (items[j].kind == TAB) lastTab = false;
        }
        int32_t leader = 0;
        const double next = tabEnd(tabs, pen, left, width, follow, lastTab, leader);
        it.width = next - pen;
        it.leader = leader;
        pen = next;
    }

    // 3. Alignment.
    double lineEnd = indentOff;
    size_t firstVisible = 0;
    size_t lastVisible = 0;
    bool anyVisible = false;
    bool endsWithBreak = false;
    for (size_t i = 0; i < items.size(); i++) {
        const Item& it = items[i];
        if (it.kind == BREAK) {
            endsWithBreak = true;
            continue;
        }
        if (it.kind == CHAR && isSpace(it.codePoint)) continue;
        lineEnd = it.x + it.width;
        if (!anyVisible) firstVisible = i;
        lastVisible = i;
        anyVisible = true;
    }
    double used = lineEnd;  // from the segment's left edge
    double limit = indentOff + avail;
    model::Align align = ps.align();
    if (used > limit + 1 && anyVisible && used > indentOff) {
        // [한글] 글이 줄보다 넓으면 한컴 2024는 먼저 낱말 사이 빈칸을 문단의 '공백 최소값'까지 좁히고, 그래도 넘치는
        // 만큼만 글자를 좁힌다 (PDF에서 잼: 최소값 20% 문단의 빈칸은 폭의 0.8 배에서 멈춘다).
        // Text wider than its line: the spaces between words narrow first, down to the paragraph's minimum
        // space, and only what is still over is taken from the characters.
        double room = 0;
        double chars = 0;
        for (size_t i = 0; i <= lastVisible; i++) {
            const bool space = i >= firstVisible && items[i].kind == CHAR && items[i].codePoint == ' ';
            if (space) room += items[i].width; else chars += items[i].width;
        }
        const double over = used - limit;
        const double least = ps.minSpace() / 100.0;
        double spaceScale = 1;
        double charScale = 1;
        if (hasTab || room <= 0 || chars <= 0) {
            spaceScale = charScale = avail / (used - indentOff);
        } else {
            spaceScale = 1 - std::min(over / room, least);
            charScale = 1 - std::max(0.0, over - room * least) / chars;
        }
        double pen = items.empty() ? 0 : indentOff;
        double old = indentOff;
        for (size_t i = 0; i < items.size(); i++) {
            Item& it = items[i];
            const bool space = i >= firstVisible && it.kind == CHAR && it.codePoint == ' ';
            const double f = space ? spaceScale : charScale;
            pen += (it.x - old) * charScale;  // gaps between items, if any
            old = it.x + it.width;
            it.x = pen;
            it.width *= f;
            it.squeeze = f;
            pen += it.width;
        }
        return items;
    }
    double extra = limit - used;
    if (!anyVisible || extra <= 0) return items;
    bool justify = align == model::Align::Justify && !lastLine && !endsWithBreak;
    bool distribute = align == model::Align::Distribute || align == model::Align::Divide;
    if (hasTab && !distribute) justify = false;
    if (justify || (distribute && lastVisible > 0)) {
        // Spread over the spaces inside the line, or between all characters when there are none.
        // [한글] 줄 첫머리의 빈칸은 늘리지 않는다 (한컴 2024 PDF). Spaces at the start of the line keep their width.
        size_t spaces = 0;
        for (size_t i = firstVisible; i < lastVisible; i++) {
            if (items[i].kind == CHAR && (items[i].codePoint == ' ' || items[i].codePoint == 0x3000)) spaces++;
        }
        // [한글] 배분 정렬은 글자 사이를, 나눔 정렬은 낱말 사이만 벌린다. 빈칸이 없는 나눔 줄은 왼쪽에 그대로 둔다
        // (n061 92쪽의 한컴 2024 PDF).
        // Distribute spreads the characters, Divide only the words: a divided line without spaces stays left.
        if (align == model::Align::Divide && spaces == 0) return items;
        bool useSpaces = spaces > 0 && align != model::Align::Distribute;
        size_t gaps = useSpaces ? spaces : lastVisible;
        if (gaps == 0) return items;
        double per = extra / static_cast<double>(gaps);
        double shift = 0;
        for (size_t i = 0; i < items.size(); i++) {
            items[i].x += shift;
            if (i >= lastVisible) continue;
            bool gap = useSpaces ? i >= firstVisible && (items[i].kind == CHAR && (items[i].codePoint == ' ' || items[i].codePoint == 0x3000)) : true;
            if (gap) {
                items[i].width += per;
                shift += per;
            }
        }
        return items;
    }
    double offset = 0;
    if (align == model::Align::Center) offset = extra / 2;
    else if (align == model::Align::Right) offset = extra;
    if (offset != 0) {
        for (Item& it : items) it.x += offset;
    }
    return items;
}

} // namespace render
} // namespace hwpimg
