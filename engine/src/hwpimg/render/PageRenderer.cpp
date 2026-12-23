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
const double HWPUNIT_PER_INCH = 7200.0;
const double NOTE_SEPARATOR_GAP = 850.0;  // 3 mm between the body and the footnote line

void drawBlock(RenderContext& ctx, Device& dev, const layout::PageLayout::Block& b) {
    if (b.control->kind() == model::ControlKind::Table) {
        const auto& table = static_cast<const model::TableControl&>(*b.control);
        if (b.headerHeight > 0) {
            TableRenderer::drawSlice(ctx, dev, table, b.x, b.y, 0, b.headerHeight);
            TableRenderer::drawSlice(ctx, dev, table, b.x, b.y + b.headerHeight, b.sliceTop, b.sliceBottom);
        } else {
            TableRenderer::drawSlice(ctx, dev, table, b.x, b.y, b.sliceTop, b.sliceBottom);
        }
        if (table.caption.list >= 0) {
            double full = TableRenderer::geometry(ctx, table).rowY.back();
            double top = std::max(0.0, b.sliceTop);
            double bottom = b.sliceBottom >= 0 ? b.sliceBottom : full;
            bool last = bottom >= full - 1;
            if (last && top > 0) bottom = std::min(bottom, TableRenderer::tailBottom(ctx, table, top));
            ObjectRenderer::drawCaption(ctx, dev, table, b.x, b.y, table.placement.width, bottom - top,
                                        top <= 0, last);
        }
    } else {
        ObjectRenderer::draw(ctx, dev, *b.control, b.x, b.y);
    }
}

void drawBlocks(RenderContext& ctx, Device& dev, const layout::PageLayout& page, int32_t layer) {
    std::vector<const layout::PageLayout::Block*> blocks;
    for (const layout::PageLayout::Block& b : page.blocks) {
        if (b.layer == layer) blocks.push_back(&b);
    }
    std::stable_sort(blocks.begin(), blocks.end(),
                     [](const layout::PageLayout::Block* a, const layout::PageLayout::Block* b) {
                         return a->zOrder < b->zOrder;
                     });
    for (const layout::PageLayout::Block* b : blocks) drawBlock(ctx, dev, *b);
}

/// The section's page border and background, around the body or inside the paper edge.
void drawPageBorder(RenderContext& ctx, Device& dev, const layout::PageLayout& page) {
    const std::vector<model::Section>& sections = ctx.document().sections;
    if (page.sectionIndex < 0 || page.sectionIndex >= static_cast<int32_t>(sections.size())) return;
    if ((page.hideFlags & 8) != 0) return;  // border hidden on this page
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
    BorderPainter::fill(ctx, dev, *bf, x, y, w, h);
    BorderPainter::borders(dev, *bf, x, y, w, h);
}

/// Paragraph borders and backgrounds: one box around each run of lines on the page whose
/// paragraphs share a border fill, from the paragraph margins to the bottom of the last line.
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
            if (ctx.paraShape(l.para->paraShapeId).borderFillId != ps.borderFillId) break;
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

void drawPageNumber(RenderContext& ctx, Device& dev, const layout::PageLayout& page) {
    const model::GenericControl* pn = page.pageNumberPos;
    if (pn == nullptr || pn->pageNumberPosition == 0 || (page.hideFlags & 32) != 0) return;
    std::u16string text = RenderContext::formatNumber(page.pageNumber, pn->numberFormat);
    if (pn->sideChar != 0) {
        std::u16string side(1, pn->sideChar);
        text = side + u" " + text + u" " + side;
    }
    const CharStyle& st = ctx.style(0, model::LANG_HANGUL);
    double size = 1000;  // 10 pt
    double width = 0;
    for (char16_t c : text) width += LineLayout::charWidth(st, c) * size / st.size;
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
    // Vertically in the middle of the header or footer area.
    double baseline = top ? pd.marginTop + pd.marginHeader / 2.0 + size * 0.35
                          : pd.paperHeight() - pd.marginBottom - pd.marginFooter / 2.0 + size * 0.35;
    for (char16_t c : text) {
        x += dev.drawChar(*st.fonts, c, x, baseline, size, 1.0, raster::Bitmap::argb(255, 0, 0, 0));
    }
}
} // namespace

int32_t PageRenderer::pixelWidth(const layout::PageLayout& page, int32_t dpi) {
    return std::max(1, static_cast<int32_t>(std::lround(page.pageDef.paperWidth() * dpi / HWPUNIT_PER_INCH)));
}

int32_t PageRenderer::pixelHeight(const layout::PageLayout& page, int32_t dpi) {
    return std::max(1, static_cast<int32_t>(std::lround(page.pageDef.paperHeight() * dpi / HWPUNIT_PER_INCH)));
}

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

void PageRenderer::renderVector(RenderContext& ctx, const layout::PageLayout& page, VectorSink& sink, int32_t dpi,
                                int32_t background) {
    Device dev(sink, ctx.fonts().glyphCache(), dpi);
    if (((background >> 24) & 0xFF) != 0 && (background & 0xFFFFFF) != 0xFFFFFF) {
        dev.fillRect(0, 0, page.pageDef.paperWidth(), page.pageDef.paperHeight(), background);
    }
    paint(ctx, dev, page);
}

void PageRenderer::paint(RenderContext& ctx, Device& dev, const layout::PageLayout& page) {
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
    if (page.masterPage != nullptr && (page.hideFlags & 4) == 0) {
        // The master page lies behind everything on the page, laid out in the body area.
        ParagraphRenderer::drawList(ctx, dev, *page.masterPage, page.bodyX, page.bodyY, page.bodyWidth);
    }
    drawBlocks(ctx, dev, page, 2);
    if (page.header != nullptr && !page.header->lists.empty() && (page.hideFlags & 1) == 0) {
        ctx.floatMinY = pd.marginTop;
        ParagraphRenderer::drawList(ctx, dev, page.header->lists[0], page.bodyX, pd.marginTop, page.bodyWidth);
        ctx.floatMinY = -1e18;
    }
    if (page.footer != nullptr && !page.footer->lists.empty() && (page.hideFlags & 2) == 0) {
        double footerTop = pd.paperHeight() - pd.marginBottom - pd.marginFooter;
        ctx.floatMinY = footerTop;
        ParagraphRenderer::drawList(ctx, dev, page.footer->lists[0], page.bodyX, footerTop, page.bodyWidth);
        ctx.floatMinY = -1e18;
    }
    drawBlocks(ctx, dev, page, 0);
    for (const layout::PageLayout::Rule& rule : page.rules) {
        dev.drawLine(rule.x, rule.y, rule.x + rule.length, rule.y, Device::borderWidth(rule.lineWidth),
                     RenderContext::colorRef(rule.color), rule.lineType);
    }
    drawParagraphBorders(ctx, dev, page);
    for (const layout::PageLayout::Line& line : page.lines) {
        if (line.noteNumber > 0) ctx.currentNote = line.noteNumber;
        ctx.inEndnote = line.noteNumber > 0;
        const std::vector<model::LineSeg>& segs = ctx.lineSegs(*line.para, line.width);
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
        double total = 0;
        for (const layout::PageLayout::Note& n : page.notes) total += partHeight(n);
        double y = page.bodyY + page.bodyHeight - total;
        dev.drawLine(page.bodyX, y - NOTE_SEPARATOR_GAP / 2, page.bodyX + page.bodyWidth / 3, y - NOTE_SEPARATOR_GAP / 2,
                     34, raster::Bitmap::argb(255, 0, 0, 0), Device::LINE_SOLID);
        for (const layout::PageLayout::Note& n : page.notes) {
            if (n.control->lists.empty()) continue;
            ctx.currentNote = n.number;
            double h = partHeight(n);
            bool part = n.sliceTop > 0 || n.sliceBottom >= 0;
            if (part) dev.pushClip(page.bodyX - 1000, y, page.bodyWidth + 2000, h);
            ParagraphRenderer::drawList(ctx, dev, n.control->lists[0], page.bodyX, y - n.sliceTop, page.bodyWidth);
            if (part) dev.popClip();
            y += h;
        }
    }
    drawPageNumber(ctx, dev, page);
}

} // namespace render
} // namespace hwpimg
