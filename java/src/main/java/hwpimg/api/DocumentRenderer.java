// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.api;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.font.FontManager;
import hwpimg.layout.PageLayout;
import hwpimg.layout.Paginator;
import hwpimg.model.Document;
import hwpimg.pdf.PdfVectorWriter;
import hwpimg.raster.Bitmap;
import hwpimg.render.PageRenderer;
import hwpimg.render.RenderContext;
import hwpimg.util.ByteList;

import java.util.ArrayList;

/**
 * [한글] 문서 한 개의 쪽 나누기 결과를 들고 쪽마다 그림(래스터) 또는 벡터 PDF로 그린다.
 *
 * Lays a loaded document out into pages once and renders pages on demand.
 * Not thread-safe: callers serialise access to one instance.
 */
public final class DocumentRenderer {
    private Document doc;
    private FontManager fonts;
    private RenderContext ctx;
    private ArrayList<PageLayout> pages = new ArrayList<>();
    private boolean laidOut = false;

    /** Keeps `doc` and `fonts` alive for its own lifetime. */
    public DocumentRenderer(Document doc, FontManager fonts) {
        this.doc = doc;
        this.fonts = fonts;
        ctx = new RenderContext(this.doc, this.fonts);
    }

    private void ensureLayout() {
        if (laidOut) return;
        Paginator paginator = new Paginator(ctx);
        pages = paginator.paginate();
        laidOut = true;
    }

    public int pageCount() {
        ensureLayout();
        return pages.size();
    }

    private PageLayout page(int pageIndex) {
        ensureLayout();
        if (pageIndex < 0 || pageIndex >= pages.size()) {
            throw new HwpException(ErrorCode.PAGE_OUT_OF_RANGE, "Page index out of range");
        }
        return pages.get(pageIndex);
    }

    /** Page size in pixels at `dpi`. */
    public void pageSize(int pageIndex, int dpi, int[] width, int[] height) {
        PageLayout p = page(pageIndex);
        width[0] = PageRenderer.pixelWidth(p, dpi);
        height[0] = PageRenderer.pixelHeight(p, dpi);
    }

    /** Renders a page (0-based). Throws HwpException(InvalidArgument) for a bad index. */
    public Bitmap renderPage(int pageIndex, RenderOptions options) {
        options.validate();
        PageLayout p = page(pageIndex);
        ctx.totalPages = pages.size();
        return PageRenderer.render(ctx, p, options.dpi, options.background);
    }

    /**
     * Vector PDF of pages first..last (0-based, inclusive): text as embedded fonts, lines and
     * shapes as paths. `options.dpi` sets hairline width and the resolution of effects drawn as
     * pictures (gradients).
     */
    public ByteList renderVectorPdf(int first, int last, RenderOptions options) {
        options.validate();
        page(first);
        page(last);
        if (last < first) {
            throw new HwpException(ErrorCode.INVALID_ARGUMENT, "Page range is empty");
        }
        ctx.totalPages = pages.size();
        PdfVectorWriter writer = new PdfVectorWriter();
        for (int i = first; i <= last; i++) {
            PageLayout p = page(i);
            writer.beginPage(p.pageDef.paperWidth(), p.pageDef.paperHeight());
            PageRenderer.renderVector(ctx, p, writer, options.dpi, options.background);
            writer.endPage();
        }
        return writer.finish();
    }
}
