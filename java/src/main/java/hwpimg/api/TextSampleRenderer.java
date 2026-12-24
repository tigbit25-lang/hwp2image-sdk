// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.api;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.font.FontManager;
import hwpimg.font.FontSet;
import hwpimg.font.TextPainter;
import hwpimg.font.TrueTypeFont;
import hwpimg.raster.Bitmap;
import hwpimg.raster.Canvas;

import java.util.ArrayList;

/**
 * [한글] 시험용: 글꼴 이름으로 글자를 그려 실제로 쓰이는 글꼴을 확인한다.
 *
 * Draws plain text with a given font name, size and style onto a white image.
 * Used by test tools to check fonts and output formats before page layout exists.
 */
public final class TextSampleRenderer {
    /** Lines are separated by '\n'. The image fits the text with a margin of one em. */
    public static Bitmap render(FontManager fonts, String text, String faceName, double sizePt, boolean bold,
            boolean italic, RenderOptions options) {
        options.validate();
        if (!(sizePt >= 1 && sizePt <= 1000)) {
            throw new HwpException(ErrorCode.INVALID_ARGUMENT, "Font size must be between 1 and 1000 pt");
        }
        double sizePx = sizePt * options.dpi / 72.0;
        FontSet set = fonts.resolve(faceName, bold, italic);
        ArrayList<String> lines = new ArrayList<>();
        StringBuilder current = new StringBuilder();
        for (int k = 0; k < text.length(); k++) {
            char c = text.charAt(k);
            if (c == '\n') {
                lines.add(current.toString());
                current.setLength(0);
            } else if (c != '\r') {
                current.append(c);
            }
        }
        lines.add(current.toString());
        double maxWidth = 0;
        for (String line : lines) {
            double w = TextPainter.measure(set, line, sizePx, 1.0, 0);
            if (w > maxWidth) {
                maxWidth = w;
            }
        }
        TrueTypeFont primary = set.primary().font();
        double ascent = primary.ascender() * sizePx / primary.unitsPerEm();
        double lineHeight = sizePx * 1.6;
        double margin = sizePx;
        double width = Math.ceil(maxWidth + 2 * margin);
        double height = Math.ceil(lineHeight * lines.size() + 2 * margin);
        if (width * height > (double) Bitmap.MAX_PIXELS || width > 65000 || height > 65000) {
            throw new HwpException(ErrorCode.INVALID_ARGUMENT, "Text image would be too large");
        }
        Bitmap bmp = new Bitmap((int) width, (int) height, options.background);
        Canvas canvas = new Canvas(bmp);
        double baseline = margin + ascent + (lineHeight - sizePx) / 2;
        for (String line : lines) {
            TextPainter.drawText(canvas, fonts.glyphCache(), set, line, margin, baseline, sizePx, 1.0, 0,
                    Bitmap.argb(255, 0, 0, 0));
            baseline += lineHeight;
        }
        return bmp;
    }

    private TextSampleRenderer() {}
}
