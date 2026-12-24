// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/api/DocumentRenderer.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/layout/Paginator.h"
#include "hwpimg/pdf/PdfVectorWriter.h"
#include "hwpimg/render/PageRenderer.h"

namespace hwpimg {
namespace api {

// [한글] 문서 하나의 쪽 배치와 쪽 그리기를 맡는다. 문서와 글꼴 관리자를 공유하고, 그리기 상태(RenderContext)를 하나 가진다.
DocumentRenderer::DocumentRenderer(std::shared_ptr<const model::Document> doc,
                                   std::shared_ptr<font::FontManager> fonts)
    : doc_(std::move(doc)), fonts_(std::move(fonts)) {
    ctx_.reset(new render::RenderContext(*doc_, *fonts_));
}

// [한글] 쪽 배치(Paginator)는 처음 필요할 때 한 번만 한다.
void DocumentRenderer::ensureLayout() {
    if (laidOut_) return;
    layout::Paginator paginator(*ctx_);
    pages_ = paginator.paginate();
    laidOut_ = true;
}

// [한글] 쪽 수.
int32_t DocumentRenderer::pageCount() {
    ensureLayout();
    return static_cast<int32_t>(pages_.size());
}

// [한글] pageIndex(0부터) 쪽의 배치 결과. 범위 밖이면 PageOutOfRange.
const layout::PageLayout& DocumentRenderer::page(int32_t pageIndex) {
    ensureLayout();
    if (pageIndex < 0 || pageIndex >= static_cast<int32_t>(pages_.size())) {
        throw HwpException(ErrorCode::PageOutOfRange, "Page index out of range");
    }
    return pages_[static_cast<size_t>(pageIndex)];
}

// [한글] dpi 에서의 쪽 화소 크기.
void DocumentRenderer::pageSize(int32_t pageIndex, int32_t dpi, int32_t& width, int32_t& height) {
    const layout::PageLayout& p = page(pageIndex);
    width = render::PageRenderer::pixelWidth(p, dpi);
    height = render::PageRenderer::pixelHeight(p, dpi);
}

// [한글] 쪽 하나를 비트맵으로 그린다 (전체 쪽 수 필드를 위해 totalPages 를 먼저 채움). 옵션이 틀리면 InvalidArgument.
raster::Bitmap DocumentRenderer::renderPage(int32_t pageIndex, const RenderOptions& options) {
    options.validate();
    const layout::PageLayout& p = page(pageIndex);
    ctx_->totalPages = static_cast<int32_t>(pages_.size());
    return render::PageRenderer::render(*ctx_, p, options.dpi, options.background);
}

// [한글] first~last 쪽을 벡터 PDF 하나로 (글자는 글꼴 부분집합으로 넣어 검색·복사 가능). 범위가 틀리면 PageOutOfRange/InvalidArgument.
std::vector<uint8_t> DocumentRenderer::renderVectorPdf(int32_t first, int32_t last, const RenderOptions& options) {
    options.validate();
    page(first);
    page(last);
    if (last < first) throw HwpException(ErrorCode::InvalidArgument, "Page range is empty");
    ctx_->totalPages = static_cast<int32_t>(pages_.size());
    pdf::PdfVectorWriter writer;
    for (int32_t i = first; i <= last; i++) {
        const layout::PageLayout& p = page(i);
        writer.beginPage(p.pageDef.paperWidth(), p.pageDef.paperHeight());
        render::PageRenderer::renderVector(*ctx_, p, writer, options.dpi, options.background);
        writer.endPage();
    }
    return writer.finish();
}

} // namespace api
} // namespace hwpimg
