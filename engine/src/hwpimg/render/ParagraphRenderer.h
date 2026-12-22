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
    static double floatExtent(RenderContext& ctx, const std::vector<model::Paragraph>& paras, double width);
    static double listHeight(RenderContext& ctx, const std::vector<model::Paragraph>& paras, double width);
    /// Where the floating objects of each paragraph of a list are placed from (relative to the
    /// list's top), given lineTops(): the first line's top, or where the paragraph began when the
    /// stored layout put its first line below a table placed above and below text anchored in it.
    static std::vector<double> floatTops(RenderContext& ctx, const std::vector<model::Paragraph>& paras,
                                         double width, const std::vector<std::vector<double>>& tops);
    /// floatTops() for one paragraph whose first line is at `top` and whose predecessor ends at `prevEnd`.
    static double floatAnchorTop(RenderContext& ctx, const model::Paragraph& para, double top, double prevEnd);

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
    static std::vector<FloatSpot> floatSpots(RenderContext& ctx, const model::Paragraph& para, double paraTop,
                                             double areaX, double areaWidth);

    /// Draws the floating (not treat-as-char) objects anchored in `para` whose layer matches:
    /// -1 any, otherwise the object's text wrap (2 behind text, 3 in front, 0/1 with text).
    static void drawFloats(RenderContext& ctx, Device& dev, const model::Paragraph& para, double paraTop,
                           double areaX, double areaWidth, int32_t layer);
};

} // namespace render
} // namespace hwpimg
