// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.render.ParagraphRenderer
//
// [한글] 문단과 문단 목록을 그린다.
//
// Draws paragraphs: one stored line at a time for the page body, or whole
// paragraph lists for table cells, headers, footers, text boxes and notes.
// Coordinates are HWPUNIT on the page.
#pragma once

#include "hwpimg/model/Document.h"
#include "hwpimg/render/Device.h"
#include "hwpimg/render/RenderContext.h"

#include <cstdint>
#include <vector>

namespace hwpimg {
namespace render {

class ParagraphRenderer {
public:
    /// Draws line `segIndex` of `para`. `areaX` is the left edge of the column or cell
    /// (the segment's columnStart is added), `lineTop` the top of the line.
    static void drawLine(RenderContext& ctx, Device& dev, const model::Paragraph& para,
                         const std::vector<model::LineSeg>& segs, int32_t segIndex, double areaX, double lineTop,
                         double areaWidth);

    /// Draws a paragraph list with its top-left corner at (x, y), including the floating
    /// objects anchored in it.
    static void drawList(RenderContext& ctx, Device& dev, const std::vector<model::Paragraph>& paras, double x,
                         double y, double width);

    /// Draws a list written vertically (text box with vertical writing): each stored line is a
    /// column read top to bottom, the first column at `right`, the next ones to its left.
    /// Characters stay upright. `length` is the column length (the box's inner height).
    /// [한글] 세로쓰기 목록을 그린다. 저장된 줄 하나가 세로 단 하나이고(위에서 아래로), 첫 단이 오른쪽 끝,
    /// 다음 단은 그 왼쪽에 놓인다. 글자는 세워서 그린다.
    /// Draws stored line `line` of a paragraph as one vertical column whose right edge is at
    /// `right`, characters from `top` downwards. `ownWidth`: characters other than CJK advance by
    /// their own width (the body of a vertically written section).
    /// [한글] 줄 하나를 세로 단 하나로 그린다 (오른쪽 끝 right, 위 끝 top 부터 아래로).
    static void drawLineVertical(RenderContext& ctx, Device& dev, const model::Paragraph& para,
                                 const std::vector<model::LineSeg>& segs, size_t line, double right, double top,
                                 bool ownWidth = false, double length = 0, int32_t direction = 2);
    static void drawListVertical(RenderContext& ctx, Device& dev, const std::vector<model::Paragraph>& paras,
                                 double right, double top, double length, int32_t direction = 2);

    /// Height of a caption above or below an object, with its gap; 0 without one or beside the object.
    static double captionHeight(RenderContext& ctx, const model::Control& control);

    /// Height of a paragraph list's content (bottom of its last line).
    /// Top of every line of a list relative to its top, per paragraph (stored positions, run on
    /// past split points; flowed positions for paragraphs without stored lines).
    /// How far tables placed like characters in stored line `line` reach below the stored line
    /// height (they grew since the layout was stored); 0 when they fit.
    static double inlineOverflow(RenderContext& ctx, const model::Paragraph& para,
                                 const std::vector<model::LineSeg>& segs, size_t line);
    /// Marks the stored lines of a list stale when they run over a table above and below text;
    /// true when it did.
    static bool discardStaleLines(RenderContext& ctx, const std::vector<model::Paragraph>& paras, double width);
    /// Top of each line of a list; `columns`, when given, receives each line's column (lists laid
    /// out in columns start a column where their stored positions start again).
    static std::vector<std::vector<double>> lineTops(RenderContext& ctx, const std::vector<model::Paragraph>& paras,
                                                     double width, std::vector<int32_t>* columns = nullptr);
    /// Bottom of the objects of the list placed beside or above and below the text of their
    /// paragraph (they can reach below the last line).
    static double floatExtent(RenderContext& ctx, const std::vector<model::Paragraph>& paras, double width,
                              bool inCell = false);
    /// How far objects behind or in front of the text (textWrap 2, 3), anchored to their
    /// paragraph, reach from the top of the list. A cell or text box aligned to the middle or the
    /// bottom is not lowered so far that they pass its bottom.
    /// [한글] 글 뒤·글 앞 배치로 문단 기준에 놓인 개체가 목록 맨 위에서 닿는 깊이. 칸·글상자의 세로 정렬이
    /// 이 개체를 아래 끝 밖으로 밀지 않게 할 때 쓴다.
    static double layeredExtent(RenderContext& ctx, const std::vector<model::Paragraph>& paras, double width,
                                bool inCell = false);
    /// [한글] 어울림·위아래 배치로 문단 기준에 놓인 개체가 목록 맨 위에서 닿는 깊이.
    /// How far objects with text around them, or above and below them, reach from the top of the list.
    static double flowingExtent(RenderContext& ctx, const std::vector<model::Paragraph>& paras, double width);
    static double listHeight(RenderContext& ctx, const std::vector<model::Paragraph>& paras, double width);
    /// Where the floating objects of each paragraph of a list are placed from (relative to the
    /// list's top), given lineTops(): the first line's top, or where the paragraph began when the
    /// stored layout put its first line below a table placed above and below text anchored in it.
    static std::vector<double> floatTops(RenderContext& ctx, const std::vector<model::Paragraph>& paras,
                                         double width, const std::vector<std::vector<double>>& tops);
    /// floatTops() for one paragraph whose first line is at `top` and whose predecessor ends at `prevEnd`.
    static double floatAnchorTop(RenderContext& ctx, const model::Paragraph& para, double top, double prevEnd, bool stored = false);
    /// [한글] 칸마다 쪽을 나눈 표의 칸에서 문단 k 의 떠 있는 개체를 놓을 기준 위치.
    /// Where the floating objects of paragraph `k` go in a cell split by layout::CellPager.
    static double cellFloatTop(RenderContext& ctx, const std::vector<model::Paragraph>& paras,
                               const std::vector<std::vector<double>>& tops, size_t k);

    /// Offset of the line holding `control`'s anchor from the paragraph's first line.
    static double anchorOffset(RenderContext& ctx, const model::Paragraph& para, const model::Control& control,
                               double width);
    /// A floating object of a list and where it goes.
    struct FloatSpot {
        const model::Control* control;
        double x, y, height;
        bool stacked;  // moved below another object it may not overlap
    };
    /// Positions of the floating objects anchored in `para`. Objects kept with the text that may
    /// not overlap stack below each other, as Hancom places them.
    /// `listTop`: top of the cell list holding `para`; objects of a cell do not go above it
    /// (Hancom 2024). Unlimited by default.
    static std::vector<FloatSpot> floatSpots(RenderContext& ctx, const model::Paragraph& para, double paraTop,
                                             double areaX, double areaWidth, double listTop = -1e18);

    /// Draws the floating (not treat-as-char) objects anchored in `para` whose layer matches:
    /// -1 any, otherwise the object's text wrap (2 behind text, 3 in front, 0/1 with text).
    static void drawFloats(RenderContext& ctx, Device& dev, const model::Paragraph& para, double paraTop,
                           double areaX, double areaWidth, int32_t layer, double listTop = -1e18);
};

} // namespace render
} // namespace hwpimg
