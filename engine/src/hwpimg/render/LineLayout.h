// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.render.LineLayout (Item -> hwpimg.render.LineLayout.Item)
//
// [한글] 한 줄 안의 글자/개체 위치를 정한다.
//
// Places the characters of one stored line segment: advances from the
// fonts, tab stops, inline objects and fields, then alignment (justify,
// centre, right, distribute). When the text measures wider than the
// segment (our fonts differ from the authoring program's), positions are
// compressed to fit.
#pragma once

#include "hwpimg/model/Document.h"
#include "hwpimg/render/CharStyle.h"
#include "hwpimg/render/RenderContext.h"

#include <cstdint>
#include <string>
#include <vector>

namespace hwpimg {
namespace render {

class LineLayout {
public:
    // [한글] 본문에 붙는 각주·미주 번호는 글자 크기의 0.75배이고 0.21배만큼 올라간다 (한컴 2024 PDF에서 잼).
    // Note reference marks: size and rise as fractions of the font size.
    static constexpr double NOTE_MARK_SIZE = 0.75;
    static constexpr double NOTE_MARK_RISE = 0.21;

    static constexpr int32_t CHAR = 0;
    static constexpr int32_t TAB = 1;
    static constexpr int32_t OBJECT = 2;   // inline (treat-as-char) object, or anchor of a floating one
    static constexpr int32_t FIELD = 3;    // footnote mark, page number ...
    static constexpr int32_t BREAK = 4;    // line/paragraph break, zero width

    class Item {
    public:
        int32_t kind = CHAR;
        int32_t index = 0;          // into Paragraph::text
        int32_t codePoint = 0;
        double x = 0;               // HWPUNIT from the segment's left edge (columnStart)
        double width = 0;
        const CharStyle* style = nullptr;
        const model::Control* control = nullptr;  // OBJECT and FIELD
        std::u16string fieldText;   // FIELD
        int32_t leader = 0;         // TAB: leader line type
        double squeeze = 1.0;       // horizontal glyph scale when the line had to be compressed
    };

    /// Lays out line `segIndex` of `para`. `segs` are the paragraph's segments (stored or synthesized);
    /// `areaWidth` is used when the segment has no width.
    static std::vector<Item> layout(RenderContext& ctx, const model::Paragraph& para,
                                    const std::vector<model::LineSeg>& segs, int32_t segIndex, double areaWidth);

    /// Object and field controls of a paragraph in text order (the k-th OBJECT_CHAR / FIELD_CHAR).
    static void inlineControls(const model::Paragraph& para, std::vector<const model::Control*>& objects,
                               std::vector<const model::Control*>& fields);

    /// Placement of an object control, or null when it has none.
    static const model::ObjectPlacement* placementOf(const model::Control& control);

    /// Text shown for a field control.
    static std::u16string fieldText(RenderContext& ctx, const model::Control& control);

    /// The number a Compose control's private-use digit pieces spell, or -1; `frame` is set to
    /// 1 for a circled and 3 for a boxed number.
    static int32_t circledNumber(const std::u16string& text, int32_t* frame = nullptr);

    /// Whether a Compose control writes several characters side by side inside a circle or rectangle.
    /// [한글] 원·네모 틀 안에 글자 여럿을 나란히 쓰는 겹침 글자인지.
    static bool spreadInFrame(const model::GenericControl* compose);

    /// Width of the cell that overlapping characters (a Compose control) share.
    static double composeWidth(RenderContext& ctx, int32_t charShapeId, const model::GenericControl& compose);

    /// [한글] 첫 줄 들여쓰기. 들여쓰고 나면 글자 하나 남짓도 남지 않는 줄은 들여쓰지 않는다 (issue7816의 한컴 2020 PDF: 줄 너비 45356,
    /// 글자 1000에서 43856은 들여 쓰고 44306부터는 쓰지 않음).
    /// First line indent, not used where it would leave room for hardly one character.
    static double firstIndent(RenderContext& ctx, const model::Paragraph& para, double width);
    /// [한글] 둘째 줄부터의 내어쓰기. 첫 줄 들여쓰기처럼 글자 하나 남짓도 남지 않는 좁은 줄에는 쓰지 않는다 (보도자료 표의 한컴 2022 PDF).
    /// Hanging indent of the later lines, with the same limit.
    static double hangingIndent(RenderContext& ctx, const model::Paragraph& para, double width);

    /// [한글] 자리 pen(줄 왼쪽 끝에서 잰 값)에 있는 탭이 끝나는 자리. follow 는 다음 탭까지의 글 너비, leader 는 채움 모양.
    /// Where a tab at `pen` ends, measured from the line's left edge; `follow` is the width of the text up to the next tab.
    static double tabEnd(const model::TabDef* tabs, double pen, double left, double width, double follow, bool lastTab,
                         int32_t& leader);

    /// Width of a character in HWPUNIT (advance plus letter spacing).
    static double charWidth(const CharStyle& style, int32_t codePoint);
    // Advance without letter spacing: Hancom widths when known, else the font's own.
    static double advance(const CharStyle& style, int32_t codePoint, double size);
};

} // namespace render
} // namespace hwpimg
