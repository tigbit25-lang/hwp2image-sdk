// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.api.DocumentRenderer
//
// [한글] 문서 한 개의 쪽 나누기 결과를 들고 쪽마다 그림(래스터) 또는 벡터 PDF로 그린다.
//
// Lays a loaded document out into pages once and renders pages on demand.
// Not thread-safe: callers serialise access to one instance.
#pragma once

#include "hwpimg/api/RenderOptions.h"
#include "hwpimg/font/FontManager.h"
#include "hwpimg/layout/PageLayout.h"
#include "hwpimg/model/Document.h"
#include "hwpimg/raster/Bitmap.h"
#include "hwpimg/render/RenderContext.h"

#include <cstdint>
#include <memory>
#include <vector>

namespace hwpimg {
namespace api {

class DocumentRenderer {
public:
    /// Keeps `doc` and `fonts` alive for its own lifetime.
    DocumentRenderer(std::shared_ptr<const model::Document> doc, std::shared_ptr<font::FontManager> fonts);

    int32_t pageCount();
    /// Page size in pixels at `dpi`.
    void pageSize(int32_t pageIndex, int32_t dpi, int32_t& width, int32_t& height);
    /// Renders a page (0-based). Throws HwpException(InvalidArgument) for a bad index.
    raster::Bitmap renderPage(int32_t pageIndex, const RenderOptions& options);
    /// Vector PDF of pages first..last (0-based, inclusive): text as embedded fonts, lines and
    /// shapes as paths. `options.dpi` sets hairline width and the resolution of effects drawn as
    /// pictures (gradients).
    std::vector<uint8_t> renderVectorPdf(int32_t first, int32_t last, const RenderOptions& options);

private:
    void ensureLayout();
    const layout::PageLayout& page(int32_t pageIndex);

    std::shared_ptr<const model::Document> doc_;
    std::shared_ptr<font::FontManager> fonts_;
    std::unique_ptr<render::RenderContext> ctx_;
    std::vector<layout::PageLayout> pages_;
    bool laidOut_ = false;
};

} // namespace api
} // namespace hwpimg
