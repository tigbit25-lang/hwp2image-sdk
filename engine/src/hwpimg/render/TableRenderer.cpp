// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/render/TableRenderer.h"

#include "hwpimg/render/LineLayout.h"

#include "hwpimg/render/BorderPainter.h"
#include "hwpimg/render/ObjectRenderer.h"
#include "hwpimg/render/ParagraphRenderer.h"

#include <algorithm>
#include <map>
#include <cmath>

namespace hwpimg {
namespace render {

std::vector<double> TableRenderer::solve(int32_t count, const std::vector<int32_t>& starts,
                                         const std::vector<int32_t>& spans, const std::vector<int32_t>& sizes,
                                         double total, std::vector<int32_t>* emptyRows) {
    // Boundaries 0..count; each cell fixes the distance between two of them.
    std::vector<double> b(static_cast<size_t>(count) + 1, 0.0);
    std::vector<bool> known(static_cast<size_t>(count) + 1, false);
    b[0] = 0;
    known[0] = true;
    // Single-span cells first: they give the most direct constraints.
    std::vector<size_t> order(starts.size());
    for (size_t i = 0; i < order.size(); i++) order[i] = i;
    std::stable_sort(order.begin(), order.end(), [&spans](size_t a, size_t b) { return spans[a] < spans[b]; });
    // [한글] 여러 행에 걸친 칸의 저장 높이가 그 안의 한 행짜리 칸들 높이 합보다 작으면(옛 높이가 남은 경우)
    // 그 칸으로 경계를 정하면 아래 경계가 위 경계보다 위로 올라가 행 높이가 음수가 된다. 한컴 2024는 이런
    // 칸 높이로 행을 줄이지 않고 한 행짜리 칸의 높이를 지킨다. 그래서 걸친 칸이 정하는 아래 경계는 이미
    // 정한 위쪽 경계들보다 위로 올라가지 않게 한다 (그 사이의 높이 없는 행은 0 에서 시작해 내용으로 큰다).
    // A spanning cell whose stale stored height is less than its one-row cells add up to does not
    // pull its bottom boundary above boundaries already fixed: the one-row cells keep their heights.
    auto lowestAbove = [&](int32_t at) {
        double m = 0;
        for (int32_t k = 0; k < at; k++) {
            if (known[static_cast<size_t>(k)]) m = std::max(m, b[static_cast<size_t>(k)]);
        }
        return m;
    };
    auto propagate = [&]() {
        bool changed = true;
        for (int32_t pass = 0; changed && pass <= count + 1; pass++) {
            changed = false;
            for (size_t i : order) {
                if (sizes[i] <= 0) continue;
                int32_t a = starts[i];
                int32_t e = starts[i] + spans[i];
                if (a < 0 || e > count) continue;
                if (known[static_cast<size_t>(a)] && !known[static_cast<size_t>(e)]) {
                    b[static_cast<size_t>(e)] = b[static_cast<size_t>(a)] + sizes[i];
                    if (spans[i] > 1) b[static_cast<size_t>(e)] = std::max(b[static_cast<size_t>(e)], lowestAbove(e));
                    known[static_cast<size_t>(e)] = true;
                    changed = true;
                } else if (!known[static_cast<size_t>(a)] && known[static_cast<size_t>(e)]) {
                    b[static_cast<size_t>(a)] = b[static_cast<size_t>(e)] - sizes[i];
                    known[static_cast<size_t>(a)] = true;
                    changed = true;
                }
            }
        }
    };
    propagate();
    bool none = true;  // no cell from the top stores a height
    for (int32_t i = 1; i <= count; i++) none = none && !known[static_cast<size_t>(i)];
    // A row whose cells all store no height stops the boundaries from the top. It is taken as
    // empty so that the rows below follow on (when they then all have their place); its content
    // and what the table's height leaves give it its height later. When the very first row is
    // such a row, nothing else would keep the heights the rows below store, so then any number
    // of them may be taken as empty.
    bool topEmpty = none && std::any_of(sizes.begin(), sizes.end(), [](int32_t v) { return v > 0; });
    if (emptyRows != nullptr) {
        std::vector<double> saved = b;
        std::vector<bool> savedKnown = known;
        // 행마다 칸이 있는지(rowAny), 모두 높이 없는 한 칸짜리인지(rowZero) 미리 센다.
        std::vector<char> rowAny(static_cast<size_t>(count), 0), rowZero(static_cast<size_t>(count), 1);
        for (size_t k = 0; k < starts.size(); k++) {
            if (starts[k] < 0 || starts[k] >= count) continue;
            rowAny[static_cast<size_t>(starts[k])] = 1;
            if (!(sizes[k] <= 0 && spans[k] == 1)) rowZero[static_cast<size_t>(starts[k])] = 0;
        }
        for (int32_t i = 1; i <= count; i++) {
            if (known[static_cast<size_t>(i)]) continue;
            if (!known[static_cast<size_t>(i) - 1]) break;
            if (!topEmpty && (emptyRows->size() + 1) * 3 > static_cast<size_t>(count)) break;  // 어차피 되돌린다
            bool any = rowAny[static_cast<size_t>(i) - 1] != 0;
            bool zero = rowZero[static_cast<size_t>(i) - 1] != 0;
            if (!any || !zero) break;
            b[static_cast<size_t>(i)] = b[static_cast<size_t>(i) - 1];
            known[static_cast<size_t>(i)] = true;
            emptyRows->push_back(i - 1);
            propagate();
        }
        bool all = true;
        for (bool k : known) all = all && k;
        // Only for a few such rows, with the stored rows inside the table's height.
        if (!all || (!topEmpty && emptyRows->size() * 3 > static_cast<size_t>(count)) || b[static_cast<size_t>(count)] > total + 1) {
            b = saved;
            known = savedKnown;
            emptyRows->clear();
        }
    }
    if (!known[static_cast<size_t>(count)]) {
        b[static_cast<size_t>(count)] = total;
        known[static_cast<size_t>(count)] = true;
        // When the top rows store no height at all, the cells at the bottom fix the boundaries
        // above them and the rows that store none share what is left.
        if (none) propagate();
    }
    // Unknown boundaries: interpolate between known neighbours.
    // 빈 구간마다 끝(hi)을 한 번만 찾아 고르게 나눈다 (행이 수만 개여도 선형 시간).
    for (int32_t i = 1; i < count; i++) {
        if (known[static_cast<size_t>(i)]) continue;
        int32_t lo = i - 1;
        int32_t hi = i + 1;
        while (!known[static_cast<size_t>(hi)]) hi++;
        double step = (b[static_cast<size_t>(hi)] - b[static_cast<size_t>(lo)]) / (hi - lo);
        for (int32_t k = i; k < hi; k++) {
            b[static_cast<size_t>(k)] = b[static_cast<size_t>(lo)] + step * (k - lo);
            known[static_cast<size_t>(k)] = true;
        }
        i = hi;
    }
    for (int32_t i = 1; i <= count; i++) {
        if (b[static_cast<size_t>(i)] < b[static_cast<size_t>(i) - 1]) b[static_cast<size_t>(i)] = b[static_cast<size_t>(i) - 1];
    }
    // [한글] 칸들이 저장한 높이가 서로 맞지 않으면(같은 행 구간을 지나는 두 열의 칸 높이 합이 다름) 위에서는
    // 먼저 만난 칸이 경계를 정해 다른 열의 칸이 저장 높이보다 작아질 수 있다. 행의 경계를 모든 칸이 자기
    // 저장 높이를 갖도록 내려 잡은 결과가 표의 저장 높이와 같으면, 한컴 2024도 그렇게 배치한 것이므로
    // 그 경계를 쓴다 (편람류 문서의 걸친 칸 표에서 확인). 표 높이와 다르면 원래 경계를 둔다.
    // 열도 같다: 칸 폭의 합이 행마다 다를 때, 모든 칸이 자기 폭을 갖도록 오른쪽으로 민 끝 경계가 표 폭과
    // 같으면 그 경계를 쓴다 (서식 문서의 아래 행만 좁게 저장된 표에서 확인).
    // Inconsistent stored cell heights: when pushing every boundary down far enough for each cell
    // to get its stored height gives exactly the table's stored height, use those boundaries.
    // Columns likewise, against the table's width.
    // [한글] 표가 쪽을 넘어가 저장 높이가 첫 쪽 조각 높이뿐인 경우(저장 높이 < 행 높이 합)도 같은 방법으로
    // 내려 잡아 본다. 내려 잡은 뒤에도 표의 저장 높이가 어느 행 경계와 같으면(첫 조각 경계가 그대로면)
    // 한컴 2024도 걸친 칸의 저장 높이를 지켜 그 아래 행들을 늘린 것이므로 그 경계를 쓴다. 첫 조각 안의
    // 경계가 밀리면 원래 경계를 둔다 (첫 조각 행 높이 합이 저장 높이와 맞으므로).
    // A table split over pages stores only its first part's height: when pushing keeps that height
    // on a row boundary, the spanning cells below it keep their stored heights.
    const bool partStored = total > 0 && b[static_cast<size_t>(count)] > total + 1;
    if (total > 0 && (b[static_cast<size_t>(count)] < total - 1 || partStored)) {
        std::vector<double> pushed = b;
        for (int32_t e = 1; e <= count; e++) {
            double need = pushed[static_cast<size_t>(e)];
            for (size_t i = 0; i < starts.size(); i++) {
                if (sizes[i] <= 0 || starts[i] < 0 || starts[i] + spans[i] != e) continue;
                need = std::max(need, pushed[static_cast<size_t>(starts[i])] + sizes[i]);
            }
            double d = need - pushed[static_cast<size_t>(e)];
            if (d > 1) {
                for (int32_t k = e; k <= count; k++) pushed[static_cast<size_t>(k)] += d;
            }
        }
        bool keepsPart = partStored && std::any_of(pushed.begin(), pushed.end(), [total](double v) { return std::fabs(v - total) <= 1; });
        if (std::fabs(pushed[static_cast<size_t>(count)] - total) <= 1 || keepsPart) b = pushed;
    }
    // [한글] 안쪽 경계가 서로 어긋난 칸들도 같다: 앞에서부터 모든 칸이 자기 저장 크기를
    // 갖도록 경계를 잡은 끝이 표 크기와 같으면 그 경계를 쓴다 (한컴 2024: 과세 서식처럼 행마다 열을 다르게 나눈 표).
    // The same for conflicting inner boundaries: placing each boundary just far
    // enough for every cell to get its stored size, if that ends at the table's size.
    if (total > 0) {
        std::vector<double> least(static_cast<size_t>(count) + 1, 0.0);
        std::vector<std::vector<size_t>> endingAt(static_cast<size_t>(count) + 1);
        for (size_t i = 0; i < starts.size(); i++) {
            const int32_t e = starts[i] + spans[i];
            if (sizes[i] > 0 && starts[i] >= 0 && spans[i] > 0 && e <= count) endingAt[static_cast<size_t>(e)].push_back(i);
        }
        bool usable = true;
        for (size_t e = 1; e < least.size() && usable; e++) {
            least[e] = least[e - 1];
            for (size_t i : endingAt[e]) least[e] = std::max(least[e], least[static_cast<size_t>(starts[i])] + sizes[i]);
            usable = !endingAt[e].empty();
        }
        // (끝 경계가 지금과 같을 때도: 안쪽 경계만 달라진다. / Also when the end stays where it is.)
        // (저장 값의 반올림 차이로 표 크기와 0.2pt 까지는 어긋날 수 있다. / Rounding leaves up to 0.2 pt.)
        if (usable && (std::fabs(least.back() - total) <= 20 || std::fabs(least.back() - b.back()) <= 1)) b = least;
    }
    return b;
}

namespace {
/// [한글] 글이 세로쓰기로 그려지는 칸인지 (개체를 품은 칸은 가로로 그린다).
/// Whether a cell's text is drawn vertically (cells holding objects are drawn horizontally).
bool verticalCell(const model::TableCell& cell, const std::vector<model::Paragraph>& list) {
    if (cell.textDirection == 0) return false;
    for (const model::Paragraph& p : list) {
        for (const auto& c : p.controls) {
            if (model::isObjectKind(c->kind())) return false;
        }
    }
    return true;
}

/// [한글] 행 높이를 정할 때 쓰는 칸 글의 높이. 세로쓰기 칸은 글이 칸 높이에 맞춰 놓이므로 행을 키우지 않는다.
/// Text height of a cell for its row: vertical text fits the cell's height and does not grow it.
double textHeight(RenderContext& ctx, const model::TableCell& cell, const std::vector<model::Paragraph>& list,
                  double width) {
    return verticalCell(cell, list) ? 0 : ParagraphRenderer::listHeight(ctx, list, width);
}
} // namespace

double TableRenderer::captionRoom(RenderContext& ctx, const model::TableControl& table) {
    const model::Caption& cap = table.caption;
    if (table.pageBreak != 2 || cap.side != 3 || cap.list < 0 || cap.list >= static_cast<int32_t>(table.lists.size())) return 0;
    return ParagraphRenderer::listHeight(ctx, table.lists[static_cast<size_t>(cap.list)], table.placement.width) + cap.gap;
}

const int32_t* TableRenderer::padding(const model::TableControl& table, const model::TableCell& cell) {
    const int32_t* pad = cell.padding;
    // [한글] 칸 여백이 모두 0이면 표 안쪽 여백을 쓴다. 단, 칸 자체 여백을 쓴다고 표시한 칸(hasMargin="1")은
    // 0 여백을 그대로 쓴다 (한컴 2024: 여백 0 칸의 행이 저장 높이를 지킴).
    // A cell marked as having its own margins keeps them even when they are all zero.
    if (pad[0] == 0 && pad[1] == 0 && pad[2] == 0 && pad[3] == 0 && !cell.ownMargins) pad = table.padding;
    return pad;
}

namespace {
/// [한글] 글 없이 개체 문자(와 공백)만 있는 문단인지 (칸 속 표를 감싸는 문단).
bool onlyObjects(const model::Paragraph& para) {
    bool any = false;
    for (char16_t ch : para.text) {
        if (ch == model::OBJECT_CHAR) any = true;
        else if (ch != u' ' && ch != u'\t' && ch != u'\r' && ch != u'\n') return false;
    }
    return any;
}
// [한글] 행 높이를 정할 때 세는 칸 속 개체. An object of a cell that counts for its row's height.
bool holdsInCell(const model::Control& c, bool all) {
    if (!model::isObjectKind(c.kind())) return false;
    const model::ObjectPlacement* pl = LineLayout::placementOf(c);
    return pl != nullptr && !pl->treatAsChar() && pl->vertRelTo() == 2 && (all || pl->flowWithText());
}
// [한글] 칸 안의 문단 기준 개체(표, 그림, 도형)가 닿는 아래 끝. 한컴은 '쪽 영역 안으로 제한'한 개체를 배치 방법(어울림, 위아래,
// 글 앞, 글 뒤)과 관계없이 칸에 담는다: 저장된 칸 높이가 작아도 행이 개체에 맞춰 커진다 (71352의 한컴 2024 PDF: 칸 속 표가
// 잘리지 않고 다음 쪽으로 이어진다). `all` 이면 제한하지 않은 개체도 센다 (행을 줄일 때만).
// How far the objects anchored to a cell's paragraphs reach. Hancom keeps every object restricted to the page body inside
// its cell, whatever its wrapping: the row grows to hold it even when the stored cell height is smaller. `all` also counts
// objects without that restriction (used only to limit shrinking).
double heldExtent(RenderContext& ctx, const std::vector<model::Paragraph>& paras, double width, bool all) {
    bool any = false;
    for (const model::Paragraph& p : paras) {
        for (const auto& c : p.controls) any = any || holdsInCell(*c, all);
    }
    if (!any) return 0;
    std::vector<std::vector<double>> tops = ParagraphRenderer::lineTops(ctx, paras, width);
    std::vector<double> anchors = ParagraphRenderer::floatTops(ctx, paras, width, tops);
    double bottom = 0;
    for (size_t k = 0; k < paras.size(); k++) {
        for (const auto& c : paras[k].controls) {
            if (!holdsInCell(*c, all)) continue;
            const model::ObjectPlacement* pl = LineLayout::placementOf(*c);
            double h = pl->height;
            if (c->kind() == model::ControlKind::Table) {
                h = std::max(h, TableRenderer::geometry(ctx, static_cast<const model::TableControl&>(*c)).rowY.back());
            }
            // [한글] 개체 위나 아래에 달린 캡션도 칸 안에 담는다 (간장 기증자 보고서 24쪽의 한컴 PDF).
            // A caption above or below the object takes room in the cell too.
            h += ParagraphRenderer::captionHeight(ctx, *c);
            // [한글] 칸 속 개체는 칸 위 끝보다 위로 나가지 않는다 (ParagraphRenderer::floatSpots 의 listTop).
            bottom = std::max(bottom, std::max(0.0, anchors[k] + pl->vertOffset + pl->outerMargin[2]) + h + pl->outerMargin[3]);
        }
    }
    return bottom;
}
// [한글] 표의 y 위치에 걸친 행이 글과 글자처럼 놓인 그림만 담은(칸 안에 다른 개체 없음) 한 쪽보다 짧은 행이면 그 행의 위
// 경계, 아니면 -1. 칸 속 표를 쪽 끝에서 자를 때 쓴다 (TableRenderer::cut).
// Top of the row crossing `y` when every cell covering it holds only text and inline pictures and the row is shorter
// than a page; -1 otherwise.
double textRowTop(RenderContext& ctx, const model::TableControl& table, double y, double pageHeight) {
    const TableGeometry& g = TableRenderer::geometry(ctx, table);
    int32_t nRows = static_cast<int32_t>(g.rowY.size()) - 1;
    auto it = std::upper_bound(g.rowY.begin(), g.rowY.end(), y);
    if (it == g.rowY.begin() || it == g.rowY.end()) return -1;
    double top = *(it - 1);
    double bottom = *it;
    if (bottom - top >= pageHeight) return -1;
    for (const model::TableCell& c : table.cells) {
        int32_t r0 = std::min(c.row, nRows);
        int32_t r1 = std::min(c.row + c.rowSpan, nRows);
        if (!(g.rowY[static_cast<size_t>(r0)] < y && g.rowY[static_cast<size_t>(r1)] > y)) continue;
        if (g.rowY[static_cast<size_t>(r1)] - g.rowY[static_cast<size_t>(r0)] >= pageHeight) return -1;
        if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
        for (const model::Paragraph& p : table.lists[static_cast<size_t>(c.listIndex)]) {
            for (const auto& k : p.controls) {
                const model::ObjectPlacement* pl = LineLayout::placementOf(*k);
                if (pl == nullptr) continue;
                // [한글] 글자처럼 놓인 그림은 글줄과 같다: 그림을 가로질러 자르지 않는다 (n088 18쪽).
                // An inline picture is a line like any other and is not cut through.
                if (pl->treatAsChar() && (k->kind() == model::ControlKind::Picture || k->kind() == model::ControlKind::Shape)) continue;
                return -1;
            }
        }
        // [한글] 여러 행에 걸친 칸(소기능 이름 등)은 그 칸 맨 위까지 올리지 않는다. 한컴 2024는 걸친 칸을
        // 나누고 자르는 위치에 걸친 행의 위 경계에서 자른다.
        // A cell spanning several rows does not move the cut to its own top: Hancom splits it.
        if (r1 - r0 > 1) continue;
        top = std::min(top, g.rowY[static_cast<size_t>(r0)]);
    }
    return top;
}
} // namespace

// [한글] y 에 걸친 칸 가운데 가운데·아래 정렬로 내용이 칸 위에서 떨어져 그려지는 칸이 있는가.
// Whether a cell crossing y has its content lowered by middle or bottom alignment.
bool TableRenderer::alignedCellAt(RenderContext& ctx, const model::TableControl& table, double y) {
    const TableGeometry& g = TableRenderer::geometry(ctx, table);
    int32_t nRows = static_cast<int32_t>(g.rowY.size()) - 1;
    int32_t nCols = static_cast<int32_t>(g.colX.size()) - 1;
    for (const model::TableCell& c : table.cells) {
        if (c.vertAlign == 0) continue;
        int32_t r0 = std::min(c.row, nRows);
        int32_t r1 = std::min(c.row + c.rowSpan, nRows);
        double top = g.rowY[static_cast<size_t>(r0)];
        double bottom = g.rowY[static_cast<size_t>(r1)];
        if (!(top < y && bottom > y)) continue;
        if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
        const int32_t* pad = TableRenderer::padding(table, c);
        int32_t c0 = std::min(c.col, nCols);
        int32_t c1 = std::min(c.col + c.colSpan, nCols);
        double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
        double innerH = bottom - top - pad[2] - pad[3];
        const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
        if (ParagraphRenderer::listHeight(ctx, list, innerW) < innerH - 1) return true;
    }
    return false;
}

// [한글] y 에 칸 속 줄(위쪽 정렬 기준 자리)이 걸치는 칸이 있는가. drawSlice 는 조각 위 끝에 걸친 줄을 그 조각 맨 위로
// 내려 그리므로, 걸친 줄이 있으면 나눠 그릴 때 아래 행과 겹칠 수 있다. 한 쪽보다 높은 줄은 세지 않는다.
// Whether a line of some cell (at its top-aligned place) crosses y.
bool TableRenderer::lineCrosses(RenderContext& ctx, const model::TableControl& table, double y) {
    const TableGeometry& g = TableRenderer::geometry(ctx, table);
    int32_t nRows = static_cast<int32_t>(g.rowY.size()) - 1;
    int32_t nCols = static_cast<int32_t>(g.colX.size()) - 1;
    for (const model::TableCell& c : table.cells) {
        int32_t r0 = std::min(c.row, nRows);
        int32_t r1 = std::min(c.row + c.rowSpan, nRows);
        if (!(g.rowY[static_cast<size_t>(r0)] < y && g.rowY[static_cast<size_t>(r1)] > y)) continue;
        if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
        const int32_t* pad = TableRenderer::padding(table, c);
        int32_t c0 = std::min(c.col, nCols);
        int32_t c1 = std::min(c.col + c.colSpan, nCols);
        double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
        const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
        std::vector<std::vector<double>> tops = ParagraphRenderer::lineTops(ctx, list, innerW);
        double contentTop = g.rowY[static_cast<size_t>(r0)] + pad[2];
        for (size_t k = 0; k < list.size(); k++) {
            const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
            for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
                double a = contentTop + tops[k][i];
                double b = a + segs[i].lineHeight;
                if (b - a >= ctx.bodyHeight) continue;
                if (a < y - 0.5 && b > y + 0.5) return true;
            }
        }
    }
    return false;
}

const TableGeometry& TableRenderer::geometry(RenderContext& ctx, const model::TableControl& table) {
    auto cached = ctx.tableGeometries.find(&table);
    if (cached != ctx.tableGeometries.end()) return cached->second;
    std::vector<int32_t> cs, csp, cw, rs, rsp, rh;
    int32_t cols = table.cols;
    int32_t rows = table.rows;
    for (const model::TableCell& c : table.cells) {
        cols = std::max(cols, c.col + c.colSpan);
        rows = std::max(rows, c.row + c.rowSpan);
        cs.push_back(c.col);
        csp.push_back(c.colSpan);
        cw.push_back(c.width);
        rs.push_back(c.row);
        rsp.push_back(c.rowSpan);
        rh.push_back(c.height);
    }
    // A row is as tall as the tallest one-row cell in it: cells of one row may store different
    // heights (one 100 shorter than the others), and taking the first would shrink the row.
    // [한글] 한 행의 한 행짜리 칸들이 서로 다른 높이를 저장한 경우(한 칸만 100 작게 저장 등)
    // 한컴 2024처럼 가장 큰 높이를 행 높이로 쓴다. 처음 만난 칸의 높이를 쓰면 행이 줄어 쪽마다
    // 행이 더 들어간다.
    {
        std::map<int32_t, int32_t> tallest;
        for (size_t i = 0; i < rs.size(); i++) {
            if (rsp[i] == 1 && rh[i] > 0) tallest[rs[i]] = std::max(tallest[rs[i]], rh[i]);
        }
        for (size_t i = 0; i < rs.size(); i++) {
            if (rsp[i] == 1 && rh[i] > 0) rh[i] = tallest[rs[i]];
        }
    }
    TableGeometry g;
    g.colX = solve(std::max(1, cols), cs, csp, cw, table.placement.width);
    // [한글] 표 폭보다 좁게 저장된 행의 칸이 끝 열 경계를 먼저 정해 마지막 열이 좁아졌으면, 표 전체 폭에
    // 걸친 칸과 마지막 열에서 끝나는 칸이 함께 표 폭을 가리킬 때 끝 경계를 표 폭으로 되돌린다 (한컴 2024는
    // 표 폭을 따른다; 마지막 열이 좁으면 칸 글이 잘린다).
    // A narrower row that set the end boundary first: when a cell spanning the whole table and a
    // cell ending at the last column both give the table's width, the end boundary takes it.
    if (cols > 1 && g.colX.size() == static_cast<size_t>(cols) + 1 && table.placement.width > 0 &&
        std::fabs(g.colX.back() - table.placement.width) > 1) {
        bool whole = false;
        bool last = false;
        for (size_t i = 0; i < cs.size(); i++) {
            if (cs[i] == 0 && csp[i] == cols && std::abs(cw[i] - table.placement.width) <= 1) whole = true;
            if (csp[i] < cols && cs[i] + csp[i] == cols && cs[i] > 0 &&
                std::fabs(g.colX[static_cast<size_t>(cs[i])] + cw[i] - table.placement.width) <= 1) {
                last = true;
            }
        }
        if (whole && last && g.colX[static_cast<size_t>(cols) - 1] < table.placement.width) {
            g.colX.back() = table.placement.width;
        }
    }
    // [한글] 칸 폭을 다 더해도 표 폭에 조금(1% 이내) 모자라면 마지막 열이 표 폭까지 늘어난다 (한컴 2024).
    // Columns that fall slightly short of the table's width: the last one reaches it.
    if (cols > 1 && table.placement.width > g.colX.back() && table.placement.width - g.colX.back() <= table.placement.width * 0.01) {
        g.colX.back() = table.placement.width;
    }
    std::vector<int32_t> emptyRows;
    g.rowY = solve(std::max(1, rows), rs, rsp, rh, table.placement.height, &emptyRows);
    const double storedRows = g.rowY.back();  // 저장된 칸 높이로 정한 행 높이의 합
    // Grow rows whose text does not fit (stored heights can be stale); single-row cells first.
    int32_t nRows = static_cast<int32_t>(g.rowY.size()) - 1;
    int32_t nCols = static_cast<int32_t>(g.colX.size()) - 1;
    // [한글] 여러 행에 걸친 칸은 적게 걸친 칸부터 본다. 많이 걸친 칸을 먼저 키우면, 그 안의 적게 걸친 칸이 나중에
    // 다른 행을 또 키워서 표가 필요한 것보다 커진다 (한컴 2024는 겹쳐 키우지 않는다).
    // Cells spanning fewer rows come first, so that the growth they cause also serves the cells
    // spanning more rows around them.
    // [한글] '크기 고정'한 표는 저장된 행 높이를 지킨다: 글이 넘쳐도 행을 키우지 않는다 (m068의 한컴 2024 PDF).
    // A table with a protected size keeps its stored row heights even when the text runs over.
    const bool keepRows = table.placement.sizeProtected() && emptyRows.empty() && storedRows > 0 &&
                          std::fabs(storedRows - table.placement.height) <= 1;
    g.keptRows = keepRows;
    std::vector<size_t> growOrder(keepRows ? 0 : table.cells.size());
    for (size_t i = 0; i < growOrder.size(); i++) growOrder[i] = i;
    std::stable_sort(growOrder.begin(), growOrder.end(), [&table](size_t a, size_t b) {
        return table.cells[a].rowSpan < table.cells[b].rowSpan;
    });
    for (int32_t pass = 0; pass < 2; pass++) {
        for (size_t cellIndex : growOrder) {
            const model::TableCell& c = table.cells[cellIndex];
            if ((pass == 0) != (c.rowSpan == 1)) continue;
            if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
            int32_t r0 = std::min(c.row, nRows);
            int32_t r1 = std::min(c.row + c.rowSpan, nRows);
            int32_t c0 = std::min(c.col, nCols);
            int32_t c1 = std::min(c.col + c.colSpan, nCols);
            if (r1 <= r0) continue;
            const int32_t* pad = padding(table, c);
            double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
            const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
            double need = std::max(textHeight(ctx, c, list, innerW), heldExtent(ctx, list, innerW, false)) + pad[2] + pad[3];
            double have = g.rowY[static_cast<size_t>(r1)] - g.rowY[static_cast<size_t>(r0)];
            // [한글] 여러 행에 걸친 칸(둘째 단계)의 저장 높이가 그 행들보다 크면 마지막 행이 나머지를 갖는다. 이렇게 더한 높이는
            // 쪽에서 나뉠 때 다시 줄일 수 있어 따로 적어 둔다 (settleSpans).
            // A spanning cell (second pass) stored taller than its rows gives the rest to its last row; that height
            // is noted because settleSpans may take it back.
            double spare = 0;
            if (pass == 1 && c.height > std::max(need, have) + 1) {
                spare = c.height - std::max(need, have);
                need = c.height;
            }
            if (need > have + 1) {
                const double extra = need - have;
                for (int32_t r = r1; r <= nRows; r++) g.rowY[static_cast<size_t>(r)] += extra;
                if (spare > 0) {
                    g.spare.resize(static_cast<size_t>(nRows), 0.0);
                    g.spare[static_cast<size_t>(r1) - 1] += spare;
                }
            }
        }
    }
    // [한글] 여러 행에 걸친 칸의 저장 높이를 맞추느라 어떤 행이 자기 칸들보다 크게 잡혔는데, 위의
    // 단계에서 그 칸이 걸친 다른 행들이 내용 때문에 커졌다면, 그 행은 커진 만큼 다시 줄인다.
    // (저장된 행 높이가 옛 여백 기준이라 한컴 2024가 행을 다시 키우면, 걸친 칸의 저장 높이는 이미
    // 채워지므로 마지막 행에 몰린 여분이 남을 이유가 없다.) 줄이는 양은 그 행을 지나는 모든 걸친 칸이
    // 저장 높이와 내용 높이를 여전히 채우는 범위로 제한한다.
    // A row made taller than its own cells only to reach a spanning cell's stored height gives the
    // extra back once the other rows of the span grew with their text.
    {
        std::vector<double> own(static_cast<size_t>(nRows), -1.0);
        std::vector<double> ownText(static_cast<size_t>(nRows), 0.0);  // 한 행짜리 칸 전부의 내용 높이
        std::vector<double> spanNeed(table.cells.size(), 0.0);
        std::vector<double> spanText(table.cells.size(), 0.0);  // 저장 높이를 빼고 내용만으로 본 높이
        for (size_t i = 0; i < table.cells.size(); i++) {
            const model::TableCell& c = table.cells[i];
            int32_t r0 = std::min(c.row, nRows);
            int32_t r1 = std::min(c.row + c.rowSpan, nRows);
            if (r1 <= r0) continue;
            double need = c.height;
            if (c.listIndex >= 0 && c.listIndex < static_cast<int32_t>(table.lists.size())) {
                const int32_t* pad = padding(table, c);
                int32_t c0 = std::min(c.col, nCols);
                int32_t c1 = std::min(c.col + c.colSpan, nCols);
                double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
                const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
                spanText[i] = std::max(textHeight(ctx, c, list, innerW), heldExtent(ctx, list, innerW, false)) + pad[2] + pad[3];
                need = std::max(need, spanText[i]);
            }
            spanNeed[i] = need;
            if (r1 - r0 == 1 && c.height > 0) own[static_cast<size_t>(r0)] = std::max(own[static_cast<size_t>(r0)], need);
            if (r1 - r0 == 1) ownText[static_cast<size_t>(r0)] = std::max(ownText[static_cast<size_t>(r0)], need);
        }
        // [한글] 높이를 저장한 칸이 있는 행이면, 높이가 0이나 음수로 저장된 같은 행의 한 행짜리 칸도 내용 높이만큼은
        // 행 높이로 친다. 그렇지 않으면 그 칸의 마지막 줄이 줄어든 행 아래로 잘려 어느 쪽에도 보이지 않는다
        // (한컴 2024는 그 칸의 글을 모두 보인다).
        // A row with a stored height also keeps the text height of its one-row cells stored with
        // zero or negative heights; otherwise their last line is cut below the shrunk row.
        for (int32_t r = 0; r < nRows; r++) {
            if (own[static_cast<size_t>(r)] >= 0) own[static_cast<size_t>(r)] = std::max(own[static_cast<size_t>(r)], ownText[static_cast<size_t>(r)]);
        }
        for (int32_t r = nRows - 1; r >= 0; r--) {
            // [한글] 걸친 칸만 있는 행은 걸친 칸들이 채워지는 데까지 줄인다 (m008 9쪽의 한컴 2024 PDF).
            // A row with spanning cells only shrinks as far as those cells stay filled.
            if (own[static_cast<size_t>(r)] < 0 && ownText[static_cast<size_t>(r)] > 0) continue;
            double h = g.rowY[static_cast<size_t>(r) + 1] - g.rowY[static_cast<size_t>(r)];
            double excess = h - std::max(0.0, own[static_cast<size_t>(r)]);
            if (excess <= 1) continue;
            double allowed = excess;
            bool spanned = false;
            for (size_t i = 0; i < table.cells.size(); i++) {
                const model::TableCell& c = table.cells[i];
                int32_t r0 = std::min(c.row, nRows);
                int32_t r1 = std::min(c.row + c.rowSpan, nRows);
                if (r1 - r0 <= 1 || r0 > r || r1 <= r) continue;
                spanned = true;
                double sum = g.rowY[static_cast<size_t>(r1)] - g.rowY[static_cast<size_t>(r0)];
                allowed = std::min(allowed, sum - spanNeed[i]);
            }
            if (!spanned || allowed <= 1) continue;
            for (int32_t k = r + 1; k <= nRows; k++) g.rowY[static_cast<size_t>(k)] -= allowed;
            if (!g.spare.empty()) g.spare[static_cast<size_t>(r)] = std::max(0.0, g.spare[static_cast<size_t>(r)] - allowed);
        }
        // [한글] 높이를 저장하지 않은 행이 섞여 있으면 그 아래 행의 저장 높이를 자리로 바꾸지 못하고 고르게 나눈다. 모든 행을
        // 저장 높이와 내용 높이 가운데 큰 값으로 잡은 합이 표의 저장 높이와 같으면 그 행 높이가 맞다 (한컴 2024).
        // With rows that store no height, the stored heights below them are lost to an even split. When
        // every row at the larger of its stored and its content height adds up to the table's height, use those.
        std::vector<double> natural(static_cast<size_t>(nRows) + 1, 0.0);
        std::vector<int32_t> unstored(static_cast<size_t>(nRows) + 1, 0);  // 그 행 앞까지 높이 없는 행의 수
        bool everyRow = true;
        for (int32_t r = 0; r < nRows; r++) {
            unstored[static_cast<size_t>(r) + 1] = unstored[static_cast<size_t>(r)] + (own[static_cast<size_t>(r)] < 0 ? 1 : 0);
            everyRow = everyRow && ownText[static_cast<size_t>(r)] > 0;
            natural[static_cast<size_t>(r) + 1] = natural[static_cast<size_t>(r)] + ownText[static_cast<size_t>(r)];
        }
        // [한글] 높이 없는 행을 둘 이상 지나는 걸친 칸의 저장 높이는 그 행들을 넣기 전의 것이라 내용 높이만 채우면 된다
        // (한컴 2020 PDF: 62행 평가표에서 높이 없는 두 행이 제 글만큼만 차지함). 그런 표는 다른 걸친 칸이 모자라면 마지막 행을 키운다.
        // The stored height of a cell spanning two or more rows without a height is stale: its text has to fit, no
        // more. In such a table the other spanning cells make their last row taller when they fall short.
        const auto staleSpan = [&](const model::TableCell& c, int32_t r0, int32_t r1) {
            return r1 - r0 > 2 && c.height > 0 && unstored[static_cast<size_t>(r1)] - unstored[static_cast<size_t>(r0)] >= 2;
        };
        const bool anyStale = std::any_of(table.cells.begin(), table.cells.end(), [&](const model::TableCell& c) {
            return staleSpan(c, std::min(c.row, nRows), std::min(c.row + c.rowSpan, nRows));
        });
        for (size_t k = 0; k < table.cells.size() && everyRow; k++) {
            const size_t i = anyStale && !growOrder.empty() ? growOrder[k] : k;
            const model::TableCell& c = table.cells[i];
            const int32_t r0 = std::min(c.row, nRows);
            const int32_t r1 = std::min(c.row + c.rowSpan, nRows);
            if (r1 <= r0) continue;
            const double more = (staleSpan(c, r0, r1) ? spanText[i] : spanNeed[i]) - (natural[static_cast<size_t>(r1)] - natural[static_cast<size_t>(r0)]);
            if (more <= 1) continue;
            everyRow = anyStale;
            for (int32_t r = r1; r <= nRows && anyStale; r++) natural[static_cast<size_t>(r)] += more;
        }
        // [한글] 쪽을 넘는 표는 첫 조각의 높이만 저장하므로 합을 견줄 수 없다. 높이 없는 행이 있고 합이 한 쪽보다 길면
        // 마찬가지로 저장 높이와 내용 높이 가운데 큰 값을 쓴다 (n061 449쪽의 한컴 2024 PDF).
        // A table crossing pages stores only its first part's height, so its sum cannot be compared.
        // [한글] 저장된 첫 조각의 높이가 어느 행의 끝과 맞아도 그 행 높이가 맞다 (71352 21쪽의 한컴 2024 PDF).
        // The stored height of the first part falling on the end of a row confirms the heights as well.
        // (나누지 않는 표도 한 쪽보다 길면 나뉜다. / A table set not to split does split when it is longer than a page.)
        const bool split = (table.pageBreak == 2 || (natural.back() > ctx.bodyHeight && ctx.bodyHeight > 0)) &&
                           std::any_of(table.cells.begin(), table.cells.end(), [](const model::TableCell& c) { return c.height <= 0; });
        const bool crossesPages = split && ((natural.back() > ctx.bodyHeight && ctx.bodyHeight > 0 && table.placement.height <= ctx.bodyHeight) ||
                                            std::any_of(natural.begin() + 1, natural.end(), [&table](double y) { return std::fabs(y - table.placement.height) <= 1; }));
        if (!keepRows && everyRow && (crossesPages || std::fabs(natural.back() - table.placement.height) <= 1)) g.rowY = natural;
    }
    // [한글] 칸 안에서 쪽을 나누는 표(쪽 경계에서 셀 나눔)에서는, 옛 버전이 행을 여러 쪽에 나눠 놓을 때
    // 앞 쪽 끝에 남은 빈 자리까지 행 높이에 더해 저장한다. 한컴 2024는 이 높이를 쓰지 않고 내용으로
    // 행을 다시 잡으므로(편람류 문서의 쪽 위치로 확인), 그런 행은 내용이 필요한 높이로 줄인다.
    // 다음 경우만 해당한다: 행의 모든 칸이 한 행짜리이고 위쪽 정렬이며, 내용이 어느 정도 길고
    // (10000 HWPUNIT 이상), 남는 높이가 내용 높이를 넘지 않는다. 일부러 크게 잡은 빈 행이나
    // 서식용 작은 행, 가운데/아래 정렬 칸은 저장된 높이를 그대로 쓴다.
    // Tables that split inside cells: older versions saved a row that crossed a page with the
    // empty space left at the bottom of that page added to its height. Hancom 2024 lays such rows
    // out from their content, so a long top-aligned row of single-row cells whose extra height is
    // at most its content height shrinks to what its content needs.
    // [한글] 글자처럼 놓인 표의 저장 높이가 본문 한 쪽에 들어가면 행을 쪽에 나눠 저장한 일이 없으므로
    // 저장된 행 높이를 그대로 쓴다 (한컴 2024: 한 쪽짜리 그림 상자 표의 아래 행이 저장 높이를 지킨다).
    // A table placed as a character whose stored height fits one page body never had a row split
    // across pages: its stored row heights stand.
    const bool fitsPage = table.placement.treatAsChar() && table.placement.height > 0 && table.placement.height <= ctx.bodyHeight;
    // [한글] 표 칸 안의 표는 저장된 행 높이를 그대로 쓴다 (한컴 2024: 칸 속 1행 표가 내용보다 큰 저장 높이를
    // 지킨다). 앞 쪽 끝 빈 자리를 더해 저장하는 일은 본문에서 쪽을 넘는 표에만 있다.
    // A table inside a cell keeps its stored row heights; the page-end padding above is only stored
    // for tables that cross pages in the body.
    const bool nestedKeep = ctx.nestedInCell(table);
    if (table.pageBreak == 2 && !fitsPage && !nestedKeep) {
        const double minContent = 10000;
        for (int32_t r = nRows - 1; r >= 0; r--) {
            double need = 0;
            bool plain = true;
            bool any = false;
            for (const model::TableCell& c : table.cells) {
                int32_t r0 = std::min(c.row, nRows);
                int32_t r1 = std::min(c.row + c.rowSpan, nRows);
                if (r1 <= r || r0 > r) continue;
                any = true;
                if (r1 - r0 != 1 || c.vertAlign != 0 || c.listIndex < 0 ||
                    c.listIndex >= static_cast<int32_t>(table.lists.size())) {
                    plain = false;
                    break;
                }
                const int32_t* pad = padding(table, c);
                int32_t c0 = std::min(c.col, nCols);
                int32_t c1 = std::min(c.col + c.colSpan, nCols);
                double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
                const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
                // [한글] 칸 속 문단 기준 개체(글 뒤·글 앞 포함)가 닿는 높이도 필요한 높이로 친다. 글 뒤 그림으로
                // 만든 표지·순서도 칸은 저장된 높이를 지킨다 (한컴 2024).
                // Objects behind or in front of the text count as needed height too.
                need = std::max(need, std::max(textHeight(ctx, c, list, innerW), heldExtent(ctx, list, innerW, true)) + pad[2] + pad[3]);
            }
            if (!any || !plain || need < minContent) continue;
            double h = g.rowY[static_cast<size_t>(r) + 1] - g.rowY[static_cast<size_t>(r)];
            double excess = h - need;
            if (excess <= 1 || excess > need) continue;
            // [한글] 칸에 저장된 줄 배치가 있는데 어느 칸에서도 줄의 세로 위치가 되돌아가지 않으면(쪽 나눔 흔적
            // 없음) 이 행은 쪽에 나뉘어 저장된 적이 없다. 앞 쪽 끝 빈 자리가 더해졌을 리 없으므로 한컴 2024처럼
            // 저장된 높이를 지킨다 (내용 아래 빈 자리가 마지막 조각에 그려진다).
            // A row whose stored lines never restart at the top (never saved split across pages)
            // keeps its stored height.
            if (r == nRows - 1 || !rowSavedSplit(table, r)) continue;
            for (int32_t k = r + 1; k <= nRows; k++) g.rowY[static_cast<size_t>(k)] -= excess;
        }
    }
    // [한글] 높이를 저장하지 않은 행(칸 높이가 모두 0)은 표 전체 높이에서 남는 만큼을 받는다.
    // 다른 행이 내용 때문에 커져 표가 저장된 높이보다 길어지면, 그 행은 늘어난 만큼 다시 줄인다
    // (자기 내용 높이 아래로는 줄이지 않는다). 그렇지 않으면 그림 표의 설명 행이 쪽 절반만큼 커진다.
    // Rows that store no height and took what the table's height left give back what other rows grew.
    int32_t zeroRows = 0;
    for (int32_t r = 0; r < nRows; r++) {
        bool any = false;
        bool allZero = true;
        for (const model::TableCell& c : table.cells) {
            if (c.row != r) continue;
            any = true;
            allZero = allZero && c.height <= 0;
        }
        if (any && allZero) zeroRows++;
    }
    // (높이 없는 행이 여러 개여도 같다. 각 행은 자기 내용 높이 아래로는 줄지 않는다.)
    if (emptyRows.empty() && nRows > 1 && zeroRows >= 1 && g.rowY.back() > table.placement.height + 1) {
        double over = g.rowY.back() - table.placement.height;
        for (int32_t r = nRows - 1; r >= 0 && over > 1; r--) {
            bool zero = false;
            bool other = false;
            double need = 0;
            for (const model::TableCell& c : table.cells) {
                if (c.row != r) continue;
                if (c.rowSpan != 1 || c.height > 0) { other = true; break; }
                zero = true;
                if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
                const int32_t* pad = padding(table, c);
                int32_t c0 = std::min(c.col, nCols);
                int32_t c1 = std::min(c.col + c.colSpan, nCols);
                double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
                const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
                need = std::max(need, std::max(textHeight(ctx, c, list, innerW), heldExtent(ctx, list, innerW, false)) +
                                          pad[2] + pad[3]);
            }
            if (!zero || other) continue;
            // 다른 행의 칸이 이 행까지 걸쳐 있으면 건드리지 않는다.
            bool spanned = false;
            for (const model::TableCell& c : table.cells) spanned = spanned || (c.row < r && c.row + c.rowSpan > r);
            if (spanned) continue;
            double h = g.rowY[static_cast<size_t>(r) + 1] - g.rowY[static_cast<size_t>(r)];
            double cut = std::min(over, h - need);
            if (cut <= 1) continue;
            for (int32_t k = r + 1; k <= nRows; k++) g.rowY[static_cast<size_t>(k)] -= cut;
            over -= cut;
        }
    }
    // [한글] 저장된 칸 높이로 정한 행 높이의 합이 표의 저장 높이보다 크면(칸 높이가 옛 배치 그대로 남은 경우), 한컴
    // 2024는 표 높이에 맞게 마지막 행을 그 칸들의 내용 높이까지 줄인다. 한 행짜리 칸만 있고, 걸친 칸이나
    // 개체가 없는 행이어야 한다.
    // Stored rows that add up to more than the table's stored height (stale cell heights): the last
    // row, when taller than its content, shrinks until the table has its stored height.
    // 조금(표 높이의 5% 이하) 넘친 경우만, 개체 없이 글만 담은 행만 줄인다.
    // Only for a small excess (at most 5% of the height), and only rows holding text alone.
    // [한글] 표의 저장 높이가 저장된 칸 높이의 합보다 크면, 저장할 때 이미 내용으로 커진 행까지 넣어 잰 높이다. 행이
    // 내용으로 커진 합이 그 높이를 넘으면 한컴 2024는 마지막 행의 남는 자리에서 그만큼 줄여 저장 높이에 맞춘다.
    // A stored height above the sum of the stored rows already counts rows grown by their text:
    // what the grown rows add beyond it comes out of the last row's spare room.
    const bool grownInside = storedRows < table.placement.height - 1 && table.placement.height <= ctx.bodyHeight;
    if (emptyRows.empty() && nRows > 1 && !table.placement.treatAsChar() && table.placement.height > 0 &&
        ((storedRows > table.placement.height + 1 &&
          storedRows - table.placement.height <= table.placement.height * 0.05) || grownInside) &&
        g.rowY.back() > table.placement.height + 1) {
        // 내용 때문에 커진 만큼은 그대로 두고, 저장된 칸 높이가 표 높이를 넘은 만큼만 줄인다.
        double over = (grownInside ? g.rowY.back() : std::min(g.rowY.back(), storedRows)) - table.placement.height;
        // 마지막 행만 줄인다 (한컴 2020은 위쪽의 큰 행은 줄이지 않고 표를 나눈다).
        // Only the last row (Hancom 2020 splits the table rather than shrink a taller row above).
        for (int32_t r = nRows - 1; r >= nRows - 1 && over > 1; r--) {
            double need = 0;
            bool any = false;
            bool spanned = false;
            for (const model::TableCell& c : table.cells) {
                int32_t r0 = std::min(c.row, nRows);
                int32_t r1 = std::min(c.row + c.rowSpan, nRows);
                if (r1 <= r || r0 > r) continue;
                if (r1 - r0 != 1) { spanned = true; break; }
                any = true;
                if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
                const int32_t* pad = padding(table, c);
                int32_t c0 = std::min(c.col, nCols);
                int32_t c1 = std::min(c.col + c.colSpan, nCols);
                double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
                const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
                for (const model::Paragraph& lp : list) {
                    for (const auto& k : lp.controls) spanned = spanned || LineLayout::placementOf(*k) != nullptr;
                }
                need = std::max(need, textHeight(ctx, c, list, innerW) + pad[2] + pad[3]);
            }
            if (!any || spanned) continue;
            double h = g.rowY[static_cast<size_t>(r) + 1] - g.rowY[static_cast<size_t>(r)];
            double cut = std::min(over, h - need);
            if (cut <= 1) continue;
            for (int32_t k = r + 1; k <= nRows; k++) g.rowY[static_cast<size_t>(k)] -= cut;
            over -= cut;
        }
    }
    // A table of one row placed as a character whose own height is larger than the row stores
    // (the row grew with its text after the cell height was saved): the row takes the table's
    // height.
    // [한글] 칸 문단에 저장된 줄 배치가 하나도 없으면(다른 프로그램이 고쳐 쓴 문서) 표의 저장 높이는
    // 믿을 수 없다: 한컴도 칸 내용으로 행 높이를 다시 잰다. 그때는 표 높이로 늘리지 않는다.
    // Without any stored line layout in the cells the table's own height is stale; Hancom
    // measures the row from its content.
    bool storedLines = hasStoredLines(table);
    if (nRows == 1 && emptyRows.empty() && table.placement.treatAsChar() && storedLines &&
        table.placement.height > g.rowY.back() + 1) {
        g.rowY.back() = table.placement.height;
    }
    // [한글] 글자처럼 취급한 여러 행 표에서 표의 저장 높이가 행 높이 합보다 크면(칸 높이가 옛 값으로 남은 경우)
    // 한컴 2024는 표 높이를 따른다: 행들을 같은 비율로 늘려 표 높이에 맞춘다. 칸에 저장된 줄 배치가 없으면
    // (표 높이를 믿을 수 없음) 늘리지 않는다. 한 행짜리 표는 위 규칙과 같은 결과다.
    // A multi-row table placed as a character whose own height is larger than its rows add up to:
    // the rows grow in proportion to fill the table's height.
    if (nRows > 1 && emptyRows.empty() && table.placement.treatAsChar() && storedLines &&
        table.placement.height > g.rowY.back() + 1 && g.rowY.back() > 0) {
        // [한글] 여러 행에 걸친 칸의 저장 높이가 그 행들의 합보다 크면, 모자란 만큼을 먼저 걸친 마지막 행이 갖는다.
        // A spanning cell that stores more than its rows add up to: its last row takes the difference first.
        for (size_t cellIndex : growOrder) {
            const model::TableCell& c = table.cells[cellIndex];
            const int32_t r0 = std::min(c.row, nRows);
            const int32_t r1 = std::min(c.row + c.rowSpan, nRows);
            if (r1 - r0 < 2) continue;
            const double have = g.rowY[static_cast<size_t>(r1)] - g.rowY[static_cast<size_t>(r0)];
            const double extra = std::min(c.height - have, table.placement.height - g.rowY.back());
            if (extra <= 1) continue;
            for (int32_t r = r1; r <= nRows; r++) g.rowY[static_cast<size_t>(r)] += extra;
        }
        const double scale = table.placement.height / g.rowY.back();
        for (size_t i = 1; i < g.rowY.size(); i++) g.rowY[i] *= scale;
    }
    // Rows that store no height share what the table's height leaves.
    double left = table.placement.height - g.rowY.back();
    if (!emptyRows.empty() && left > 1) {
        double each = left / static_cast<double>(emptyRows.size());
        std::vector<double> add(g.rowY.size(), 0.0);
        for (int32_t r : emptyRows) {
            for (size_t i = static_cast<size_t>(r) + 1; i < add.size(); i++) add[i] += each;
        }
        for (size_t i = 0; i < add.size(); i++) g.rowY[i] += add[i];
    }
    // [한글] 그림만 담은 한 행짜리 표가 쪽 끝에서 나뉘어 저장되면, 저장된 칸 높이에는 앞 쪽에 남긴 빈 자리까지 들어 있다. 그림이 다음
    // 쪽에 통째로 놓이면 행은 그림과 캡션의 높이다 (간장 기증자 보고서 24쪽의 한컴 PDF와 저장된 줄 위치).
    // A one-row table holding only a picture, saved split at the page's end, stores a cell height that includes the empty room left
    // on the first page: the row takes the height of the picture and its caption.
    if (nRows == 1 && table.cells.size() == 1 && table.pageBreak == 2 && !table.placement.treatAsChar() && table.placement.height > 0 &&
        table.placement.height < g.rowY.back() - 1000 && ctx.bodyHeight > 0) {
        const model::TableCell& c = table.cells.front();
        if (c.listIndex >= 0 && c.listIndex < static_cast<int32_t>(table.lists.size())) {
            const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
            const int32_t* pad = padding(table, c);
            const double innerW = std::max(0.0, g.colX.back() - g.colX.front() - pad[0] - pad[1]);
            const bool picture = list.size() == 1 && onlyObjects(list.front()) && list.front().controls.size() == 1 &&
                                 list.front().controls.front()->kind() != model::ControlKind::Table;
            const double held = picture ? heldExtent(ctx, list, innerW, false) : 0;
            const double need = held + pad[2] + pad[3];
            if (held > table.placement.height && need < g.rowY.back() - 1 && need <= ctx.bodyHeight) g.rowY.back() = need;
        }
    }
    return ctx.tableGeometries.emplace(&table, std::move(g)).first->second;
}

// [한글] 행 r 을 덮는 칸들에 저장된 줄 배치가 그 행이 쪽에 나뉘어 저장되었음을 보이는지. 쪽이 바뀌면 칸의
// 줄 세로 위치가 다시 0 근처에서 시작하므로, 한 칸 안에서 다음 줄의 세로 위치가 앞 줄보다 작아지면 나뉜 것이다.
// 저장된 줄 배치가 하나도 없으면 알 수 없으므로 나뉜 것으로 친다 (예전 규칙 그대로).
// Whether the stored lines of the cells covering row r show it was saved split across pages:
// a line's vertical position going back up within a cell. Without stored lines, assume so.
bool TableRenderer::rowSavedSplit(const model::TableControl& table, int32_t r) {
    bool anyLines = false;
    for (const model::TableCell& c : table.cells) {
        if (c.row > r || c.row + c.rowSpan <= r) continue;
        if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
        int32_t prev = -1;
        for (const model::Paragraph& para : table.lists[static_cast<size_t>(c.listIndex)]) {
            for (const model::LineSeg& seg : para.lineSegs) {
                anyLines = true;
                if (seg.vertPos < prev) return true;
                prev = seg.vertPos;
            }
        }
    }
    return !anyLines;
}

// [한글] 칸 문단 가운데 저장된 줄 배치(LineSeg)가 있는 것이 하나라도 있는지. 없으면 다른 프로그램이
// 고쳐 쓴 문서라 표의 저장 높이를 믿을 수 없다.
bool TableRenderer::hasStoredLines(const model::TableControl& table) {
    for (const model::TableCell& c : table.cells) {
        if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
        for (const model::Paragraph& para : table.lists[static_cast<size_t>(c.listIndex)]) {
            if (!para.lineSegs.empty()) return true;
        }
    }
    return false;
}

double TableRenderer::inlineHeight(RenderContext& ctx, const model::TableControl& table) {
    const double rows = geometry(ctx, table).rowY.back();
    return hasStoredLines(table) ? std::max<double>(table.placement.height, rows) : rows;
}

void TableRenderer::draw(RenderContext& ctx, Device& dev, const model::TableControl& table, double x, double y) {
    drawSlice(ctx, dev, table, x, y, 0, geometry(ctx, table).rowY.back());
}

double TableRenderer::headerHeight(RenderContext& ctx, const model::TableControl& table) {
    if (!table.repeatHeader) return 0;
    const TableGeometry& g = geometry(ctx, table);
    int32_t nRows = static_cast<int32_t>(g.rowY.size()) - 1;
    int32_t rows = 0;
    int32_t end = 0;
    for (int32_t r = 0; r < nRows; r++) {
        // A row is a title row when one of its cells is marked as a header cell: Hancom repeats
        // it even when only its first cell carries the mark. Rows still covered by a title
        // cell spanning down belong to the title block too.
        bool covered = r < end;
        bool header = false;
        for (const model::TableCell& c : table.cells) {
            if (c.row != r) continue;
            header = header || c.header;
            end = std::max(end, c.row + c.rowSpan);
        }
        if (!header && !covered) break;
        if (end == r + 1) rows = r + 1;
    }
    if (rows <= 0 || rows >= nRows) return 0;
    return g.rowY[static_cast<size_t>(rows)];
}

// [한글] 조각 위 경계(sliceTop)가 가로지르는 칸마다, 그 칸에 띄워 놓인 표 가운데 제목 행 반복을 켠 표를 찾는다.
// 그 표의 제목 행이 경계 위(앞 조각)에 다 있고 표의 나머지가 경계 아래로 이어지면, 이어지는 조각 맨 위에
// 제목 행을 다시 그린다. 한컴 2024는 바깥 표가 제목 행 반복을 끈 경우에도 칸 속 표의 제목 행을 반복한다.
// 나란한 칸에 반복 표가 하나씩 있으면(현행·개정 비교표) 모두 반복하고, 내용은 가장 높은 제목 행만큼 내린다 (n075 25쪽).
TableRenderer::NestedHeader TableRenderer::nestedHeader(RenderContext& ctx, const model::TableControl& table,
                                                        double sliceTop) {
    NestedHeader out;
    if (sliceTop <= 1) return out;
    const TableGeometry& g = geometry(ctx, table);
    int32_t nCols = static_cast<int32_t>(g.colX.size()) - 1;
    int32_t nRows = static_cast<int32_t>(g.rowY.size()) - 1;
    for (const model::TableCell& c : table.cells) {
        int32_t r0 = std::min(c.row, nRows);
        int32_t r1 = std::min(c.row + c.rowSpan, nRows);
        double top = g.rowY[static_cast<size_t>(r0)];
        double bottom = g.rowY[static_cast<size_t>(r1)];
        if (!(top < sliceTop - 1 && bottom > sliceTop + 1)) continue;
        if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
        const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
        const int32_t* pad = padding(table, c);
        int32_t c0 = std::min(c.col, nCols);
        int32_t c1 = std::min(c.col + c.colSpan, nCols);
        double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
        double contentTop = top + pad[2];
        std::vector<std::vector<double>> tops = ParagraphRenderer::lineTops(ctx, list, innerW);
        std::vector<double> anchors = ParagraphRenderer::floatTops(ctx, list, innerW, tops);
        for (size_t k = 0; k < list.size(); k++) {
            for (const ParagraphRenderer::FloatSpot& s : ParagraphRenderer::floatSpots(
                     ctx, list[k], contentTop + anchors[k], g.colX[static_cast<size_t>(c0)] + pad[0], innerW)) {
                if (s.control->kind() != model::ControlKind::Table) continue;
                const auto& inner = static_cast<const model::TableControl&>(*s.control);
                double head = headerHeight(ctx, inner);
                if (head <= 0 || s.y + head > sliceTop + 1 || s.y + s.height <= sliceTop + 1) continue;
                out.titles.push_back({&inner, s.x, head});
                out.height = std::max(out.height, head);
            }
        }
    }
    return out;
}

namespace {
/// 표·그림 등 개체를 품은 문단인지 (그런 줄은 개체가 줄 밖으로 나올 수 있어 따로 다룬다).
bool holdsObjectPara(const model::Paragraph& para) {
    for (const auto& ctl : para.controls) {
        if (ctl && model::isObjectKind(ctl->kind())) return true;
    }
    return false;
}

} // namespace

// [한글] 앞 쪽에서 이어진 칸의 줄이 이 조각에서 아래로 내려오는 양. 조각의 첫 줄은 조각 위 끝에서 칸 위 여백만큼 아래에
// 놓이므로, 첫 줄이 이미 조각 위 끝보다 아래에 있으면(칸 높이에 남은 자리가 없는 칸) 그만큼 덜 내려온다.
// 줄을 앞 쪽에 다 그린 칸은 0, 개체를 품은 칸은 위 여백 그대로다.
// How far the lines of a cell continued from the page before move down in this part: the first line sits
// one top padding below the part's top.
static double continuedShift(RenderContext& ctx, const model::TableControl& table, const TableGeometry& g,
                             const model::TableCell& c, double from) {
    // Java mapping: TableRenderer.continuedShift
    const int32_t* pad = TableRenderer::padding(table, c);
    const double whole = static_cast<double>(pad[2]);
    if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) return whole;
    const int32_t nCols = static_cast<int32_t>(g.colX.size()) - 1;
    const int32_t nRows = static_cast<int32_t>(g.rowY.size()) - 1;
    const int32_t c0 = std::min(c.col, nCols);
    const int32_t c1 = std::min(c.col + c.colSpan, nCols);
    const double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
    const double contentTop = g.rowY[static_cast<size_t>(std::min(c.row, nRows))] + pad[2];
    const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
    const std::vector<std::vector<double>> tops = ParagraphRenderer::lineTops(ctx, list, innerW);
    for (size_t k = 0; k < list.size(); k++) {
        if (holdsObjectPara(list[k])) return whole;
        const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
        for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
            const double a = contentTop + tops[k][i];
            if (a + segs[i].lineHeight <= from + 1) continue;
            // 칸이 하나뿐인 표에서 앞 조각의 마지막 줄이 위 여백까지 걸친 것 (oneCellPart). / Drawn in the part before.
            if (table.pageBreak == 2 && table.cells.size() == 1 && a + segs[i].lineHeight <= from + whole + 0.5) continue;
            // 한 쪽보다 높은 줄은 가로질러 자르므로 내려오지 않는다. / A line taller than a page is cut through.
            if (segs[i].lineHeight >= ctx.bodyHeight) return whole;
            return std::max(0.0, from + whole - a);
        }
    }
    return 0;
}

namespace {
/// [한글] 글자처럼 놓이지 않은 개체를 품은 문단인지. / Whether a paragraph anchors a floating object.
bool holdsFloat(const model::Paragraph& para) {
    for (const auto& ctl : para.controls) {
        const model::ObjectPlacement* pl = ctl ? LineLayout::placementOf(*ctl) : nullptr;
        if (pl != nullptr && !pl->treatAsChar()) return true;
    }
    return false;
}

// [한글] 문단의 끝 줄 다음에 저장된 줄 위치가 위로 돌아가면, 한컴이 그 끝 줄까지 앞 쪽에 넣고 쪽을 나눈 것이다. 이때는 줄 간격이
// 쪽 끝을 넘어도 그 줄을 이 쪽에 둔다 (pps_design_eval 6쪽의 한컴 2024 PDF).
// The stored positions restart after a paragraph's last line: Hancom kept that line on the page before.
bool storedPartEnd(RenderContext& ctx, const std::vector<model::Paragraph>& list, size_t k, const model::LineSeg& last) {
    if (k + 1 >= list.size() || list[k + 1].lineSegs.empty() || ctx.synthesized(list[k]) || ctx.synthesized(list[k + 1])) return false;
    return last.vertPos > 0 && list[k + 1].lineSegs.front().vertPos < last.vertPos;
}
} // namespace

double TableRenderer::nestedCut(RenderContext& ctx, const model::TableControl& table, double space, double pageHeight) {
    // Java mapping: TableRenderer.nestedCut
    double at = cut(ctx, table, 0, space, pageHeight);
    if (at <= 1) return at;
    // [한글] 반복하는 제목 행도 다 들어가지 않으면 표를 통째로 다음 쪽으로 넘긴다 (n075 28쪽).
    // When not even the repeated title rows fit, the whole table moves on.
    if (at < headerHeight(ctx, table) - 1) return 0;
    return storedCut(ctx, table, 0, at);
}

namespace {
/// [한글] 떠 있는 개체 가운데 위 끝이 from ~ to 안에 있는 것이 있는가. / Whether a floating object starts between `from` and `to`.
bool floatsReach(RenderContext& ctx, const std::vector<model::Paragraph>& list, const std::vector<std::vector<double>>& tops,
                 double innerW, double contentTop, double from, double to) {
    if (std::none_of(list.begin(), list.end(), holdsFloat)) return false;
    const std::vector<double> anchors = ParagraphRenderer::floatTops(ctx, list, innerW, tops);
    for (size_t k = 0; k < list.size(); k++) {
        for (const ParagraphRenderer::FloatSpot& f : ParagraphRenderer::floatSpots(ctx, list[k], contentTop + anchors[k], 0, innerW)) {
            if (f.y >= from && f.y < to) return true;
        }
    }
    return false;
}
/// [한글] 문단 첫 줄 위에 두는 간격. 간격을 절반으로 저장하는 문서가 있어 저장된 줄 위치를 넘지 않게 한다.
/// The space above a paragraph's first line, no more than its stored position (some documents store half of it).
double leadingSpace(RenderContext& ctx, const model::Paragraph& para, const model::LineSeg& first) {
    return std::max(0, std::min(ctx.paraShape(para.paraShapeId).spacingBefore, first.vertPos));
}
/// [한글] 이 조각의 첫 줄이 조각 위 경계와 칸 위 여백 사이에 있으면, 위 여백 아래로 내릴 양 (n112 24쪽). 아니면 0.
/// How far down the part's first line moves when it lies between the part's top and the cell's top padding.
double firstLineDrop(RenderContext& ctx, const model::TableControl& table, const std::vector<model::Paragraph>& list,
                     const std::vector<std::vector<double>>& tops, double innerW, double contentTop, double from, double padTop) {
    // 칸이 하나뿐인 표의 조각은 문단 위 간격 없이 첫 줄 위 여백에서 시작한다 (oneCellPart).
    // A one-cell part starts at the padding above its first line, without the paragraph space.
    const bool byLines = table.pageBreak == 2 && table.cells.size() == 1;
    // 떠 있는 개체는 모두 이 조각 안에서 시작할 때만 글과 함께 내린다 (doc02 50쪽).
    // Floating objects move with the text only when all of them start in this part.
    if (floatsReach(ctx, list, tops, innerW, contentTop, -1e18, from - 1)) return 0;
    for (size_t k = 0; k < list.size(); k++) {
        const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
        for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
            const double a = contentTop + tops[k][i];
            if (a + segs[i].lineHeight <= from + 0.5) continue;
            const double at = from + padTop + (i == 0 && !byLines ? leadingSpace(ctx, list[k], segs[0]) : 0);
            return a >= from - 0.5 && a < at - 0.5 ? at - a : 0;
        }
    }
    return 0;
}
/// [한글] 앞 조각에서 나뉜 칸 속 표만 이 조각에 남았으면, 칸 위 여백과 그 표의 위 바깥 여백만큼 내릴 양 (n045 7쪽). 아니면 0.
/// How far a nested table left alone in this part moves down: the cell's top padding and its own top margin.
double nestedPartDrop(RenderContext& ctx, const std::vector<model::Paragraph>& list, const std::vector<std::vector<double>>& tops,
                      double innerW, double contentTop, double from, double padTop) {
    const std::vector<double> anchors = ParagraphRenderer::floatTops(ctx, list, innerW, tops);
    double drop = 0;
    for (size_t k = 0; k < list.size(); k++) {
        const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
        for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
            if (contentTop + tops[k][i] + segs[i].lineHeight > from + 0.5) return 0;
        }
        for (const ParagraphRenderer::FloatSpot& f : ParagraphRenderer::floatSpots(ctx, list[k], contentTop + anchors[k], 0, innerW)) {
            if (f.y + f.height <= from + 1) continue;
            if (f.y >= from - 1 || f.control->kind() != model::ControlKind::Table) return 0;
            const auto& inner = static_cast<const model::TableControl&>(*f.control);
            if (inner.pageBreak != 2 || TableRenderer::headerHeight(ctx, inner) > 0) return 0;
            drop = std::max(drop, padTop + std::max(0, inner.placement.outerMargin[2]));
        }
    }
    return drop;
}
/// [한글] 가운데 정렬 칸의 첫 조각이 칸 속 표의 행 경계에서 끊겼으면, 칸 내용(글과 그 표의 조각)을 늘린 조각(room 만큼 아래까지)
/// 가운데로 내릴 양 (n088 18쪽의 한컴 2024 PDF). 아니면 0.
/// How far the first part of a centred cell moves down when it is cut at a row edge of the table inside it.
double nestedCentreOffset(RenderContext& ctx, const std::vector<model::Paragraph>& list, const std::vector<std::vector<double>>& tops,
                          double innerW, double contentTop, double end, double room) {
    if (room <= 1) return 0;
    const std::vector<double> anchors = ParagraphRenderer::floatTops(ctx, list, innerW, tops);
    bool atEdge = false;
    for (size_t k = 0; k < list.size(); k++) {
        for (const ParagraphRenderer::FloatSpot& f : ParagraphRenderer::floatSpots(ctx, list[k], contentTop + anchors[k], 0, innerW)) {
            if (f.y >= end - 1) continue;
            if (f.control->kind() != model::ControlKind::Table) return 0;
            const auto& inner = static_cast<const model::TableControl&>(*f.control);
            if (inner.pageBreak != 2) return 0;
            if (f.y + f.height <= end + 1) continue;
            const std::vector<double>& rows = TableRenderer::geometry(ctx, inner).rowY;
            const double at = end - f.y;
            if (std::none_of(rows.begin(), rows.end(), [at](double y) { return y > 1 && std::fabs(y - at) <= 1; })) return 0;
            atEdge = true;
        }
    }
    return atEdge ? room / 2 : 0;
}
/// [한글] 이 조각의 첫 줄이 조각 위 경계보다 아래로 적혀 있는지 (oneCellPart). 그 위의 줄은 앞 조각에서 이미 그렸다.
/// Whether the part's first line is noted below its top: the lines above it were drawn in the part before.
bool startsAtLine(const std::vector<double>* carry, size_t cell, double from) {
    return carry != nullptr && cell < carry->size() && (*carry)[cell] >= from - 0.5;
}
} // namespace

bool TableRenderer::oneCellPart(RenderContext& ctx, const model::TableControl& table, double from, double& end,
                                double& next, std::vector<double>& carry) {
    // Java mapping: TableRenderer.oneCellPart
    const TableGeometry& g = geometry(ctx, table);
    if (table.pageBreak != 2 || table.cells.size() != 1 || end >= g.rowY.back() - 1) return false;
    const model::TableCell& c = table.cells[0];
    if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) return false;
    const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
    const int32_t* pad = padding(table, c);
    const double innerW = std::max(0.0, g.colX.back() - g.colX[0] - pad[0] - pad[1]);
    const std::vector<std::vector<double>> tops = ParagraphRenderer::lineTops(ctx, list, innerW);
    const double cut = storedCut(ctx, table, from, end);
    double last = -1;   // 이 조각의 마지막 줄 아래
    double first = -1;  // 다음 조각의 첫 줄 위
    for (size_t k = 0; k < list.size() && first < 0; k++) {
        const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
        for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
            const double a = pad[2] + tops[k][i];
            const double b = a + segs[i].lineHeight;
            if (b <= from + pad[2] + 0.5) continue;
            if (holdsFloat(list[k])) return false;
            if (b > cut + 0.5) {
                first = a;
                break;
            }
            last = b;
        }
    }
    if (first < 0 || last < 0 || first < last - 0.5 || first - pad[2] <= from + 1) return false;
    end = last + pad[3];
    next = first - pad[2];
    // [한글] 나뉜 채 저장한 첫 조각의 높이(표 높이) 바로 아래(아래 여백 안)에서 이어지면 그 높이부터 센다 (n052 3쪽).
    // Just below the stored first-part height, the rest is counted from that height.
    const double stored = table.placement.height;
    if (from <= 0 && stored > end - 1 && next > stored && next - stored <= pad[3]) next = stored;
    // [한글] 줄 사이가 위 여백보다 좁으면 앞 조각의 마지막 줄이 다음 조각에 걸친다. 다음 조각의 첫 줄을 적어 두어 그 줄을
    // 넘어온 줄로 보지 않게 한다 (startsAtLine, n012 2쪽).
    // The line above reaches into the next part when they are close: the next part's first line is noted.
    carry.clear();
    if (next < last - 0.5) carry.assign(1, first);
    return true;
}

namespace {
// [한글] 저장된 줄 위치가 되돌아갔는가. 첫 줄만 앞 쪽에 있던 문단은 둘째 줄도 같은 0에서 다시 시작한다. 단, 개체를 피해
// 나란히 나뉜 조각은 시작 x가 다르다.
// Whether a stored line starts over. A paragraph with only its first line on the page before has its second line at the
// same position; pieces of one line beside an object differ in their start.
// [한글] 줄 아래 자리가 칸 아래 여백보다 이만큼 더 있어도 저장된 배치를 따른다.
// Room beyond the bottom padding within which the stored layout still decides.
const double TIGHT_SLACK = 100;
bool goesBack(const std::vector<model::LineSeg>& segs, size_t i, int32_t before) {
    return segs[i].vertPos < before ||
           (i > 0 && segs[i].vertPos == segs[i - 1].vertPos && segs[i].columnStart == segs[i - 1].columnStart);
}
} // namespace

double TableRenderer::tightCut(RenderContext& ctx, const model::TableControl& table, double from, double end, double target) {
    const TableGeometry& g = geometry(ctx, table);
    const int32_t nCols = static_cast<int32_t>(g.colX.size()) - 1;
    const int32_t nRows = static_cast<int32_t>(g.rowY.size()) - 1;
    for (const model::TableCell& c : table.cells) {
        const double top = g.rowY[static_cast<size_t>(std::min(c.row, nRows))];
        const double bottom = g.rowY[static_cast<size_t>(std::min(c.row + c.rowSpan, nRows))];
        // 앞 쪽에서 넘어온 칸은 줄이 내려 그려져 저장 위치와 맞지 않으므로 보지 않는다.
        // Cells continued from the page before draw their lines lower than stored and are left out.
        // 행 경계에서 끝나도 그 경계가 늘리는 끝보다 아래(바깥 여백 안)이면 함께 본다 (air-traffic 147쪽).
        // A part ending on a row edge counts too when that edge lies in the margin below the filled end.
        if (!(top > from - 1 && top < end - 1 && bottom > (end > target + 1 ? end - 1 : end + 1))) continue;
        if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
        const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
        const int32_t* pad = padding(table, c);
        const int32_t c0 = std::min(c.col, nCols);
        const int32_t c1 = std::min(c.col + c.colSpan, nCols);
        const double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
        const std::vector<std::vector<double>> tops = ParagraphRenderer::lineTops(ctx, list, innerW);
        int32_t before = -1;
        for (size_t k = 0; k < list.size(); k++) {
            const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
            for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
                const double b = top + pad[2] + tops[k][i] + segs[i].lineHeight;
                const bool restart = !list[k].lineSegs.empty() && goesBack(segs, i, before);
                before = segs[i].vertPos;
                if (restart && b <= end + 0.5 && b > target - pad[3] - TIGHT_SLACK) return storedCut(ctx, table, from, end);
                // [한글] 행의 첫 줄부터 그렇게 빠듯하고 저장된 배치에 그 행을 나눈 흔적이 없으면 행째로 다음 쪽에 둔다.
                // When even the row's first line is that tight and the row was not stored split, the whole row moves on.
                if (k == 0 && i == 0 && c.rowSpan == 1 && !list[k].lineSegs.empty() && top > from + 1 && b <= end + 0.5 &&
                    b > target - pad[3] && !rowSavedSplit(table, c.row)) {
                    return top;
                }
            }
        }
    }
    return end;
}

double TableRenderer::storedCut(RenderContext& ctx, const model::TableControl& table, double from, double at) {
    // Java mapping: TableRenderer.storedCut
    const TableGeometry& g = geometry(ctx, table);
    if (at >= g.rowY.back() - 1) return at;
    const int32_t nCols = static_cast<int32_t>(g.colX.size()) - 1;
    const int32_t nRows = static_cast<int32_t>(g.rowY.size()) - 1;
    struct Line { double top, bottom; bool restart; };
    std::vector<Line> lines;  // 자르는 위치에 걸친 칸들의 줄
    for (const model::TableCell& c : table.cells) {
        const double top = g.rowY[static_cast<size_t>(std::min(c.row, nRows))];
        const double bottom = g.rowY[static_cast<size_t>(std::min(c.row + c.rowSpan, nRows))];
        if (!(top < at - 1 && bottom > at - 1)) continue;
        if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
        const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
        const int32_t* pad = padding(table, c);
        const int32_t c0 = std::min(c.col, nCols);
        const int32_t c1 = std::min(c.col + c.colSpan, nCols);
        const double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
        const std::vector<std::vector<double>> tops = ParagraphRenderer::lineTops(ctx, list, innerW);
        int32_t before = -1;
        for (size_t k = 0; k < list.size(); k++) {
            const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
            for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
                const double a = top + pad[2] + tops[k][i];
                if (a + segs[i].lineHeight > at - 3000 && holdsFloat(list[k])) return at;
                lines.push_back({a, a + segs[i].lineHeight, !list[k].lineSegs.empty() && goesBack(segs, i, before)});
                before = segs[i].vertPos;
            }
        }
    }
    // [한글] 자르는 위치 바로 위(두 줄 안)에 저장된 줄의 세로 위치가 되돌아간 줄이 있으면 한컴이 그 줄부터 다음 쪽에 놓은
    // 것이다. 그 줄 위에서 자르고, 거기에 걸치는 다른 칸의 줄도 같이 넘긴다 (n075 24쪽·30쪽).
    // A line just above the cut whose stored position starts over is where Hancom went on to the next page.
    double moved = at;
    for (const Line& l : lines) {
        if (l.restart && l.top < moved - 1 && l.top > at - 3000) moved = l.top;
    }
    if (moved >= at) return at;
    for (bool again = true; again;) {
        again = false;
        for (const Line& l : lines) {
            if (l.top < moved - 0.5 && l.bottom > moved + 0.5) {
                moved = l.top;
                again = true;
            }
        }
    }
    return moved > std::max(from, headerHeight(ctx, table)) + 1 ? moved : at;
}

double TableRenderer::cut(RenderContext& ctx, const model::TableControl& table, double from, double space,
                          double pageHeight) {
    const TableGeometry& g = geometry(ctx, table);
    double limit = from + space;
    double total = g.rowY.back();
    if (limit >= total) return total;
    double best = from;
    for (double b : g.rowY) {
        if (b > from + 1 && b <= limit) best = b;
    }
    // Tables that split inside rows continue from the first text line that does not fit.
    // A row taller than a whole page must split anyway, so it starts filling this page.
    bool hugeNext = false;
    if (pageHeight > 0) {
        auto next = std::upper_bound(g.rowY.begin(), g.rowY.end(), best);
        hugeNext = next != g.rowY.end() && *next - best > pageHeight;
    }
    // [한글] 행 단위로 나누는 표(셀 단위 나눔이 아닌 표)는 여러 행을 합친 칸 안에서 자르지 않는다.
    // 자르는 행 경계를 합친 칸이 가로지르면, 그보다 위에서 어떤 합친 칸도 가로지르지 않는 마지막 행
    // 경계로 올린다 (합친 칸은 통째로 다음 쪽으로 간다). 그런 경계가 조각 시작보다 위에 없으면
    // (합친 칸이 쪽보다 길면) 원래 경계에서 자른다. 한컴 2024와 같다.
    // Tables split at row boundaries never cut through a cell that spans rows: move the cut up to
    // the last boundary no spanning cell crosses (unless there is none below the part's top).
    if (best > from && table.pageBreak == 1 && !hugeNext) {
        int32_t rows = static_cast<int32_t>(g.rowY.size()) - 1;
        auto crossed = [&](double y) {
            for (const model::TableCell& c : table.cells) {
                if (c.rowSpan <= 1) continue;
                int32_t r0 = std::min(c.row, rows);
                int32_t r1 = std::min(c.row + c.rowSpan, rows);
                if (g.rowY[static_cast<size_t>(r0)] < y - 1 && g.rowY[static_cast<size_t>(r1)] > y + 1) return true;
            }
            return false;
        };
        if (crossed(best)) {
            for (size_t r = g.rowY.size(); r-- > 0;) {
                double y = g.rowY[r];
                if (y >= best || y <= from + 1) continue;
                if (!crossed(y)) {
                    best = y;
                    break;
                }
            }
        }
    }
    if (best > from && table.pageBreak != 2 && !hugeNext) return best;
    // One row taller than the space: cut between text lines of the cells crossing the limit.
    int32_t nCols = static_cast<int32_t>(g.colX.size()) - 1;
    int32_t nRows = static_cast<int32_t>(g.rowY.size()) - 1;
    // A part that continues inside a row starts with the cells' top padding again.
    if (std::find(g.rowY.begin(), g.rowY.end(), from) == g.rowY.end()) {
        double topPad = 0;
        for (const model::TableCell& c : table.cells) {
            int32_t r0 = std::min(c.row, nRows);
            int32_t r1 = std::min(c.row + c.rowSpan, nRows);
            if (g.rowY[static_cast<size_t>(r0)] < from && g.rowY[static_cast<size_t>(r1)] > from) {
                // [한글] 이 쪽보다 아래까지 이어지는 행이면 내려온 만큼을 다 치고, 아니면 칸 위 여백까지만 친다.
                // The whole shift counts only in a row that goes on past this page.
                const double shift = continuedShift(ctx, table, g, c, from);
                const bool goesOn = r1 - r0 == 1 && g.rowY[static_cast<size_t>(r1)] > from + space;
                topPad = std::max(topPad, goesOn ? shift : std::min(shift, static_cast<double>(padding(table, c)[2])));
            }
        }
        limit -= topPad;
    }
    double keepDown = -1;  // bottom of the lowest tall line kept in this part
    double cutAt = limit;
    bool spanCut = false;  // the cut was moved up by a line of a cell spanning rows
    for (const model::TableCell& c : table.cells) {
        int32_t r0 = std::min(c.row, nRows);
        int32_t r1 = std::min(c.row + c.rowSpan, nRows);
        double top = g.rowY[static_cast<size_t>(r0)];
        double bottom = g.rowY[static_cast<size_t>(r1)];
        if (!(top < cutAt && bottom > cutAt)) continue;
        if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
        const int32_t* pad = padding(table, c);
        int32_t c0 = std::min(c.col, nCols);
        int32_t c1 = std::min(c.col + c.colSpan, nCols);
        double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
        double contentTop = top + pad[2];
        const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
        std::vector<std::vector<double>> tops = ParagraphRenderer::lineTops(ctx, list, innerW);
        std::vector<double> anchors = ParagraphRenderer::floatTops(ctx, list, innerW, tops);
        for (size_t k = 0; k < list.size(); k++) {
            const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
            // [한글] 칸 맨 위에 개체 문자만 있는 문단으로 놓인 칸 속 셀 나눔 표(여러 행, 한 쪽보다 짧음)는 그 표의 규칙대로
            // 줄 사이에서 자른다 (topNestedCut). 그 문단의 줄(개체 높이로 잡힌 줄)로는 자르지 않는다. 한컴 2024는 칸을
            // 감싸개처럼 쓴 표 속 표를 쪽 끝에서 나눈다 (외부 표본 3개의 한컴 PDF 쪽 수와 같음).
            // A cell-split table of several rows (shorter than a page) at the very top of the cell, in a
            // paragraph holding only object characters, is cut between its own lines.
            const ParagraphRenderer::FloatSpot* topNested = nullptr;
            std::vector<ParagraphRenderer::FloatSpot> spots =
                ParagraphRenderer::floatSpots(ctx, list[k], contentTop + anchors[k], 0, innerW, contentTop);
            if (k == 0 && table.pageBreak == 2 && onlyObjects(list[k])) {
                for (const ParagraphRenderer::FloatSpot& s : spots) {
                    if (s.stacked || s.control->kind() != model::ControlKind::Table) continue;
                    const auto& inner = static_cast<const model::TableControl&>(*s.control);
                    if (inner.pageBreak != 2 || inner.rows < 2 || (pageHeight > 0 && s.height > pageHeight)) continue;
                    if (s.y > top + pad[2] + std::max(0, inner.placement.outerMargin[2]) + 1) continue;
                    topNested = &s;
                    break;
                }
            }
            for (size_t i = 0; i < segs.size(); i++) {
                if (topNested != nullptr) break;
                double a = contentTop + tops[k][i];
                double b = a + segs[i].lineHeight;
                // The cell keeps its bottom padding below the last line on the page, measured from
                // the page's limit (not from a cut already moved up, which would push the lines above
                // it off the page one after another). Lines crossing a moved cut follow it.
                // A line taller than a page is cut through instead.
                // [한글] 쪽 끝 줄 아래에는 칸의 아래 여백이 남아야 한다. 이 검사는 쪽 한계 기준이다.
                // 이미 위로 옮겨진 자르는 위치를 기준으로 하면 그 위 줄들이 연달아 다음 쪽으로 밀려
                // 쪽마다 한두 줄씩 덜 들어간다. 옮겨진 위치에 걸치는 줄은 그 위치를 따라 함께 넘어간다.
                if (pageHeight > 0 && b - a > pageHeight) continue;
                // [한글] 이어지는 조각(앞 쪽에서 넘어온 조각)에서는 칸의 마지막 줄 아래에 그 줄의 줄 간격까지
                // 들어갈 자리가 있어야 그 줄을 이 쪽에 둔다 (칸 아래 여백 대신 줄 간격을 본다). 한컴 2024가
                // 이어지는 조각의 마지막 줄을 쪽 끝에 붙이지 않고 다음 쪽으로 넘기는 것과 같다. 첫 조각과
                // 칸 가운데 줄은 전과 같다.
                // In a continuation part the last line of a cell stays only when its line spacing also
                // fits above the limit.
                // [한글] 칸이 여럿인 표(열 2개 이상)에서는 칸 안에서 두 줄 이상인 문단의 끝 줄도 같다 (개체를 품은
                // 문단은 빼고). 한 줄짜리 문단(목록처럼 한 줄씩 쓴 칸)은 줄 아래 끝만 본다. 한 칸짜리 표(글 상자처럼
                // 쓰는 큰 칸)는 칸의 마지막 줄만 본다 (한컴 2024 쪽 수와 같음).
                // In a table of several columns the last line of each paragraph of two or more lines in a
                // cell needs its spacing too (paragraphs holding objects aside); one-line paragraphs and
                // one-column tables check only the cell's last line.
                const bool lastLine = k + 1 == list.size() && i + 1 == segs.size();
                const bool paraEnd = nCols > 1 && i > 0 && i + 1 == segs.size() && !holdsObjectPara(list[k]) &&
                                     !storedPartEnd(ctx, list, k, segs[i]);
                // [한글] 칸의 첫 줄(행이 이 조각에서 시작하는 칸의 한 줄짜리 내용 등)은 줄 아래 끝만 본다. 한컴 2024는
                // 쪽 끝에서 새로 시작하는 행의 첫 줄을 줄 간격이 넘쳐도 이 쪽에 둔다.
                // A cell's first line checks only its bottom: a row starting at the page end keeps its
                // first line on this page even when its spacing does not fit.
                const bool firstLine = k == 0 && i == 0;
                // [한글] 이 조각에서 시작하는 행의 칸은 줄 아래 끝만 본다: 줄 간격이 넘쳐도 마지막 줄을 이 쪽에 두고 행을 쪽
                // 끝에 맞춰 줄인다 (n029 220쪽의 한컴 2024 PDF). 줄 간격까지 보는 것은 앞 쪽에서 넘어온 칸뿐이다.
                // Only a cell continued from the page before needs the spacing; a row starting in this part
                // keeps its last line and is shortened to the page end.
                const bool spacingOut = from > 0 && top < from - 1 && (lastLine || paraEnd) && !firstLine &&
                                        b + std::max(0, segs[i].lineSpacing) > limit;
                // [한글] 다른 칸의 줄 때문에 위로 옮겨진 위치에 걸렸지만 쪽 끝 안에는 온전히 들어가는, 표나 그림을 담은 높은 줄은
                // 이 조각에 둔다 (issue9379 14쪽의 한컴 2020 PDF). 자르는 위치는 아래에서 그 줄 아래로 내린다.
                // A tall line holding a table or picture that fits above the page's end stays in this part even when another
                // cell's line moved the cut up: the cut goes back below it afterwards.
                if (a < cutAt && b > cutAt && b <= limit - pad[3] && !spacingOut && segs[i].lineHeight > 5000 && holdsObjectPara(list[k])) {
                    keepDown = std::max(keepDown, b);
                    continue;
                }
                // [한글] 여러 행을 합친 칸의 줄 때문에 옮겨진 위치에 걸렸지만 쪽 끝 안에 들어가는 한 행짜리 칸의 첫 줄도 이 조각에 둔다.
                // So does the first line of a one-row cell when a line of a cell spanning rows moved the cut up.
                if (spanCut && r1 - r0 == 1 && firstLine && a < cutAt && b > cutAt && b <= limit - pad[3]) {
                    keepDown = std::max(keepDown, b);
                    continue;
                }
                if (a < cutAt && (b > cutAt || b > limit - pad[3] || spacingOut) && a > from + 1) {
                    // [한글] 여러 행에 걸친 칸의 줄이 걸리고 그 줄 위와 자르는 위치 사이에 행 경계가 있으면 그
                    // 경계에서 자른다. 다른 칸의 행은 이 조각에 두고, 걸린 줄만 다음 조각 맨 위로 넘어간다
                    // (drawSlice 가 나뉜 칸의 걸친 줄을 다음 조각에서 그린다). 한컴 2024와 같다.
                    // A line of a cell spanning rows that crosses the cut: cut at the last row
                    // boundary below the line's top; only that line moves on to the next part.
                    double edge = -1;
                    if (r1 - r0 > 1 && !holdsObjectPara(list[k])) {
                        for (int32_t r = r0 + 1; r < r1; r++) {
                            double y = g.rowY[static_cast<size_t>(r)];
                            if (y > a && y <= cutAt && y > from + 1) edge = y;
                        }
                    }
                    cutAt = edge > 0 ? edge : a;
                    spanCut = spanCut || r1 - r0 > 1;
                }
            }
            // Floating objects that would cross the cut start the next part, unless taller than a page.
            if (topNested != nullptr) {
                const ParagraphRenderer::FloatSpot& s = *topNested;
                if (s.y < cutAt && s.y + s.height > cutAt) {
                    const auto& inner = static_cast<const model::TableControl&>(*s.control);
                    const double keep = pad[3] + std::max(0, inner.placement.outerMargin[3]);
                    const double at = nestedCut(ctx, inner, std::min(cutAt, limit - keep) - s.y, pageHeight);
                    if (at > 1 && at < cutAt - s.y + 1 && s.y + at > from + 1) cutAt = s.y + at;
                    else if (s.y > from + 1) cutAt = s.y;
                }
                continue;
            }
            for (const ParagraphRenderer::FloatSpot& s : spots) {
                // [한글] 칸 맨 위에 놓인 그림이 쪽 끝에 걸리면 반으로 자르지 않고 행을 다음 쪽에서 시작한다 (8688 98쪽의 한컴 PDF).
                // A picture at the very top of the cell that crosses the page's end is not cut in half: the row starts on
                // the next page.
                const bool topPicture = s.control->kind() != model::ControlKind::Table && pageHeight > 0 && s.height <= pageHeight && top > from - 1;
                if (!s.stacked && s.y <= top + pad[2] + 1 && !topPicture) continue;
                if (pageHeight > 0 && s.height > pageHeight) {
                    // A table in the cell taller than a page splits at its own row boundaries
                    // where the row crossing the cut holds only text and is shorter than a page.
                    // Rows holding tables of their own are still cut through, as before.
                    // [한글] 칸 안의 표가 한 쪽보다 길면, 자르는 위치에 걸친 그 표의 행이 글만 담고
                    // 한 쪽보다 짧을 때 그 행 위 경계에서 자른다. 한컴은 칸 속 표의 글 행을 쪽 끝에서
                    // 가로질러 자르지 않고 다음 쪽으로 넘긴다. 표를 품은 행은 전처럼 자른다.
                    if (s.control->kind() == model::ControlKind::Table && s.y < cutAt && s.y + s.height > cutAt) {
                        const auto& inner = static_cast<const model::TableControl&>(*s.control);
                        double at = textRowTop(ctx, inner, cutAt - s.y, pageHeight);
                        // [한글] 칸 속 표가 행 안에서 나뉘는 표(셀 단위 나눔, pageBreak 2)면 그 표의 규칙대로 줄 사이에서
                        // 자른다 (한컴 2024). 위에서 찾은 글 행 경계가 있을 때만(at >= 0) 그보다 아래로 옮기고, 표를 품은
                        // 행이라 원래 가로질러 자르던 경우는 그대로 둔다. 행 단위로만 나뉘는 표는 글 행을 통째로 넘긴다.
                        // A table in the cell that splits inside rows (pageBreak 2) is cut between its lines
                        // below the text row edge found above.
                        if (inner.pageBreak == 2 && at >= 0) {
                            double inside = cut(ctx, inner, 0, cutAt - s.y, pageHeight);
                            // [한글] 자르는 위치에 걸친 그 표의 칸이 가운데·아래 정렬이어도 줄 사이에서 자른다. 칸 속 표는
                            // 조각마다 나눠 그리므로(ObjectRenderer 가 drawSlice 로 그림) 나뉜 정렬 칸은 조각 안에서 다시
                            // 정렬되어 글줄이 잘리지 않는다 (한컴 2024: 칸 속 표의 행을 줄 사이에서 나눔).
                            // A crossing cell aligned to the middle or the bottom is cut between lines too: the
                            // nested table is drawn per part, so each part realigns its lines.
                            if (inside > at && inside < cutAt - s.y + 1) at = inside;
                        }
                        if (at >= 0 && s.y + at < cutAt && s.y + at > from + 1) cutAt = s.y + at;
                    }
                    continue;
                }
                // [한글] 칸 속 표가 한 행짜리 상자(글 상자처럼 쓰는 표)이고 나뉘어도 되면(pageBreak 1, 2) 통째로
                // 넘기지 않고 그 안의 줄 사이에서 자른다 (한컴 2024). 셀 단위로
                // 나뉘는 표(pageBreak 2)는 여러 행이어도 쪽 끝에서 나눈다 (n098). 그 표의 첫 줄도 안 들어가면 표 위에서 자른다.
                // 표 아래에는 그 표의 아래 바깥 여백과 칸 아래 여백이 남아야 한다 (n075).
                // A one-row table in the cell (a box) that may split is cut between its lines, and so is a
                // cell-split table of several rows; its bottom outer margin and the cell's padding stay free.
                if (s.control->kind() == model::ControlKind::Table && s.y < cutAt && s.y + s.height > cutAt && s.y > from + 1) {
                    const auto& inner = static_cast<const model::TableControl&>(*s.control);
                    if (inner.pageBreak == 2 || (inner.pageBreak != 0 && inner.rows == 1)) {
                        const double keep = pad[3] + std::max(0, inner.placement.outerMargin[3]);
                        const double at = nestedCut(ctx, inner, std::min(cutAt, limit - keep) - s.y, pageHeight);
                        if (at > 1 && at < cutAt - s.y + 1) {
                            cutAt = s.y + at;
                            continue;
                        }
                    }
                }
                if (s.y < cutAt && s.y + s.height > cutAt && (s.y > from + 1 || (topPicture && from <= 0))) cutAt = std::max(s.y, from + 2);
            }
        }
    }
    if (keepDown > cutAt) return keepDown;
    // [한글] 한 행 안에서 자를 때, 자르는 위치 아래의 줄(걸친 줄이든 그 아래 줄이든)이 쪽 한계 안에 다
    // 들어가면 그 줄 아래까지 이 조각에 둔다. 한컴 2024는 나뉜 행의 칸마다 쪽에 들어가는 줄까지 그리고,
    // 행의 앞 부분은 그중 가장 아래 줄에서 끝난다. 한 칸의 걸친 줄 때문에 위로 옮겨진 자르는 위치에
    // 맞춰 다른 칸의 줄까지 줄이지 않는다 (칸마다 따로 채운다). 이어지는 조각에서 칸의 마지막 줄은 그
    // 줄(여러 열 표는 두 줄 이상 문단의 끝 줄도)의 줄 간격까지 쪽 한계 안에 들어가야 한다 (위 자르기 규칙과 같음). 그 아래에 걸치는 다른 칸의 줄은 다음 조각 맨 위로
    // 넘어가므로(drawSlice), 넘어간 줄과 그 아래 줄들이 행 안에 다 들어갈 때만 늘린다. 개체를 품은
    // 칸이나 여러 행에 걸친 칸이 걸리면 늘리지 않는다.
    // Cutting inside one row: any line below the cut (crossing it or not) that fits within the page limit
    // stays in this part, and the part ends below the lowest such line. Lines of other cells
    // crossing the new cut move to the next part, so this applies only when they still fit in
    // the row there; cells holding objects or spanning rows keep the cut as it is.
    if (cutAt > from + 1 && cutAt < limit) {
        auto at = std::upper_bound(g.rowY.begin(), g.rowY.end(), cutAt);
        bool inside = at != g.rowY.begin() && at != g.rowY.end() && *(at - 1) < cutAt - 1;
        // 칸마다 줄 위치 (위에서부터 채운 위치: 나뉜 칸은 정렬을 쓰지 않는다)
        // spaced: 이어지는 조각에서 칸의 마지막 줄이면 그 줄 간격 (아니면 0)
        struct CellLines { double rowBottom; int32_t padTop, padBottom; std::vector<std::pair<double, double>> lines; std::vector<double> spaced; };
        std::vector<CellLines> cells;
        for (const model::TableCell& c : table.cells) {
            if (!inside) break;
            int32_t r0 = std::min(c.row, nRows);
            int32_t r1 = std::min(c.row + c.rowSpan, nRows);
            double top = g.rowY[static_cast<size_t>(r0)];
            double bottom = g.rowY[static_cast<size_t>(r1)];
            if (!(top < cutAt && bottom > cutAt)) continue;
            if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
            const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
            const int32_t* pad = padding(table, c);
            int32_t c0 = std::min(c.col, nCols);
            int32_t c1 = std::min(c.col + c.colSpan, nCols);
            double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
            std::vector<std::vector<double>> tops = ParagraphRenderer::lineTops(ctx, list, innerW);
            CellLines cl{bottom, pad[2], pad[3], {}, {}};
            for (size_t k = 0; k < list.size() && inside; k++) {
                if (holdsObjectPara(list[k])) { inside = false; break; }
                const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
                for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
                    double a = top + pad[2] + tops[k][i];
                    cl.lines.emplace_back(a, a + segs[i].lineHeight);
                    const bool lastLine = k + 1 == list.size() && i + 1 == segs.size();
                    const bool paraEnd = nCols > 1 && i > 0 && i + 1 == segs.size() && !storedPartEnd(ctx, list, k, segs[i]);  // 개체를 품은 칸은 위에서 이미 뺐다
                    cl.spaced.push_back(from > 0 && top < from - 1 && (lastLine || paraEnd) ? std::max(0, segs[i].lineSpacing) : 0.0);
                }
            }
            cells.push_back(std::move(cl));
        }
        double newCut = cutAt;
        if (inside) {
            for (const CellLines& cl : cells) {
                for (size_t li = 0; li < cl.lines.size(); li++) {
                    const auto& ln = cl.lines[li];
                    if (cl.spaced[li] > 0 && ln.second + cl.spaced[li] > limit) continue;
                    if (ln.second > cutAt && ln.first > from + 1 && ln.second <= limit - cl.padBottom)
                        newCut = std::max(newCut, ln.second);
                }
            }
        }
        if (newCut > cutAt + 0.5) {
            // 새 위치에 걸치는 줄은 다음 조각 맨 위(위 여백 아래)로 내려간다. 그 칸의 나머지 줄이 행 안에 다 들어가야 한다.
            bool fits = true;
            for (const CellLines& cl : cells) {
                double shift = 0, last = 0;
                for (const auto& ln : cl.lines) {
                    last = std::max(last, ln.second);
                    if (shift <= 0 && ln.first < newCut - 0.5 && ln.second > newCut + 0.5) shift = newCut + cl.padTop - ln.first;
                }
                if (shift > 0 && last + shift > cl.rowBottom - cl.padBottom + 0.5) fits = false;
            }
            if (fits) cutAt = newCut;
        }
    }
    // [한글] 자르는 위치가 행의 위 여백 안(그 행의 첫 줄도 안 들어감)이면 행 위 경계에서 자른다.
    // 위 여백만 앞 쪽(앞 단)에 남기면 그 행의 첫 줄 글자 윗부분이 앞 조각 끝에도 찍혀 같은 행이
    // 두 번 보인다. 한컴 2024는 그 행을 통째로 다음 쪽(다음 단)으로 넘긴다.
    // A cut inside a row's top padding (not even its first line fits) moves to the row's top,
    // so the row is not drawn at the end of both parts.
    if (cutAt > from + 1) {
        auto at = std::upper_bound(g.rowY.begin(), g.rowY.end(), cutAt);
        if (at != g.rowY.begin()) {
            double rowTop = *(at - 1);
            double topPad = 0;
            for (const model::TableCell& c : table.cells) {
                int32_t r0 = std::min(c.row, nRows);
                if (g.rowY[static_cast<size_t>(r0)] == rowTop) topPad = std::max(topPad, static_cast<double>(padding(table, c)[2]));
            }
            if (rowTop > from + 1 && cutAt > rowTop && cutAt <= rowTop + topPad + 1) cutAt = rowTop;
            // [한글] 행 안에서 자를 때, 걸친 칸마다 줄이 하나뿐이고 그 줄을 칸 맨 위에 놓아도 어느 칸의 줄도 자르는 위치
            // 위에 온전히 들어가지 않으면 행을 통째로 다음 쪽으로 넘긴다. 한 칸이라도 들어가면 한컴 2024는 그 행을 쪽 끝에
            // 맞춰 줄여 이 쪽에 두고, 줄을 줄인 칸 안에서 정렬한다 (n029). 줄이 여럿인 칸, 개체를 품은 칸, 여러 행에 걸친
            // 칸이 걸리면 그대로 둔다 (줄 사이에서 나눔).
            // Cutting inside a row whose crossing cells hold one line each: when no such line, placed at
            // the top of its cell, fits above the cut, the whole row moves on; otherwise the row is
            // shortened to the page end.
            double rowBottom = at != g.rowY.end() ? *at : rowTop;
            if (rowTop > from + 1 && cutAt > rowTop + 1 && rowBottom > cutAt) {
                bool anyFits = false;
                bool simple = true;
                int32_t rowCells = 0;  // 이 행에서 시작하는 한 행짜리 칸 수
                for (const model::TableCell& c : table.cells) {
                    int32_t r0 = std::min(c.row, nRows);
                    int32_t r1 = std::min(c.row + c.rowSpan, nRows);
                    double top = g.rowY[static_cast<size_t>(r0)];
                    double bottom = g.rowY[static_cast<size_t>(r1)];
                    if (!(top < cutAt && bottom > cutAt)) continue;
                    // [한글] 위 행에서 시작해 이 행까지 걸친 칸은 어차피 이 행 위 경계에서 나뉘므로 보지 않는다.
                    // A cell spanning down from a row above is split at this row's top anyway.
                    if (r1 - r0 != 1 && top < rowTop - 1) continue;
                    // [한글] 이 행에서 시작해 아래로 걸친 칸은 줄이 여럿이어도 첫 줄(칸 맨 위에 둔 자리)만 본다.
                    // A cell starting here and spanning down: only its first line, placed at the top.
                    const bool spannedHere = r1 - r0 != 1;
                    if (!spannedHere) rowCells++;
                    if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
                    const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
                    if (list.empty()) continue;
                    const int32_t* pad = padding(table, c);
                    int32_t c0 = std::min(c.col, nCols);
                    int32_t c1 = std::min(c.col + c.colSpan, nCols);
                    double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
                    // 줄이 둘 이상이거나 개체를 품은 칸이 걸리면 줄 사이에서 나눌 수 있으므로 이 규칙을 쓰지 않는다.
                    size_t lineCount = 0;
                    for (const model::Paragraph& para : list) {
                        if (holdsObjectPara(para)) simple = false;
                        lineCount += ctx.lineSegs(para, innerW).size();
                    }
                    if ((lineCount > 1 && !spannedHere) || !simple) { simple = false; break; }
                    std::vector<std::vector<double>> tops = ParagraphRenderer::lineTops(ctx, list, innerW);
                    const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[0], innerW);
                    if (segs.empty() || tops.empty() || tops[0].empty()) continue;
                    double firstBottom = top + pad[2] + tops[0][0] + segs[0].lineHeight;
                    if (firstBottom <= cutAt + 0.5) { anyFits = true; break; }
                }
                if (simple && !anyFits && rowCells > 0) cutAt = rowTop;
            }
            // [한글] 행 안에서 자를 때, 이 행에서 시작하는 칸(아래로 합친 칸 포함) 가운데 첫 줄이 자르는 위치 위에
            // 온전히 들어가는 칸이 하나도 없으면(이 조각에 그 행의 글이 한 줄도 그려지지 않음) 행 위 경계에서
            // 자른다. 그러지 않으면 그 행의 위 여백과 줄 윗부분만 앞 조각 끝에 찍힌다. 한컴 2024는 그 행을 통째로
            // 다음 쪽(다음 단)으로 넘긴다. 줄이 여럿인 칸도 같다 (나뉜 칸의 줄은 위에서부터 채운 자리로 본다).
            // 떠 있는 개체를 품은 칸이 걸리면 그대로 둔다 (글자처럼 놓인 개체는 줄과 같다: doc02 71쪽).
            // Cutting inside a row where no cell starting in it has its first line wholly above the
            // cut (nothing of the row would be drawn in this part): cut at the row's top instead.
            if (rowTop > from + 1 && cutAt > rowTop + 1 && rowBottom > cutAt) {
                bool drawn = false;  // 이 행에서 시작하는 칸의 첫 줄이 이 조각에 그려진다
                bool any = false;    // 줄이 있는 칸이 걸린다
                bool plain = true;   // 떠 있는 개체를 품은 칸이 없다
                for (const model::TableCell& c : table.cells) {
                    int32_t r0 = std::min(c.row, nRows);
                    int32_t r1 = std::min(c.row + c.rowSpan, nRows);
                    double top = g.rowY[static_cast<size_t>(r0)];
                    double bottom = g.rowY[static_cast<size_t>(r1)];
                    if (!(top < cutAt && bottom > cutAt)) continue;
                    if (top < rowTop - 1) continue;  // 위 행에서 내려온 칸은 이 행 위 경계에서 어차피 나뉜다
                    if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
                    const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
                    if (list.empty()) continue;
                    const int32_t* pad = padding(table, c);
                    int32_t c0 = std::min(c.col, nCols);
                    int32_t c1 = std::min(c.col + c.colSpan, nCols);
                    double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
                    for (const model::Paragraph& para : list) {
                        if (holdsFloat(para)) plain = false;
                    }
                    std::vector<std::vector<double>> tops = ParagraphRenderer::lineTops(ctx, list, innerW);
                    const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[0], innerW);
                    if (segs.empty() || tops.empty() || tops[0].empty()) continue;
                    any = true;
                    if (top + pad[2] + tops[0][0] + segs[0].lineHeight <= cutAt + 0.5) drawn = true;
                }
                if (plain && any && !drawn) cutAt = rowTop;
            }
        }
    }
    // [한글] 한 행이 여러 쪽에 걸칠 때, 앞 쪽에서 넘어온 줄을 맨 위로 내려 그린 만큼 이 조각의 줄도 내려온다. 자르는 위치 위의
    // 마지막 줄이 내려온 자리까지 조각 끝을 내린다. 그러지 않으면 자리가 있는데도 그 줄이 다음 쪽으로 밀린다.
    // Inside one row going on over several pages the lines sit lower than their stored place by the
    // shift of the carried line: the part ends below the last line where it is drawn.
    if (cutAt > from + 1) {
        const auto row = std::upper_bound(g.rowY.begin(), g.rowY.end(), cutAt);
        if (row != g.rowY.begin() && row != g.rowY.end() && *(row - 1) < from - 1) {
            double lowered = cutAt;
            for (const model::TableCell& c : table.cells) {
                const int32_t r0 = std::min(c.row, nRows);
                const int32_t r1 = std::min(c.row + c.rowSpan, nRows);
                const double top = g.rowY[static_cast<size_t>(r0)];
                if (!(top < from - 1 && g.rowY[static_cast<size_t>(r1)] > cutAt + 1)) continue;
                if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
                const double shift = continuedShift(ctx, table, g, c, from);
                const int32_t* pad = padding(table, c);
                if (shift <= pad[2]) continue;
                const int32_t c0 = std::min(c.col, nCols);
                const int32_t c1 = std::min(c.col + c.colSpan, nCols);
                const double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
                const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
                const std::vector<std::vector<double>> tops = ParagraphRenderer::lineTops(ctx, list, innerW);
                for (size_t k = 0; k < list.size(); k++) {
                    const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
                    for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
                        const double b = top + pad[2] + tops[k][i] + segs[i].lineHeight;
                        if (b <= cutAt + 0.5) lowered = std::max(lowered, b + shift);
                    }
                }
            }
            if (lowered <= from + space && lowered < *row - 1) cutAt = lowered;
        }
    }
    return cutAt > from + 1 ? cutAt : limit;
}

// [한글] nextPartTop 도움: 조각이 끝난 행의 남은 빈 자리를 다음 쪽에 둘지. 자르는 위치에 걸친 칸 가운데 한 행짜리
// 가운데 정렬 칸이 있고, 남은 빈 높이(자르는 위치 ~ 행 아래 경계)가 그 칸들의 줄 하나와 줄 간격(가장 큰 값)보다 크면,
// 한컴 2024는 그 빈 자리를 다음 쪽(다음 단) 맨 위에 그린다. 가운데 정렬 칸은 저장된 행 높이 안에서 내용을
// 가운데에 두므로 그 높이를 행의 크기로 지킨다. 남은 자리가 줄 하나보다 작으면(쪽 끝 여유를 더해 저장한
// 높이) 전처럼 건너뛴다.
// 위쪽 정렬 칸이나 여러 행에 걸친 칸이 섞여 있어도 가운데 정렬 칸이 하나라도 있으면 같다 (doc02 83쪽).
// Java mapping: a private static method of TableRenderer with the same arguments.
// The empty rest of a row holding a single-row centred cell is carried to the next page when it is
// taller than one line of the centred cells plus its spacing, whatever the other cells are.
static bool centeredRestCarries(RenderContext& ctx, const model::TableControl& table, double end, double rowTop,
                                double rowBottom) {
    const TableGeometry& g = TableRenderer::geometry(ctx, table);
    int32_t nRows = static_cast<int32_t>(g.rowY.size()) - 1;
    double pitch = 0;
    bool any = false;
    for (const model::TableCell& c : table.cells) {
        int32_t r0 = std::min(c.row, nRows);
        int32_t r1 = std::min(c.row + c.rowSpan, nRows);
        double top = g.rowY[static_cast<size_t>(r0)];
        double bottom = g.rowY[static_cast<size_t>(r1)];
        if (!(top < end && bottom > end)) continue;
        if (bottom > rowBottom + 1 || top < rowTop - 1) continue;
        if (c.vertAlign != 1) continue;
        any = true;
        if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
        for (const model::Paragraph& para : table.lists[static_cast<size_t>(c.listIndex)]) {
            for (const model::LineSeg& seg : para.lineSegs) pitch = std::max(pitch, static_cast<double>(seg.lineHeight + seg.lineSpacing));
        }
    }
    return any && pitch > 0 && rowBottom - end > pitch;
}

namespace {
/// [한글] 그 행에서 시작하는 칸에 글도 개체도 없는가. / Whether the cells starting in the row hold neither text nor objects.
bool blankRow(const model::TableControl& table, double rowTop, const TableGeometry& g) {
    for (const model::TableCell& c : table.cells) {
        if (c.row < 0 || static_cast<size_t>(c.row) >= g.rowY.size() || std::fabs(g.rowY[static_cast<size_t>(c.row)] - rowTop) > 0.5) continue;
        if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
        for (const model::Paragraph& p : table.lists[static_cast<size_t>(c.listIndex)]) {
            if (!p.controls.empty() || p.text.find_first_not_of(u" \t\r\n") != std::u16string::npos) return false;
        }
    }
    return true;
}
} // namespace

double TableRenderer::nextPartTop(RenderContext& ctx, const model::TableControl& table, double end, bool spansBlock) {
    // [한글] 조각이 행 안에서 끝났는데 그 행에 자르는 위치 아래로 남은 줄이나 개체가 없으면(저장된 행
    // 높이의 남는 자리뿐), 다음 조각은 그 행 아래 경계에서 시작한다. 한컴은 쪽에서 나눈 행을 앞 쪽의
    // 남는 자리까지 넣어 저장하므로 그 나머지는 비어 있다. 빈 자리를 다음 쪽(다음 단) 맨 위에 두면
    // 그 행의 아래 테두리와 글자 끝이 다시 찍히고 행 하나만큼 덜 들어간다.
    const TableGeometry& g = geometry(ctx, table);
    int32_t nCols = static_cast<int32_t>(g.colX.size()) - 1;
    int32_t nRows = static_cast<int32_t>(g.rowY.size()) - 1;
    auto at = std::upper_bound(g.rowY.begin(), g.rowY.end(), end);
    if (at == g.rowY.end() || at == g.rowY.begin() || *(at - 1) >= end - 1) return end;
    double rowTop = *(at - 1);
    double rowBottom = *at;
    for (const model::TableCell& c : table.cells) {
        int32_t r0 = std::min(c.row, nRows);
        int32_t r1 = std::min(c.row + c.rowSpan, nRows);
        double top = g.rowY[static_cast<size_t>(r0)];
        double bottom = g.rowY[static_cast<size_t>(r1)];
        if (!(top < end && bottom > end)) continue;
        // [한글] 여러 행에 걸친 칸에 남은 줄은 빈 자리 건너뛰기를 막지 않는다. 한컴은 그 줄을 다음 조각 맨 위부터 놓고, 자리가
        // 모자라면 걸친 마지막 행을 키운다 (growSpans, issue8141 37쪽). 자르는 위치에 걸친 개체가 있을 때만 막는다.
        // Lines left in a cell spanning rows do not block the skip: they go on at the top of the next part, and the
        // last spanned row grows when they need more room (growSpans). Only an object across the cut blocks it.
        const bool spans = bottom > rowBottom + 1 || top < rowTop - 1;
        if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
        const int32_t* pad = padding(table, c);
        int32_t c0 = std::min(c.col, nCols);
        int32_t c1 = std::min(c.col + c.colSpan, nCols);
        double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
        double contentTop = top + pad[2];
        const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
        std::vector<std::vector<double>> tops = ParagraphRenderer::lineTops(ctx, list, innerW);
        std::vector<double> anchors = ParagraphRenderer::floatTops(ctx, list, innerW, tops);
        for (size_t k = 0; k < list.size(); k++) {
            const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
            for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
                double a = contentTop + tops[k][i];
                double b = a + segs[i].lineHeight;
                if (spans ? (spansBlock && b > end && a < rowBottom) : b > end) return end;
            }
            for (const ParagraphRenderer::FloatSpot& f :
                 ParagraphRenderer::floatSpots(ctx, list[k], contentTop + anchors[k], 0, innerW)) {
                if (!spans || (f.y + f.height > end && f.y < rowBottom)) return end;
            }
        }
    }
    // [한글] 가운데 정렬 칸만 걸친 행은 남은 빈 자리가 줄 하나보다 크면 다음 쪽에 그대로 둔다.
    // 표의 마지막 행이면 다음 쪽에 빈 상자만 남으므로 두지 않는다.
    // The empty rest of a row of centred cells taller than a line stays for the next part, except in the
    // last row, where nothing but an empty box would be left.
    // [한글] 글이 하나도 없는 마지막 행(서식의 빈 행)이 처음부터 남은 높이가 본문 절반에 가까울 만큼 크면 다음 쪽에 그대로 잇는다
    // (한컴 2020 PDF: 둘째 행이 통째로 빈 2행 서식).
    // A last row without any text whose rest is still tall goes on, empty, on the next page.
    if (rowBottom >= g.rowY.back() - 1 && ctx.bodyHeight > 0 && rowBottom - end > ctx.bodyHeight * 0.3 && blankRow(table, rowTop, g)) return end;
    if (rowBottom < g.rowY.back() - 1 && centeredRestCarries(ctx, table, end, rowTop, rowBottom)) return end;
    return rowBottom;
}

namespace {
// [한글] `at` 이 칸 속 셀 나눔 표의 행 경계에서 그 칸을 자르면 그 표의 아래 바깥 여백과 칸 아래 여백의 합, 아니면 -1.
// When `at` cuts a cell at a row edge of a table inside it: that table's bottom outer margin plus the cell's padding, else -1.
double nestedCutGap(RenderContext& ctx, const model::TableControl& table, double at) {
    const TableGeometry& g = TableRenderer::geometry(ctx, table);
    const int32_t nRows = static_cast<int32_t>(g.rowY.size()) - 1;
    const int32_t nCols = static_cast<int32_t>(g.colX.size()) - 1;
    double gap = -1;
    for (const model::TableCell& c : table.cells) {
        if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
        const double top = g.rowY[static_cast<size_t>(std::min(c.row, nRows))];
        const double bottom = g.rowY[static_cast<size_t>(std::min(c.row + c.rowSpan, nRows))];
        if (top >= at - 1 || bottom <= at + 1) continue;
        const int32_t* pad = TableRenderer::padding(table, c);
        const double innerW = std::max(0.0, g.colX[static_cast<size_t>(std::min(c.col + c.colSpan, nCols))] -
                                                g.colX[static_cast<size_t>(std::min(c.col, nCols))] - pad[0] - pad[1]);
        const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
        const std::vector<double> anchors = ParagraphRenderer::floatTops(ctx, list, innerW, ParagraphRenderer::lineTops(ctx, list, innerW));
        for (size_t k = 0; k < list.size(); k++) {
            for (const ParagraphRenderer::FloatSpot& f : ParagraphRenderer::floatSpots(ctx, list[k], top + pad[2] + anchors[k], 0, innerW)) {
                if (f.control->kind() != model::ControlKind::Table || f.y >= at - 1 || f.y + f.height <= at + 1) continue;
                const auto& inner = static_cast<const model::TableControl&>(*f.control);
                const std::vector<double>& rows = TableRenderer::geometry(ctx, inner).rowY;
                if (std::none_of(rows.begin(), rows.end(), [&](double y) { return std::fabs(f.y + y - at) <= 1; })) continue;
                gap = std::max(gap, static_cast<double>(std::max(0, inner.placement.outerMargin[3]) + pad[3]));
            }
        }
    }
    return gap;
}
}  // namespace

double TableRenderer::drawnFill(RenderContext& ctx, const model::TableControl& table, double sliceTop, double sliceBottom,
                                double fill, const std::vector<double>* carry) {
    // Java mapping: TableRenderer.drawnFill
    const TableGeometry& g = geometry(ctx, table);
    if (fill < 0 || table.pageBreak != 2 || sliceBottom < 0 || sliceBottom >= g.rowY.back() - 1) return fill;
    const int32_t rows = static_cast<int32_t>(g.rowY.size()) - 1;
    const int32_t nCols = static_cast<int32_t>(g.colX.size()) - 1;
    double end = -1;
    bool goesOn = false;
    for (size_t ci = 0; ci < table.cells.size(); ci++) {
        const model::TableCell& c = table.cells[ci];
        const double top = g.rowY[static_cast<size_t>(std::min(c.row, rows))];
        const double bottom = g.rowY[static_cast<size_t>(std::min(c.row + c.rowSpan, rows))];
        if (top >= sliceBottom - 1 || bottom <= sliceBottom + 1) continue;
        if (c.rowSpan != 1 || c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) return fill;
        const int32_t* pad = padding(table, c);
        const int32_t c0 = std::min(c.col, nCols);
        const int32_t c1 = std::min(c.col + c.colSpan, nCols);
        const double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
        const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
        if (list.empty()) return fill;
        // [한글] 저장된 행 높이까지는 늘어난다. / The part is filled as far as the stored row height.
        end = std::max(end, top + c.height);
        const std::vector<std::vector<double>> tops = ParagraphRenderer::lineTops(ctx, list, innerW);
        double first = carry != nullptr && ci < carry->size() && (*carry)[ci] >= 0 && (*carry)[ci] < sliceTop - 0.5 ? (*carry)[ci] : -1;
        double last = -1;
        bool more = false;
        for (size_t k = 0; k < list.size() && !more; k++) {
            if (holdsObjectPara(list[k])) return fill;
            const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
            for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
                const double a = top + pad[2] + tops[k][i];
                const double b = a + segs[i].lineHeight;
                if (first < 0 ? b <= sliceTop + 0.5 : a < first - 0.5) continue;
                if (first < 0) first = a;
                const double shift = sliceTop > top + 1 ? std::max(0.0, sliceTop + pad[2] - first) : 0.0;
                if (b + shift > sliceBottom + 0.5) {
                    more = true;
                    break;
                }
                last = b + shift + pad[3];
            }
        }
        // [한글] 앞 쪽들에서 글이 끝난 칸은 세지 않는다. / A cell whose text ended on a page before does not count.
        if (last < 0) continue;
        goesOn = goesOn || more;
        end = std::max(end, last);
    }
    return goesOn && end > sliceTop + 1 ? std::min(fill, end - sliceBottom) : fill;
}

double TableRenderer::partFill(RenderContext& ctx, const model::TableControl& table, double sliceBottom,
                               double partBottom, double limit) {
    // [한글] 셀 단위로 나뉘는 표(pageBreak 2)가 행 안에서 끊겨 다음 쪽으로 이어지면, 한컴 2024는 이 조각의
    // 나뉜 행을 쪽 끝(본문 아래)까지 늘려 그린다 (글은 넘어가는 줄 앞까지만).
    if (table.pageBreak != 2 || sliceBottom < 0 || limit <= 0) return 0;
    const TableGeometry& g = geometry(ctx, table);
    if (sliceBottom >= g.rowY.back() - 1) return 0;
    bool insideRow = std::none_of(g.rowY.begin(), g.rowY.end(), [&](double r) { return std::fabs(r - sliceBottom) <= 1; });
    // [한글] 행 경계에서 끊겼어도 여러 행을 합친 칸이 그 경계를 가로지르면 (그 칸이 행 안에서 나뉨)
    // 한컴 2024는 같은 규칙으로 늘려 그린다: 경계 위 행들의 칸과 합친 칸이 쪽 끝까지 내려온다.
    // A cut on a row edge that a cell spanning rows crosses is filled the same way.
    if (!insideRow) {
        const int32_t n = static_cast<int32_t>(g.rowY.size()) - 1;
        for (const model::TableCell& c : table.cells) {
            int32_t r0 = std::min(c.row, n);
            int32_t r1 = std::min(c.row + c.rowSpan, n);
            if (g.rowY[static_cast<size_t>(r0)] < sliceBottom - 1 && g.rowY[static_cast<size_t>(r1)] > sliceBottom + 1) insideRow = true;
        }
    }
    // [한글] 한컴 2024 PDF 에서 늘린 조각의 아래 끝은 본문 아래보다 1pt(100)에 표의 아래 바깥 여백을 더한
    // 만큼 위에 놓인다 (바깥 여백 0·138~141·283 인 여러 문서에서 같은 규칙).
    // The filled part ends 1 pt plus the table's bottom outer margin above the body bottom.
    const double gap = partGap(table) + captionRoom(ctx, table) + std::max(0, table.placement.outerMargin[3]);
    // [한글] 행 경계에서 끊긴 조각이 그 끝보다 아래로 내려오면(여백 안) 한컴 2024는 마지막 행을 그만큼 줄여 그 끝에 맞춘다
    // (n074 14·15쪽, n046 55쪽). 음수를 돌려준다. 자르는 위치와 다음 조각은 그대로다.
    // A part ending on a row edge below that end has its last row shortened to it: a negative fill.
    if (partBottom > limit - gap + 1 && partBottom <= limit + 1) {
        auto edge = std::find_if(g.rowY.begin(), g.rowY.end(), [&](double r) { return std::fabs(r - sliceBottom) <= 1; });
        if (edge != g.rowY.begin() && edge != g.rowY.end() && *edge - *(edge - 1) > 1000) {
            // [한글] 그 행의 글이 들어갈 높이보다는 줄이지 않는다. / Never below what the row's text needs.
            const int32_t row = static_cast<int32_t>(edge - g.rowY.begin()) - 1;
            const int32_t nCols = static_cast<int32_t>(g.colX.size()) - 1;
            double need = 0;
            for (const model::TableCell& c : table.cells) {
                if (c.row != row || c.rowSpan != 1 || c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
                const int32_t* pad = padding(table, c);
                const int32_t c0 = std::min(c.col, nCols);
                const int32_t c1 = std::min(c.col + c.colSpan, nCols);
                const double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
                need = std::max(need, textHeight(ctx, c, table.lists[static_cast<size_t>(c.listIndex)], innerW) + pad[2]);
            }
            return std::min(0.0, std::max(limit - gap - partBottom, *(edge - 1) + need - *edge));
        }
    }
    double fill = insideRow && limit - gap > partBottom ? limit - gap - partBottom : 0;
    // [한글] 글 앞·글 뒤에 놓인 표의 칸 속 표가 행 경계에서 나뉘면, 한컴 2024는 그 조각을 쪽 끝까지 늘리지 않고 칸 속 표의
    // 아래 바깥 여백과 칸 아래 여백에서 끝낸다 (pr9349-cell-floats 의 한컴 2024 PDF).
    // A table in front of or behind the text whose cell is cut at a row edge of the table inside it is not filled down to
    // the page end: the part ends below that table's outer margin and the cell's padding.
    if (fill > 0 && insideRow && table.placement.textWrap() >= 2) {
        const double gapBelow = nestedCutGap(ctx, table, sliceBottom);
        if (gapBelow >= 0) return std::min(fill, gapBelow);
    }
    // [한글] 한컴이 쪽에 나뉜 채 저장한 표는 표 높이로 첫 쪽 조각의 높이를 저장한다 (칸 높이 합보다 작음). 한컴 2024는
    // 첫 쪽 조각을 그 저장 높이까지만 늘린다 (시험 문서 F3과 n029 여러 표의 PDF: 쪽 끝보다 1.4pt 위에서 끝남).
    // 저장 높이가 이 조각 끝보다 아래이고 표 전체보다 작을 때만 (첫 조각) 그 높이를 넘지 않게 한다.
    // A table saved split stores its first part's height as the table height; the first part is
    // filled only down to that height.
    if (fill > 0) {
        double stored = table.placement.height;
        bool first = stored > sliceBottom - 1 && stored < g.rowY.back() - 1 && sliceBottom + fill > stored;
        if (first) fill = std::max(0.0, stored - sliceBottom);
        // [한글] 칸이 하나뿐인 표(글 상자처럼 쓰는 표)는 저장 높이 규칙이 아니면 쪽 끝까지 늘리지 않는다. 한컴 2024는
        // 이런 표의 조각을 마지막 줄 아래에서 끝낸다 (시험 문서 F1·F2, 줄 정보 유무와 관계없음).
        // A single-cell table is not filled to the page end (Hancom 2024 ends the part below its last line).
        else if (table.cells.size() == 1) fill = 0;
    }
    return fill;
}

double TableRenderer::pulledPartEnd(RenderContext& ctx, const model::TableControl& table, double sliceTop, double end,
                                    double target, bool* lineBelow) {
    if (lineBelow != nullptr) *lineBelow = false;
    // [한글] 셀 단위로 나뉘는 표가 행 안에서 끊길 때, 자르는 위치가 쪽 끝 바로 위(본문 아래에서 1pt + 아래 바깥
    // 여백 안쪽)에 오면 한컴 2024는 그 조각을 늘려 그리는 끝(partFill 과 같은 자리)에서 끝내고 다음 조각도 거기서
    // 시작한다. 다음 쪽으로 넘어가는 줄은 다음 조각 맨 위에 그려지므로 자리는 같고, 다음 쪽 첫 행이 그만큼 길어진다.
    // 이 조각에 그리는 줄이 그 끝 아래까지 내려오면 줄이 잘리므로 그대로 둔다. 개체를 품은
    // 칸이 걸리면 그대로 둔다.
    // A part cut inside a row just above the page end ends at the filled end instead, and the next
    // part starts there, when no line drawn in this part reaches below it.
    if (table.pageBreak != 2 || target >= end - 0.5 || target <= sliceTop + 1) return end;
    const TableGeometry& g = geometry(ctx, table);
    int32_t nCols = static_cast<int32_t>(g.colX.size()) - 1;
    int32_t nRows = static_cast<int32_t>(g.rowY.size()) - 1;
    auto at = std::upper_bound(g.rowY.begin(), g.rowY.end(), end);
    if (at == g.rowY.end() || at == g.rowY.begin() || *(at - 1) >= end - 1) return end;  // 행 경계에서 끊김
    double rowTop = *(at - 1);
    if (target <= rowTop + 1) return end;
    // 이 행에 남은 것이 없으면(다음 조각이 행 아래에서 시작) 개체를 품은 칸도 막지 않는다 (doc02 72쪽).
    // Cells holding objects do not matter when nothing of the row is left for the next part.
    const bool restEmpty = nextPartTop(ctx, table, end, true) > end + 0.5;
    double lifted = target;
    for (const model::TableCell& c : table.cells) {
        int32_t r0 = std::min(c.row, nRows);
        int32_t r1 = std::min(c.row + c.rowSpan, nRows);
        double cellTop = g.rowY[static_cast<size_t>(r0)];
        double cellBottom = g.rowY[static_cast<size_t>(r1)];
        if (!(cellTop < end && cellBottom > end)) continue;
        // 여러 행에 걸친 칸도 그 칸의 줄이 이 조각에서 target 아래까지 내려오지 않으면 막지 않는다 (아래 줄 검사).
        // 한컴 2024는 왼쪽 항목 칸이 여러 행에 걸친 표도 빈 자리에서 끊긴 조각을 늘려 그리는 끝에서 끝낸다.
        if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
        const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
        const int32_t* pad = padding(table, c);
        int32_t c0 = std::min(c.col, nCols);
        int32_t c1 = std::min(c.col + c.colSpan, nCols);
        double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
        std::vector<std::vector<double>> tops = ParagraphRenderer::lineTops(ctx, list, innerW);
        for (size_t k = 0; k < list.size(); k++) {
            if (holdsObjectPara(list[k]) && !restEmpty) return end;
            const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
            for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
                double b = cellTop + pad[2] + tops[k][i] + segs[i].lineHeight;
                // 이 조각에 그리는 줄(end 위에서 끝남)이 target 아래까지 내려오면 올리지 않는다. 3 HU 안은 반올림
                // 차이로 보고 그 줄 아래 끝까지만 올린다 (n029 129쪽: 2 HU 넘는 줄을 한컴 2024가 이 쪽에 둠).
                // A line reaching less than 3 HU below the target is rounding: the part ends at the line's bottom.
                if (b <= end + 0.5 && b > target + 0.5) {
                    if (b <= target + 3) {
                        lifted = std::max(lifted, b);
                        continue;
                    }
                    if (lineBelow != nullptr) *lineBelow = true;
                    return end;
                }
            }
        }
    }
    return lifted;
}

double TableRenderer::filledPartTop(RenderContext& ctx, const model::TableControl& table, double end, double fill,
                                    const std::vector<double>* carry) {
    // [한글] 행 안에서 끊긴 조각을 쪽 끝까지 늘려 그리면(partFill), 한컴 2024는 그 늘린 만큼 나뉜 행의 높이를
    // 이 쪽에서 쓴 것으로 친다. 다음 조각은 늘린 아래 끝에서 시작한다. 다만
    //  - 행 아래 경계를 넘지 않는다,
    //  - 다 그리지 못하고 넘어가는 줄은 다음 조각 맨 위에 그려져야 하므로 그 줄 아래 끝보다 위에서 시작한다,
    //  - 행의 저장 높이 가운데 내용(줄 + 아래 여백) 아래 남는 자리보다 많이 쓰지 않는다 (내용으로 정해진 행은
    //    늘린 만큼 줄어들지 않는다),
    //  - 여러 행에 걸친 칸이나 자르는 위치를 가로지르는 개체가 걸리면 쓰지 않는다,
    //  - 다음 조각 맨 위로 내려 그리는 줄(drawSlice 의 shift)부터 칸 내용 끝까지가 남은 행(시작 ~ 행 아래
    //    경계)에 위 여백과 함께 들어가야 한다. 시작을 내리면 남은 행이 그만큼 줄지만 내려 그리는 줄의 위치는
    //    그대로라, 들어가지 않으면 칸 맨 아래 줄이 아래 테두리에 걸려 잘린다.
    // The next part starts at the filled bottom of this part, within the row, above any line that
    // still has to be drawn at the top of the next part, and by no more than the row's spare height.
    // [한글] 쪽 끝에 딱 맞게 끊겨 늘릴 것이 없어도(fill 0), 넘어가는 줄 위에 여백까지 두려고 시작을 올리는 일은 필요하다.
    // A part that already ends at the page end (fill 0) may still need an earlier start for the padding above a
    // moved line.
    if (fill < 0 || (fill <= 0 && (table.pageBreak != 2 || table.cells.size() == 1 || carry == nullptr))) return end;
    const TableGeometry& g = geometry(ctx, table);
    int32_t nCols = static_cast<int32_t>(g.colX.size()) - 1;
    int32_t nRows = static_cast<int32_t>(g.rowY.size()) - 1;
    auto at = std::upper_bound(g.rowY.begin(), g.rowY.end(), end);
    if (at == g.rowY.end() || at == g.rowY.begin() || *(at - 1) >= end - 1) return end;
    double rowTop = *(at - 1);
    double rowBottom = *at;
    double floor = rowTop + 1;          // 이 조각에 그린 줄의 가장 아래 끝: 다음 조각은 그 위에서 시작하지 않는다
    double need = 1e18;                 // 넘어가는 줄 위에 칸 위 여백까지 두려면 여기서 시작해야 한다
    double top = std::min(end + fill, rowBottom);
    double contentBottom = rowTop;  // 칸 내용(위에서부터 채운 줄 + 아래 여백)의 가장 아래
    bool anyCarried = false;            // 다 그리지 못하고 다음 조각으로 넘어가는 줄이 있는 칸이 있는가
    for (const model::TableCell& c : table.cells) {
        int32_t r0 = std::min(c.row, nRows);
        int32_t r1 = std::min(c.row + c.rowSpan, nRows);
        double cellTop = g.rowY[static_cast<size_t>(r0)];
        double cellBottom = g.rowY[static_cast<size_t>(r1)];
        if (!(cellTop < end && cellBottom > end)) continue;
        const bool spans = cellBottom > rowBottom + 1 || cellTop < rowTop - 1;
        if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
        const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
        const int32_t* pad = padding(table, c);
        int32_t c0 = std::min(c.col, nCols);
        int32_t c1 = std::min(c.col + c.colSpan, nCols);
        double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
        std::vector<std::vector<double>> tops = ParagraphRenderer::lineTops(ctx, list, innerW);
        const size_t ci = static_cast<size_t>(&c - table.cells.data());
        const double moved = carry != nullptr && ci < carry->size() ? (*carry)[ci] : -1;
        double lead = 0;                    // 넘어가는 첫 줄이 새 쪽 맨 위에 두는 문단 위 간격 (저장된 줄 위치)
        double firstA = -1;                 // 이 조각에서 다 그리지 못한 첫 줄의 위
        double cellBottomContent = cellTop;  // 이 칸 내용(줄 + 아래 여백)의 아래
        std::vector<double> anchorsOf;
        for (size_t k = 0; k < list.size(); k++) {
            if (holdsObjectPara(list[k])) {
                // [한글] 자르는 위치를 가로지르는 떠 있는 개체가 있거나 행이 한 쪽 반보다 더 남았으면 쓰지 않는다. 개체가 모두 자르는
                // 위치 위나 아래에 있으면 글만 있는 칸과 같다 (6712, 10235, 9038의 한컴 PDF).
                // Not used when a floating object crosses the cut or more than a page and a half of the row is left;
                // objects wholly above or below the cut change nothing.
                if (tops[k].empty() || rowBottom - end > ctx.bodyHeight * 1.5) return end;
                bool past = false;
                if (anchorsOf.empty()) anchorsOf = ParagraphRenderer::floatTops(ctx, list, innerW, tops);
                for (const ParagraphRenderer::FloatSpot& s : ParagraphRenderer::floatSpots(ctx, list[k], cellTop + pad[2] + anchorsOf[k], 0, innerW)) {
                    if (s.y < end - 1 && s.y + s.height > end + 0.5) past = true;
                }
                if (past) return end;
            }
            const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
            for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
                double a = cellTop + pad[2] + tops[k][i];
                double b = a + segs[i].lineHeight;
                if (b > end + 0.5) {
                    // [한글] 다음 조각이 넘어가는 줄을 carry 로 받을 수 있으면(이어지는 조각) 시작을 그 줄 아래 끝 위로
                    // 묶지 않는다: 한컴 2024는 늘린 끝에서 시작하고 그 줄을 다음 조각 맨 위에 내려 그린다
                    // (carryCrossing). 첫 조각은 carry 를 넘기지 않으므로 전처럼 그 줄 아래 끝보다 위에서 시작한다.
                    // With a carry list the start is not held above the line; carryCrossing moves the line.
                    // [한글] 글자처럼 놓인 개체의 줄은 내려 그리지 않으므로 그 줄 위 끝보다 아래에서 시작하면 개체가 가려진다 (n084의 그림).
                    // The line of an inline object is not moved, so starting below its top would hide the object.
                    // 남은 행에 그 줄이 넉넉히(2000 이상 남게) 들어가면 다음 조각 맨 위에 놓이므로 괜찮다 (10235). It is fine while the rest of the row still holds the line.
                    const bool stillFits = segs[i].lineHeight + 2000 <= rowBottom - std::min(end + fill, rowBottom);
                    if (holdsObjectPara(list[k]) && segs[i].lineHeight > 3000 && !stillFits) top = std::min(top, std::max(end, a));
                    else if (carry == nullptr) top = std::min(top, b - 1);
                    if (firstA < 0 || a < firstA) {
                        firstA = a;
                        lead = i == 0 && k > 0 && !list[k - 1].lineSegs.empty() && segs[i].vertPos > 0 && segs[i].vertPos <= 1000 &&
                                       segs[i].vertPos < list[k - 1].lineSegs.back().vertPos
                                   ? segs[i].vertPos
                                   : 0;
                    }
                }
                // 앞 조각에서 밀려 넘어온 줄(carry)은 이 조각에 그리지 않았으므로 세지 않는다.
                else if (!(moved >= 0 && a >= moved - 0.5)) floor = std::max(floor, b);
                cellBottomContent = std::max(cellBottomContent, b + pad[3]);
            }
        }
        if (!spans) contentBottom = std::max(contentBottom, cellBottomContent);
        // [한글] 이 조각에서 밀려 그려지지 않은 줄(carriedLines)도 다음 조각 맨 위에 그려지므로 같이 센다.
        // A line this part did not draw (carriedLines) starts the next part as well.
        if (moved >= 0 && (firstA < 0 || moved < firstA)) firstA = moved;
        if (firstA >= 0 && !spans) anyCarried = true;
        if (firstA >= 0) {
            // 시작이 그 줄 위보다 아래면 그 줄은 내려 그려진다: 남은 행에 그 줄부터 내용 끝 + 위 여백이 들어가야 한다.
            double fit = cellBottom - (cellBottomContent - firstA) - pad[2] - lead;
            need = std::min(need, fit);
        }
    }
    // [한글] 넘어가는 줄을 다음 조각 맨 위에 내려 그리는 경우(carry 를 받는 이어지는 조각)에는 그 줄부터의 내용이
    // 남은 행에 들어가는지(fit)만 따지고, 행의 남는 자리 한도는 두지 않는다.
    // The spare-height limit applies only when no line is moved to the next part.
    if (!(carry != nullptr && anyCarried)) top = std::min(top, end + std::max(0.0, rowBottom - contentBottom));
    if (need < top) top = need;
    const double start = std::max(std::min(end, floor), top);
    // [한글] 늘릴 것이 없을 때(fill 0)는 여백과 문단 간격만큼만 올린다 (한 쪽보다 긴 줄에서 제자리에 머물지 않게).
    // With nothing filled the start moves up only by the padding and paragraph space.
    return fill <= 0 && end - start > 1500 ? end : start;
}

double TableRenderer::gapStart(RenderContext& ctx, const model::TableControl& table, double end) {
    // [한글] 줄과 줄 사이의 빈 자리(문단 간격 등)에서 끝난 조각 다음에는, 넘어가는 첫 줄이 새 쪽에서 칸 위 여백과 문단 위
    // 간격만 두고 시작한다. 그 사이 남은 빈 자리는 다음 쪽에 넘기지 않는다 (doc01 5쪽). 걸친 칸 가운데 남은 줄이 있는
    // 칸마다 그 자리를 구해 가장 위를 쓴다.
    // After a part ended in the space between lines, the first remaining line starts the next page below
    // the top padding and its paragraph's own space; the rest of that gap is not carried over.
    // Java mapping: TableRenderer.gapStart
    const TableGeometry& g = geometry(ctx, table);
    const int32_t nCols = static_cast<int32_t>(g.colX.size()) - 1;
    const int32_t nRows = static_cast<int32_t>(g.rowY.size()) - 1;
    double start = 1e18;
    for (const model::TableCell& c : table.cells) {
        const int32_t r0 = std::min(c.row, nRows);
        const int32_t r1 = std::min(c.row + c.rowSpan, nRows);
        const double cellTop = g.rowY[static_cast<size_t>(r0)];
        if (!(cellTop < end && g.rowY[static_cast<size_t>(r1)] > end)) continue;
        if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
        const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
        const int32_t* pad = padding(table, c);
        const int32_t c0 = std::min(c.col, nCols);
        const int32_t c1 = std::min(c.col + c.colSpan, nCols);
        const double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
        const std::vector<std::vector<double>> tops = ParagraphRenderer::lineTops(ctx, list, innerW);
        const std::vector<double> anchors = ParagraphRenderer::floatTops(ctx, list, innerW, tops);
        for (size_t k = 0; k < list.size(); k++) {
            // 떠 있는 개체가 끝을 가로지르면 빈 자리가 아니다.
            for (const ParagraphRenderer::FloatSpot& s : ParagraphRenderer::floatSpots(ctx, list[k], cellTop + pad[2] + anchors[k], 0, innerW)) {
                if (s.y < end - 1 && s.y + s.height > end + 1) return -1;
            }
        }
        for (size_t k = 0; k < list.size(); k++) {
            if (tops[k].empty()) continue;
            bool found = false;
            for (size_t i = 0; i < tops[k].size() && !found; i++) {
                const double a = cellTop + pad[2] + tops[k][i];
                if (a < end - 0.5) continue;
                const double lead = i == 0 ? std::max(0, ctx.paraShape(list[k].paraShapeId).spacingBefore) : 0;
                start = std::min(start, a - pad[2] - lead);
                found = true;
            }
            if (found) break;
        }
    }
    return start > end && start - end <= 2000 ? start : end;
}

void TableRenderer::carryCrossing(RenderContext& ctx, const model::TableControl& table, double end, double top,
                                  std::vector<double>& carry) {
    // [한글] 다음 조각 시작이 이 조각 끝에 걸친 줄의 아래 끝보다 아래면, 그 줄은 다음 조각의 걸친 줄 규칙으로 찾을 수
    // 없다. 그 줄 위를 carry 에 적어 다음 조각 맨 위에 내려 그리게 한다.
    // Java mapping: TableRenderer.carryCrossing (carry 는 double[]).
    if (top <= end + 0.5) return;
    const TableGeometry& g = geometry(ctx, table);
    int32_t nCols = static_cast<int32_t>(g.colX.size()) - 1;
    int32_t nRows = static_cast<int32_t>(g.rowY.size()) - 1;
    if (carry.size() < table.cells.size()) carry.resize(table.cells.size(), -1.0);
    for (size_t ci = 0; ci < table.cells.size(); ci++) {
        if (carry[ci] >= 0) continue;
        const model::TableCell& c = table.cells[ci];
        int32_t r0 = std::min(c.row, nRows);
        int32_t r1 = std::min(c.row + c.rowSpan, nRows);
        double cellTop = g.rowY[static_cast<size_t>(r0)];
        double cellBottom = g.rowY[static_cast<size_t>(r1)];
        if (!(cellTop < end && cellBottom > top)) continue;
        if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
        const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
        const int32_t* pad = padding(table, c);
        int32_t c0 = std::min(c.col, nCols);
        int32_t c1 = std::min(c.col + c.colSpan, nCols);
        double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
        std::vector<std::vector<double>> tops = ParagraphRenderer::lineTops(ctx, list, innerW);
        bool found = false;
        for (size_t k = 0; k < list.size() && !found; k++) {
            if (holdsObjectPara(list[k])) break;
            const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
            for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
                double a = cellTop + pad[2] + tops[k][i];
                double b = a + segs[i].lineHeight;
                if (b <= end + 0.5) continue;
                // 다음 조각 시작(top) 위에서 끝나는 줄은 다음 조각에서 걸친 줄로 잡히지 않으니 carry 로 넘긴다.
                if (b <= top + 0.5) carry[ci] = a;
                found = true;
                break;
            }
        }
    }
}

double TableRenderer::carryFitTop(RenderContext& ctx, const model::TableControl& table, double top, double end,
                                  const std::vector<double>& carry) {
    // [한글] 다음 조각 맨 위로 내려 그릴 줄(앞 조각에서 넘어온 줄, 없으면 시작에 걸친 첫 줄)부터 칸 내용 끝까지가
    // 남은 행(시작 ~ 칸 아래 경계)에 위 여백과 함께 들어가야 한다. 들어가지 않으면 시작을 그만큼 올린다.
    // Java mapping: TableRenderer.carryFitTop (같은 이름, carry 는 double[]).
    const TableGeometry& g = geometry(ctx, table);
    int32_t nCols = static_cast<int32_t>(g.colX.size()) - 1;
    int32_t nRows = static_cast<int32_t>(g.rowY.size()) - 1;
    if (top >= g.rowY.back() - 1 || end > top + 0.5) return top;
    double result = top;
    const bool atEdge = top > end + 0.5 && std::any_of(g.rowY.begin(), g.rowY.end(), [top](double y) { return std::fabs(y - top) <= 0.5; });
    double grow = 0;        // 들어가지 않는 만큼 (한 행짜리 칸)
    bool cutText = false;   // 글이 있는 줄이 행 아래 경계에서 잘린다
    int32_t growRow = -1;
    for (size_t ci = 0; ci < table.cells.size(); ci++) {
        const model::TableCell& c = table.cells[ci];
        int32_t r0 = std::min(c.row, nRows);
        int32_t r1 = std::min(c.row + c.rowSpan, nRows);
        double cellTop = g.rowY[static_cast<size_t>(r0)];
        double cellBottom = g.rowY[static_cast<size_t>(r1)];
        if (!(cellTop < top - 1 && cellBottom > top + 1)) continue;
        if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
        const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
        const int32_t* pad = padding(table, c);
        int32_t c0 = std::min(c.col, nCols);
        int32_t c1 = std::min(c.col + c.colSpan, nCols);
        double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
        std::vector<std::vector<double>> tops = ParagraphRenderer::lineTops(ctx, list, innerW);
        double first = ci < carry.size() && carry[ci] >= 0 && carry[ci] < top - 0.5 ? carry[ci] : -1;
        double contentEnd = -1;
        double textEnd = -1;  // 글이나 개체가 있는 문단의 마지막 줄 아래 끝
        double lead = 0;  // 첫 줄이 문단의 첫 줄이면 그 문단 위 간격
        for (size_t k = 0; k < list.size(); k++) {
            if (holdsFloat(list[k])) return top;
            const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
            for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
                double a = cellTop + pad[2] + tops[k][i];
                double b = a + segs[i].lineHeight;
                if (first < 0 && a < top - 0.5 && b > top + 0.5) first = a;
                // 시작보다 아래에 있는 첫 줄도 위 여백과 문단 위 간격 아래로 내려 그린다 (firstLineDrop).
                // The first line below the start is moved down to its padding too.
                if (first < 0 && b > top + 0.5 && a >= top - 0.5) {
                    first = a;
                    lead = i == 0 ? leadingSpace(ctx, list[k], segs[0]) : 0;
                }
                contentEnd = std::max(contentEnd, b);
                if (!list[k].controls.empty() || std::any_of(list[k].text.begin(), list[k].text.end(), [](char16_t ch) { return ch > 32 && ch != 0x3000; })) {
                    textEnd = std::max(textEnd, b);
                }
            }
        }
        if (first < 0 || contentEnd < 0) continue;
        // 내려 그린 뒤 마지막 줄 아래 끝: contentEnd + (top + 위 여백 - first)
        double over = contentEnd + (top + pad[2] + lead - first) + std::max(0, pad[3]) - cellBottom;
        // 빈 자리를 건너뛰어 행 경계에서 시작하면 여러 행에 걸친 칸은 걸친 마지막 행이 커진다 (growSpans).
        // From a row edge below the cut a cell spanning rows makes its last row grow instead.
        if (r1 - r0 > 1 && atEdge) continue;
        if (over > 0.5) result = std::min(result, top - over);
        const double hidden = textEnd + (top + pad[2] + lead - first) - cellBottom;
        // (시작에 걸쳤지만 넘어온 줄이 아니면 앞 조각에서 이미 그린 줄이므로 세지 않는다. 한 쪽을 넘게 남은 행도 다음 쪽에서 다시 본다)
        const bool goesOn = (first >= top - 0.5 || (ci < carry.size() && carry[ci] >= 0)) && cellBottom - top <= ctx.bodyHeight;
        if (goesOn && textEnd > 0 && hidden > 0.5) cutText = true;
        if (goesOn && over > grow && r1 - r0 == 1) {
            grow = over;
            growRow = r0;
        }
    }
    if (result >= top - 0.5) return top;
    // [한글] 올린 시작과 이 조각 끝 사이에 이 조각에서 이미 그린 줄(아래 끝이 그 사이)이 있으면 다시 그려지므로 올리지 않는다.
    // Lines this part drew whole that end between the new start and `end` would be drawn twice.
    for (size_t ci = 0; ci < table.cells.size(); ci++) {
        const model::TableCell& c = table.cells[ci];
        int32_t r0 = std::min(c.row, nRows);
        int32_t r1 = std::min(c.row + c.rowSpan, nRows);
        double cellTop = g.rowY[static_cast<size_t>(r0)];
        double cellBottom = g.rowY[static_cast<size_t>(r1)];
        if (!(cellTop < top + 1 && cellBottom > result - 1)) continue;
        if (cellTop > result - 1) return top;  // 올린 자리 안에서 시작하는 칸
        if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
        const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
        const int32_t* pad = padding(table, c);
        int32_t c0 = std::min(c.col, nCols);
        int32_t c1 = std::min(c.col + c.colSpan, nCols);
        double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
        std::vector<std::vector<double>> tops = ParagraphRenderer::lineTops(ctx, list, innerW);
        double carried = ci < carry.size() ? carry[ci] : -1;
        for (size_t k = 0; k < list.size(); k++) {
            const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
            for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
                double a = cellTop + pad[2] + tops[k][i];
                double b = a + segs[i].lineHeight;
                if (carried >= 0 && a >= carried - 0.5) continue;  // 넘어온 줄은 이 조각에서 그리지 않았다
                if (b > result + 0.5 && b <= end + 0.5) {
                    // [한글] 시작을 올릴 수 없으면 그 행을 모자란 만큼 키운다. 그러지 않으면 내려 그린 칸의 마지막 줄이 행 아래
                    // 경계에서 잘린다 (pps_design_eval 15쪽).
                    // When the start cannot move up, the row grows instead, or the last line would be cut at its bottom.
                    if (growRow >= 0) {
                        TableGeometry& own = ctx.tableGeometries.find(&table)->second;
                        for (int32_t r = growRow + 1; r <= nRows; r++) own.rowY[static_cast<size_t>(r)] += grow;
                    }
                    return top;
                }
            }
        }
    }
    return result;
}

std::vector<double> TableRenderer::carriedLines(RenderContext& ctx, const model::TableControl& table, double sliceTop,
                                                double end, const std::vector<double>& carry) {
    // [한글] 이 조각에서 앞 조각의 줄을 맨 위로 내려 그리면(drawSlice 의 shift) 그 칸의 줄이 모두 그만큼 밀린다.
    // 밀린 자리가 조각 끝(end) 아래로 나가 그려지지 않는 첫 줄이, 원래 자리로는 end 안이면(그래서 다음 조각의
    // 걸친 줄 규칙으로도 찾지 못하면) 그 줄의 위를 칸마다 돌려준다. 다음 조각은 그 줄부터 맨 위로 내려 그린다.
    // Lines moved down to the top of this part push the cell's later lines down; the first one pushed
    // below `end` though stored above it is returned per cell, for the next part to draw at its top.
    std::vector<double> out(table.cells.size(), -1.0);
    if (sliceTop <= 0) return out;
    const TableGeometry& g = geometry(ctx, table);
    int32_t nCols = static_cast<int32_t>(g.colX.size()) - 1;
    int32_t nRows = static_cast<int32_t>(g.rowY.size()) - 1;
    for (size_t ci = 0; ci < table.cells.size(); ci++) {
        const model::TableCell& c = table.cells[ci];
        int32_t r0 = std::min(c.row, nRows);
        int32_t r1 = std::min(c.row + c.rowSpan, nRows);
        double cellTop = g.rowY[static_cast<size_t>(r0)];
        double cellBottom = g.rowY[static_cast<size_t>(r1)];
        if (!(cellTop < sliceTop - 1 && cellBottom > end + 0.5)) continue;
        if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
        const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
        bool object = false;
        for (const model::Paragraph& para : list) object = object || holdsObjectPara(para);
        if (object) continue;
        const int32_t* pad = padding(table, c);
        int32_t c0 = std::min(c.col, nCols);
        int32_t c1 = std::min(c.col + c.colSpan, nCols);
        double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
        double contentTop = cellTop + pad[2];
        std::vector<std::vector<double>> tops = ParagraphRenderer::lineTops(ctx, list, innerW);
        // 이 조각에서 맨 위로 내려 그리는 양 (drawSlice 와 같은 규칙)
        double shift = 0;
        if (ci < carry.size() && carry[ci] >= 0 && carry[ci] < sliceTop - 0.5) shift = sliceTop + pad[2] - carry[ci];
        for (size_t k = 0; k < list.size() && shift <= 0 && !startsAtLine(&carry, ci, sliceTop); k++) {
            const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
            for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
                double a = contentTop + tops[k][i];
                double b = a + segs[i].lineHeight;
                if (b - a >= end - sliceTop) continue;
                if (a < sliceTop - 0.5 && b > sliceTop + 0.5) {
                    shift = sliceTop + pad[2] - a;
                    break;
                }
            }
        }
        if (shift <= 0 && !startsAtLine(&carry, ci, sliceTop)) shift = firstLineDrop(ctx, table, list, tops, innerW, contentTop, sliceTop, pad[2]);
        if (shift <= 0.5) continue;
        bool found = false;
        for (size_t k = 0; k < list.size() && !found; k++) {
            const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
            for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
                double a = contentTop + tops[k][i];
                double b = a + segs[i].lineHeight;
                if (b + shift <= end + 0.5) continue;
                // 원래 자리로도 end 에 걸치거나 아래면 다음 조각의 걸친 줄 규칙이 찾는다.
                if (b <= end + 0.5 && a + shift > sliceTop) out[ci] = a;
                found = true;
                break;
            }
        }
    }
    return out;
}

double TableRenderer::filledCellEnd(RenderContext& ctx, const model::TableControl& table, size_t ci, double sliceTop, double end,
                                    double fill, double* next) {
    if (table.pageBreak != 2 || fill <= 1 || end <= 0) return end;
    const TableGeometry& g = geometry(ctx, table);
    if (std::none_of(g.rowY.begin(), g.rowY.end(), [end](double y) { return std::fabs(y - end) <= 1; })) return end;
    const int32_t nRows = static_cast<int32_t>(g.rowY.size()) - 1;
    const int32_t nCols = static_cast<int32_t>(g.colX.size()) - 1;
    const model::TableCell& c = table.cells[ci];
    const double cellTop = g.rowY[static_cast<size_t>(std::min(c.row, nRows))];
    const double cellBottom = g.rowY[static_cast<size_t>(std::min(c.row + c.rowSpan, nRows))];
    if (cellTop < sliceTop - 1 || cellTop >= end - 1 || cellBottom <= end + 1) return end;
    if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) return end;
    const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
    if (std::any_of(list.begin(), list.end(), holdsObjectPara)) return end;
    const int32_t* pad = padding(table, c);
    const int32_t c0 = std::min(c.col, nCols);
    const int32_t c1 = std::min(c.col + c.colSpan, nCols);
    const double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
    const std::vector<std::vector<double>> tops = ParagraphRenderer::lineTops(ctx, list, innerW);
    double drawn = end;
    double after = cellBottom;  // 남은 줄이 없으면 다음 조각에는 이 칸의 글이 없다
    for (size_t k = 0; k < list.size() && after >= cellBottom; k++) {
        const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
        for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
            const double a = cellTop + pad[2] + tops[k][i];
            const double b = a + segs[i].lineHeight;
            if (b <= end + 0.5) continue;
            if (b + pad[3] > end + fill + 0.5) {
                after = a;
                break;
            }
            drawn = b;
        }
    }
    if (drawn > end && next != nullptr) *next = after;
    return drawn;
}

void TableRenderer::carryFilled(RenderContext& ctx, const model::TableControl& table, double sliceTop, double end, double fill,
                                double top, std::vector<double>& carry) {
    for (size_t ci = 0; ci < table.cells.size(); ci++) {
        double next = -1;
        filledCellEnd(ctx, table, ci, sliceTop, end, fill, &next);
        if (next < 0) continue;
        if (carry.size() < table.cells.size()) carry.resize(table.cells.size(), -1.0);
        carry[ci] = std::max(next, top);
    }
}

bool TableRenderer::spansPast(RenderContext& ctx, const model::TableControl& table, double end, double next) {
    const TableGeometry& g = geometry(ctx, table);
    const int32_t nRows = static_cast<int32_t>(g.rowY.size()) - 1;
    return std::any_of(table.cells.begin(), table.cells.end(), [&](const model::TableCell& c) {
        return g.rowY[static_cast<size_t>(std::min(c.row, nRows))] < end && g.rowY[static_cast<size_t>(std::min(c.row + c.rowSpan, nRows))] > next + 1;
    });
}

void TableRenderer::growSpans(RenderContext& ctx, const model::TableControl& table, double end, double next, const std::vector<double>& carry) {
    // Java mapping: TableRenderer.growSpans (carry 는 double[]).
    if (next <= end + 0.5) return;
    geometry(ctx, table);
    TableGeometry& g = ctx.tableGeometries.find(&table)->second;
    const int32_t nRows = static_cast<int32_t>(g.rowY.size()) - 1;
    const int32_t nCols = static_cast<int32_t>(g.colX.size()) - 1;
    if (next >= g.rowY.back() - 1 || std::none_of(g.rowY.begin(), g.rowY.end(), [next](double y) { return std::fabs(y - next) <= 0.5; })) return;
    for (size_t ci = 0; ci < table.cells.size(); ci++) {
        const model::TableCell& c = table.cells[ci];
        const int32_t r0 = std::min(c.row, nRows);
        const int32_t r1 = std::min(c.row + c.rowSpan, nRows);
        const double cellTop = g.rowY[static_cast<size_t>(r0)];
        const double cellBottom = g.rowY[static_cast<size_t>(r1)];
        if (r1 - r0 < 2 || cellTop >= end || cellBottom <= next + 1) continue;
        if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
        const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
        const int32_t* pad = padding(table, c);
        const int32_t c0 = std::min(c.col, nCols);
        const int32_t c1 = std::min(c.col + c.colSpan, nCols);
        const double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
        const std::vector<std::vector<double>> tops = ParagraphRenderer::lineTops(ctx, list, innerW);
        double first = ci < carry.size() && carry[ci] >= 0 ? carry[ci] : -1;
        double last = -1;
        bool object = false;
        for (size_t k = 0; k < list.size() && !object; k++) {
            object = holdsFloat(list[k]);
            const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
            for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
                const double a = cellTop + pad[2] + tops[k][i];
                const double b = a + segs[i].lineHeight;
                if (first < 0 && b > end + 0.5) first = a;
                if (first >= 0) last = std::max(last, b);
            }
        }
        if (object || first < 0) continue;
        const double by = next + pad[2] + (last - first) + pad[3] - cellBottom;
        if (by <= 1 || by > ctx.bodyHeight) continue;
        for (int32_t r = r1; r <= nRows; r++) g.rowY[static_cast<size_t>(r)] += by;
    }
}

void TableRenderer::settleSpans(RenderContext& ctx, const model::TableControl& table, double end, double next, double fill) {
    geometry(ctx, table);
    TableGeometry& g = ctx.tableGeometries.find(&table)->second;
    const int32_t nRows = static_cast<int32_t>(g.rowY.size()) - 1;
    const double extra = end + fill - next;
    g.taken.resize(table.cells.size(), 0.0);
    std::vector<int32_t> lasts;
    for (size_t i = 0; i < table.cells.size(); i++) {
        const model::TableCell& c = table.cells[i];
        const int32_t r0 = std::min(c.row, nRows);
        const int32_t r1 = std::min(c.row + c.rowSpan, nRows);
        if (r1 - r0 < 2 || g.rowY[static_cast<size_t>(r0)] >= end - 1 || g.rowY[static_cast<size_t>(r1)] <= next + 1) continue;
        g.taken[i] += extra;
        if (g.rowY[static_cast<size_t>(r1) - 1] >= next - 1) lasts.push_back(r1 - 1);
    }
    std::sort(lasts.begin(), lasts.end());
    lasts.erase(std::unique(lasts.begin(), lasts.end()), lasts.end());
    // 그 행을 지나는 걸친 칸 모두의 저장 높이를 지키는 만큼 바꾼다. 줄일 때는 spare 까지만 줄인다.
    // Every spanning cell over the row keeps its stored height; a row shrinks by no more than its spare.
    for (int32_t r : lasts) {
        double least = -1e18;
        bool ends = false;
        bool filledSpan = false;
        for (size_t i = 0; i < table.cells.size(); i++) {
            const model::TableCell& c = table.cells[i];
            const int32_t r0 = std::min(c.row, nRows);
            const int32_t r1 = std::min(c.row + c.rowSpan, nRows);
            if (r1 - r0 < 2 || r0 > r || r1 <= r) continue;
            const double over = g.rowY[static_cast<size_t>(r1)] - g.rowY[static_cast<size_t>(r0)] - (c.height - g.taken[i]);
            least = std::max(least, -over);
            ends = true;
            if (r1 == r + 1 && std::fabs(over - g.taken[i]) <= 2) filledSpan = true;
        }
        if (!ends) continue;
        double spare = g.spare.empty() ? 0 : g.spare[static_cast<size_t>(r)];
        // 행들의 합이 처음부터 걸친 칸의 저장 높이와 같으면 마지막 행이 나머지를 이미 갖고 있는 것이다 (n028 36쪽).
        // Rows already adding up to the cell's stored height hold that rest in the last one.
        if (filledSpan) spare = std::max(spare, g.rowY[static_cast<size_t>(r) + 1] - g.rowY[static_cast<size_t>(r)]);
        // [한글] 그 행만의 칸이 저장한 높이와 글이 들어갈 높이보다는 줄이지 않는다 (issue9353 문서: 뒤쪽 행의 글이 가려짐).
        // Never below the stored height or the text of the cells of that row alone.
        for (const model::TableCell& c : table.cells) {
            if (spare <= 0) break;
            if (c.row != r || c.rowSpan != 1 || c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
            const int32_t nCols = static_cast<int32_t>(g.colX.size()) - 1;
            const int32_t* pad = padding(table, c);
            const int32_t c0 = std::min(c.col, nCols);
            const int32_t c1 = std::min(c.col + c.colSpan, nCols);
            const double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
            const double own = std::max(static_cast<double>(c.height),
                                        textHeight(ctx, c, table.lists[static_cast<size_t>(c.listIndex)], innerW) + pad[2] + pad[3]);
            spare = std::min(spare, std::max(0.0, g.rowY[static_cast<size_t>(r) + 1] - g.rowY[static_cast<size_t>(r)] - own));
        }
        const double by = std::max(least, -spare);
        if (std::fabs(by) <= 1) continue;
        g.spare.resize(static_cast<size_t>(nRows), 0.0);
        g.spare[static_cast<size_t>(r)] = std::max(0.0, g.spare[static_cast<size_t>(r)] + by);
        for (int32_t k = r + 1; k <= nRows; k++) g.rowY[static_cast<size_t>(k)] += by;
    }
}

double TableRenderer::usedRest(RenderContext& ctx, const model::TableControl& table, double from, double end, double fill, double next) {
    // Java mapping: TableRenderer.usedRest
    const TableGeometry& g = geometry(ctx, table);
    const int32_t nRows = static_cast<int32_t>(g.rowY.size()) - 1;
    const double total = g.rowY.back();
    if (nRows <= 0 || end <= g.rowY[static_cast<size_t>(nRows) - 1] + 1 || end >= total - 1) return 0;
    // [한글] 나뉜 채 저장한 표는 첫 조각의 높이를 표 높이로 저장하므로 그 높이까지 쓴 것이다.
    // A table saved split stores its first part's height as the table height.
    const double stored = table.placement.height;
    double bottom = end + fill;
    if (from <= 0 && stored > end + 1 && stored < total - 1) bottom = std::max(bottom, stored);
    return std::max(0.0, bottom - std::max(end, next));
}

double TableRenderer::tailBottom(RenderContext& ctx, const model::TableControl& table, double from,
                                 const std::vector<double>* carry, double used) {
    // [한글] 여러 쪽으로 나뉜 마지막 행의 남은 부분 높이. 한컴은 나뉜 칸의 행 높이를 앞 쪽의 남는
    // 자리까지 더해 저장하므로, 새 쪽에서는 남은 줄이 필요한 만큼만 차지하게 줄인다.
    const TableGeometry& g = geometry(ctx, table);
    double total = g.rowY.back();
    int32_t nRows = static_cast<int32_t>(g.rowY.size()) - 1;
    int32_t nCols = static_cast<int32_t>(g.colX.size()) - 1;
    if (from <= 0 || nRows <= 0) return total;
    double rowTop = g.rowY[static_cast<size_t>(nRows - 1)];
    if (!(from > rowTop + 1 && from < total - 1)) return total;
    double bottom = from;
    for (const model::TableCell& c : table.cells) {
        int32_t r0 = std::min(c.row, nRows);
        int32_t r1 = std::min(c.row + c.rowSpan, nRows);
        if (r1 != nRows) continue;
        double top = g.rowY[static_cast<size_t>(r0)];
        if (top >= from) return total;  // a cell that starts below the cut: keep the row as stored
        // (쪽에서 나뉜 칸은 정렬과 관계없이 위에서부터 채워진다 — drawSlice 참고)
        if (c.listIndex < 0 || c.listIndex >= static_cast<int32_t>(table.lists.size())) continue;
        const int32_t* pad = padding(table, c);
        int32_t c0 = std::min(c.col, nCols);
        int32_t c1 = std::min(c.col + c.colSpan, nCols);
        double innerW = std::max(0.0, g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)] - pad[0] - pad[1]);
        double contentTop = top + pad[2];
        const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c.listIndex)];
        std::vector<std::vector<double>> tops = ParagraphRenderer::lineTops(ctx, list, innerW);
        std::vector<double> anchors = ParagraphRenderer::floatTops(ctx, list, innerW, tops);
        // [한글] 앞 조각 끝에 걸쳐 이 조각 맨 위(위 여백 아래)로 내려 그리는 줄이 있으면 그만큼 아래로
        // 밀린 위치로 잰다 (drawSlice 와 같은 규칙). 밀린 만큼 빼고 재면 마지막 줄이 잘린다.
        // Lines moved down to start this part (as drawSlice draws them) are measured where drawn.
        double shift = 0;
        // 앞 조각에서 그리지 못하고 넘어온 줄(carriedLines)이 있으면 그 줄을 맨 위로 내린다 (drawSlice 와 같음).
        const size_t ci = static_cast<size_t>(&c - table.cells.data());
        if (carry != nullptr && ci < carry->size() && (*carry)[ci] >= 0 && (*carry)[ci] < from - 0.5) shift = from + pad[2] - (*carry)[ci];
        for (size_t k = 0; k < list.size() && shift <= 0 && !startsAtLine(carry, ci, from); k++) {
            if (holdsObjectPara(list[k])) continue;
            const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
            for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
                double a = contentTop + tops[k][i];
                double b = a + segs[i].lineHeight;
                if (a < from - 0.5 && b > from + 0.5) {
                    shift = from + pad[2] - a;
                    break;
                }
            }
        }
        if (shift <= 0 && !startsAtLine(carry, ci, from)) shift = firstLineDrop(ctx, table, list, tops, innerW, contentTop, from, pad[2]);
        const double nestedDrop = nestedPartDrop(ctx, list, tops, innerW, contentTop, from, pad[2]);
        shift = std::max(0.0, shift);
        for (size_t k = 0; k < list.size(); k++) {
            const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
            for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
                double a = contentTop + tops[k][i];
                double b = a + segs[i].lineHeight;
                const bool carried = carry != nullptr && ci < carry->size() && (*carry)[ci] >= 0 && a >= (*carry)[ci] - 0.5;
                if (b > from || carried) bottom = std::max(bottom, b + shift + pad[3]);
            }
            double paraTop = contentTop + anchors[k];
            for (const ParagraphRenderer::FloatSpot& sp : ParagraphRenderer::floatSpots(ctx, list[k], paraTop, 0, innerW)) {
                if (sp.y + sp.height > from) bottom = std::max(bottom, sp.y + sp.height + std::max(nestedDrop, shift) + pad[3]);
            }
        }
    }
    return std::min(total, std::max(bottom, total - used));
}

void TableRenderer::drawSlice(RenderContext& ctx, Device& dev, const model::TableControl& table, double x, double y,
                              double sliceTop, double sliceBottom, double fill, const std::vector<double>* carry, double used) {
    const TableGeometry& g = geometry(ctx, table);
    int32_t rows = static_cast<int32_t>(g.rowY.size()) - 1;
    double total = g.rowY.back();
    sliceTop = std::max(0.0, sliceTop);
    if (sliceBottom < 0 || sliceBottom > total) sliceBottom = total;
    if (sliceBottom <= sliceTop) return;
    bool partial = sliceTop > 0 || sliceBottom < total;
    // [한글] 행 안에서 나뉜 조각은 쪽 끝(fill 만큼 아래)까지 칸을 늘려 그린다. 글은 sliceBottom 까지만 둔다.
    if (sliceBottom >= total) fill = 0;
    // [한글] 칸 속 표의 제목 행을 반복하면 조각 내용은 그 높이만큼 아래에 그린다 (nestedHeader).
    const NestedHeader nested = nestedHeader(ctx, table, sliceTop);
    y += nested.height;
    // 마지막 조각이 마지막 행 안에서 시작하면 그 행은 남은 줄 높이만큼만 그린다 (tailBottom).
    // 칸마다 쪽을 나눈 표(layout::CellPager)는 줄과 행의 자리가 이미 조각에 맞춰져 있다.
    // A table split cell by cell already has its lines and rows placed for the parts.
    const bool planned = ctx.cellPages.count(&table) != 0;
    double tail = sliceBottom >= total - 1 && sliceTop > 0 && !planned ? tailBottom(ctx, table, sliceTop, carry, used) : total;
    double shrink = total - tail;
    double dy = y - sliceTop;
    double sliceH = sliceBottom - sliceTop;
    double width = g.colX.back();
    std::vector<RenderContext::CellFloat> pageFloats;  // 칸에서 잘리지 않는 개체 (cellFloats)
    std::vector<RenderContext::CellFloat>* const outerFloats = ctx.cellFloats;
    const double borderSlack = 60;  // keep border lines on the table's outer edges visible
    if (partial) {
        double top = sliceTop > 0 ? y - nested.height : y - borderSlack;
        double bottom = sliceBottom < total ? y + sliceH + fill : y + sliceH - shrink + borderSlack;
        dev.pushClip(x - borderSlack, top, width + 2 * borderSlack, bottom - top);
    }

    std::vector<const model::TableCell*> visible;
    for (const model::TableCell& c : table.cells) {
        int32_t r0 = std::min(c.row, rows);
        int32_t r1 = std::min(c.row + c.rowSpan, rows);
        if (g.rowY[static_cast<size_t>(r1)] <= sliceTop || g.rowY[static_cast<size_t>(r0)] >= sliceBottom) continue;
        visible.push_back(&c);
    }
    auto box = [&](const model::TableCell& c, double& cx, double& cy, double& cw, double& ch) {
        int32_t c0 = std::min(c.col, static_cast<int32_t>(g.colX.size()) - 1);
        int32_t c1 = std::min(c.col + c.colSpan, static_cast<int32_t>(g.colX.size()) - 1);
        int32_t r0 = std::min(c.row, rows);
        int32_t r1 = std::min(c.row + c.rowSpan, rows);
        cx = x + g.colX[static_cast<size_t>(c0)];
        cw = g.colX[static_cast<size_t>(c1)] - g.colX[static_cast<size_t>(c0)];
        cy = dy + g.rowY[static_cast<size_t>(r0)];
        ch = g.rowY[static_cast<size_t>(r1)] - g.rowY[static_cast<size_t>(r0)];
        if (shrink > 0 && r1 == rows) ch -= shrink;
        // 조각 아래 경계에서 나뉜 칸은 쪽 끝까지 늘린다 (배경과 테두리).
        if (fill != 0 && g.rowY[static_cast<size_t>(r0)] < sliceBottom && g.rowY[static_cast<size_t>(r1)] > sliceBottom - 1) {
            ch = dy + sliceBottom + fill - cy;
        }
    };

    // [한글] 배경과 테두리를 그릴 상자: 칸 간격이 있는 표는 칸 자리보다 그만큼 안쪽이다.
    // The box to paint and to border: inside the cell's place by the table's cell spacing.
    auto inset = [](const model::TableCell& c, double& cx, double& cy, double& cw, double& ch) {
        cx += c.gap[0];
        cy += c.gap[2];
        cw = std::max(0.0, cw - c.gap[0] - c.gap[1]);
        ch = std::max(0.0, ch - c.gap[2] - c.gap[3]);
    };

    // [한글] 칸 배경의 가장자리를 화소 경계에 맞춘다. 화소 중간에서 맞닿은 두 배경은 경계 화소가 둘 다 옅게 칠해져
    // 같은 색 칸 사이에 흰 실금이 보인다.
    // Cell backgrounds end on pixel edges: two of them meeting inside a pixel both cover it only
    // in part, which shows as a pale hairline between cells of the same colour.
    auto fillCell = [&](const model::BorderFill& bf, double cx, double cy, double cw, double ch) {
        const double x0 = dev.snap(cx);
        const double x1 = dev.snap(cx + cw);
        const double y0 = dev.snap(cy);
        const double y1 = dev.snap(cy + ch);
        const bool wide = x1 > x0;  // 한 화소보다 좁은 칸은 그대로 옅게 칠한다
        const bool tall = y1 > y0;
        BorderPainter::fill(ctx, dev, bf, wide ? x0 : cx, tall ? y0 : cy, wide ? x1 - x0 : cw, tall ? y1 - y0 : ch);
    };

    // [한글] 표 자체의 배경은 칸 배경보다 먼저 표 전체(이 조각)에 칠한다. 칸에 배경이 없는 표가 뒤의 그림을 가린다.
    // The table's own background lies under those of its cells.
    if (const model::BorderFill* bf = ctx.borderFill(table.borderFillId)) {
        const double top = dy + sliceTop;
        const double bottom = sliceBottom < total ? dy + sliceBottom + fill : dy + sliceBottom - shrink;
        if (bottom > top) fillCell(*bf, x, top, width, bottom - top);
    }
    // [한글] 셀 영역 배경은 칸 배경 아래에 칠한다: 자기 배경이 있는 칸은 그 색이 보인다 (한컴 2020·2022·2024 PDF의 그리기 순서).
    // Cell zones: their backgrounds lie under those of the cells, which show over them.
    for (const model::TableControl::Zone& z : table.zones) {
        const model::BorderFill* bf = ctx.borderFill(z.borderFillId);
        if (bf == nullptr) continue;
        for (const model::TableCell* c : visible) {
            if (c->row < z.row0 || c->col < z.col0 || c->row + c->rowSpan - 1 > z.row1 ||
                c->col + c->colSpan - 1 > z.col1) {
                continue;
            }
            double cx, cy, cw, ch;
            box(*c, cx, cy, cw, ch);
            inset(*c, cx, cy, cw, ch);
            fillCell(*bf, cx, cy, cw, ch);
        }
    }
    for (const model::TableCell* c : visible) {
        const model::BorderFill* bf = ctx.borderFill(c->borderFillId);
        if (bf == nullptr) continue;
        double cx, cy, cw, ch;
        box(*c, cx, cy, cw, ch);
        inset(*c, cx, cy, cw, ch);
        fillCell(*bf, cx, cy, cw, ch);
    }
    for (const model::TableCell* c : visible) {
        if (c->listIndex < 0 || c->listIndex >= static_cast<int32_t>(table.lists.size())) continue;
        const std::vector<model::Paragraph>& list = table.lists[static_cast<size_t>(c->listIndex)];
        double cx, cy, cw, ch;
        box(*c, cx, cy, cw, ch);
        const int32_t* pad = padding(table, *c);
        double innerW = std::max(0.0, cw - pad[0] - pad[1]);
        double innerH = ch - pad[2] - pad[3];
        // [한글] 세로쓰기 칸: 칸 안 높이를 단 길이로 삼아 단을 오른쪽에서 왼쪽으로 놓는다. 세로 정렬(위·가운데·아래)은
        // 단 묶음을 칸 너비 안에서 오른쪽·가운데·왼쪽에 둔다. 쪽에서 나뉜 칸은 첫 조각에만 그린다.
        // A cell written vertically: columns as long as the cell is high, from right to left; the cell's
        // vertical alignment places them across its width.
        if (verticalCell(*c, list)) {
            const double partTop = std::max(cy, dy + sliceTop);
            const double partBottom = std::min(cy + ch, dy + sliceBottom + fill);
            if (cy < dy + sliceTop - 1) continue;
            const double length = std::max(0.0, partBottom - partTop - pad[2] - pad[3]);
            const double room = std::max(0.0, innerW - ParagraphRenderer::listHeight(ctx, list, length));
            const double moved = c->vertAlign == 1 ? room / 2 : c->vertAlign == 2 ? room : 0;
            dev.pushClip(cx, partTop, cw, partBottom - partTop);
            ParagraphRenderer::drawListVertical(ctx, dev, list, cx + cw - pad[1] - moved, partTop + pad[2], length,
                                                c->textDirection);
            dev.popClip();
            continue;
        }
        // Pictures placed above and below the text count too: a cell holding one taller than
        // the cell starts it at the top.
        double contentH = std::max(ParagraphRenderer::listHeight(ctx, list, innerW),
                                   ParagraphRenderer::floatExtent(ctx, list, innerW, true));
        double top = cy + pad[2];
        // [한글] 쪽에서 나뉜 칸(조각 경계에 걸친 칸)은 가운데·아래 정렬이어도 위에서부터 채운다.
        // 한컴은 나뉜 행 높이에 앞 쪽의 남는 자리까지 넣어 저장하므로, 정렬을 적용하면 내용이
        // 아래로 밀려 쪽 끝 줄이 잘린다.
        int32_t cr0 = std::min(c->row, rows);
        int32_t cr1 = std::min(c->row + c->rowSpan, rows);
        bool crossesCut = (sliceTop > g.rowY[static_cast<size_t>(cr0)] + 1) ||
                          (sliceBottom < g.rowY[static_cast<size_t>(cr1)] - 1);
        if (contentH < innerH && !crossesCut) {
            double offset = 0;
            // [한글] 가운데 정렬은 글 뒤·글 앞에 놓인 문단 기준 개체가 닿는 깊이(세로 오프셋 + 높이)까지를 내용으로 보고
            // 가운데에 둔다. 한컴 2024 자체 제작 시험 문서(묶음 칸 속 글 앞 사각형, 세로 오프셋 450)에서 사각형 위 끝이
            // (칸 안 높이 - 오프셋 - 사각형 높이) / 2 + 오프셋 자리에 놓였다. 줄 높이만 내용으로 보면 개체가 칸 아래로
            // 밀렸다가 아래 규칙에 막혀 칸 아래 끝에 붙는다. 개체가 칸 안 높이보다 깊이 닿으면 위에서부터 둔다.
            // A centred cell centres its content down to the bottom of objects behind or in front of
            // the text anchored to its paragraphs (offset plus height), as Hancom 2024 lays it out.
            if (c->vertAlign == 1) offset = std::max(0.0, (innerH - std::max(contentH, ParagraphRenderer::layeredExtent(ctx, list, innerW, true))) / 2);
            else if (c->vertAlign == 2) offset = innerH - contentH;
            // [한글] 글 뒤·글 앞에 놓인 문단 기준 개체가 정렬로 내린 자리에서 칸 아래를 넘으면, 넘지 않을 만큼만
            // 내린다 (칸보다 크면 위에서부터). 한컴 2024와 같이 개체가 칸 아래로 밀려 잘리지 않는다.
            // Objects behind or in front of the text are not pushed below the cell by the alignment.
            if (offset > 0) offset = std::min(offset, std::max(0.0, innerH - ParagraphRenderer::layeredExtent(ctx, list, innerW, true)));
            top += offset;
        }
        // [한글] 조각 경계에 걸친 칸은 칸마다 온전한 줄까지만 그린다. 아래 경계에 걸친 줄은 이 조각에서
        // 빼고(반쪽 줄을 남기지 않음), 다음 조각에서는 앞 조각에서 빠진 그 줄을 위 여백 아래로 내려
        // 처음부터 그린다. 한컴도 칸마다 마지막 온전한 줄에서 끊고 다음 쪽에서 그 다음 줄부터 잇는다.
        // A cell crossing a part boundary draws whole lines only: a line crossing the bottom is
        // left for the next part, which draws it from below its top padding.
        double clipTop = cy;
        double clipBottom = cy + ch;
        // [한글] 크기를 고정한 표에서 넘친 글은 칸 아래에서 자르지 않고 아래 행 위에 그대로 그린다 (m068의 한컴 2024 PDF).
        // In a table of protected size, text running over its cell is not clipped at the cell's bottom.
        if (g.keptRows && !crossesCut) clipBottom = std::max(clipBottom, top + contentH);
        // [한글] 늘린 칸 아래에는 글을 그리지 않는다. 다만 조각 아래 경계에서 끝나는 칸(나뉘지 않음)은 늘린 높이 안에서
        // 정렬한 글을 늘린 아래 끝까지 그린다: 한컴 2024는 그 칸 글을 늘린 칸 가운데에 온전히 그린다. 조각 아래에서
        // 자르면 마지막 줄이 잘리고 다음 조각에도 없어 어느 쪽에도 보이지 않는다.
        // A cell ending at the bottom of a filled part draws its text, aligned in the filled height,
        // down to the filled end; cutting it at the part bottom would lose its last line.
        // 걸친 칸은 늘린 자리에 온전히 들어가는 줄까지 그린다 (filledCellEnd).
        // A spanning cell also draws the lines that fit whole in the filled room.
        const double textBottom = fill > 0 && crossesCut
                                      ? filledCellEnd(ctx, table, static_cast<size_t>(c - table.cells.data()), sliceTop, sliceBottom, fill, nullptr)
                                      : sliceBottom;
        if (fill > 0 && crossesCut) clipBottom = std::min(clipBottom, dy + textBottom);
        // 반복 제목 행 띠(조각 맨 위) 안에는 앞 조각의 내용을 그리지 않는다.
        if (nested.height > 0 && sliceTop > g.rowY[static_cast<size_t>(cr0)] + 1) clipTop = std::max(clipTop, dy + sliceTop);
        double nestedDrop = 0;  // 칸 속 표의 나머지를 내려 그리는 양 (nestedPartDrop)
        double nestedCentre = 0;  // 나뉜 칸 속 표를 조각 가운데로 내리는 양 (nestedCentreOffset)
        if (crossesCut && !planned) {
            // (개체를 품은 문단의 줄은 개체가 줄 밖으로 나올 수 있어 전처럼 자르기 영역으로만 다룬다.)
            auto holdsObject = [](const model::Paragraph& para) {
                for (const auto& ctl : para.controls) {
                    if (ctl && model::isObjectKind(ctl->kind())) return true;
                }
                return false;
            };
            std::vector<std::vector<double>> tops = ParagraphRenderer::lineTops(ctx, list, innerW);
            double contentTop = g.rowY[static_cast<size_t>(cr0)] + pad[2];
            double shift = 0;
            // 개체를 품은 칸은 줄 사이 자르기를 하지 않는다 (개체가 줄 사이 빈 곳에 놓일 수 있음).
            bool anyObject = false;
            bool anyFloat = false;
            for (const model::Paragraph& para : list) {
                anyObject = anyObject || holdsObject(para);
                anyFloat = anyFloat || holdsFloat(para);
            }
            if (sliceTop > g.rowY[static_cast<size_t>(cr0)] + 1) {
                // [한글] 앞 조각에서 밀려 그리지 못한 줄(carriedLines)이 있으면 그 줄부터 맨 위로 내려 그린다.
                // A line the previous part did not draw (carriedLines) starts this part.
                const size_t ci = static_cast<size_t>(c - table.cells.data());
                if (carry != nullptr && ci < carry->size() && (*carry)[ci] >= 0 && (*carry)[ci] < sliceTop - 0.5) {
                    shift = sliceTop + pad[2] - (*carry)[ci];
                }
                double held = 0;  // 칸 끝에 막혀 덜 내린 양: 첫 줄이 그만큼 위에 있다 / how much less the lines moved
                const bool atLine = startsAtLine(carry, ci, sliceTop);
                for (size_t k = 0; k < list.size() && shift <= 0 && !atLine; k++) {
                    if (holdsObject(list[k])) continue;
                    const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
                    for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
                        double a = contentTop + tops[k][i];
                        double b = a + segs[i].lineHeight;
                        if (b - a >= sliceH) continue;
                        if (a < sliceTop - 0.5 && b > sliceTop + 0.5) {
                            shift = sliceTop + pad[2] - a;
                            break;
                        }
                    }
                }
                if (shift <= 0 && !atLine) {
                    shift = firstLineDrop(ctx, table, list, tops, innerW, contentTop, sliceTop, pad[2]);
                    // [한글] 이 조각에서 끝나는 칸은 마지막 줄이 칸 아래로 나가지 않는 만큼만 내린다.
                    // A cell ending in this part moves down only while its last line stays inside it.
                    const double cellEnd = g.rowY[static_cast<size_t>(cr1)];
                    if (shift > 0 && sliceBottom >= cellEnd - 1) {
                        double lastEnd = contentTop;
                        for (size_t k = 0; k < list.size(); k++) {
                            const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
                            for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) lastEnd = std::max(lastEnd, contentTop + tops[k][i] + segs[i].lineHeight);
                        }
                        const double room = std::max(0.0, cellEnd - lastEnd);
                        held = std::max(0.0, shift - room);
                        shift = std::min(shift, room);
                    }
                }
                nestedDrop = nestedPartDrop(ctx, list, tops, innerW, contentTop, sliceTop, pad[2]);
                if (nestedDrop > 0) {
                    top += nestedDrop;
                    clipTop = std::max(clipTop, dy + sliceTop + nestedDrop);
                } else if (shift > 0) {
                    top += shift;
                    clipTop = std::max(clipTop, dy + sliceTop + std::max(0.0, pad[2] - held));
                } else if (atLine) {
                    clipTop = std::max(clipTop, dy + (*carry)[ci]);
                } else {
                    // [한글] 앞 조각에서 끝난 줄(아래가 조각 위 경계 이하)의 글자 아랫부분이 이 조각 맨 위에
                    // 찍히지 않게, 그 줄과 다음 줄 사이(줄 간격 가운데)에서 자른다. 글자는 줄 높이 밖으로
                    // 조금 나올 수 있다.
                    // Glyphs of a line that ended in the previous part can reach a little below the
                    // line; clip between that line and the next one.
                    double prevBottom = -1, prevHeight = 0, nextTop = g.rowY[static_cast<size_t>(cr1)];
                    for (size_t k = 0; k < list.size(); k++) {
                        const bool objectPara = holdsObject(list[k]);
                        const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
                        for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
                            double a = contentTop + tops[k][i];
                            double b = a + segs[i].lineHeight;
                            // (개체를 품은 문단의 줄은 아래 줄로만 센다: 그 줄을 가리지 않게)
                            if (b <= sliceTop + 0.5) {
                                if (!objectPara && b > prevBottom) {
                                    prevBottom = b;
                                    prevHeight = segs[i].lineHeight;
                                }
                            } else {
                                nextTop = std::min(nextTop, a);
                            }
                        }
                    }
                    if (!anyObject && prevBottom > sliceTop - pad[3] - 1 && nextTop >= prevBottom &&
                        nextTop - prevBottom <= prevHeight + 0.5) {
                        clipTop = std::max(clipTop, dy + (prevBottom + nextTop) / 2);
                    }
                }
            }
            if (sliceBottom < g.rowY[static_cast<size_t>(cr1)] - 1) {
                // [한글] 칸이 하나뿐인 표는 줄 단위로 나뉘므로(oneCellPart) 글자처럼 놓인 개체의 줄도 다음 쪽 것이면 가린다.
                // One-cell tables split by lines, so a next-page line holding an inline object is hidden too.
                const bool byLines = table.pageBreak == 2 && table.cells.size() == 1;
                for (size_t k = 0; k < list.size(); k++) {
                    if (byLines ? holdsFloat(list[k]) : holdsObject(list[k])) continue;
                    const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
                    for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
                        double a = contentTop + std::max(0.0, shift) + tops[k][i];
                        double b = a + segs[i].lineHeight;
                        if (b - a >= sliceH) continue;
                        if (a < textBottom - 0.5 && b > textBottom + 0.5) clipBottom = std::min(clipBottom, dy + a);
                    }
                }
                // [한글] 이 조각에 들어가지 않는 첫 줄(걸친 줄이나 그 아래 줄)의 글자 윗부분이 줄 높이 위로
                // 조금 나와 조각 끝에 점처럼 찍히지 않게, 그 줄과 바로 위 줄 사이(줄 간격 가운데)에서 자른다.
                // The first line left for the next part can reach a little above its top: clip
                // between it and the line above.
                double nextTop = -1, prevBottom = -1, nextHeight = 0;
                for (size_t k = 0; k < list.size(); k++) {
                    if (holdsObject(list[k])) continue;
                    const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
                    for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
                        double a = contentTop + std::max(0.0, shift) + tops[k][i];
                        double b = a + segs[i].lineHeight;
                        if (b - a >= sliceH) continue;
                        if (b > textBottom + 0.5 && (nextTop < 0 || a < nextTop)) {
                            nextTop = a;
                            nextHeight = b - a;
                        }
                    }
                }
                if (nextTop >= 0) {
                    // (위 줄은 개체를 품은 문단의 줄도 센다: 그 줄을 가리지 않게)
                    for (size_t k = 0; k < list.size(); k++) {
                        const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
                        for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
                            double b = contentTop + std::max(0.0, shift) + tops[k][i] + segs[i].lineHeight;
                            if (b <= nextTop + 0.5) prevBottom = std::max(prevBottom, b);
                        }
                    }
                    if (!anyFloat && prevBottom >= 0 && nextTop < textBottom + 0.5 && nextTop - prevBottom <= nextHeight + 0.5) {
                        clipBottom = std::min(clipBottom, dy + (prevBottom + nextTop) / 2);
                    }
                }
            }
            // [한글] 가운데·아래 정렬 칸이 쪽에서 나뉘면, 한컴 2024는 줄을 위에서부터 조각마다 나눈 뒤 (위 규칙)
            // 조각마다 그 조각에 든 줄들을 조각 안에서 다시 정렬한다. 조각 안 칸 영역은 칸 위(앞 조각이 있으면
            // 조각 위)부터 칸 아래(뒤 조각이 있으면 쪽 끝까지 늘린 조각 아래)까지이고 위아래 여백을 뺀다.
            // A centred or bottom-aligned cell split across parts aligns the lines of each part inside
            // that part (lines are first shared out from the top as above).
            // 글자처럼 놓인 개체의 줄도 글줄과 같이 정렬한다 (n080 76쪽). 떠 있는 개체를 품은 칸은 그대로 둔다.
            // Lines holding inline objects are aligned the same way; cells with floating ones are left alone.
            // 다만 떠 있는 개체가 모두 다음 조각에서 시작하면 이 조각의 글은 정렬한다 (doc02 49쪽).
            // When all of them start in a later part, this part's lines are aligned.
            if (c->vertAlign != 0 && !floatsReach(ctx, list, tops, innerW, contentTop, -1e18, sliceBottom)) {
                // 이 조각에서 보이는 범위: 칸 자르기 영역과 조각(앞 조각 아래 ~ 이 조각 아래)의 겹침
                clipTop = std::max(clipTop, dy + sliceTop);
                clipBottom = std::min(clipBottom, dy + textBottom);
                double minA = 1e18, maxB = -1e18;
                for (size_t k = 0; k < list.size(); k++) {
                    const std::vector<model::LineSeg>& segs = ctx.lineSegs(list[k], innerW);
                    for (size_t i = 0; i < segs.size() && i < tops[k].size(); i++) {
                        double a = top + tops[k][i];
                        double b = a + segs[i].lineHeight;
                        // [한글] 칸 안 여백이 음수(−1 등)로 저장된 칸은 첫 줄 위가 칸 위보다 그만큼 위에 온다. 그 줄도 이
                        // 조각에 든 줄로 센다 (빼면 한 줄짜리 칸은 정렬하지 않고, 여러 줄 칸은 정렬 위치가 어긋난다).
                        // A cell stored with negative padding starts its first line that much above the
                        // cell top; that line still belongs to this part.
                        const double slackTop = std::max(0, -pad[2]);
                        const double slackBottom = std::max(0, -pad[3]);
                        if (a < clipTop - 0.5 - slackTop || b > clipBottom + 0.5 + slackBottom) continue;
                        // [한글] 칸의 첫 줄이 이 조각에 있으면 내용 위 끝은 첫 줄 위가 아니라 칸 내용 위(첫 줄 앞
                        // 간격 포함)로 잡는다. 나뉘지 않은 칸의 정렬(내용 높이 = 첫 줄 앞 간격부터 마지막 줄까지)과 같다.
                        // The first line of the cell counts from the content top, its leading space included,
                        // as in an unsplit cell.
                        // 앞 조각에서 이어진 칸이면 이 조각의 첫 문단 위 간격도 센다 (n029 254쪽).
                        // In a continued part the space before its first paragraph counts too.
                        const bool byLines = table.pageBreak == 2 && table.cells.size() == 1;  // 문단 위 간격 없이 시작 (firstLineDrop)
                        const double lead = i == 0 && !byLines ? leadingSpace(ctx, list[k], segs[0]) : 0;
                        minA = std::min(minA, (k == 0 && i == 0) ? top : a - lead);
                        maxB = std::max(maxB, b);
                    }
                }
                double regionTop = std::max(cy, dy + sliceTop) + pad[2];
                double regionBottom = std::min(cy + ch, dy + sliceBottom + fill) - pad[3];
                if (maxB > minA) {
                    double offset = c->vertAlign == 1 ? ((regionTop + regionBottom) - (minA + maxB)) / 2
                                                      : regionBottom - maxB;
                    if (offset > 0) {
                        top += offset;
                        clipTop += offset;
                        clipBottom = std::min(clipBottom + offset, cy + ch);
                    }
                }
            }
            if (c->vertAlign == 1 && fill > 0 && table.placement.textWrap() < 2 && sliceTop <= g.rowY[static_cast<size_t>(cr0)] + 1) {
                nestedCentre = nestedCentreOffset(ctx, list, tops, innerW, contentTop, sliceBottom, fill - pad[3]);
                top += nestedCentre;
                clipBottom = std::min(clipBottom + nestedCentre, cy + ch);
            }
        }
        if (clipBottom > clipTop) {
            dev.pushClip(cx, clipTop, cw, clipBottom - clipTop);
            ctx.cellListTop = top;
            // [한글] 쪽에서 나뉜 칸이면 칸 속 셀 나눔 표가 조각만 그리도록 조각의 위·아래 끝을 알린다 (ObjectRenderer).
            // A split cell tells the cell-split tables inside it the part's edges.
            const double winTop = ctx.sliceWinTop;
            const double winBottom = ctx.sliceWinBottom;
            const double winFill = ctx.sliceWinFill;
            const size_t fillsBefore = ctx.nestedFills.size();
            if (crossesCut) {
                const bool cutBelow = sliceBottom < g.rowY[static_cast<size_t>(cr1)] - 1;
                ctx.sliceWinTop = sliceTop > g.rowY[static_cast<size_t>(cr0)] + 1 ? dy + sliceTop + nestedDrop : -1e18;
                ctx.sliceWinBottom = cutBelow ? dy + sliceBottom + nestedCentre : 1e18;
                // 늘린 칸이면 칸 속 표가 늘어날 끝: 늘린 칸 아래 끝에서 칸 아래 안쪽 여백만큼 위.
                ctx.sliceWinFill = cutBelow && fill > 0 ? dy + sliceBottom + fill - pad[3] : 0;
            } else {
                ctx.sliceWinTop = 1;
                ctx.sliceWinBottom = 0;
                ctx.sliceWinFill = 0;
            }
            ctx.cellFloats = crossesCut ? nullptr : outerFloats != nullptr ? outerFloats : &pageFloats;
            ParagraphRenderer::drawList(ctx, dev, list, cx + pad[0], top, innerW);
            ctx.cellFloats = outerFloats;
            ctx.sliceWinTop = winTop;
            ctx.sliceWinBottom = winBottom;
            ctx.sliceWinFill = winFill;
            dev.popClip();
            // [한글] 칸 속 표의 늘어난 부분은 칸 자르기 영역(조각 끝에서 막힘) 밖이라, 조각 끝 아래 띠만 열어 다시 그린다.
            // 조각 안 내용은 이미 그렸고 늘린 띠에는 선과 배경만 있다 (글은 조각 끝까지만 그린다).
            // The stretched part of a nested table lies below the cell's clip: draw it again in that band only.
            for (size_t k = fillsBefore; k < ctx.nestedFills.size(); k++) {
                const RenderContext::NestedFill nf = ctx.nestedFills[k];
                double bandTop = dy + sliceBottom;
                dev.pushClip(cx, bandTop, cw, std::max(0.0, cy + ch - bandTop));
                drawSlice(ctx, dev, *nf.table, nf.x, nf.y, nf.sliceTop, nf.sliceBottom, nf.fill);
                dev.popClip();
            }
            ctx.nestedFills.resize(fillsBefore);
        }
    }
    // [한글] 칸 속 표의 제목 행을 조각 맨 위(내용을 내린 띠)에 다시 그린다.
    // The repeated title rows of the table inside the cell, in the band above the moved content.
    for (const NestedHeader::Title& t : nested.titles) drawSlice(ctx, dev, *t.table, x + t.x, y - t.height, 0, t.height);
    auto drawBorders = [&](const model::TableCell* c, const model::BorderFill* bf) {
        double cx, cy, cw, ch;
        box(*c, cx, cy, cw, ch);
        // [한글] 조각 아래 경계에서 나뉜 칸은 그 경계에 아래 테두리를 그어 닫는다 (한컴과 같이).
        // A cell split at the bottom of the part is closed with its bottom border there.
        int32_t cr1 = std::min(c->row + c->rowSpan, rows);
        if (sliceBottom < total && sliceBottom < g.rowY[static_cast<size_t>(cr1)] + 1 && fill != 0) ch = dy + sliceBottom + fill - cy;
        else if (sliceBottom < total && sliceBottom < g.rowY[static_cast<size_t>(cr1)] - 1) ch = dy + sliceBottom - cy;
        // [한글] 조각 위 경계에서 나뉜 칸(앞 조각에서 이어지는 칸)은 그 경계에 위 테두리를 그어 연다.
        // 한컴 2024는 행 안에서 다음 쪽으로 이어진 칸의 맨 위에 칸의 위 테두리를 다시 긋는다
        // (칸 속 표의 제목 행을 반복하는 조각은 그 띠가 맨 위라 제외).
        // A cell continued from the previous part gets its top border at the part's top.
        if (sliceTop > 0 && nested.height <= 0 && g.rowY[static_cast<size_t>(std::min(c->row, rows))] < sliceTop - 1) {
            ch -= dy + sliceTop - cy;
            cy = dy + sliceTop;
        }
        inset(*c, cx, cy, cw, ch);
        BorderPainter::borders(dev, *bf, cx, cy, cw, ch);
    };
    for (const model::TableCell* c : visible) {
        const model::BorderFill* bf = ctx.borderFill(c->borderFillId);
        if (bf != nullptr) drawBorders(c, bf);
    }
    // [한글] 셀 영역의 테두리는 영역 바깥 둘레에, 칸 테두리 위에 그린다 (안쪽 칸 경계에는 긋지 않는다).
    // Cell zones: their borders run around the zone, over the cells' own.
    for (const model::TableControl::Zone& z : table.zones) {
        const model::BorderFill* bf = ctx.borderFill(z.borderFillId);
        if (bf == nullptr) continue;
        if (bf->left.type == 0 && bf->right.type == 0 && bf->top.type == 0 && bf->bottom.type == 0) continue;
        for (const model::TableCell* c : visible) {
            const int32_t row1 = c->row + c->rowSpan - 1;
            const int32_t col1 = c->col + c->colSpan - 1;
            if (c->row < z.row0 || c->col < z.col0 || row1 > z.row1 || col1 > z.col1) continue;
            model::BorderFill edge;
            if (c->col == z.col0) edge.left = bf->left;
            if (col1 == z.col1) edge.right = bf->right;
            if (c->row == z.row0) edge.top = bf->top;
            if (row1 == z.row1) edge.bottom = bf->bottom;
            drawBorders(c, &edge);
        }
    }
    if (partial) dev.popClip();
    for (const RenderContext::CellFloat& f : pageFloats) ObjectRenderer::draw(ctx, dev, *f.control, f.x, f.y);
}

} // namespace render
} // namespace hwpimg
