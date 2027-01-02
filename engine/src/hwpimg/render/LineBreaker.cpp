// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/render/LineBreaker.h"

#include "hwpimg/font/TextPainter.h"
#include "hwpimg/render/LineLayout.h"
#include "hwpimg/render/EquationRenderer.h"
#include "hwpimg/render/RenderContext.h"
#include "hwpimg/render/ParagraphRenderer.h"
#include "hwpimg/render/TableRenderer.h"

#include <algorithm>
#include <cmath>

namespace hwpimg {
namespace render {

namespace {

// [한글] 줄 나누기 (파일에 쓸 수 있는 줄 정보가 없을 때). 글자 갈래 판별 도우미.
bool isHangul(int32_t c) {
    return (c >= 0xAC00 && c <= 0xD7A3) || (c >= 0x1100 && c <= 0x11FF) || (c >= 0x3130 && c <= 0x318F);
}

bool isIdeograph(int32_t c) {
    return (c >= 0x4E00 && c <= 0x9FFF) || (c >= 0x3400 && c <= 0x4DBF) || (c >= 0xF900 && c <= 0xFAFF) ||
           (c >= 0x3040 && c <= 0x30FF) || (c >= 0x3300 && c <= 0x33FF);
}

bool isLatinLetter(int32_t c) {
    return (c >= 'A' && c <= 'Z') || (c >= 'a' && c <= 'z') || (c >= '0' && c <= '9') || (c >= 0xC0 && c <= 0x24F);
}

// Characters that may not begin a line (closing marks and punctuation).
// [한글] 줄 맨 앞에 오면 안 되는 글자 (닫는 괄호, 마침표, 쉼표 등; 한컴 금칙 기본값).
bool startForbidden(int32_t c) {
    switch (c) {
        case ')': case ']': case '}': case ',': case '.': case ':': case ';': case '!': case '?':
        case '%': case 0x2019: case 0x201D: case 0x3001: case 0x3002: case 0x3009: case 0x300B:
        case 0x300D: case 0x300F: case 0x3011: case 0x3015: case 0xFF09: case 0xFF0C: case 0xFF0E:
        case 0xFF1A: case 0xFF1B: case 0xFF01: case 0xFF1F: case 0xFF05: case 0x00B7: case 0x2026:
        case 0x2025: case 0x00B0: case 0x2032: case 0x2033: case 0x2103: case 0x30FB: case 0x318D:
            return true;
        default:
            return false;
    }
}

// Characters that may not end a line (opening marks).
// [한글] 줄 맨 끝에 오면 안 되는 글자 (여는 괄호, 따옴표 등).
bool endForbidden(int32_t c) {
    switch (c) {
        case '(': case '[': case '{': case '<': case 0x2018: case 0x201C: case 0x3008: case 0x300A: case 0x300C:
        case 0x300E: case 0x3010: case 0x3014: case 0xFF08:
            return true;
        default:
            return false;
    }
}

// [한글] 한글처럼 글자마다 나뉘는 부호: 전각 부호, 화살표, 수학 기호, 도형, 낫표 (저장된 줄에서 확인).
// Symbols that break like Hangul: full-width marks, arrows, mathematical signs, shapes and corner brackets.
bool isWideSymbol(int32_t c) {
    return c == 0xF7 || c == 0xD7 || (c >= 0x2190 && c <= 0x22FF) || (c >= 0x25A0 && c <= 0x26FF) || (c >= 0x3001 && c <= 0x303F) ||
           (c >= 0xFF01 && c <= 0xFF5E);
}

} // namespace

// [한글] text[k] 앞에서 줄을 나눌 수 있는지.
// 공백 뒤는 언제나 가능, 금칙 글자 앞뒤는 불가. 영문 단어 안은 latinUnit==2(글자 단위)일 때만,
// 한글은 otherUnit==1(글자 단위)일 때만 글자 사이에서 나눈다. 한자는 글자마다 나눌 수 있다.
bool LineBreaker::canBreakBefore(const std::u16string& text, size_t k, int32_t latinUnit, int32_t otherUnit) {
    if (k == 0 || k >= text.size()) return false;
    int32_t c = text[k];
    int32_t prev = text[k - 1];
    if (c >= 0xDC00 && c <= 0xDFFF) return false;  // inside a surrogate pair
    if (prev == ' ' || prev == 0x3000 || prev == 0x2007) return true;
    if (prev == model::SOFT_HYPHEN) return true;  // [한글] 숨은 하이픈 뒤에서 나눌 수 있다
    // [한글] 가운뎃점 대신 쓰는 아래아(ㆍ)는 글자 단위로 나누는 문단에서 줄 머리에 올 수 있다 (저장된 줄 391개 가운데 388개).
    // The letter used as a middle dot may start a line where Hangul breaks between letters.
    if (c == 0x318D && otherUnit == 1 && isHangul(prev)) return true;
    if (startForbidden(c) || endForbidden(prev)) return false;
    // [한글] 영문을 글자 단위로 나누면 숫자와 반각 부호 사이에서도 나눈다 ("-----" 등, 저장된 줄 1,301개에서 확인).
    // Where Latin breaks between letters, so do digits and ASCII marks.
    if (latinUnit == 2 && (c < 0x80 || prev < 0x80)) return true;
    if (otherUnit == 1) {
        // [한글] 여는 괄호는 뒤따르는 글자를 따른다: 괄호 안이 한글로 시작하면 영문이나 부호 뒤에서도 그 앞에서 나눈다.
        // An opening bracket goes with what follows it: before one holding Hangul a line may break after anything.
        if (endForbidden(c)) {
            size_t next = k + 1;
            while (next < text.size() && endForbidden(text[next])) next++;
            if (next < text.size() && (isHangul(text[next]) || isIdeograph(text[next]))) return true;
        }
        if ((isWideSymbol(c) && c != 0xFF5E) || isWideSymbol(prev)) return true;
    }
    bool cl = isLatinLetter(c);
    bool pl = isLatinLetter(prev);
    if (cl && pl) return latinUnit == 2;
    if (isIdeograph(c) || isIdeograph(prev)) return true;
    if (isHangul(c) || isHangul(prev)) return otherUnit == 1;
    return false;
}

// [한글] 줄 높이에 더할 줄 간격(HWPUNIT). 종류: 고정값(설정값 - 글자 높이), 여백만 지정(설정값 그대로),
// 최소(설정값 - 글자 높이, 0 이상), 글자에 따라(%; 글자 높이 x (비율-100)/100).
double LineBreaker::lineSpacing(const model::ParaShape& ps, double lineHeight) {
    switch (ps.lineSpacingType) {
        case model::LineSpacingType::Fixed:
            return std::max(0.0, ps.lineSpacing - lineHeight);
        case model::LineSpacingType::BetweenLines:
            return ps.lineSpacing;
        case model::LineSpacingType::AtLeast:
            return std::max(0.0, ps.lineSpacing - lineHeight);
        default:
            return lineHeight * (ps.lineSpacing - 100) / 100.0;
    }
}

// [한글] 문단을 주어진 너비(문단 여백 제외)에 맞춰 줄로 나눈다.
// 글자마다 폭과 높이를 구하고(글자처럼 취급한 개체는 개체 크기와 바깥 여백, 표는 내용에 맞춰 늘어난 높이),
// 넣을 수 있는 데까지 채운 뒤 마지막으로 나눌 수 있는 자리에서 자른다. 나눌 자리가 없으면 글자 단위로 자른다.
// 결과 줄마다 시작 위치, 세로 위치, 줄 높이, 글자 높이, 기준선, 줄 간격을 한글과 같은 방식으로 채운다.
std::vector<model::LineSeg> LineBreaker::breakLines(RenderContext& ctx, const model::Paragraph& para, double width) {
    return breakLines(ctx, para, width, nullptr);
}

std::vector<model::LineSeg> LineBreaker::breakLines(RenderContext& ctx, const model::Paragraph& para, double width,
                                                    const std::vector<int32_t>* starts) {
    const model::ParaShape& ps = ctx.paraShape(para.paraShapeId);
    double segWidth = std::max(1.0, width - ps.leftMargin - ps.rightMargin);
    std::vector<const model::Control*> objects;
    std::vector<const model::Control*> fields;
    LineLayout::inlineControls(para, objects, fields);

    // Widths and heights per UTF-16 index (second half of a surrogate pair gets 0).
    size_t n = para.text.size();
    std::vector<double> widths(n, 0.0);
    std::vector<double> heights(n, 0.0);
    // [한글] 글자마다 더해지는 자간. 줄 끝 글자의 자간은 줄에 들어가는지 볼 때 세지 않는다 (저장된 줄 약 5만 개에서 확인).
    // Letter spacing of each character. That of a line's last character does not count when the line is filled.
    std::vector<double> spacings(n, 0.0);
    // [한글] 줄 기준선은 글자와 개체의 기준선 위 높이 가운데 가장 큰 값이다 (수식이 든 저장된 줄 9,507개에서 확인).
    // The line's baseline lies below its top by the largest ascent of its characters and objects.
    std::vector<double> ascents(n, 0.0);
    std::vector<bool> isObject(n, false);
    // [한글] 글자처럼 놓인 표·그림·도형. 앞 글자가 무엇이든 그 앞에서, 줄 머리에 올 수 있는 글자라면 그 뒤에서 줄을 나눌 수 있다.
    // 수식은 앞뒤 글자와 한 낱말로 묶인다 (저장된 줄 48개와 21개에서 확인).
    // Tables, pictures and shapes set as characters: a line may break before them after any character, and after them
    // before any that may start a line. An equation stays with the word around it.
    std::vector<bool> loose(n, false);
    std::vector<double> marks(n, 0.0);  // 개체 글자 자신의 크기 / the size of an object's own character
    size_t objIdx = 0;
    size_t fieldIdx = 0;
    // [한글] 줄 높이는 상대 크기와 위·아래 첨자로 줄거나 늘기 전의 글자 크기를 따른다 (저장된 줄 236개에서 예외 없음).
    // Line heights follow the font size before the relative size and super- or subscript apply.
    double defaultHeight = ctx.style(para.charShapeAt(0), model::LANG_HANGUL).lineSize;
    for (size_t k = 0; k < n;) {
        int32_t units = 1;
        int32_t cp = font::TextPainter::codePointAt(para.text, k, units);
        const CharStyle& st = ctx.styleFor(para.charShapeAt(static_cast<int32_t>(k)), cp);
        heights[k] = st.lineSize;
        if (cp == model::OBJECT_CHAR) {
            marks[k] = st.lineSize;
            if (objIdx < objects.size()) {
                const model::ObjectPlacement* pl = LineLayout::placementOf(*objects[objIdx]);
                if (pl != nullptr && pl->treatAsChar() && para.lineSegs.empty() && objects[objIdx]->kind() == model::ControlKind::Equation) {
                    pl = EquationRenderer::refit(ctx, static_cast<const model::EquationControl&>(*objects[objIdx]));
                }
                if (pl != nullptr && pl->treatAsChar()) {
                    loose[k] = objects[objIdx]->kind() != model::ControlKind::Equation;
                    widths[k] = pl->width + pl->outerMargin[0] + pl->outerMargin[1];
                    double objH = pl->height;
                    if (objects[objIdx]->kind() == model::ControlKind::Table) {
                        // Rows grow to fit their text.
                        const auto& table = static_cast<const model::TableControl&>(*objects[objIdx]);
                        objH = TableRenderer::inlineHeight(ctx, table);
                    }
                    const model::Caption& cap = objects[objIdx]->caption;
                    if (cap.list >= 0 && cap.list < static_cast<int32_t>(objects[objIdx]->lists.size()) &&
                        (cap.side == 2 || cap.side == 3)) {
                        objH += ParagraphRenderer::listHeight(
                                    ctx, objects[objIdx]->lists[static_cast<size_t>(cap.list)], pl->width) +
                                cap.gap;
                    }
                    heights[k] = objH + pl->outerMargin[2] + pl->outerMargin[3];
                    isObject[k] = !pl->affectsLineSpacing();
                    if (objects[objIdx]->kind() == model::ControlKind::Equation) {
                        ascents[k] = pl->outerMargin[2] + ctx.equationAscent(static_cast<const model::EquationControl&>(*objects[objIdx]));
                    }
                } else {
                    heights[k] = st.lineSize;
                }
            }
            objIdx++;
        } else if (cp == '\t') {
            // 너비는 줄에서의 자리에 따라 다르므로 줄을 채울 때 구한다 / set while the line is filled
        } else if (cp == model::FIELD_CHAR) {
            if (fieldIdx < fields.size() && fields[fieldIdx]->kind() == model::ControlKind::Compose) {
                const auto* g = static_cast<const model::GenericControl*>(fields[fieldIdx]);
                widths[k] = LineLayout::composeWidth(ctx, para.charShapeAt(static_cast<int32_t>(k)), *g);
            }
            fieldIdx++;
        } else if (cp != '\n' && cp != '\r') {
            widths[k] = LineLayout::charWidth(st, cp);
            spacings[k] = widths[k] - LineLayout::advance(st, cp, st.size);
            // [한글] 세로쓰기: 한중일 글자는 정사각 칸만큼 내려간다 (drawLineVertical 과 같은 규칙).
            if (ctx.verticalText && cp >= 0x2E80) widths[k] = std::max(widths[k], st.size);
        }
        k += static_cast<size_t>(units);
    }

    std::vector<model::LineSeg> segs;
    double y = ps.spacingBefore;
    size_t lineStart = 0;
    bool first = true;
    const double condense = ps.minSpace() / 100.0;
    const int32_t latinUnit = ps.latinBreakUnit();
    const int32_t otherUnit = ps.nonLatinBreakUnit();
    // [한글] '한 줄로 입력' 문단은 아무리 길어도 나누지 않는다. 그릴 때 줄 너비에 맞게 좁힌다 (LineLayout, issue9085의 한컴 2024 PDF).
    // A one-line paragraph is never broken; it is narrowed to the line when drawn.
    const bool oneLine = ps.oneLine() || para.oneLine;
    const RenderContext::ParaHeadText* head = ctx.paraHead(para);
    double headWidth = head != nullptr ? ctx.paraHeadWidth(para, *head) : 0.0;
    const model::TabDef* tabs = ctx.tabDef(ps.tabDefId);
    const double tabLeft = std::max(0, ps.leftMargin);
    while (true) {
        double indentOff = first ? LineLayout::firstIndent(ctx, para, segWidth) : LineLayout::hangingIndent(ctx, para, segWidth);
        if (!first && head != nullptr && head->head != nullptr && head->head->autoIndent) {
            indentOff = std::max(indentOff, std::max(0, ps.indent) + headWidth);
        }
        double avail = segWidth - indentOff - (first ? headWidth : 0.0);
        double w = 0;          // width of the line so far
        double shrink = 0;     // how much its inner spaces may shrink
        bool hasText = false;  // spaces before the first character never shrink
        double textEnd = 0;    // where the last character that is no space ends
        size_t k = lineStart;
        size_t lastBreak = 0;  // index the line may end before, 0 = none
        // [한글] 정해진 줄 시작 위치가 있으면 다음 시작 위치(또는 강제 줄바꿈)까지가 한 줄이다.
        size_t forcedEnd = n;
        if (starts != nullptr) {
            for (int32_t st : *starts) {
                if (st > static_cast<int32_t>(lineStart)) {
                    forcedEnd = std::min(n, static_cast<size_t>(st));
                    break;
                }
            }
        }
        while (starts != nullptr && k < forcedEnd) {
            char16_t c = para.text[k];
            k++;
            if (c == '\n' || c == '\r') break;
        }
        while (starts == nullptr && k < n) {
            char16_t c = para.text[k];
            if (c == '\n' || c == '\r') {
                k++;
                break;
            }
            bool space = c == ' ' || c == 0x3000;
            if (!space && k > lineStart &&
                (loose[k] || (loose[k - 1] && !startForbidden(c)) || canBreakBefore(para.text, k, latinUnit, otherUnit))) {
                lastBreak = k;
            }
            if (c == '\t') {
                double follow = 0;
                size_t j = k + 1;
                for (; j < n && para.text[j] != '\t' && para.text[j] != '\n' && para.text[j] != '\r'; j++) follow += widths[j];
                int32_t leader = 0;
                const double pen = indentOff + (first ? headWidth : 0.0) + w;
                widths[k] = LineLayout::tabEnd(tabs, pen, tabLeft, segWidth, follow, j >= n || para.text[j] != '\t', leader) - pen;
            }
            // [한글] 빈칸을 줄이지 않고 잰 글이 이미 줄 너비를 채웠으면 그 뒤로 새 낱말을 시작하지 않는다. 빈칸을 줄이는 것은 줄에
            // 걸친 낱말을 마저 넣을 때뿐이다 (저장된 줄 약 2만 5천 개에서 확인).
            // No new word starts once the text fills the line with its spaces at full width: shrinking them only makes
            // room for the word that crosses the line's end.
            if (!oneLine && !space && shrink > 0 && para.text[k - 1] == ' ' && textEnd >= avail) break;
            if (!oneLine && !space && k > lineStart && w + widths[k] - spacings[k] - shrink > avail + 0.5) {
                // [한글] 나눌 자리가 없어 글자 단위로 자를 때, 줄 맨 앞에 올 수 없는 글자(닫는 괄호 등)는
                // 다음 줄로 넘기지 않고 이 줄 끝에 붙인다 (한컴 2024: 글자 사이를 좁혀 한 줄에 넣는다).
                // Forced in-word breaks keep a closing mark on this line; the line is squeezed.
                if (lastBreak > lineStart) {
                    k = lastBreak;
                    break;
                }
                if (!startForbidden(c)) break;
            }
            w += widths[k];
            if (space) {
                if (hasText) shrink += (widths[k] - spacings[k]) * condense;
            } else if (widths[k] > 0) {
                hasText = true;
                textEnd = w;
            }
            k++;
            if (space) lastBreak = k;
        }
        double h = 0;
        double ascent = 0;
        double textH = 0;  // tallest text, without objects: percent line spacing follows it
        for (size_t i = lineStart; i < k; i++) {
            h = std::max(h, heights[i]);
            ascent = std::max(ascent, ascents[i] > 0 ? ascents[i] : heights[i] * 0.85);
            textH = std::max(textH, isObject[i] ? marks[i] : std::max(heights[i], marks[i]));
        }
        // [한글] 마지막 줄의 높이와 줄 간격은 문단 끝 표시의 글자 크기도 센다. 개체만 있는 줄의 줄 간격은 개체 글자와 문단 끝
        // 표시 가운데 큰 크기를 따른다 (저장된 줄 335개에서 예외 없음).
        // The paragraph end mark counts in the last line's height and spacing; a line of objects alone takes its spacing
        // from the larger of the object characters and the end mark.
        if (k >= n) {
            const double endSize = ctx.style(para.charShapeAt(static_cast<int32_t>(n)), model::LANG_HANGUL).lineSize;
            h = std::max(h, endSize);
            ascent = std::max(ascent, endSize * 0.85);
            textH = std::max(textH, endSize);
        }
        if (h <= 0) h = defaultHeight;
        if (textH <= 0) textH = defaultHeight;
        model::LineSeg seg;
        seg.textStart = static_cast<int32_t>(lineStart);
        seg.vertPos = static_cast<int32_t>(std::lround(y));
        seg.lineHeight = static_cast<int32_t>(std::lround(h));
        seg.textHeight = seg.lineHeight;
        seg.baselineGap = static_cast<int32_t>(std::lround(ascent > 0 ? ascent : h * 0.85));
        seg.lineSpacing = static_cast<int32_t>(std::lround(
            ps.lineSpacingType == model::LineSpacingType::Percent ? lineSpacing(ps, textH) : lineSpacing(ps, h)));
        seg.columnStart = ps.leftMargin;
        seg.segmentWidth = static_cast<int32_t>(std::lround(segWidth));
        segs.push_back(seg);
        y += seg.lineHeight + seg.lineSpacing;
        first = false;
        if (k >= n) break;
        if (k <= lineStart) k = lineStart + 1;  // always make progress
        lineStart = k;
    }
    return segs;
}

} // namespace render
} // namespace hwpimg
