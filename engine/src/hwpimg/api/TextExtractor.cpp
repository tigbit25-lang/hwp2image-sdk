// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/api/TextExtractor.h"

namespace hwpimg {
namespace api {

using model::Control;
using model::ControlKind;
using model::Paragraph;

// [한글] 문서의 텍스트를 뽑는다 (구역 순서대로, 문단마다 줄바꿈).
std::u16string TextExtractor::extract(const model::Document& doc) {
    std::u16string out;
    for (const model::Section& s : doc.sections) {
        appendParagraphs(s.paragraphs, out, 0);
    }
    return out;
}

// [한글] 문단 글자를 덧붙인다 (제어 문자 제외). 문단 안의 표·글상자 같은 개체 내용과
// 각주/미주, 머리말/꼬리말은 그 문단 뒤에 이어 붙인다. 중첩 깊이 16 제한.
void TextExtractor::appendParagraphs(const std::vector<Paragraph>& paras, std::u16string& out, int32_t depth) {
    if (depth > 16) return; // guard against pathological nesting
    for (const Paragraph& p : paras) {
        size_t objectIndex = 0;
        std::vector<const Control*> objects;
        for (const auto& c : p.controls) {
            if (model::isObjectKind(c->kind())) {
                objects.push_back(c.get());
            }
        }
        for (char16_t ch : p.text) {
            if (ch == model::OBJECT_CHAR) {
                if (objectIndex < objects.size()) {
                    appendControl(*objects[objectIndex++], out, depth + 1);
                }
            } else if (ch != model::FIELD_CHAR && ch != model::SOFT_HYPHEN) {  // 숨은 하이픈은 글자로 내지 않는다
                out.push_back(ch);
            }
        }
        out.push_back(u'\n');
        // Footnotes/endnotes, headers and footers follow their paragraph.
        for (const auto& c : p.controls) {
            ControlKind k = c->kind();
            if (k == ControlKind::Footnote || k == ControlKind::Endnote || k == ControlKind::Header
                || k == ControlKind::Footer) {
                appendControl(*c, out, depth + 1);
            }
        }
    }
}

// [한글] 컨트롤 하나의 내용: 표는 칸 사이를 탭, 줄 사이를 줄바꿈으로; 그 밖은 안의 문단 목록을 차례로.
void TextExtractor::appendControl(const Control& c, std::u16string& out, int32_t depth) {
    if (c.kind() == ControlKind::Table) {
        const model::TableControl& t = static_cast<const model::TableControl&>(c);
        int32_t lastRow = -1;
        bool first = true;
        if (!out.empty() && out.back() != u'\n') out.push_back(u'\n');
        for (const model::TableCell& cell : t.cells) {
            if (!first) out.push_back(cell.row != lastRow ? u'\n' : u'\t');
            first = false;
            lastRow = cell.row;
            if (cell.listIndex < 0 || cell.listIndex >= static_cast<int32_t>(c.lists.size())) continue;
            std::u16string cellText;
            appendParagraphs(c.lists[cell.listIndex], cellText, depth);
            while (!cellText.empty() && cellText.back() == u'\n') cellText.pop_back();
            for (char16_t& ch : cellText) {
                if (ch == u'\n') ch = u' ';
            }
            out += cellText;
        }
        out.push_back(u'\n');
        return;
    }
    for (const auto& list : c.lists) {
        appendParagraphs(list, out, depth);
    }
    if (depth > 16) return;
    for (const auto& child : c.children) {
        appendControl(*child, out, depth + 1);
    }
}

} // namespace api
} // namespace hwpimg
