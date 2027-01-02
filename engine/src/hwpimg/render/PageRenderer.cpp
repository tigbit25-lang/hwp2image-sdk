// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/render/PageRenderer.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/render/BorderPainter.h"
#include "hwpimg/render/Device.h"
#include "hwpimg/render/LineLayout.h"
#include "hwpimg/render/ObjectRenderer.h"
#include "hwpimg/render/ParagraphRenderer.h"
#include "hwpimg/render/TableRenderer.h"

#include <algorithm>
#include <cmath>

namespace hwpimg {
namespace render {

namespace {
// [한글] 쪽 하나를 그린다 (쪽 배치 결과 PageLayout 을 받아 장치에 그림).
const double HWPUNIT_PER_INCH = 7200.0;

// [한글] 머리말·꼬리말은 본문 폭이 다른 구역(가로 용지 등)에서도 이어 쓰인다. 저장된 줄은 처음 만든 구역의 폭이므로, 폭이 다르면
// 한 줄짜리 문단의 줄 폭을 이 쪽에 맞춘다 (n029 문서의 가로 쪽: 한컴 2024는 오른쪽 정렬 머리말을 이 쪽 본문 오른쪽 끝에 둠).
// 글이 옆으로 흐르는 개체가 있는 문단과 여러 줄 문단은 저장된 대로 둔다.
// A header or footer is also used by later sections of another body width (landscape pages): lines stored for the
// first section's width take this page's width when the paragraph has a single line.
const std::vector<model::Paragraph>& marginList(RenderContext& ctx, const model::Control& c, double width) {
    const std::vector<model::Paragraph>& list = c.lists[0];
    auto lineWidth = [&](const model::Paragraph& para) {
        const model::ParaShape& ps = ctx.paraShape(para.paraShapeId);
        return width - ps.leftMargin - ps.rightMargin;
    };
    auto stale = [&](const model::Paragraph& para) {
        if (para.lineSegs.size() != 1 || para.lineSegs[0].segmentWidth <= 0) return false;
        for (const auto& ctl : para.controls) {
            const model::ObjectPlacement* pl = LineLayout::placementOf(*ctl);
            if (pl != nullptr && !pl->treatAsChar() && pl->textWrap() == 0) return false;
        }
        return std::fabs(para.lineSegs[0].segmentWidth - lineWidth(para)) > 300;
    };
    if (std::none_of(list.begin(), list.end(), stale)) return list;
    auto made = ctx.marginLists.emplace(std::make_pair(&c, static_cast<int32_t>(width)), std::vector<model::Paragraph>());
    std::vector<model::Paragraph>& fitted = made.first->second;
    if (made.second) {
        fitted = list;
        for (model::Paragraph& para : fitted) {
            if (stale(para)) para.lineSegs[0].segmentWidth = static_cast<int32_t>(lineWidth(para));
        }
    }
    return fitted;
}

// [한글] 머리말·꼬리말 영역 안 세로 정렬(가운데·아래)로 내용을 내리는 양. 내용이 영역보다 크면 내리지 않는다.
// How far the header/footer content is lowered by its vertical alignment in the area.
double areaOffset(RenderContext& ctx, const model::Control& c, double areaHeight, double width) {
    if (c.lists.empty()) return 0;
    const auto* g = dynamic_cast<const model::GenericControl*>(&c);
    if (g == nullptr || g->textVertAlign == 0) return 0;
    // [한글] 문단 기준으로 놓인 어울림·위아래 배치 개체(로고 그림, 표)도 내용 높이에 든다. 영역 위로 올라간 만큼은
    // 영역 맨 위에 놓인 것으로 센다 (한컴 2024 PDF의 꼬리말 로고 자리).
    // Objects the text goes around or above and below count in the height too, from the area's top at least.
    double room = areaHeight - std::max(ParagraphRenderer::listHeight(ctx, c.lists[0], width),
                                        ParagraphRenderer::flowingExtent(ctx, c.lists[0], width));
    if (room <= 0) return 0;
    double offset = g->textVertAlign == 1 ? room / 2 : room;
    // [한글] 글 앞·글 뒤에 놓인 문단 기준 개체(로고 그림 등)가 정렬로 내린 자리에서 영역 아래를 넘으면, 넘지 않을
    // 만큼만 내린다 (칸·글상자와 같은 규칙, TableRenderer::drawSlice).
    // Objects in front of or behind the text are not pushed below the area by the alignment.
    return std::min(offset, std::max(0.0, areaHeight - ParagraphRenderer::layeredExtent(ctx, c.lists[0], width)));
}

// [한글] 배치된 개체 블록 하나(표·그림·도형 등)를 그린다. 잘린 부분(쪽 나눔)만 그릴 때는 자르기 영역을 건다.
void drawBlock(RenderContext& ctx, Device& dev, const layout::PageLayout::Block& b, double limit) {
    if (b.control->kind() == model::ControlKind::Table) {
        const auto& table = static_cast<const model::TableControl&>(*b.control);
        // [한글] 셀 단위로 나뉘는 표(pageBreak 2)가 행 안에서 끊겨 다음 쪽으로 이어지면, 한컴 2024는 이 조각의
        // 나뉜 행을 쪽 끝(본문 아래)까지 늘려 그린다 (글은 넘어가는 줄 앞까지만). 늘릴 만큼(fill)을 구한다.
        // A part of a table split inside a row is drawn down to the bottom of the body, as Hancom does.
        double end = b.y + b.headerHeight + b.sliceBottom - std::max(0.0, b.sliceTop);
        double fill = TableRenderer::partFill(ctx, table, b.sliceBottom, end, limit);
        fill = TableRenderer::drawnFill(ctx, table, std::max(0.0, b.sliceTop), b.sliceBottom, fill, &b.carry);
        // [한글] 칸 속 표의 반복 제목 행(nestedHeader)은 drawSlice 가 조각 맨 위에 그린다.
        double own = b.headerHeight - b.nestedHeader;
        if (own > 0) {
            TableRenderer::drawSlice(ctx, dev, table, b.x, b.y, 0, own);
            TableRenderer::drawSlice(ctx, dev, table, b.x, b.y + own, b.sliceTop, b.sliceBottom, fill, &b.carry, b.used);
        } else {
            TableRenderer::drawSlice(ctx, dev, table, b.x, b.y, b.sliceTop, b.sliceBottom, fill, &b.carry, b.used);
        }
        if (table.caption.list >= 0) {
            double full = TableRenderer::geometry(ctx, table).rowY.back();
            double top = std::max(0.0, b.sliceTop);
            double bottom = b.sliceBottom >= 0 ? b.sliceBottom : full;
            bool last = bottom >= full - 1;
            if (last && top > 0) bottom = std::min(bottom, TableRenderer::tailBottom(ctx, table, top, &b.carry, b.used));
            ObjectRenderer::drawCaption(ctx, dev, table, b.x, b.y, table.placement.width, bottom - top,
                                        top <= 0, last);
        }
    } else {
        ObjectRenderer::draw(ctx, dev, *b.control, b.x, b.y);
    }
}

// [한글] 지정한 층의 블록을 그린다. 층: 2 글 뒤, 0 본문과 같은 층, 3 글 앞.
void drawBlocks(RenderContext& ctx, Device& dev, const layout::PageLayout& page, int32_t layer) {
    std::vector<const layout::PageLayout::Block*> blocks;
    for (const layout::PageLayout::Block& b : page.blocks) {
        if (b.layer == layer) blocks.push_back(&b);
    }
    std::stable_sort(blocks.begin(), blocks.end(),
                     [](const layout::PageLayout::Block* a, const layout::PageLayout::Block* b) {
                         return a->zOrder < b->zOrder;
                     });
    // 각주가 있는 쪽은 본문 아래 한계가 각주에 따라 달라지므로 나뉜 표 조각을 늘리지 않는다.
    double limit = page.notes.empty() ? page.bodyY + page.bodyHeight : 0;
    for (const layout::PageLayout::Block* b : blocks) drawBlock(ctx, dev, *b, limit);
}

/// The section's page border and background, around the body or inside the paper edge.
// [한글] 구역의 쪽 테두리와 배경 (본문 기준 또는 종이 기준, 여백 반영).
void drawPageBorder(RenderContext& ctx, Device& dev, const layout::PageLayout& page) {
    const std::vector<model::Section>& sections = ctx.document().sections;
    if (page.sectionIndex < 0 || page.sectionIndex >= static_cast<int32_t>(sections.size())) return;
    if ((page.hideFlags & 24) == 24) return;  // border and background hidden on this page
    const model::PageBorder& pb = sections[static_cast<size_t>(page.sectionIndex)].pageBorder;
    const model::BorderFill* bf = ctx.borderFill(pb.borderFillId);
    if (bf == nullptr) return;
    const model::PageDef& pd = page.pageDef;
    double x, y, w, h;
    if (pb.paper) {
        x = pb.offset[0];
        y = pb.offset[2];
        w = pd.paperWidth() - pb.offset[0] - pb.offset[1];
        h = pd.paperHeight() - pb.offset[2] - pb.offset[3];
    } else {
        double top = pb.headerInside ? pd.marginTop : page.bodyY;
        double bottom = pb.footerInside ? pd.paperHeight() - pd.marginBottom : page.bodyY + page.bodyHeight;
        x = page.bodyX - pb.offset[0];
        y = top - pb.offset[2];
        w = page.bodyWidth + pb.offset[0] + pb.offset[1];
        h = bottom - top + pb.offset[2] + pb.offset[3];
    }
    if (w <= 0 || h <= 0) return;
    // [한글] 배경은 채울 영역(종이 전체, 쪽 본문, 테두리 안)에, 테두리 선은 테두리 자리에 그린다.
    // The background fills its area (paper, body or the border box); the lines go on the border.
    if ((page.hideFlags & 16) == 0) {
        if (pb.fillArea == 0) BorderPainter::fill(ctx, dev, *bf, 0, 0, pd.paperWidth(), pd.paperHeight());
        else if (pb.fillArea == 1) BorderPainter::fill(ctx, dev, *bf, page.bodyX, page.bodyY, page.bodyWidth, page.bodyHeight);
        else BorderPainter::fill(ctx, dev, *bf, x, y, w, h);
    }
    if ((page.hideFlags & 8) == 0) BorderPainter::borders(dev, *bf, x, y, w, h);
}

/// Paragraph borders and backgrounds: one box around each run of lines on the page whose
/// paragraphs share a border fill, from the paragraph margins to the bottom of the last line.
// [한글] 문단 테두리/배경: 같은 테두리를 쓰는 연속된 줄 묶음마다 상자 하나 (다단·되돌아감에서 끊음).
void drawParagraphBorders(RenderContext& ctx, Device& dev, const layout::PageLayout& page) {
    const std::vector<layout::PageLayout::Line>& lines = page.lines;
    size_t i = 0;
    while (i < lines.size()) {
        const layout::PageLayout::Line& first = lines[i];
        const model::ParaShape& ps = ctx.paraShape(first.para->paraShapeId);
        const model::BorderFill* bf = first.noteNumber == 0 ? ctx.borderFill(ps.borderFillId) : nullptr;
        size_t j = i + 1;
        if (bf == nullptr || (bf->fillType == 0 && bf->left.type == 0 && bf->right.type == 0 && bf->top.type == 0 &&
                              bf->bottom.type == 0)) {
            i = j;
            continue;
        }
        double bottom = 0;
        for (size_t k = i; k < lines.size(); k++) {
            const layout::PageLayout::Line& l = lines[k];
            if (l.x != first.x || l.noteNumber != 0) break;
            // [한글] 테두리 번호가 달라도 보기에 같은 테두리(선·배경이 같음)면 한컴 2024처럼 한 상자로 잇는다.
            // Paragraphs whose border fills look the same share one box, as in Hancom 2024.
            int32_t id = ctx.paraShape(l.para->paraShapeId).borderFillId;
            if (id != ps.borderFillId) {
                const model::BorderFill* other = ctx.borderFill(id);
                if (other == nullptr || !BorderPainter::sameLook(*bf, *other)) break;
            }
            if (k > i && l.y + 1 < lines[k - 1].y) break;  // next column or a jump back
            const std::vector<model::LineSeg>& segs = ctx.lineSegs(*l.para, l.width);
            if (l.seg >= 0 && l.seg < static_cast<int32_t>(segs.size())) {
                bottom = std::max(bottom, l.y + segs[static_cast<size_t>(l.seg)].lineHeight);
            }
            j = k + 1;
        }
        double x = first.x + ps.leftMargin - ps.borderSpacing[0];
        double w = first.width - ps.leftMargin - ps.rightMargin + ps.borderSpacing[0] + ps.borderSpacing[1];
        double y = first.y - ps.borderSpacing[2];
        double h = bottom - first.y + ps.borderSpacing[2] + ps.borderSpacing[3];
        if (w > 0 && h > 0) {
            BorderPainter::fill(ctx, dev, *bf, x, y, w, h);
            BorderPainter::borders(dev, *bf, x, y, w, h);
        }
        i = j;
    }
}

// [한글] 아래쪽 번호의 기준선을 꼬리말 영역 아래 끝에서 글자 크기의 이 비율만큼 올린다 (한컴 PDF에서 잼).
const double PAGE_NUMBER_DESCENT = 0.16;
// [한글] 위쪽 번호의 기준선은 머리말 영역 위 끝에서 글자 크기의 이 비율만큼 아래다.
const double PAGE_NUMBER_ASCENT = 0.85;

// [한글] 구역의 쪽 번호 위치 설정(위/아래, 왼쪽/가운데/오른쪽, 안쪽/바깥쪽)에 따라 쪽 번호를 그린다.
// [한글] 번호의 글꼴과 크기는 한컴처럼 "쪽 번호"(Page Number) 스타일을 따르고, 그런 스타일이 없으면 첫 스타일(바탕글)을
// 따른다 (한컴 2024 PDF에서 잼).
// The number takes the font and size of the "Page Number" style, or of the first style without one.
int32_t pageNumberCharShape(const model::DocInfo& info) {
    for (const model::Style& s : info.styles) {
        if (s.name == u"쪽 번호" || s.englishName == u"Page Number") return s.charShapeId;
    }
    return info.styles.empty() ? 0 : info.styles[0].charShapeId;
}

void drawPageNumber(RenderContext& ctx, Device& dev, const layout::PageLayout& page) {
    const model::GenericControl* pn = page.pageNumberPos;
    if (pn == nullptr || pn->pageNumberPosition == 0 || (page.hideFlags & 32) != 0) return;
    std::u16string text = RenderContext::formatNumber(page.pageNumber, pn->numberFormat);
    if (pn->sideChar != 0) {
        std::u16string side(1, pn->sideChar);
        text = side + u" " + text + u" " + side;
    }
    const int32_t shape = pageNumberCharShape(ctx.document().docInfo);
    double size = ctx.styleFor(shape, u'0').size;
    double width = 0;
    for (char16_t c : text) width += LineLayout::charWidth(ctx.styleFor(shape, c), c);
    const model::PageDef& pd = page.pageDef;
    int32_t pos = pn->pageNumberPosition;
    bool even = page.pageNumber % 2 == 0;
    bool top = pos == 1 || pos == 2 || pos == 3 || pos == 7 || pos == 9;
    int32_t h = 0;  // 0 left, 1 centre, 2 right
    if (pos == 2 || pos == 5) h = 1;
    else if (pos == 3 || pos == 6) h = 2;
    else if (pos == 7 || pos == 8) h = even ? 0 : 2;   // outside
    else if (pos == 9 || pos == 10) h = even ? 2 : 0;  // inside
    double x = page.bodyX;
    if (h == 1) x = page.bodyX + (page.bodyWidth - width) / 2;
    else if (h == 2) x = page.bodyX + page.bodyWidth - width;
    // [한글] 위쪽 번호는 머리말 영역이 있으면 그 맨 위에 놓인 한 줄이다 (한컴 2024 PDF에서 기준선 = 위 여백 + 0.85 x
    // 글자 크기). 머리말 영역이 0이면 그 자리 가운데 높이에 둔다. 아래쪽 번호는 꼬리말 영역이 있으면 한컴 2024처럼
    // 그 맨 아래(종이 아래 끝에서 아래 여백만큼 위)에 글자 아래를 맞춘다: 기준선 = 그 선 - 0.16 x 글자 크기.
    // 꼬리말 영역이 0이면 아래 여백의 가운데 선에 글자 아래를 맞춘다.
    // Top numbers are a line at the top of the header area; bottom numbers rest on the bottom of the
    // footer area as in Hancom 2024's PDFs (on the middle of the bottom margin
    // when the footer area has no height).
    double baseline = top ? pd.marginTop + size * (pd.marginHeader > 0 ? PAGE_NUMBER_ASCENT : 0.35)
                      : pd.marginFooter > 0 ? pd.paperHeight() - pd.marginBottom - size * PAGE_NUMBER_DESCENT
                                            : pd.paperHeight() - pd.marginBottom / 2.0 - size * PAGE_NUMBER_DESCENT;
    for (char16_t c : text) {
        const CharStyle& st = ctx.styleFor(shape, c);
        dev.drawChar(*st.fonts, c, x, baseline, st.size, st.scaleX, st.color);
        x += LineLayout::charWidth(st, c);
    }
}
} // namespace

// [한글] 쪽의 화소 크기 = 종이 크기(HWPUNIT) x dpi / 7200 (반올림).
int32_t PageRenderer::pixelWidth(const layout::PageLayout& page, int32_t dpi) {
    return std::max(1, static_cast<int32_t>(std::lround(page.pageDef.paperWidth() * dpi / HWPUNIT_PER_INCH)));
}

int32_t PageRenderer::pixelHeight(const layout::PageLayout& page, int32_t dpi) {
    return std::max(1, static_cast<int32_t>(std::lround(page.pageDef.paperHeight() * dpi / HWPUNIT_PER_INCH)));
}

// [한글] 쪽을 background 색 바탕의 비트맵으로 그린다. 화소 수가 상한을 넘으면 InvalidArgument (dpi 를 낮추라는 뜻).
raster::Bitmap PageRenderer::render(RenderContext& ctx, const layout::PageLayout& page, int32_t dpi,
                                    int32_t background) {
    int32_t w = pixelWidth(page, dpi);
    int32_t h = pixelHeight(page, dpi);
    if (static_cast<int64_t>(w) * h > raster::Bitmap::MAX_PIXELS) {
        throw HwpException(ErrorCode::InvalidArgument, "Page image would be too large; use a lower DPI");
    }
    raster::Bitmap bmp(w, h, background);
    Device dev(bmp, ctx.fonts().glyphCache(), dpi);
    paint(ctx, dev, page);
    return bmp;
}

// [한글] 쪽을 벡터 출력(sink)으로 그린다 (벡터 PDF).
void PageRenderer::renderVector(RenderContext& ctx, const layout::PageLayout& page, VectorSink& sink, int32_t dpi,
                                int32_t background) {
    Device dev(sink, ctx.fonts().glyphCache(), dpi);
    if (((background >> 24) & 0xFF) != 0 && (background & 0xFFFFFF) != 0xFFFFFF) {
        dev.fillRect(0, 0, page.pageDef.paperWidth(), page.pageDef.paperHeight(), background);
    }
    paint(ctx, dev, page);
}

// [한글] 그리는 순서: 쪽 테두리 → 바탕쪽 → 글 뒤 개체 → 머리말 → 꼬리말 → 본문 층 개체 → 구분선 →
// 문단 테두리 → 본문 줄 → 글 앞 개체 → 각주(아래에서 위로 쌓고, 쪽을 넘는 각주는 이 쪽 부분만) → 쪽 번호.
// hideFlags 로 이 쪽에서 감춘 머리말(1)/꼬리말(2)/바탕쪽(4)/테두리(8)/쪽 번호(32)는 건너뛴다.
void PageRenderer::paint(RenderContext& ctx, Device& dev, const layout::PageLayout& laid) {
    // [한글] 세로쓰기 쪽은 배치할 때 바꾼 본문 폭·높이를 되돌려 그린다.
    // A vertically written page swaps the body size back for drawing.
    layout::PageLayout swapped;
    const layout::PageLayout* source = &laid;
    if (laid.vertical) {
        swapped = laid;
        std::swap(swapped.bodyWidth, swapped.bodyHeight);
        source = &swapped;
    }
    const layout::PageLayout& page = *source;
    const model::PageDef& pd = page.pageDef;
    ctx.pageNumber = page.pageNumber;
    ctx.paperWidth = pd.paperWidth();
    ctx.paperHeight = pd.paperHeight();
    ctx.bodyX = page.bodyX;
    ctx.bodyY = page.bodyY;
    ctx.bodyWidth = page.bodyWidth;
    ctx.bodyHeight = page.bodyHeight;
    ctx.depth = 0;

    drawPageBorder(ctx, dev, page);
    ctx.masterPage = true;
    if (page.masterPage != nullptr && (page.hideFlags & 4) == 0) {
        // The master page lies behind everything on the page, laid out in the body area.
        ParagraphRenderer::drawList(ctx, dev, *page.masterPage, page.bodyX, page.bodyY, page.bodyWidth);
    }
    if (page.masterPageOver != nullptr && (page.hideFlags & 4) == 0) {
        ParagraphRenderer::drawList(ctx, dev, *page.masterPageOver, page.bodyX, page.bodyY, page.bodyWidth);
    }
    ctx.masterPage = false;
    drawBlocks(ctx, dev, page, 2);
    if (page.header != nullptr && !page.header->lists.empty() && (page.hideFlags & 1) == 0) {
        const double headerTop = pd.marginTop + areaOffset(ctx, *page.header, pd.marginHeader, page.bodyWidth);
        ctx.floatMinY = headerTop;
        ctx.listParagraphBorders = true;
        ParagraphRenderer::drawList(ctx, dev, marginList(ctx, *page.header, page.bodyWidth), page.bodyX, headerTop,
                                    page.bodyWidth);
        ctx.listParagraphBorders = false;
        ctx.floatMinY = -1e18;
    }
    if (page.footer != nullptr && !page.footer->lists.empty() && (page.hideFlags & 2) == 0) {
        const double footerTop = pd.paperHeight() - pd.marginBottom - pd.marginFooter +
                                 areaOffset(ctx, *page.footer, pd.marginFooter, page.bodyWidth);
        ctx.floatMinY = footerTop;
        ctx.listParagraphBorders = true;
        ParagraphRenderer::drawList(ctx, dev, marginList(ctx, *page.footer, page.bodyWidth), page.bodyX, footerTop,
                                    page.bodyWidth);
        ctx.listParagraphBorders = false;
        ctx.floatMinY = -1e18;
    }
    drawBlocks(ctx, dev, page, 0);
    for (const layout::PageLayout::Rule& rule : page.rules) {
        if (rule.vertical) {
            dev.drawLine(rule.x, rule.y, rule.x, rule.y + rule.length, Device::borderWidth(rule.lineWidth),
                         RenderContext::colorRef(rule.color), rule.lineType);
        } else {
            dev.drawLine(rule.x, rule.y, rule.x + rule.length, rule.y, Device::borderWidth(rule.lineWidth),
                         RenderContext::colorRef(rule.color), rule.lineType);
        }
    }
    drawParagraphBorders(ctx, dev, page);
    for (const layout::PageLayout::Line& line : page.lines) {
        if (line.noteNumber > 0) ctx.currentNote = line.noteNumber;
        ctx.inEndnote = line.noteNumber > 0;
        const std::vector<model::LineSeg>& segs = ctx.lineSegs(*line.para, line.width);
        if (page.vertical) {
            // 배치의 y(줄 쌓임)는 오른쪽 끝에서 왼쪽으로, x(줄 안)는 위에서 아래로.
            ParagraphRenderer::drawLineVertical(ctx, dev, *line.para, segs, line.seg,
                                                page.bodyX + page.bodyWidth - (line.y - page.bodyY),
                                                page.bodyY + (line.x - page.bodyX), true);
            continue;
        }
        ParagraphRenderer::drawLine(ctx, dev, *line.para, segs, line.seg, line.x, line.y, line.width);
    }
    ctx.inEndnote = false;
    drawBlocks(ctx, dev, page, 3);

    if (!page.notes.empty()) {
        // Height of each note's part on this page (a long note may continue on the next).
        auto partHeight = [&](const layout::PageLayout::Note& n) {
            if (n.control->lists.empty()) return 0.0;
            double full = ParagraphRenderer::listHeight(ctx, n.control->lists[0], page.bodyWidth);
            double bottom = n.sliceBottom >= 0 ? std::min(full, n.sliceBottom) : full;
            return std::max(0.0, bottom - n.sliceTop);
        };
        // [한글] 각주 사이는 '각주 사이' 간격만큼 띄우고, 구분선은 첫 각주에서 '구분선 아래' 간격만큼 위에 그린다.
        // Notes stand 'betweenNotes' apart; the separator is 'belowLine' above the first one.
        const model::NoteShape& ns = page.noteShape;
        ctx.footnoteShape = ns;  // [한글] 각주 번호의 모양은 이 쪽이 속한 구역의 것이다.
        double total = ns.betweenNotes * static_cast<double>(page.notes.size() - 1);
        for (const layout::PageLayout::Note& n : page.notes) total += partHeight(n);
        double y = page.bodyY + page.bodyHeight - total;
        if (ns.lineType > 0) {
            dev.drawLine(page.bodyX, y - ns.belowLine, page.bodyX + ns.separatorLength(page.bodyWidth), y - ns.belowLine,
                         Device::borderWidth(ns.lineWidth), RenderContext::colorRef(ns.lineColor), ns.lineType);
        }
        for (const layout::PageLayout::Note& n : page.notes) {
            if (n.control->lists.empty()) continue;
            ctx.currentNote = n.number;
            double h = partHeight(n);
            bool part = n.sliceTop > 0 || n.sliceBottom >= 0;
            if (part) dev.pushClip(page.bodyX - 1000, y, page.bodyWidth + 2000, h);
            ParagraphRenderer::drawList(ctx, dev, n.control->lists[0], page.bodyX, y - n.sliceTop, page.bodyWidth);
            if (part) dev.popClip();
            y += h + ns.betweenNotes;
        }
    }
    drawPageNumber(ctx, dev, page);
}

} // namespace render
} // namespace hwpimg
