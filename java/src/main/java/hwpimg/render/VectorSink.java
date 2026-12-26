// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.render;

import hwpimg.font.FontFace;
import hwpimg.raster.Bitmap;
import hwpimg.raster.Path;
import hwpimg.util.DoubleList;

/**
 * [한글] 벡터 PDF 로 보낼 그리기 명령.
 *
 * Receives what a Device draws as shapes, images and glyphs instead of pixels,
 * for vector output such as PDF. Coordinates are HWPUNIT (1/7200 inch) from the
 * top-left corner of the page, y downwards. Colours are ARGB.
 */
public abstract class VectorSink {
    /** Fills a path; fillRule is raster.Rasterizer.NONZERO or EVEN_ODD. */
    public abstract void fillPath(Path path, int fillRule, int argb);

    /** Strokes a straight line `width` wide with butt ends. `dash` holds on/off lengths (empty: solid). */
    public abstract void strokeLine(double x1, double y1, double x2, double y2, double width, int argb,
            DoubleList dash);

    /** Draws the source rectangle (pixels) of an image into the destination box. */
    public abstract void drawImage(Bitmap image, double sx, double sy, double sw, double sh, double x, double y,
            double w, double h);

    /**
     * Draws one glyph with its pen at (x, baseline); `size` is the em size. `codePoint` is the
     * character it stands for (for text search and copy). `advance` is the room the layout gives
     * the character (0 when unknown), so copied text gets no false spaces.
     */
    public abstract void drawGlyph(FontFace face, int glyph, int codePoint, double x, double baseline, double size,
            double scaleX, double boldWidth, int argb, double advance);

    /**
     * Puts one glyph into the text layer only (not drawn), for a character drawn as a shape, so
     * text search and copy still find it. Sinks without a text layer ignore it.
     * [한글] 도형으로 그린 글자를 글자 층에만 넣는다(보이지 않음). 찾기·복사가 되게 한다.
     */
    public void drawTextOnly(FontFace face, int glyph, int codePoint, double x, double baseline, double size,
            double scaleX, double advance) {
    }

    /** Intersects the clip with a rectangle (or with a path when `path` is given) until popClip(). */
    public abstract void pushClip(double x, double y, double w, double h, Path path);

    public abstract void popClip();
}
