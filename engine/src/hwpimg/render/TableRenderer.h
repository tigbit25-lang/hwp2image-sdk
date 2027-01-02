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
    // [한글] y 에 걸친 칸 가운데 가운데·아래 정렬로 내용이 칸 위에서 떨어져 그려지는 칸이 있는가.
    // Whether a cell crossing y has its content lowered by middle or bottom alignment.
    static bool alignedCellAt(RenderContext& ctx, const model::TableControl& table, double y);
    // [한글] y 에 칸 속 줄이 걸치는 칸이 있는가 (위쪽 정렬 기준 자리). Whether a cell line crosses y.
    static bool lineCrosses(RenderContext& ctx, const model::TableControl& table, double y);
    // [한글] 행 r 이 쪽에 나뉘어 저장되었는지 (칸 줄 배치의 세로 위치가 되돌아감). 줄 배치가 없으면 true.
    // Whether row r was saved split across pages (a cell's stored line positions restart).
    static bool rowSavedSplit(const model::TableControl& table, int32_t r);
    // 칸 문단에 저장된 줄 배치가 하나라도 있는지 (없으면 표의 저장 높이를 믿지 않는다).
    static bool hasStoredLines(const model::TableControl& table);
    /// [한글] 줄을 직접 나눈 문단에서 글자처럼 놓인 표의 높이. 칸에도 저장된 줄 배치가 없으면 표의 저장 높이는 낡은 값이라
    /// 행 높이 합을 쓴다.
    /// Height of a table set as a character in a line broken here. Without stored lines in its cells the
    /// table's stored height is stale and the sum of its rows counts.
    static double inlineHeight(RenderContext& ctx, const model::TableControl& table);
    static const TableGeometry& geometry(RenderContext& ctx, const model::TableControl& table);

    /// Cell padding (the table's when the cell has none).
    static const int32_t* padding(const model::TableControl& table, const model::TableCell& cell);

    /// Draws the whole table with its top-left corner at (x, y).
    static void draw(RenderContext& ctx, Device& dev, const model::TableControl& table, double x, double y);

    /// Draws the part of the table between sliceTop and sliceBottom (table coordinates)
    /// with sliceTop at page position y.
    /// carry: per cell (index in table.cells), the top of the line the previous part did not draw
    /// (see carriedLines), drawn at the top of this part; -1 or empty = none.
    static void drawSlice(RenderContext& ctx, Device& dev, const model::TableControl& table, double x, double y,
                          double sliceTop, double sliceBottom, double fill = 0,
                          const std::vector<double>* carry = nullptr, double used = 1e18);
    /// [한글] 조각을 그릴 때 앞 조각에서 넘어온 줄을 맨 위로 내려 그리면 그 칸의 아래 줄들도 함께 밀린다. 밀려서 이
    /// 조각 끝(end) 아래로 나가 그려지지 않는 줄은, 원래 자리로는 이 조각 안이라도 다음 조각 맨 위에 그려야 한다
    /// (한컴 2024). 칸마다 그 첫 줄의 위(표 좌표)를 돌려준다 (없으면 -1). carry 는 이 조각의 것.
    /// Per cell, the top of the first line this part does not draw because the lines moved down to
    /// its top push it below `end`, though it lies above `end` where stored; -1 for none.
    /// [한글] 다음 조각의 시작(top)에서 칸의 첫 줄을 맨 위로 내려 그리면(drawSlice 의 shift) 그 칸의 남은 줄이 행 아래
    /// 경계를 넘어 마지막 줄이 잘릴 수 있다. 한컴 2024는 그 줄들을 모두 그린다. 그럴 때 다음 조각을 그만큼 위(이 조각
    /// 끝 end 위)에서 시작해 남은 줄이 행 안에 들어가게 한다. 이 조각에서 이미 다 그린 줄이 다시 그려지면 그대로 둔다.
    /// The start of the next part, moved up from `top` (not above lines `end` already drew whole) so
    /// that the lines moved down to its top still fit inside their row; `top` when not needed.
    /// [한글] 줄과 줄 사이의 빈 자리에서 끝난 조각(end) 다음 조각의 시작: 넘어가는 첫 줄이 칸 위 여백과 문단 위 간격만 두고
    /// 새 쪽 맨 위에 온다. 떠 있는 개체가 끝을 가로지르면 -1.
    /// Start of the part after one that ended in the space between lines at `end`; -1 when an object crosses it.
    static double gapStart(RenderContext& ctx, const model::TableControl& table, double end);
    /// [한글] 다음 조각이 이 조각 끝(end)에 걸친 줄의 아래 끝 이후(top)에서 시작하면, 그 줄을 다음 조각 맨 위에
    /// 내려 그리도록 carry 에 그 줄 위를 적는다 (이미 적힌 칸은 그대로).
    /// Records in `carry` the lines crossing `end` that end above the next part's start `top`.
    static void carryCrossing(RenderContext& ctx, const model::TableControl& table, double end, double top,
                              std::vector<double>& carry);
    static double carryFitTop(RenderContext& ctx, const model::TableControl& table, double top, double end,
                              const std::vector<double>& carry);
    static std::vector<double> carriedLines(RenderContext& ctx, const model::TableControl& table, double sliceTop,
                                            double end, const std::vector<double>& carry);

    /// Height of the title rows repeated at the top of each continued part: the leading rows
    /// made only of header cells, when the table repeats them; 0 otherwise.
    static double headerHeight(RenderContext& ctx, const model::TableControl& table);

    /// Tables inside cells whose title rows repeat at the top of a continued part (one per cell at most).
    struct NestedHeader {
        struct Title {
            const model::TableControl* table = nullptr;  // the table inside the cell
            double x = 0;       // its left edge, from the outer table's left edge
            double height = 0;  // its title rows' height
        };
        std::vector<Title> titles;
        double height = 0;  // the tallest title (0 = nothing repeats)
    };
    /// The title rows of a table inside a cell that a part starting at `sliceTop` cuts through,
    /// when that table repeats them and they lie wholly above the cut. Hancom 2024 draws them
    /// at the top of the continued part and the rest of the cell below them.
    /// [한글] 칸 속 표가 제목 행 반복을 켜 두었고 조각 위 경계(sliceTop)가 그 표를 가로지르면(제목
    /// 행은 앞 조각에 다 있음), 이어지는 조각 맨 위에 그 표의 제목 행을 다시 그린다 (한컴 2024).
    static NestedHeader nestedHeader(RenderContext& ctx, const model::TableControl& table, double sliceTop);

    /// [한글] 칸 속 표를 `space` 안에서 자를 위치 (cut 에 제목 행과 저장된 쪽 나눔 규칙을 더함). 0 이면 통째로 넘긴다.
    /// Where a table inside a cell is cut within `space`; 0 when it moves on whole.
    static double nestedCut(RenderContext& ctx, const model::TableControl& table, double space, double pageHeight);
    /// [한글] 칸이 하나뿐인 셀 나눔 표의 조각: 한컴 2024는 마지막 줄 아래에 칸 아래 여백을 두고 끝내고(end), 다음 조각은 첫 줄 위에
    /// 칸 위 여백을 두고 시작한다(next). 떠 있는 개체가 걸리면 false 이고 그대로 둔다 (n012, n074 59~62쪽).
    /// A part of a one-cell table ends its bottom padding below the last line; the next part starts its top
    /// padding above the first one. `carry`: the next part's first line when the line above it reaches into that part. False (nothing changed) when a floating object is in the way.
    static bool oneCellPart(RenderContext& ctx, const model::TableControl& table, double from,
                            double& end, double& next, std::vector<double>& carry);
    /// [한글] 자르는 위치(at) 바로 위에 저장된 줄의 세로 위치가 되돌아간 줄이 있으면 그 줄 위로 올린 위치, 아니면 at.
    /// `at` raised to a line just above it where the stored positions start over; otherwise `at`.
    static double storedCut(RenderContext& ctx, const model::TableControl& table, double from, double at);
    /// [한글] 이 조각의 마지막 줄 아래에 칸 아래 여백이 들어갈 자리가 없고(target 은 늘리는 끝) 저장된 줄 위치가 그 줄에서
    /// 되돌아갔으면, 한컴이 그 줄부터 다음 쪽에 둔 것이므로 그 위에서 자른다. 아니면 end.
    /// Cuts above the part's last line when it leaves no room for the padding and its stored position starts over.
    static double tightCut(RenderContext& ctx, const model::TableControl& table, double from, double end, double target);

    /// Where to end a slice that starts at `from` and may be `space` tall: the last row
    /// boundary that fits, or inside a row too tall for a page, between two text lines.
    static double cut(RenderContext& ctx, const model::TableControl& table, double from, double space,
                      double pageHeight = 0);
    /// Where the last part of a table ends when it starts at `from` inside its last row:
    /// below the cells' remaining lines instead of at the stored row bottom. Hancom stores the
    /// row of a split cell as tall as both parts including the unused room at the bottom of
    /// the earlier page; on the new page the row takes only what its remaining lines need.
    /// Returns the full table height when `from` is not inside the last row.
    /// [한글] used: 앞 조각들이 그 행의 저장 높이에서 내용 말고 더 쓴 높이. 한컴 2024는 저장 높이에서 그만큼 뺀 나머지와 남은
    /// 줄 높이 가운데 큰 쪽을 쓴다. 주지 않으면 남은 줄 높이만 쓴다.
    /// used: how much of the row's stored height the earlier parts took beyond their content; the last part
    /// keeps the rest of the stored height. Without it only the remaining lines count.
    static double tailBottom(RenderContext& ctx, const model::TableControl& table, double from,
                             const std::vector<double>* carry = nullptr, double used = 1e18);
    /// [한글] 행 경계(end)에서 끊긴 조각을 쪽 끝까지 늘리면(fill), 그 경계를 가로지르는 걸친 칸은 늘린 자리에 온전히 들어가는
    /// 줄까지 이 쪽에 둔다 (n061 552쪽의 한컴 2024 PDF). 이 칸의 글이 끝나는 자리를 돌려주고, 다음 줄의 위를 next 에 적는다.
    /// In a part cut on a row edge and filled down, a cell spanning that edge keeps the lines that fit whole in the
    /// filled room. Returns where its text ends (`end` when nothing more fits); `next` gets the top of its next line.
    static double filledCellEnd(RenderContext& ctx, const model::TableControl& table, size_t ci, double sliceTop, double end,
                                double fill, double* next);
    /// [한글] filledCellEnd 로 더 그린 칸마다 다음 조각(top 에서 시작)의 첫 줄을 carry 에 적는다.
    /// Notes in `carry` the next line of each cell that filledCellEnd extended, for the part starting at `top`.
    static void carryFilled(RenderContext& ctx, const model::TableControl& table, double sliceTop, double end, double fill, double top,
                            std::vector<double>& carry);
    /// [한글] 여러 행에 걸친 칸은 저장 높이가 그 행들의 높이 합을 정한다. end 에서 끝난 조각이 쪽 끝까지 늘어났거나(fill)
    /// 남은 빈 자리를 건너뛰었으면(next) 그만큼을 이미 쓴 것이므로, 걸친 마지막 행을 그만큼 줄이거나 늘려 합을 맞춘다.
    /// A spanning cell's stored height fixes the total of its rows: what a part used beyond its slice (its fill, or
    /// less when an empty rest is skipped) is taken from the last spanned row.
    static void settleSpans(RenderContext& ctx, const model::TableControl& table, double end, double next, double fill);
    /// [한글] end 위에서 시작해 next 아래까지 걸친 칸이 있는지. / Whether a cell runs from above `end` past `next`.
    static bool spansPast(RenderContext& ctx, const model::TableControl& table, double end, double next);
    /// [한글] 빈 자리를 건너뛰어 다음 조각이 행 경계(next)에서 시작할 때, 여러 행에 걸친 칸의 남은 줄이 남은 행들에 들어가지
    /// 않으면 걸친 마지막 행을 모자란 만큼 키운다.
    /// When the next part starts at a row edge past an empty rest, the last row of a cell spanning rows grows until
    /// the lines left in the cell fit.
    static void growSpans(RenderContext& ctx, const model::TableControl& table, double end, double next, const std::vector<double>& carry);
    /// [한글] end 에서 끝난 조각 뒤에 next 에서 이어질 때, 나뉜 마지막 행에서 내용 말고 더 쓴 높이 (used 에 더할 값).
    /// What a part ending at `end` and going on at `next` adds to `used`; `fill` is partFill's.
    static double usedRest(RenderContext& ctx, const model::TableControl& table, double from, double end, double fill, double next);

    /// Where the next part starts after a part ending at `end`: the bottom of the row that
    /// `end` is inside when nothing of that row (no line, no object) is left below `end`.
    /// Hancom stores a row it split as tall as the room left on the earlier page, so the rest
    /// is empty there. Returns `end` otherwise.
    /// [한글] `end` 에서 끝난 조각 다음 조각의 시작 위치. `end` 가 든 행에 그 아래로 남은 줄이나
    /// 개체가 없으면 그 행 아래 경계, 아니면 `end`.
    /// [한글] spansBlock: 여러 행에 걸친 칸에 그 행 안에 걸친 줄이 남았으면 건너뛰지 않는 것으로 본다 (그 행이 이 쪽에서 끝났는지 볼 때).
    /// spansBlock: a line of a cell spanning rows left inside the row counts as rest (to tell whether the row is done).
    static double nextPartTop(RenderContext& ctx, const model::TableControl& table, double end, bool spansBlock = false);

    /// [한글] 나뉜 조각이 쪽 끝(본문 아래에서 아래 바깥 여백을 뺀 곳)에서 더 띄우는 만큼: 1pt(100). 자동 조정을 끈 표
    /// (noAdjust)는 띄우지 않는다. 한컴 2024가 저장한 첫 조각 높이와 PDF 의 조각 아래 끝에서 확인했다.
    /// The gap a part keeps above the page end besides the bottom outer margin: 1 pt, none with noAdjust.
    static double partGap(const model::TableControl& table) { return table.noAdjust ? 0.0 : 100.0; }
    /// [한글] 쪽에서 나뉘는 표가 조각마다 비우는 아래 캡션의 자리 (캡션 높이 + 간격).
    /// Room each part of a split table leaves for a caption below it.
    static double captionRoom(RenderContext& ctx, const model::TableControl& table);
    /// How far a part of a table that splits inside rows (pageBreak 2) is drawn down below its
    /// bottom `partBottom` (absolute) when it continues on the next page: to 1 pt plus the
    /// table's bottom outer margin above `limit` (the body bottom, absolute; 0 for none). Only a
    /// part ending inside a row, or on a row edge that a cell spanning rows crosses, is filled.
    /// [한글] 늘려 그릴 양(partFill)을 실제로 그리는 양으로 고친다: 한 줄 높이로 저장되어 글에 맞춰 늘어난 행은
    /// 쪽 끝이 아니라 마지막 줄과 칸 아래 여백에서 끝난다 (한컴의 신·구조문 표).
    /// How far a part is really drawn: a row stored one line high that grew to its text ends
    /// below its last line and padding instead of at the page end.
    static double drawnFill(RenderContext& ctx, const model::TableControl& table, double sliceTop, double sliceBottom,
                            double fill, const std::vector<double>* carry);
    /// [한글] 행 안에서 끊긴 조각(pageBreak 2)을 쪽 끝까지 늘려 그릴 양. 끝은 본문 아래(limit)보다 1pt에 표 아래
    /// 바깥 여백을 더한 만큼 위. 행 경계에서 끊긴 조각은 여러 행을 합친 칸이 그 경계를 가로지를 때만 늘린다.
    static double partFill(RenderContext& ctx, const model::TableControl& table, double sliceBottom,
                           double partBottom, double limit);
    /// [한글] partFill 로 늘려 그린 조각 다음에 이어질 조각의 시작 위치 (늘린 만큼을 이 쪽에서 쓴 것으로 친다).
    /// Where the part after a filled part starts.
    /// carry: the next part's carried lines (carriedLines), which also have to fit in the rest of the row.
    static double filledPartTop(RenderContext& ctx, const model::TableControl& table, double end, double fill,
                                const std::vector<double>* carry = nullptr);
    /// [한글] 행 안에서 끊긴 조각의 끝(end)이 늘려 그릴 끝(target, partFill 과 같은 자리)보다 아래이면, 이 조각에
    /// 그리는 줄이 모두 target 위에서 끝날 때 조각 끝을 target 으로 올린다. 아니면 end 를 그대로 돌려준다.
    /// The end of a part cut inside a row (pageBreak 2), raised to `target` (the filled end) when
    /// the cut lies below it and every line drawn in the part ends above it; otherwise `end`.
    /// [한글] lineBelow 가 있으면, 이 조각에 그리는 줄이 target 아래까지 내려와서 올리지 못했을 때 true 로 둔다.
    /// When given, `lineBelow` is set when a line drawn in the part reaching below `target` kept the end.
    static double pulledPartEnd(RenderContext& ctx, const model::TableControl& table, double sliceTop, double end,
                                double target, bool* lineBelow = nullptr);

private:
    static std::vector<double> solve(int32_t count, const std::vector<int32_t>& starts,
                                     const std::vector<int32_t>& spans, const std::vector<int32_t>& sizes,
                                     double total, std::vector<int32_t>* emptyRows = nullptr);
};

} // namespace render
} // namespace hwpimg
