// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/layout/CellPager.h"

#include <algorithm>
#include <cmath>

#include "hwpimg/render/LineLayout.h"
#include "hwpimg/render/ParagraphRenderer.h"
#include "hwpimg/render/TableRenderer.h"

namespace hwpimg {
namespace layout {

namespace {
const int32_t MAX_PASSES = 200;   // 행을 키우고 다시 놓는 횟수 / passes after a row grew
const int32_t MAX_PARTS = 2000;
// 칸 속 표 다음 글의 저장 위치가 표 끝보다 이만큼 위여도 같은 쪽으로 본다 (행 높이 차이).
// The text after a nested table may be stored this much above the table's end on the same page.
const double AFTER_TABLE_SLACK = 1500;

/// [한글] 위아래로 배치한, 셀 단위로 나뉘는 칸 속 표. / A nested table above and below text that splits inside.
const model::TableControl* splittable(const model::Control& c) {
    if (c.kind() != model::ControlKind::Table) return nullptr;
    const auto& t = static_cast<const model::TableControl&>(c);
    const model::ObjectPlacement& pl = t.placement;
    return !pl.treatAsChar() && pl.textWrap() == 1 && pl.vertRelTo() == 2 && t.pageBreak == 2 ? &t : nullptr;
}

const model::TableControl* splittableIn(const model::Paragraph& para) {
    for (const auto& c : para.controls) {
        const model::TableControl* t = splittable(*c);
        if (t != nullptr) return t;
    }
    return nullptr;
}

bool holdsNote(const std::vector<model::Paragraph>& list) {
    for (const model::Paragraph& p : list) {
        for (const auto& c : p.controls) {
            if (c->kind() == model::ControlKind::Footnote || c->kind() == model::ControlKind::Endnote) return true;
            for (const std::vector<model::Paragraph>& inner : c->lists) {
                if (holdsNote(inner)) return true;
            }
        }
    }
    return false;
}

const std::vector<model::Paragraph>* listOf(const model::TableControl& table, const model::TableCell& c) {
    if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) return nullptr;
    return &table.lists[static_cast<size_t>(c.listIndex)];
}
} // namespace

bool CellPager::applies(render::RenderContext& ctx, const model::TableControl& table, double laterRoom) {
    if (table.pageBreak != 2 || table.cells.size() < 2 || laterRoom <= 0) return false;
    std::vector<const model::TableCell*> tall;  // 여러 쪽짜리 표를 품은 칸
    for (const model::TableCell& c : table.cells) {
        const std::vector<model::Paragraph>* list = listOf(table, c);
        if (list == nullptr) continue;
        for (const model::Paragraph& p : *list) {
            const model::TableControl* t = splittableIn(p);
            if (t == nullptr || render::TableRenderer::geometry(ctx, *t).rowY.back() <= laterRoom) continue;
            if (render::TableRenderer::headerHeight(ctx, *t) > 0) return false;
            tall.push_back(&c);
            break;
        }
    }
    bool beside = false;
    for (const model::TableCell* a : tall) {
        for (const model::TableCell* b : tall) {
            beside = beside || (a->col < b->col && a->row < b->row + b->rowSpan && b->row < a->row + a->rowSpan);
        }
    }
    if (!beside) return false;
    // 줄 위치를 저장하지 않은 문단이나 각주가 있으면 하지 않는다.
    // Every paragraph needs its stored lines, and footnotes are left to the usual split.
    for (const model::TableCell& c : table.cells) {
        const std::vector<model::Paragraph>* list = listOf(table, c);
        if (list == nullptr || c.textDirection != 0 || holdsNote(*list)) return false;
        for (const model::Paragraph& p : *list) {
            if (!ctx.storedLinesFit(p)) return false;
        }
    }
    return true;
}

std::vector<double> CellPager::storedRows(const model::TableControl& table) {
    int32_t rows = table.rows;
    for (const model::TableCell& c : table.cells) rows = std::max(rows, c.row + c.rowSpan);
    std::vector<double> heights(static_cast<size_t>(rows), 0.0);
    std::vector<const model::TableCell*> spans;
    for (const model::TableCell& c : table.cells) {
        if (c.rowSpan == 1) heights[static_cast<size_t>(c.row)] = std::max(heights[static_cast<size_t>(c.row)], static_cast<double>(c.height));
        else spans.push_back(&c);
    }
    std::stable_sort(spans.begin(), spans.end(), [](const model::TableCell* a, const model::TableCell* b) {
        return a->row + a->rowSpan < b->row + b->rowSpan;
    });
    for (const model::TableCell* c : spans) {
        double sum = 0;
        for (int32_t r = c->row; r < c->row + c->rowSpan; r++) sum += heights[static_cast<size_t>(r)];
        if (sum < c->height) heights[static_cast<size_t>(c->row + c->rowSpan - 1)] += c->height - sum;
    }
    return heights;
}

bool CellPager::finished(const std::vector<model::Paragraph>& list, const Progress& at) {
    return at.inner == nullptr && at.para >= list.size();
}

// [한글] 칸 속 표를 top 에서부터 이 조각에 들어가는 행까지 놓는다. 남으면 at.inner 를 그대로 두고, 다 놓으면 비운다.
// 자른 자리 아래에 그 행의 내용이 없으면(빈 자리뿐) 다음 조각은 그 행 아래에서 시작한다.
// Places the rows that fit from `top` on; `at.inner` stays set while rows are left.
bool CellPager::layInner(render::RenderContext& ctx, double top, double partTop, double partEnd, double padBottom, Progress& at,
                         PartMap& parts, double& stored) {
    const model::TableControl& t = *at.inner;
    const std::vector<double>& rowY = render::TableRenderer::geometry(ctx, t).rowY;
    const double height = rowY.back();
    double to = height;
    double next = height;
    const double room = at.innerFrom + partEnd - top;  // 조각 끝에 해당하는 표 안의 자리
    if (height > room + 1) {
        // 글은 칸의 아래 여백과 이 표의 아래 바깥 여백을 뺀 자리까지 들어간다 (표에 저장된 첫 조각 높이와 같다).
        // Text goes down to the cell's bottom padding and the table's bottom margin above the part's end.
        to = room - padBottom - std::max(0, t.placement.outerMargin[3]);
        if (to <= at.innerFrom + 1) return false;
        next = render::TableRenderer::nextPartTop(ctx, t, to);
        const bool edge = next > to + 0.5 && std::any_of(rowY.begin(), rowY.end(), [next](double y) { return std::fabs(y - next) <= 0.5; });
        if (edge) {
            to = std::min(next, room);
        } else {
            next = at.innerFrom;
            for (double y : rowY) {
                if (y <= to + 1) next = std::max(next, y);
            }
            to = next;
        }
        if (to <= at.innerFrom + 1) return false;
    }
    parts[&t].push_back({top - at.innerY, at.innerFrom, to});
    at.innerFrom = next;
    at.bottom = std::max(at.bottom, top + to - parts[&t].back().from);
    if (next >= height - 1) {
        stored = at.bottom + std::max(0, t.placement.outerMargin[3]) - partTop - AFTER_TABLE_SLACK;
        at.inner = nullptr;
    }
    return true;
}

// [한글] 칸의 내용을 이 조각(partTop ~ partEnd)에 놓는다. 저장된 위치가 되돌아간 줄 앞에서 멈춘다. 들어가지 않으면 false.
// Lays the cell's next lines into this part, up to the line where the stored positions start over.
bool CellPager::layPage(render::RenderContext& ctx, const std::vector<model::Paragraph>& list, double width, double cellTop,
                        double partTop, double partEnd, double padBottom, Progress& at, PartMap& parts) {
    double last = -1;  // 이 조각에 놓은 마지막 줄의 저장 위치
    if (at.inner != nullptr) {
        if (!layInner(ctx, partTop + std::max(0, at.inner->placement.outerMargin[2]), partTop, partEnd, padBottom, at, parts, last)) return false;
        if (at.inner != nullptr) return true;
    }
    int32_t lastStart = -1;
    for (; at.para < list.size(); at.para++, at.line = 0) {
        const model::Paragraph& para = list[at.para];
        if (at.tops.size() <= at.para) at.tops.resize(at.para + 1);
        for (; at.line < para.lineSegs.size(); at.line++) {
            const model::LineSeg& seg = para.lineSegs[at.line];
            // 같은 높이에 나란히 저장된 조각(개체를 피해 나뉜 한 줄)은 되돌아간 줄이 아니다.
            // Pieces of one line beside an object share a position and are not a restart.
            const bool piece = at.line > 0 && seg.vertPos == last && seg.columnStart != lastStart;
            if (seg.vertPos <= last && !piece) return true;
            const double y = partTop + seg.vertPos;
            if (y + seg.lineHeight > partEnd + 1) return false;
            at.tops[at.para].push_back(y);
            at.bottom = std::max(at.bottom, y + seg.lineHeight);
            last = seg.vertPos;
            lastStart = seg.columnStart;
        }
        const model::TableControl* t = splittableIn(para);
        if (t == nullptr) continue;
        for (const render::ParagraphRenderer::FloatSpot& f :
             render::ParagraphRenderer::floatSpots(ctx, para, at.tops[at.para][0], 0, width, cellTop)) {
            if (f.control != t) continue;
            at.inner = t;
            at.innerFrom = 0;
            at.innerY = f.y;
            parts.erase(t);
            if (!layInner(ctx, std::max(f.y, partTop), partTop, partEnd, padBottom, at, parts, last)) return false;
            if (at.inner != nullptr) {
                at.para++;
                at.line = 0;
                return true;
            }
        }
    }
    return true;
}

bool CellPager::plan(render::RenderContext& ctx, const model::TableControl& table, double firstRoom, double laterRoom) {
    if (ctx.cellPages.count(&table) != 0) return true;
    if (!applies(ctx, table, laterRoom)) return false;
    const render::TableGeometry& g = render::TableRenderer::geometry(ctx, table);
    std::vector<double> heights = storedRows(table);
    const size_t rows = heights.size();
    if (g.rowY.size() != rows + 1) return false;
    const int32_t cols = static_cast<int32_t>(g.colX.size()) - 1;

    std::vector<double> rowY;
    std::vector<double> ends;
    std::vector<Progress> state;
    PartMap parts;
    bool settled = false;
    for (int32_t pass = 0; pass < MAX_PASSES && !settled; pass++) {
        settled = true;
        rowY.assign(1, 0.0);
        for (double h : heights) rowY.push_back(rowY.back() + h);
        ends.clear();
        parts.clear();
        state.assign(table.cells.size(), Progress());
        double from = 0;
        size_t nextRow = 0;  // 아직 시작하지 않은 첫 행
        for (int32_t n = 0; settled && from < rowY.back() - 1; n++) {
            if (n >= MAX_PARTS) return false;
            double end = from + (n == 0 ? firstRoom : laterRoom);
            // 앞 쪽에서 이어지는 칸, 그다음 이 조각에서 시작하는 행 차례로 놓는다.
            // First the cells going on from the page before, then the rows starting in this part.
            auto lay = [&](size_t i, Progress& at) {
                const model::TableCell& c = table.cells[i];
                const int32_t* pad = render::TableRenderer::padding(table, c);
                const double top = rowY[static_cast<size_t>(c.row)];
                const double width = std::max(0.0, g.colX[static_cast<size_t>(std::min(c.col + c.colSpan, cols))] -
                                                       g.colX[static_cast<size_t>(std::min(c.col, cols))] - pad[0] - pad[1]);
                return layPage(ctx, *listOf(table, c), width, top + pad[2], std::max(from, top) + pad[2], end, pad[3], at, parts);
            };
            for (size_t i = 0; i < table.cells.size(); i++) {
                if (static_cast<size_t>(table.cells[i].row) >= nextRow || finished(*listOf(table, table.cells[i]), state[i])) continue;
                if (!lay(i, state[i])) return false;
            }
            for (; nextRow < rows && rowY[nextRow] < end - 1; nextRow++) {
                bool fits = true;
                for (size_t i = 0; i < table.cells.size() && fits; i++) {
                    if (static_cast<size_t>(table.cells[i].row) != nextRow) continue;
                    state[i] = Progress();
                    fits = lay(i, state[i]);
                }
                if (fits) continue;
                if (rowY[nextRow] <= from + 1) return false;  // 빈 쪽에도 들어가지 않는다
                end = rowY[nextRow];
                break;
            }
            // 내용이 행 아래로 나가는 칸이 있으면 그 칸의 마지막 행을 키워 처음부터 다시 놓는다.
            // A cell whose content passes its bottom makes its last row grow, and the layout starts over.
            for (size_t i = 0; i < table.cells.size() && settled; i++) {
                const model::TableCell& c = table.cells[i];
                if (static_cast<size_t>(c.row) >= nextRow) continue;
                const double bottom = rowY[static_cast<size_t>(c.row + c.rowSpan)];
                const int32_t* pad = render::TableRenderer::padding(table, c);
                double need = state[i].bottom + pad[3];
                if (!finished(*listOf(table, c), state[i])) need = std::max(need, end + pad[2] + pad[3] + 1000);
                if (need <= bottom + 1) continue;
                heights[static_cast<size_t>(c.row + c.rowSpan - 1)] += need - bottom;
                settled = false;
            }
            end = std::min(end, rowY.back());
            ends.push_back(end);
            from = end;
        }
    }
    if (!settled || ends.size() < 2) return false;

    for (size_t i = 0; i < table.cells.size(); i++) {
        const model::TableCell& c = table.cells[i];
        const std::vector<model::Paragraph>& list = *listOf(table, c);
        const double contentTop = rowY[static_cast<size_t>(c.row)] + render::TableRenderer::padding(table, c)[2];
        for (std::vector<double>& t : state[i].tops) {
            for (double& y : t) y -= contentTop;
        }
        for (const model::Paragraph& p : list) ctx.keepStoredLines(p);
        ctx.cellTops[&list] = std::move(state[i].tops);
    }
    for (auto& p : parts) ctx.nestedParts[p.first] = std::move(p.second);
    render::TableGeometry& own = ctx.tableGeometries.find(&table)->second;
    own.rowY = rowY;
    own.spare.clear();
    own.taken.clear();
    ctx.cellPages[&table] = ends;
    return true;
}

double CellPager::partEnd(render::RenderContext& ctx, const model::TableControl& table, double from) {
    auto it = ctx.cellPages.find(&table);
    if (it == ctx.cellPages.end()) return -1;
    for (double end : it->second) {
        if (end > from + 0.5) return end;
    }
    return it->second.back();
}

} // namespace layout
} // namespace hwpimg
