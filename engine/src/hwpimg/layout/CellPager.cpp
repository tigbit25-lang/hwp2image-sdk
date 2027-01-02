// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/layout/CellPager.h"

#include <algorithm>
#include <cmath>
#include <utility>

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
// 저장된 줄이 되돌아간 자리는 쪽 끝에서 다음 줄 높이와 이만큼 안에 있어야 한다. 아니면 옛 배치가 남은 줄이다.
// A stored restart must lie this near the part's end (besides the next line); otherwise it is stale.
const double RESTART_SLACK = 4000;
// 내용이 다 들어간 행이 저장 높이 때문에 쪽 끝을 이만큼 이내로 넘으면 쪽 끝에 맞춰 줄인다.
// A row whose content fits but whose stored height passes the part's end by no more than this ends there.
const double ROW_OVERHANG = 1500;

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

/// [한글] 행이 저장된 높이보다 커졌는가 (글에 맞춰 늘어난 행). / Whether the row is higher than stored: it grew to its text.
bool grownRow(const model::TableControl& table, size_t row, double height) {
    for (const model::TableCell& c : table.cells) {
        if (static_cast<size_t>(c.row) > row || static_cast<size_t>(c.row + c.rowSpan) <= row) continue;
        if (c.rowSpan != 1 || c.height >= height - 1) return false;
    }
    return true;
}

/// [한글] from 에서 시작하는(또는 from 이 든) 행의 한 행짜리 칸에 저장된 줄 위치가 되돌아간 곳이 있는가.
/// Whether a cell of the row starting at (or holding) `from` has stored lines that start over.
bool splitInRow(const model::TableControl& table, const std::vector<double>& rowY, double from) {
    size_t row = 0;
    while (row + 2 < rowY.size() && rowY[row + 1] <= from + 1) row++;
    for (const model::TableCell& c : table.cells) {
        if (static_cast<size_t>(c.row) != row || c.rowSpan != 1) continue;
        if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
        int32_t last = -1;
        for (const model::Paragraph& p : table.lists[static_cast<size_t>(c.listIndex)]) {
            for (const model::LineSeg& s : p.lineSegs) {
                if (s.vertPos < last) return true;
                last = s.vertPos;
            }
        }
    }
    return false;
}

/// [한글] y 가 든 행의 한 행짜리 칸에 y 아래로 남은 줄이 없는가. / Whether the one-row cells of the row at `y` have no line below it.
bool rowDone(render::RenderContext& ctx, const model::TableControl& table, const std::vector<double>& rowY, double y) {
    size_t row = 0;
    while (row + 2 < rowY.size() && rowY[row + 1] <= y) row++;
    const render::TableGeometry& g = render::TableRenderer::geometry(ctx, table);
    const int32_t cols = static_cast<int32_t>(g.colX.size()) - 1;
    for (const model::TableCell& c : table.cells) {
        if (static_cast<size_t>(c.row) != row || c.rowSpan != 1) continue;
        if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
        const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
        const int32_t* pad = render::TableRenderer::padding(table, c);
        const double width = std::max(0.0, g.colX[static_cast<size_t>(std::min(c.col + c.colSpan, cols))] -
                                               g.colX[static_cast<size_t>(std::min(c.col, cols))] - pad[0] - pad[1]);
        const std::vector<std::vector<double>> tops = render::ParagraphRenderer::lineTops(ctx, list, width);
        for (size_t k = 0; k < list.size(); k++) {
            if (!list[k].controls.empty()) return false;
            const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], width);
            for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
                if (rowY[row] + pad[2] + tops[k][i] + segs[i].lineHeight > y) return false;
            }
        }
    }
    return true;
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

// [한글] 개체만 있는데 줄 배치가 저장되지 않은 문단. A paragraph of objects alone saved without its line.
bool CellPager::lostLine(const model::Paragraph& p) {
    return p.lineSegs.empty() && !p.text.empty() &&
           std::all_of(p.text.begin(), p.text.end(), [](char16_t ch) { return ch == model::OBJECT_CHAR || ch <= 32; });
}

// [한글] 칸의 문단마다 저장된 줄. 저장되지 않은 문단(lostLine)은 새로 만든 줄을 앞 문단 바로 아래에 둔다 (issue7062).
// The stored lines of each paragraph; one saved without lines gets fresh ones right below the paragraph before it.
std::vector<std::vector<model::LineSeg>> CellPager::linesOf(render::RenderContext& ctx, const std::vector<model::Paragraph>& list,
                                                            double width) {
    std::vector<std::vector<model::LineSeg>> out;
    int32_t end = 0;
    for (const model::Paragraph& p : list) {
        out.push_back(p.lineSegs);
        if (p.lineSegs.empty() && lostLine(p)) {
            out.back() = ctx.lineSegs(p, width);
            for (model::LineSeg& s : out.back()) s.vertPos += end;
        }
        if (!out.back().empty()) end = out.back().back().vertPos + out.back().back().lineHeight + out.back().back().lineSpacing;
    }
    return out;
}

// [한글] 한컴이 칸마다 나눠 저장한 표인가: 셀 단위로 나뉘는 표가 한 쪽보다 길고, 어느 칸의 줄 위치가 처음으로 되돌아간다.
// 모든 문단이 저장된 줄을 갖고 각주·세로쓰기가 없어야 한다.
// Whether the stored lines show that Hancom split this table cell by cell.
bool CellPager::savedByCells(render::RenderContext& ctx, const model::TableControl& table, double laterRoom) {
    if (table.pageBreak != 2 || laterRoom <= 0 || render::TableRenderer::headerHeight(ctx, table) > 0) return false;
    if (render::TableRenderer::geometry(ctx, table).rowY.back() <= laterRoom) return false;
    int32_t restarts = 0;
    for (const model::TableCell& c : table.cells) {
        const std::vector<model::Paragraph>* list = listOf(table, c);
        if (list == nullptr || c.textDirection != 0 || holdsNote(*list)) return false;
        int32_t last = -1;
        int32_t lastStart = -1;
        for (const model::Paragraph& p : *list) {
            if (!ctx.storedLinesFit(p) && !lostLine(p)) return false;
            for (const model::LineSeg& s : p.lineSegs) {
                if (s.vertPos <= last && !(s.vertPos == last && s.columnStart != lastStart)) restarts++;
                last = s.vertPos;
                lastStart = s.columnStart;
            }
        }
    }
    return restarts > 0;
}

std::vector<double> CellPager::storedRows(const model::TableControl& table, bool withSpans) {
    int32_t rows = table.rows;
    for (const model::TableCell& c : table.cells) rows = std::max(rows, c.row + c.rowSpan);
    std::vector<double> heights(static_cast<size_t>(rows), 0.0);
    std::vector<const model::TableCell*> spans;
    for (const model::TableCell& c : table.cells) {
        if (c.rowSpan == 1) heights[static_cast<size_t>(c.row)] = std::max(heights[static_cast<size_t>(c.row)], static_cast<double>(c.height));
        else if (withSpans) spans.push_back(&c);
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
        next = render::TableRenderer::nextPartTop(ctx, t, to, true);
        const bool edge = next > to + 0.5 && std::any_of(rowY.begin(), rowY.end(), [next](double y) { return std::fabs(y - next) <= 0.5; });
        if (edge) {
            to = std::min(next, room);
        } else {
            next = at.innerFrom;
            for (double y : rowY) {
                if (y <= to + 1) next = std::max(next, y);
            }
            to = next;
            // [한글] 저장된 줄이 행 안에서 되돌아간 칸 속 표는 한컴이 그 행의 줄 사이에서 나눈 표다 (m008 5·6쪽, m045 77쪽).
            // A nested table whose stored lines start over inside the row was split between those lines.
            // 나란한 칸의 표는 언제나 줄 사이에서 나눈다 (한컴 2020 PDF: 신·구조문 대비표 속 별표).
            // One in side-by-side cells always splits between lines.
            if (!at.byLines || splitInRow(t, rowY, to)) {
                const double limit = room - padBottom - std::max(0, t.placement.outerMargin[3]);
                const double cut = render::TableRenderer::cut(ctx, t, at.innerFrom, limit - at.innerFrom, ctx.bodyHeight);
                const double line = render::TableRenderer::storedCut(ctx, t, at.innerFrom, cut);
                if (line > to + 1 && line <= limit + 1) {
                    const double rowBottom = *std::upper_bound(rowY.begin(), rowY.end() - 1, line);
                    to = next = line;
                    // [한글] 그 행의 한 행짜리 칸이 모두 이 조각에서 끝나면 조각은 쪽 끝까지 가고 다음 조각은 다음 행에서 시작한다.
                    // 여러 행에 걸친 칸의 남은 줄은 다음 조각에서 이어진다 (한컴 2020 PDF).
                    // When every one-row cell of the row ends here, the part goes down to its end and the next one
                    // starts with the row below; the lines left in a cell spanning rows go on there.
                    if (!at.byLines && rowBottom > limit && rowDone(ctx, t, rowY, line)) {
                        to = limit;
                        next = rowBottom;
                    }
                }
            }
        }
        if (to <= at.innerFrom + 1) return false;
    }
    parts[&t].push_back({top - at.innerY, at.innerFrom, to, at.carry});
    at.carry.clear();
    if (!at.byLines && next > to + 1 && next < height - 1) {
        render::TableRenderer::carryCrossing(ctx, t, to, next, at.carry);
        render::TableRenderer::growSpans(ctx, t, to, next, at.carry);
    }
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
    if (at.segs.empty()) at.segs = linesOf(ctx, list, width);
    double last = -1;  // 이 조각에 놓은 마지막 줄의 저장 위치
    if (at.inner != nullptr) {
        if (!layInner(ctx, partTop + std::max(0, at.inner->placement.outerMargin[2]), partTop, partEnd, padBottom, at, parts, last)) return false;
        if (at.inner != nullptr) return true;
    }
    int32_t lastStart = -1;
    for (; at.para < list.size(); at.para++, at.line = 0) {
        const model::Paragraph& para = list[at.para];
        if (at.tops.size() <= at.para) at.tops.resize(at.para + 1);
        for (; at.line < at.segs[at.para].size(); at.line++) {
            const model::LineSeg& seg = at.segs[at.para][at.line];
            // 같은 높이에 나란히 저장된 조각(개체를 피해 나뉜 한 줄)은 되돌아간 줄이 아니다.
            // Pieces of one line beside an object share a position and are not a restart.
            const bool piece = at.line > 0 && seg.vertPos == last && seg.columnStart != lastStart;
            if (seg.vertPos <= last && !piece) {
                // [한글] 그 문단에 달린 표나 그림이 남은 자리에 들어가지 않아 문단째 넘어간 때도 있다 (issue1949).
                // The paragraph also moves on when an object anchored to it does not fit here.
                double held = 0;
                for (const auto& c : para.controls) {
                    const model::ObjectPlacement* pl = model::isObjectKind(c->kind()) ? render::LineLayout::placementOf(*c) : nullptr;
                    if (at.line == 0 && pl != nullptr && !pl->treatAsChar() && pl->textWrap() <= 1) held += pl->height;
                }
                return !at.byLines || partEnd - padBottom - at.bottom <= seg.lineHeight + held + RESTART_SLACK;
            }
            const double y = partTop + seg.vertPos;
            if (y + seg.lineHeight > partEnd + 1) return false;
            at.tops[at.para].push_back(y);
            at.bottom = std::max(at.bottom, y + seg.lineHeight);
            last = seg.vertPos;
            lastStart = seg.columnStart;
        }
        const model::TableControl* t = splittableIn(para);
        // [한글] 위아래로 배치한 그림·표가 이 조각을 넘으면 칸마다 나누지 않는다 (doc01 5쪽: 그림이 잘림).
        // An object above and below the text that passes this part's end is left to the usual split.
        if (at.byLines && !para.controls.empty() && !at.tops[at.para].empty()) {
            for (const render::ParagraphRenderer::FloatSpot& f :
                 render::ParagraphRenderer::floatSpots(ctx, para, render::ParagraphRenderer::cellFloatTop(ctx, list, at.tops, at.para), 0, width, cellTop)) {
                const model::ObjectPlacement* pl = render::LineLayout::placementOf(*f.control);
                if (f.control == t || pl == nullptr || pl->textWrap() > 1) continue;
                if (f.y + f.height > partEnd + 1) return false;
                at.bottom = std::max(at.bottom, f.y + f.height);
            }
        }
        if (t == nullptr) continue;
        for (const render::ParagraphRenderer::FloatSpot& f :
             render::ParagraphRenderer::floatSpots(ctx, para, render::ParagraphRenderer::cellFloatTop(ctx, list, at.tops, at.para), 0, width, cellTop)) {
            if (f.control != t) continue;
            at.inner = t;
            at.innerFrom = 0;
            at.innerY = f.y;
            parts.erase(t);
            if (!layInner(ctx, std::max(f.y, partTop), partTop, partEnd, padBottom, at, parts, last) && !at.byLines) return false;
            // (한 행도 들어가지 않은 표는 통째로 다음 조각 맨 위로 간다.)
            if (at.inner != nullptr) {
                at.para++;
                at.line = 0;
                return true;
            }
        }
    }
    return true;
}

// [한글] 가운데·아래로 정렬한 칸의 줄을 조각마다 그 조각 안에서 정렬한다: 내용의 아래 끝은 그 조각의 마지막 줄(또는 떠 있는
// 개체, 나뉜 칸 속 표 조각)의 아래다. 칸 속 표 조각도 자기 조각의 줄과 함께 내린다.
// Centres (or drops) the lines and the nested pieces of an aligned cell inside each of its parts.
void CellPager::alignParts(render::RenderContext& ctx, const model::TableControl& table, const std::vector<double>& rowY,
                           const std::vector<double>& ends, std::vector<Progress>& state, PartMap& parts) {
    auto partOf = [&ends](double y) {
        size_t n = 0;
        while (n + 1 < ends.size() && y >= ends[n] - 0.5) n++;
        return n;
    };
    const std::vector<double>& colX = render::TableRenderer::geometry(ctx, table).colX;
    const int32_t cols = static_cast<int32_t>(colX.size()) - 1;
    struct CellParts {
        bool split = false;
        std::vector<double> content;  // 조각마다 내용의 아래 끝 / where the content of each part ends
        std::vector<std::pair<const model::TableControl*, double>> inner;  // 나뉜 칸 속 표와 그 자리
        std::vector<size_t> anchor;                                         // 그 표의 문단이 시작하는 조각
    };
    std::vector<CellParts> cells(table.cells.size());
    for (size_t i = 0; i < table.cells.size(); i++) {
        const model::TableCell& c = table.cells[i];
        const std::vector<model::Paragraph>& list = *listOf(table, c);
        const int32_t* pad = render::TableRenderer::padding(table, c);
        const double cellTop = rowY[static_cast<size_t>(c.row)];
        const double cellBottom = rowY[static_cast<size_t>(c.row + c.rowSpan)];
        // 나뉘지 않은 칸은 보통 표처럼 그릴 때 정렬한다 (TableRenderer::drawSlice).
        // A cell inside one part is aligned when it is drawn, as in any other table.
        if (std::none_of(ends.begin(), ends.end(), [&](double e) { return e > cellTop + 1 && e < cellBottom - 1; })) continue;
        const double width = std::max(0.0, colX[static_cast<size_t>(std::min(c.col + c.colSpan, cols))] -
                                               colX[static_cast<size_t>(std::min(c.col, cols))] - pad[0] - pad[1]);
        cells[i].split = true;
        std::vector<double>& content = cells[i].content;
        content.assign(ends.size(), -1.0);
        auto reach = [&](double y, double bottom) {
            double& v = content[partOf(y)];
            v = std::max(v, bottom);
        };
        std::vector<std::pair<const model::TableControl*, double>>& inner = cells[i].inner;
        std::vector<size_t>& anchor = cells[i].anchor;
        for (size_t k = 0; k < list.size() && k < state[i].tops.size(); k++) {
            const std::vector<double>& t = state[i].tops[k];
            if (t.empty()) continue;
            for (size_t l = 0; l < t.size(); l++) {
                reach(t[l], t[l] + state[i].segs[k][l].lineHeight);
            }
            const model::TableControl* split = splittableIn(list[k]);
            for (const render::ParagraphRenderer::FloatSpot& f : render::ParagraphRenderer::floatSpots(
                     ctx, list[k], render::ParagraphRenderer::cellFloatTop(ctx, list, state[i].tops, k), 0, width, cellTop)) {
                auto pieces = f.control == split ? parts.find(split) : parts.end();
                if (pieces == parts.end()) {
                    reach(t[0], f.y + f.height);
                    continue;
                }
                inner.emplace_back(split, f.y);
                anchor.push_back(partOf(t[0]));
                for (const render::RenderContext::NestedPart& p : pieces->second) reach(f.y + p.y, f.y + p.y + p.to - p.from);
            }
        }
    }
    // [한글] 나뉜 행의 조각은 가장 긴 칸의 글 아래와 저장된 행 높이 가운데 아래쪽까지만 내려온다 (TableRenderer::drawnFill 과 같음).
    // A part of a split row reaches the end of its longest cell or the stored row height, whichever is lower.
    std::vector<std::vector<double>> reached(rowY.size() - 1);
    for (size_t i = 0; i < table.cells.size(); i++) {
        const model::TableCell& c = table.cells[i];
        const size_t r = static_cast<size_t>(c.row);
        if (!cells[i].split || c.rowSpan != 1) continue;
        if (reached[r].empty()) reached[r].assign(ends.size(), -1.0);
        for (size_t n = 0; n < ends.size(); n++) {
            if (cells[i].content[n] < 0) continue;
            reached[r][n] = std::max({reached[r][n], cells[i].content[n] + render::TableRenderer::padding(table, c)[3], rowY[r] + c.height});
        }
    }
    // [한글] 여러 행을 합친 칸이 걸치는 행은 쪽 끝까지 늘어난다 (m008). / A row a spanning cell runs through is filled to the page end.
    for (const model::TableCell& c : table.cells) {
        if (c.rowSpan <= 1) continue;
        for (size_t r = static_cast<size_t>(c.row); r < static_cast<size_t>(c.row + c.rowSpan) && r < reached.size(); r++) reached[r].clear();
    }
    for (size_t i = 0; i < table.cells.size(); i++) {
        const model::TableCell& c = table.cells[i];
        // [한글] 반복을 켠 한 칸 너비 표는 첫 행 뒤의 칸을 조각마다 가운데로 옮기지 않는다 (issue1949, 1770, 9009).
        // One-column tables with a repeat flag keep the later rows' parts at the top.
        if (!cells[i].split || c.vertAlign == 0 || (table.repeatHeader && c.row > 0 && table.cols == 1)) continue;
        const int32_t* pad = render::TableRenderer::padding(table, c);
        const double cellBottom = rowY[static_cast<size_t>(c.row + c.rowSpan)];
        const std::vector<double>& content = cells[i].content;
        const std::vector<double>& low = reached[static_cast<size_t>(c.row)];
        const auto& inner = cells[i].inner;
        const std::vector<size_t>& anchor = cells[i].anchor;
        std::vector<double> shift(ends.size(), 0.0);
        for (size_t n = 0; n < ends.size(); n++) {
            double end = std::min(ends[n], cellBottom);
            if (c.rowSpan == 1 && !low.empty() && ends[n] < cellBottom - 1 && low[n] >= 0) end = std::min(end, low[n]);
            const double spare = end - pad[3] - content[n];
            if (content[n] >= 0 && spare > 1) shift[n] = c.vertAlign == 1 ? spare / 2 : spare;
        }
        for (std::vector<double>& t : state[i].tops) {
            for (double& y : t) y += shift[partOf(y)];
        }
        // 조각의 자리는 표가 놓인 자리(문단과 함께 내려간다)에서 잰 값이다.
        // A piece is placed from the table's own place, which moves with its paragraph.
        for (size_t n = 0; n < inner.size(); n++) {
            for (render::RenderContext::NestedPart& p : parts[inner[n].first]) {
                p.y += shift[partOf(inner[n].second + p.y)] - shift[anchor[n]];
            }
        }
    }
}

bool CellPager::plan(render::RenderContext& ctx, const model::TableControl& table, double firstRoom, double laterRoom) {
    if (ctx.cellPages.count(&table) != 0) return true;
    const bool byLines = !applies(ctx, table, laterRoom);
    if (byLines && !savedByCells(ctx, table, laterRoom)) return false;
    // [한글] 이런 표에 저장된 높이는 첫 쪽 조각의 높이다. 남은 자리보다 조금 작으면 그 높이에서 끊는다 (doc01 4쪽).
    // The stored height of such a table is its first part's: a little less than the room, it ends the part.
    const double saved = table.placement.height;
    if (byLines && saved > 0 && saved < firstRoom && firstRoom - saved <= ROW_OVERHANG) firstRoom = saved;
    // [한글] 저장된 높이가 이 쪽에 남은 자리의 두 배를 넘으면 한컴은 표를 다음 쪽에서 시작했다 (issue9060 151쪽).
    // A stored first part over twice the room left here started on the next page.
    if (byLines && saved > firstRoom * 2 && saved <= laterRoom + ROW_OVERHANG) return false;
    const render::TableGeometry& g = render::TableRenderer::geometry(ctx, table);
    std::vector<double> heights = storedRows(table, !byLines);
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
            double unused = 0;  // 다음 행이 들어가지 않아 남은 자리 / room the next row does not fit
            for (; nextRow < rows && rowY[nextRow] < end - 1; nextRow++) {
                bool fits = true;
                for (size_t i = 0; i < table.cells.size() && fits; i++) {
                    if (static_cast<size_t>(table.cells[i].row) != nextRow) continue;
                    state[i] = Progress();
                    state[i].byLines = byLines;
                    fits = lay(i, state[i]);
                }
                if (fits) continue;
                if (rowY[nextRow] <= from + 1) return false;  // 빈 쪽에도 들어가지 않는다
                unused = end - rowY[nextRow];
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
                if (!finished(*listOf(table, c), state[i])) need = std::max(need, byLines ? end + unused + 2 : end + pad[2] + pad[3] + 1000);
                if (need <= bottom + 1) continue;
                heights[static_cast<size_t>(c.row + c.rowSpan - 1)] += need - bottom;
                settled = false;
            }
            // [한글] 여러 행을 합친 칸이 이 조각에서 끝나면, 글을 앞 쪽에 다 그렸어도 이 조각에 글 전체의 높이만큼은 있어야 한다.
            // 모자라면 걸친 마지막 행이 커진다 (한컴 2020 PDF: 재난문자 표준문안 17번 행).
            // A spanning cell ending in this part keeps room for all its text there, even when the pages before drew it.
            for (size_t i = 0; i < table.cells.size() && byLines && settled && from > 0; i++) {
                const model::TableCell& c = table.cells[i];
                const size_t last = static_cast<size_t>(c.row + c.rowSpan);
                if (c.rowSpan <= 1 || rowY[static_cast<size_t>(c.row)] >= from - 1 || rowY[last - 1] < from - 1 || rowY[last] > end + 1) continue;
                const int32_t* pad = render::TableRenderer::padding(table, c);
                double text = 0;
                int32_t lastTop = -1;
                bool whole = true;  // 쪽을 넘지 않은 글 / text that stays on one page
                for (const std::vector<model::LineSeg>& p : state[i].segs) {
                    for (const model::LineSeg& l : p) {
                        whole = whole && l.vertPos >= lastTop;
                        lastTop = l.vertPos;
                        text = std::max(text, static_cast<double>(l.vertPos + l.lineHeight));
                    }
                }
                const double lack = pad[2] + text + pad[3] - (rowY[last] - from);
                if (!whole || lack <= 1) continue;
                heights[last - 1] += lack;
                settled = false;
            }
            // 다음 행이 들어가지 않아 남은 자리는 앞 행이 쪽 끝까지 늘어나 채운다.
            // The row before the one that does not fit reaches the part's end.
            // 저장된 높이보다 커진 행은 늘어나지 않고 글 아래에서 끝난다.
            // A row that outgrew its stored height does not: it ends below its text.
            if (byLines && settled && unused > 1 && !grownRow(table, nextRow - 1, heights[nextRow - 1])) {
                heights[nextRow - 1] += unused;
                settled = false;
            }
            // 이 조각에서 내용이 끝난 행이 저장 높이 때문에 쪽 끝을 조금 넘으면 쪽 끝에 맞춘다.
            // A row done in this part whose stored height passes the end by a little ends there.
            if (byLines && settled && nextRow > 0) {
                const size_t r = nextRow - 1;
                const double over = rowY[r + 1] - end;
                bool done = over > 1 && over <= ROW_OVERHANG && heights[r] > over;
                for (size_t i = 0; i < table.cells.size() && done; i++) {
                    const model::TableCell& c = table.cells[i];
                    if (static_cast<size_t>(c.row) > r || static_cast<size_t>(c.row + c.rowSpan) <= r) continue;
                    done = finished(*listOf(table, c), state[i]) &&
                           state[i].bottom + render::TableRenderer::padding(table, c)[3] <= end + 1;
                }
                if (done) {
                    heights[r] -= over;
                    settled = false;
                }
            }
            end = std::min(end, rowY.back());
            ends.push_back(end);
            from = end;
        }
    }
    if (!settled || ends.size() < 2) return false;
    if (byLines) alignParts(ctx, table, rowY, ends, state, parts);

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
