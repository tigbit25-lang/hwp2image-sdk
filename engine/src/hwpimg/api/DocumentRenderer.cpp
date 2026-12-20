#include "hwpimg/api/DocumentRenderer.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/layout/Paginator.h"
#include "hwpimg/render/PageRenderer.h"

namespace hwpimg {
namespace api {

DocumentRenderer::DocumentRenderer(std::shared_ptr<const model::Document> doc,
                                   std::shared_ptr<font::FontManager> fonts)
    : doc_(std::move(doc)), fonts_(std::move(fonts)) {
    ctx_.reset(new render::RenderContext(*doc_, *fonts_));
}

void DocumentRenderer::ensureLayout() {
    if (laidOut_) return;
    layout::Paginator paginator(*ctx_);
    pages_ = paginator.paginate();
    laidOut_ = true;
}

int32_t DocumentRenderer::pageCount() {
    ensureLayout();
    return static_cast<int32_t>(pages_.size());
}

const layout::PageLayout& DocumentRenderer::page(int32_t pageIndex) {
    ensureLayout();
    if (pageIndex < 0 || pageIndex >= static_cast<int32_t>(pages_.size())) {
        throw HwpException(ErrorCode::PageOutOfRange, "Page index out of range");
    }
    return pages_[static_cast<size_t>(pageIndex)];
}

void DocumentRenderer::pageSize(int32_t pageIndex, int32_t dpi, int32_t& width, int32_t& height) {
    const layout::PageLayout& p = page(pageIndex);
    width = render::PageRenderer::pixelWidth(p, dpi);
    height = render::PageRenderer::pixelHeight(p, dpi);
}

raster::Bitmap DocumentRenderer::renderPage(int32_t pageIndex, const RenderOptions& options) {
    options.validate();
    const layout::PageLayout& p = page(pageIndex);
    ctx_->totalPages = static_cast<int32_t>(pages_.size());
    return render::PageRenderer::render(*ctx_, p, options.dpi, options.background);
}

} // namespace api
} // namespace hwpimg
