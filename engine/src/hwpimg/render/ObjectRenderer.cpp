// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/render/ObjectRenderer.h"

#include "hwpimg/font/HancomMetrics.h"
#include "hwpimg/font/TextPainter.h"
#include "hwpimg/metafile/EmfPlayer.h"
#include "hwpimg/metafile/SvgPlayer.h"
#include "hwpimg/metafile/WmfPlayer.h"

#include "hwpimg/render/BorderPainter.h"
#include "hwpimg/render/EquationRenderer.h"
#include "hwpimg/render/LineLayout.h"
#include "hwpimg/render/ParagraphRenderer.h"
#include "hwpimg/render/ShapeRenderer.h"
#include "hwpimg/render/TableRenderer.h"

#include <algorithm>
#include <cmath>
#include <memory>

namespace hwpimg {
namespace render {

namespace {
// [한글] 개체(표·그림·도형·수식·글상자) 그리기. 중첩 깊이 12 제한. 크기 정보 없는 그림 자르기는 96dpi 기준.
const int32_t MAX_DEPTH = 12;
const double HWPUNIT_PER_PIXEL = 75.0;  // 96 dpi, the usual reference for picture crops
}

// [한글] 캡션이 왼쪽/위에 있을 때 개체 본체를 얼마나 옮겨야 하는지.
void ObjectRenderer::captionShift(RenderContext& ctx, const model::Control& control, double w, double& dx,
                                  double& dy) {
    dx = 0;
    dy = 0;
    const model::Caption& cap = control.caption;
    if (cap.list < 0 || cap.list >= static_cast<int32_t>(control.lists.size())) return;
    if (cap.side == 2) {
        dy = ParagraphRenderer::listHeight(ctx, control.lists[static_cast<size_t>(cap.list)], w) + cap.gap;
    } else if (cap.side == 0) {
        dx = (cap.width > 0 ? cap.width : w / 3) + cap.gap;
    }
}

// [한글] 캡션 문단 목록을 개체 위/아래(개체 너비) 또는 옆에 그린다.
void ObjectRenderer::drawCaption(RenderContext& ctx, Device& dev, const model::Control& control, double x, double y,
                                 double w, double h, bool top, bool bottom) {
    const model::Caption& cap = control.caption;
    if (cap.list < 0 || cap.list >= static_cast<int32_t>(control.lists.size())) return;
    const std::vector<model::Paragraph>& list = control.lists[static_cast<size_t>(cap.list)];
    // Captions sit outside the object's box: above or below it across its width, or beside it.
    if (cap.side == 2 || cap.side == 3) {
        if ((cap.side == 2 && !top) || (cap.side == 3 && !bottom)) return;
        double ch = ParagraphRenderer::listHeight(ctx, list, w);
        double cy = cap.side == 2 ? y - cap.gap - ch : y + h + cap.gap;
        ParagraphRenderer::drawList(ctx, dev, list, x, cy, w);
    } else {
        if (!top) return;
        double cw = cap.width > 0 ? cap.width : w / 3;
        double cx = cap.side == 0 ? x - cap.gap - cw : x + w + cap.gap;
        // [한글] 옆에 단 캡션은 개체 높이 안에서 위·가운데·아래로 정렬한다 (n041의 한컴 2024 PDF).
        // A caption beside the object is aligned within the object's height.
        const double room = std::max(0.0, h - ParagraphRenderer::listHeight(ctx, list, cw));
        const double cy = y + (cap.vertAlign == 1 ? room / 2 : cap.vertAlign == 2 ? room : 0);
        ParagraphRenderer::drawList(ctx, dev, list, cx, cy, cw);
    }
}

// [한글] 개체 하나를 (x, y) 에 그린다: 종류별로 표/그림/도형/수식/묶음으로 보내고 캡션을 그린다.
void ObjectRenderer::draw(RenderContext& ctx, Device& dev, const model::Control& control, double x, double y) {
    if (ctx.depth >= MAX_DEPTH) return;
    if (control.caption.list >= 0) {
        const model::ObjectPlacement* pl = LineLayout::placementOf(control);
        if (pl != nullptr) {
            double h = pl->height;
            if (control.kind() == model::ControlKind::Table) {
                h = TableRenderer::geometry(ctx, static_cast<const model::TableControl&>(control)).rowY.back();
            }
            drawCaption(ctx, dev, control, x, y, pl->width, h, true, true);
        }
    }
    ctx.depth++;
    switch (control.kind()) {
        case model::ControlKind::Table: {
            const auto& table = static_cast<const model::TableControl&>(control);
            // [한글] 쪽에서 나뉜 칸 속의 셀 나눔 표가 조각 위·아래 끝에 걸리면, 표를 통째로 그려 조각 끝에서 자르지 않고
            // 그 조각에 든 부분만 나눠 그린다 (TableRenderer::drawSlice). 한컴 2024는 칸 속 표의 행을 줄 사이에서
            // 나누고, 나뉜 가운데·아래 정렬 칸은 조각마다 그 안에서 다시 정렬한다. 칸 속 표 안의 표는 다시 묻지 않는다.
            // A cell-split table inside a split cell that crosses the part's edge is drawn as a slice.
            const double winTop = ctx.sliceWinTop;
            const double winBottom = ctx.sliceWinBottom;
            const double winFill = ctx.sliceWinFill;
            const double h = TableRenderer::geometry(ctx, table).rowY.back();
            ctx.sliceWinTop = 1;
            ctx.sliceWinBottom = 0;
            ctx.sliceWinFill = 0;
            // 걸린 끝에서 그 표의 칸이 가운데·아래 정렬일 때만 나눠 그린다. 위쪽 정렬 칸만 걸리면 자르는 위치가 이미
            // 줄 사이라 통째로 그려 잘라도 같다 (그 경우는 전처럼 둔다).
            // Only when a crossing cell at the edge is aligned to the middle or the bottom.
            const bool edgeTop = y < winTop - 0.5 && y + h > winTop + 0.5;
            const bool edgeBottom = y < winBottom - 0.5 && y + h > winBottom + 0.5;
            // 또 그 끝에 칸 속 표의 어느 칸의 줄도 걸치지 않아야 한다 (TableRenderer::lineCrosses).
            // 칸 바깥 줄에 맞춰 정해진 끝이 칸 속 표의 줄에 걸치면, 나눠 그릴 때 걸친 줄을 다음 조각 맨 위로 내려
            // 그 아래 행과 겹치므로 전처럼 통째로 그려 자른다.
            // The edge must also be the nested table's own cut (no line crossing it).
            auto sliceEdge = [&](double e) {
                return TableRenderer::alignedCellAt(ctx, table, e) &&
                       !TableRenderer::lineCrosses(ctx, table, e);
            };
            // [한글] 칸마다 쪽을 나눈 표의 칸 속 표는 이 조각에 정해 둔 행만 그린다 (layout::CellPager).
            // A nested table split with its cell draws the rows planned for this part.
            auto pieces = ctx.nestedParts.find(&table);
            if (pieces != ctx.nestedParts.end()) {
                const bool window = winTop < winBottom;
                for (const RenderContext::NestedPart& p : pieces->second) {
                    if (window && (y + p.y < winTop - 1 || y + p.y >= winBottom)) continue;
                    // 행 안의 빈 자리에서 끝나면 아래 선을 그 끝에 긋는다. / A piece ending in a row's empty rest is closed there.
                    TableRenderer::drawSlice(ctx, dev, table, x, y + p.y, p.from, p.to, p.to < h - 1 ? 1 : 0, p.carry.empty() ? nullptr : &p.carry);
                }
            } else if (table.pageBreak == 2 && winTop < winBottom && (edgeTop || edgeBottom) &&
                (!edgeTop || sliceEdge(winTop - y)) && (!edgeBottom || sliceEdge(winBottom - y))) {
                const double sTop = std::max(0.0, winTop - y);
                const double sBottom = std::min(h, winBottom - y);
                // [한글] 나뉜 칸이 쪽 끝까지 늘려 그려지면 한컴 2024는 칸 속 표의 나뉜 행도 늘려 그린다. 늘어난 끝은 칸
                // 속 표의 아래 바깥 여백만큼 위다 (바깥 표의 늘린 끝과 같은 규칙, TableRenderer::partFill). 칸 자르기
                // 영역 안에서는 늘린 대로 그리고(조각 끝에 아래 선을 긋지 않음), 늘어난 부분은 칸 자르기 영역 밖이라
                // 칸을 다 그린 뒤 다시 그린다 (RenderContext::nestedFills).
                // A nested slice in a filled cell is stretched down to the filled end less its bottom outer margin.
                double fill = 0;
                if (edgeBottom && sBottom < h - 1 && winFill > winBottom + 0.5) {
                    fill = std::max(0.0, winFill - winBottom - std::max(0, table.placement.outerMargin[3]));
                }
                TableRenderer::drawSlice(ctx, dev, table, x, y + sTop, sTop, sBottom, fill);
                if (fill > 0) ctx.nestedFills.push_back({&table, x, y + sTop, sTop, sBottom, fill});
            } else {
                TableRenderer::draw(ctx, dev, table, x, y);
            }
            ctx.sliceWinTop = winTop;
            ctx.sliceWinBottom = winBottom;
            ctx.sliceWinFill = winFill;
            break;
        }
        case model::ControlKind::Picture: {
            const auto& pic = static_cast<const model::PictureControl&>(control);
            drawPicture(ctx, dev, pic, x, y, pic.placement.width, pic.placement.height);
            break;
        }
        case model::ControlKind::Shape: {
            const auto* g = dynamic_cast<const model::GenericControl*>(&control);
            if (g == nullptr) break;
            double m[6];
            double sx = 0, sy = 0;
            if (g->children.empty()) ShapeRenderer::shadowOrigin(g->geometry, g->placement.width, g->placement.height, sx, sy);
            ShapeRenderer::topMatrix(g->geometry, x + sx, y + sy, g->placement.width, g->placement.height, m);
            drawShape(ctx, dev, *g, m, x + sx, y + sy);
            break;
        }
        case model::ControlKind::Equation:
            EquationRenderer::draw(ctx, dev, static_cast<const model::EquationControl&>(control), x, y);
            break;
        default:
            break;
    }
    ctx.depth--;
}

namespace {
/// 글맵시: 줄마다 상자 높이를 나눠 갖고, 글자를 상자 너비에 맞게 가로로 늘린다.
/// 색은 채우기 색 (없으면 선 색, 그것도 없으면 검정).
void drawTextArt(RenderContext& ctx, Device& dev, const model::GenericControl& g, const double* box) {
    std::vector<std::u16string> lines(1);
    for (char16_t ch : g.textArt) {
        if (ch == u'\n') lines.emplace_back();
        else lines.back().push_back(ch);
    }
    if (box[2] <= 0 || box[3] <= 0) return;
    double spacing = std::max(100, std::min(400, g.textArtLineSpacing)) / 100.0;
    double n = static_cast<double>(lines.size());
    // n 줄 + (n-1) 줄 간격 여백이 상자 높이를 채운다.
    double size = box[3] / (n + (n - 1) * (spacing - 1));
    CharStyle st;
    st.fonts = ctx.fonts().resolve(g.textArtFont, g.textArtBold, false);
    st.metrics = font::HancomMetrics::find(g.textArtFont);
    st.size = size;
    const model::BorderFill& f = g.geometry.fill;
    int32_t color = (f.fillType & 1) != 0 && f.backgroundColor != -1 ? f.backgroundColor
                    : g.geometry.lineType != 0 ? g.geometry.lineColor : 0;
    st.color = RenderContext::colorRef(color);
    if ((st.color >> 24) == 0) st.color = raster::Bitmap::argb(255, 0, 0, 0);
    double widest = 0;
    std::vector<double> widths;
    for (const std::u16string& line : lines) {
        double w = 0;
        for (size_t k = 0; k < line.size();) {
            int32_t units = 1;
            int32_t cp = font::TextPainter::codePointAt(line, k, units);
            w += LineLayout::advance(st, cp, size);
            k += static_cast<size_t>(units);
        }
        widths.push_back(w);
        widest = std::max(widest, w);
    }
    if (widest <= 0) return;
    double scale = box[2] / widest;  // 가장 긴 줄이 상자 너비를 채운다
    for (size_t i = 0; i < lines.size(); i++) {
        double w = widths[i] * scale;
        double x = box[0] + (g.textArtAlign == 0 ? 0 : g.textArtAlign == 2 ? box[2] - w : (box[2] - w) / 2);
        double base = box[1] + static_cast<double>(i) * size * spacing + size * 0.86;
        for (size_t k = 0; k < lines[i].size();) {
            int32_t units = 1;
            int32_t cp = font::TextPainter::codePointAt(lines[i], k, units);
            double adv = LineLayout::advance(st, cp, size) * scale;
            dev.drawChar(*st.fonts, cp, x, base, size, scale, st.color, adv);
            x += adv;
            k += static_cast<size_t>(units);
        }
    }
}
} // namespace

// [한글] 그리기 개체: 묶음은 자식마다 행렬을 곱해 재귀, 글상자는 도형 뒤 안쪽 여백 안에 문단 목록, 글맵시도 처리.
void ObjectRenderer::drawShape(RenderContext& ctx, Device& dev, const model::GenericControl& g, const double* m,
                               double groupX, double groupY) {
    ShapeRenderer::draw(ctx, dev, g.geometry, m);
    double box[4];
    ShapeRenderer::bounds(g.geometry, m, box);
    if (g.geometry.originalWidth <= 0 && g.hasPlacement) {
        box[2] = g.placement.width;
        box[3] = g.placement.height;
    }
    if (!g.textArt.empty()) drawTextArt(ctx, dev, g, box);
    for (size_t li = 0; li < g.lists.size(); li++) {
        if (static_cast<int32_t>(li) == g.caption.list) continue;  // drawn outside the box
        const std::vector<model::Paragraph>& list = g.lists[li];
        double inner = std::max(0.0, box[2] - g.textMargin[0] - g.textMargin[1]);
        double top = box[1] + g.textMargin[2];
        // [한글] 세로쓰기 글상자: 단을 오른쪽에서 왼쪽으로 놓고 글자를 위에서 아래로 쌓는다.
        // A text box written vertically: columns from right to left, characters top to bottom.
        if (g.textDirection != 0) {
            const double length = std::max(0.0, box[3] - g.textMargin[2] - g.textMargin[3]);
            // [한글] 세로 정렬(위·가운데·아래)은 단 묶음을 상자 너비 안에서 오른쪽·가운데·왼쪽에 둔다 (한컴).
            // The vertical alignment places the columns across the width of the box.
            const double room = std::max(0.0, inner - ParagraphRenderer::listHeight(ctx, list, length));
            const double moved = g.textVertAlign == 1 ? room / 2 : g.textVertAlign == 2 ? room : 0;
            ParagraphRenderer::drawListVertical(ctx, dev, list, box[0] + box[2] - g.textMargin[1] - moved, top, length,
                                                g.textDirection);
            continue;
        }
        if (g.textVertAlign != 0) {
            double innerH = box[3] - g.textMargin[2] - g.textMargin[3];
            // [한글] 글상자 안에서 위아래로 글을 밀어내는 개체(표 등)도 내용의 높이에 넣는다. 한컴은 그 개체까지 들어가게 글상자를
            // 키워 저장하므로, 글만 세면 글이 아래로 밀린다.
            // Objects that push the text of the box up and down count as content: Hancom grows the box to hold them.
            double room = innerH - std::max(ParagraphRenderer::listHeight(ctx, list, inner), ParagraphRenderer::flowingExtent(ctx, list, inner));
            if (room > 0) {
                double offset = g.textVertAlign == 1 ? room / 2 : room;
                // [한글] 글 뒤·글 앞에 놓인 문단 기준 개체(글상자 안의 표 등)가 정렬로 내린 자리에서 글상자 아래를
                // 넘으면, 넘지 않을 만큼만 내린다 (칸과 같은 규칙, TableRenderer::drawSlice).
                // Objects behind or in front of the text are not pushed below the box by the alignment.
                offset = std::min(offset, std::max(0.0, innerH - ParagraphRenderer::layeredExtent(ctx, list, inner)));
                top += offset;
            }
        }
        // [한글] 글상자 안 개체도 칸처럼 글 영역 위 끝보다 위로 나가지 않는다 (한컴 2024).
        // Objects in a text box stay below the top of its text, as in a cell.
        ctx.cellListTop = top;
        ParagraphRenderer::drawList(ctx, dev, list, box[0] + g.textMargin[0], top, inner);
    }
    // Members of a group: their matrices place them in the top-level group's box.
    for (const auto& child : g.children) {
        if (ctx.depth >= MAX_DEPTH) break;
        ctx.depth++;
        if (child->kind() == model::ControlKind::Picture) {
            const auto& pic = static_cast<const model::PictureControl&>(*child);
            double cm[6];
            if (pic.geometry.inGroup) {
                ShapeRenderer::groupMatrix(pic.geometry, groupX, groupY, cm);
            } else {
                ShapeRenderer::boxMatrix(pic.geometry, groupX + pic.placement.horzOffset,
                                         groupY + pic.placement.vertOffset, pic.placement.width,
                                         pic.placement.height, cm);
            }
            double pb[4];
            ShapeRenderer::bounds(pic.geometry, cm, pb);
            if (pic.geometry.originalWidth <= 0) {
                pb[0] = groupX;
                pb[1] = groupY;
                pb[2] = g.placement.width;
                pb[3] = g.placement.height;
            }
            drawPicture(ctx, dev, pic, pb[0], pb[1], pb[2], pb[3]);
        } else if (const auto* member = dynamic_cast<const model::GenericControl*>(child.get())) {
            double cm[6];
            if (member->geometry.inGroup) {
                ShapeRenderer::groupMatrix(member->geometry, groupX, groupY, cm);
            } else {
                ShapeRenderer::boxMatrix(member->geometry, groupX + member->placement.horzOffset,
                                         groupY + member->placement.vertOffset, member->placement.width,
                                         member->placement.height, cm);
            }
            drawShape(ctx, dev, *member, cm, groupX, groupY);
        } else {
            draw(ctx, dev, *child, groupX, groupY);
        }
        ctx.depth--;
    }
}

// [한글] 떠 있는 개체의 실제 위치: 가로 기준(용지/쪽/단/문단)과 세로 기준(용지/쪽/문단)에 정렬(왼쪽/가운데/오른쪽 등)과 오프셋을 더한다.
// 문단 기준 세로 위치는 문단 위 + 오프셋 + 위쪽 바깥 여백.
void ObjectRenderer::floatPosition(const RenderContext& ctx, const model::ObjectPlacement& pl, double paraTop,
                                   double areaX, double areaWidth, double& x, double& y, double paraLeft,
                                   double paraRight) {
    double w = pl.width;
    double h = pl.height;
    // Horizontal reference: 0 paper, 1 page (body), 2 column, 3 paragraph.
    double refX = areaX;
    double refW = areaWidth;
    bool flow = false;
    switch (pl.horzRelTo()) {
        case 0:
            refX = 0;
            refW = ctx.paperWidth;
            break;
        case 1:
            refX = ctx.bodyX;
            refW = ctx.bodyWidth;
            break;
        case 3:
            // [한글] 문단 기준 가로 위치는 문단의 왼쪽·오른쪽 여백 안쪽에서 잰다 (한컴 2024: 왼쪽 여백 23.3pt 문단의
            // 표가 단 왼쪽보다 23.3pt 오른쪽에 놓인다). The paragraph's margins narrow the reference.
            refX = areaX + paraLeft;
            refW = areaWidth - paraLeft - paraRight;
            flow = true;
            break;
        default:
            flow = true;
            break;
    }
    int32_t ha = pl.horzAlign();
    if (ha == 1) x = refX + (refW - w) / 2 + pl.horzOffset;
    // [한글] 단·문단 기준(flow)으로 오른쪽에 맞춘 개체는 왼쪽 맞춤이 왼쪽 바깥 여백만큼 들어가는 것처럼 오른쪽 바깥
    // 여백만큼 안쪽(왼쪽)에 놓인다 (한컴 2024: 단 기준 오른쪽 맞춤 글 앞 표, 바깥 여백 140 이 1.4pt 왼쪽).
    // A right-aligned object relative to the column or paragraph stays its right outer margin inside,
    // as a left-aligned one does with its left margin.
    else if (ha == 2 || ha == 4) x = refX + refW - w - pl.horzOffset - (flow ? pl.outerMargin[1] : 0);
    else x = refX + pl.horzOffset + (flow ? pl.outerMargin[0] : 0);

    // Vertical reference: 0 paper, 1 page (body), 2 paragraph.
    int32_t va = pl.vertAlign();
    if (pl.vertRelTo() == 2) {
        y = paraTop + pl.vertOffset + pl.outerMargin[2];
        return;
    }
    double refY = pl.vertRelTo() == 0 ? 0 : ctx.bodyY;
    double refH = pl.vertRelTo() == 0 ? ctx.paperHeight : ctx.bodyHeight;
    if (va == 1) y = refY + (refH - h) / 2 + pl.vertOffset;
    else if (va == 2 || va == 4) y = refY + refH - h - pl.vertOffset;
    else y = refY + pl.vertOffset;
}

// [한글] WMF/EMF 그림, 또는 미리보기가 없는 차트(OLE 차트, HWPX 의 OOXML 차트)를 데이터로 그린 WMF 를 그린다.
void ObjectRenderer::drawMetafile(RenderContext& ctx, Device& dev, const model::PictureControl& pic, double x,
                                  double y, double w, double h) {
    std::shared_ptr<const std::vector<uint8_t>> mf = ctx.metafile(pic.binDataId);
    // 미리보기가 없는 옛 차트: 저장된 데이터로 차트를 그린다.
    if (!mf) mf = pic.chartXml ? ctx.ooxmlChart(pic.chartXml, w, h) : ctx.chart(pic.binDataId, w, h);
    if (!mf) return;
    double fx = x, fy = y, fw = w, fh = h;
    bool cropped = pic.cropRight > pic.cropLeft && pic.cropBottom > pic.cropTop && pic.originalWidth > 0
        && pic.originalHeight > 0;
    if (cropped) {
        // Draw the whole picture so that the visible part lands in the box.
        double kx = w / (pic.cropRight - pic.cropLeft);
        double ky = h / (pic.cropBottom - pic.cropTop);
        fx = x - pic.cropLeft * kx;
        fy = y - pic.cropTop * ky;
        fw = pic.originalWidth * kx;
        fh = pic.originalHeight * ky;
    }
    dev.pushClip(x, y, w, h);
    if (metafile::EmfPlayer::isEmf(*mf)) metafile::EmfPlayer::play(ctx, dev, *mf, fx, fy, fw, fh);
    else if (metafile::SvgPlayer::isSvg(*mf)) metafile::SvgPlayer::play(dev, *mf, fx, fy, fw, fh);
    else metafile::WmfPlayer::play(ctx, dev, *mf, fx, fy, fw, fh);
    dev.popClip();
    drawPictureBorder(dev, pic, x, y, w, h);
}

// [한글] 그림 테두리 선.
void ObjectRenderer::drawPictureBorder(Device& dev, const model::PictureControl& pic, double x, double y, double w,
                                       double h) {
    const model::ShapeGeometry& g = pic.geometry;
    if (g.lineType > 0 && g.lineColor != -1) {
        double lw = g.lineWidth > 0 ? g.lineWidth : 28.0;
        int32_t color = RenderContext::colorRef(g.lineColor);
        dev.drawLine(x, y, x + w, y, lw, color, g.lineType);
        dev.drawLine(x, y + h, x + w, y + h, lw, color, g.lineType);
        dev.drawLine(x, y, x, y + h, lw, color, g.lineType);
        dev.drawLine(x + w, y, x + w, y + h, lw, color, g.lineType);
    }
}

// [한글] 그림: 자르기(crop)를 반영해 보이는 부분이 상자에 오도록 그림 전체를 그리고 자르기 영역을 건다. 밝기·대비·효과, 테두리도 반영.
void ObjectRenderer::drawPicture(RenderContext& ctx, Device& dev, const model::PictureControl& pic, double x,
                                 double y, double w, double h) {
    if (w <= 0 || h <= 0) return;
    std::shared_ptr<const raster::Bitmap> img = ctx.image(pic.binDataId);
    if (!img) {
        drawMetafile(ctx, dev, pic, x, y, w, h);
        return;
    }
    if (pic.brightness != 0 || pic.contrast != 0 || pic.effect != 0) {
        // Washed-out watermark, grey scale ...: adjust a copy of the image.
        img = std::make_shared<const raster::Bitmap>(
            BorderPainter::adjust(*img, pic.brightness, pic.contrast, pic.effect));
    }
    double iw = img->width();
    double ih = img->height();
    double sx = 0, sy = 0, sw = iw, sh = ih;
    bool cropped = pic.cropRight > pic.cropLeft && pic.cropBottom > pic.cropTop;
    if (cropped) {
        // Crop coordinates are HWPUNIT of the original image size.
        double refW = pic.originalWidth > 0 ? pic.originalWidth : std::max(iw * HWPUNIT_PER_PIXEL, 1.0 * pic.cropRight);
        double refH = pic.originalHeight > 0 ? pic.originalHeight
                                             : std::max(ih * HWPUNIT_PER_PIXEL, 1.0 * pic.cropBottom);
        sx = pic.cropLeft * iw / refW;
        sy = pic.cropTop * ih / refH;
        sw = (pic.cropRight - pic.cropLeft) * iw / refW;
        sh = (pic.cropBottom - pic.cropTop) * ih / refH;
        sx = std::max(0.0, std::min(sx, iw - 1));
        sy = std::max(0.0, std::min(sy, ih - 1));
        sw = std::max(1.0, std::min(sw, iw - sx));
        sh = std::max(1.0, std::min(sh, ih - sy));
    }
    // A picture turned a quarter turn (e.g. a camera photo stored on its side): the part shown
    // is turned before it fills the box.
    const double* m = pic.geometry.matrix;
    bool quarter = std::abs(m[0]) < 1e-9 && std::abs(m[4]) < 1e-9 && std::abs(m[1]) > 1e-9 && std::abs(m[3]) > 1e-9;
    if (quarter) {
        int32_t x0 = static_cast<int32_t>(sx);
        int32_t y0 = static_cast<int32_t>(sy);
        int32_t cw = std::max(1, std::min(static_cast<int32_t>(sw), img->width() - x0));
        int32_t ch = std::max(1, std::min(static_cast<int32_t>(sh), img->height() - y0));
        raster::Bitmap turned(ch, cw, 0);
        bool clockwise = m[1] < 0;  // the top of the picture goes to the right
        for (int32_t yy = 0; yy < ch; yy++) {
            for (int32_t xx = 0; xx < cw; xx++) {
                int32_t v = img->get(x0 + xx, y0 + yy);
                if (clockwise) turned.set(ch - 1 - yy, xx, v);
                else turned.set(yy, cw - 1 - xx, v);
            }
        }
        dev.drawImage(turned, 0, 0, ch, cw, x, y, w, h);
        drawPictureBorder(dev, pic, x, y, w, h);
        return;
    }
    dev.drawImage(*img, sx, sy, sw, sh, x, y, w, h);
    if (pic.video) drawPlayMark(dev, x, y, w, h);
    drawPictureBorder(dev, pic, x, y, w, h);
}

// [한글] 동영상 재생 표시: 가운데에 흰 고리와 흰 삼각형 (한컴 2024 PDF에서 잰 크기, 한 변 50pt).
void ObjectRenderer::drawPlayMark(Device& dev, double x, double y, double w, double h) {
    double side = std::min(5020.0, 0.9 * std::min(w, h));
    if (side <= 0) return;
    double cx = x + w / 2, cy = y + h / 2;
    const int32_t white = static_cast<int32_t>(0xFFFFFFFFu);
    raster::Path ring;
    const double k = 0.5522847498;
    auto circle = [&](double r, bool reverse) {
        double s = reverse ? -1 : 1;
        ring.moveTo(cx + r, cy);
        ring.cubicTo(cx + r, cy + s * k * r, cx + k * r, cy + s * r, cx, cy + s * r);
        ring.cubicTo(cx - k * r, cy + s * r, cx - r, cy + s * k * r, cx - r, cy);
        ring.cubicTo(cx - r, cy - s * k * r, cx - k * r, cy - s * r, cx, cy - s * r);
        ring.cubicTo(cx + k * r, cy - s * r, cx + r, cy - s * k * r, cx + r, cy);
        ring.close();
    };
    circle(0.44 * side, false);
    circle(0.39 * side, true);
    dev.fillPath(ring, white);
    raster::Path tri;
    tri.moveTo(cx - 0.17 * side, cy - 0.24 * side);
    tri.lineTo(cx + 0.22 * side, cy);
    tri.lineTo(cx - 0.17 * side, cy + 0.24 * side);
    tri.close();
    dev.fillPath(tri, white);
}

} // namespace render
} // namespace hwpimg
