// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.render.TableRenderer
//
// [한글] 표 배치 계산, 쪽 경계에서 자를 위치 계산, 표 그리기.
//
// Draws a table: column and row boundaries are solved from the cell sizes,
// then cell backgrounds, cell paragraphs (with vertical alignment) and
// borders. A range of rows can be drawn on its own for tables split across
// pages.
#pragma once

#include "hwpimg/model/Document.h"
#include "hwpimg/render/Device.h"
#include "hwpimg/render/RenderContext.h"
#include "hwpimg/render/TableGeometry.h"

#include <cstdint>
#include <vector>

namespace hwpimg {
namespace render {

class TableRenderer {
public:
    /// Boundaries from the stored cell sizes; rows grow where a cell's text needs more height.
    /// Cached per table in the context.
    static const TableGeometry& geometry(RenderContext& ctx, const model::TableControl& table);

    /// Cell padding (the table's when the cell has none).
    static const int32_t* padding(const model::TableControl& table, const model::TableCell& cell);

    /// Draws the whole table with its top-left corner at (x, y).
    static void draw(RenderContext& ctx, Device& dev, const model::TableControl& table, double x, double y);

    /// Draws the part of the table between sliceTop and sliceBottom (table coordinates)
    /// with sliceTop at page position y. `skip`: blank rest of the split row the part starts in
    /// that is left out (the rows below move up by it; see sliceSkip).
    static void drawSlice(RenderContext& ctx, Device& dev, const model::TableControl& table, double x, double y,
                          double sliceTop, double sliceBottom, double skip = 0);

    /// Height of the title rows repeated at the top of each continued part: the leading rows
    /// made only of header cells, when the table repeats them; 0 otherwise.
    static double headerHeight(RenderContext& ctx, const model::TableControl& table);

    /// Where to end a slice that starts at `from` and may be `space` tall: the last row
    /// boundary that fits, or inside a row too tall for a page, between two text lines.
    static double cut(RenderContext& ctx, const model::TableControl& table, double from, double space,
                      double pageHeight = 0);
    /// Where the last part of a table ends when it starts at `from` inside its last row:
    /// below the cells' remaining lines instead of at the stored row bottom. Hancom stores the
    /// row of a split cell as tall as both parts including the unused room at the bottom of
    /// the earlier page; on the new page the row takes only what its remaining lines need.
    /// Returns the full table height when `from` is not inside the last row.
    static double tailBottom(RenderContext& ctx, const model::TableControl& table, double from);
    /// Where the remaining content of the row that `from` falls inside ends (its cells' lines and
    /// objects below `from`, plus bottom padding), at most the row's stored bottom. Returns the
    /// stored row bottom when a cell crossing `from` reaches into a later row, and `from` when
    /// `from` is on a row boundary.
    static double restBottom(RenderContext& ctx, const model::TableControl& table, double from);
    /// The most blank room a part starting at `sliceTop` inside a row (not the last) can leave
    /// out: the row keeps at least what its remaining content needs. 0 when the part does not
    /// reach the row's bottom.
    static double sliceSkip(RenderContext& ctx, const model::TableControl& table, double sliceTop, double sliceBottom);

    /// Where the next part starts after a part ending at `end`: the bottom of the row that
    /// `end` is inside when nothing of that row (no line, no object) is left below `end`.
    /// Hancom stores a row it split as tall as the room left on the earlier page, so the rest
    /// is empty there. Returns `end` otherwise.
    /// [한글] `end` 에서 끝난 조각 다음 조각의 시작 위치. `end` 가 든 행에 그 아래로 남은 줄이나
    /// 개체가 없으면 그 행 아래 경계, 아니면 `end`.
    static double nextPartTop(RenderContext& ctx, const model::TableControl& table, double end);

private:
    static std::vector<double> solve(int32_t count, const std::vector<int32_t>& starts,
                                     const std::vector<int32_t>& spans, const std::vector<int32_t>& sizes,
                                     double total, std::vector<int32_t>* emptyRows = nullptr);
};

} // namespace render
} // namespace hwpimg
