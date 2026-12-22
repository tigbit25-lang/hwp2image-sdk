// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.api;

import hwpimg.ErrorCode;
import hwpimg.HwpException;

/**
 * [한글] 변환 옵션(형식, DPI, JPEG 품질, TIFF 압축, 배경색, 벡터 PDF 여부).
 */
public final class RenderOptions {
    public ImageFormat format = ImageFormat.PNG;
    public int dpi = 96;
    public int jpegQuality = 90;
    public int tiffCompression = 1; // 0 none, 1 LZW, 2 PackBits
    public int background = -1; // ARGB, default opaque white
    public boolean vectorPdf = false; // PDF: text, lines and shapes as vectors instead of page pictures

    /** Throws HwpException(InvalidArgument) when a value is out of range. */
    public void validate() {
        if (dpi < 1 || dpi > 1200) {
            throw new HwpException(ErrorCode.INVALID_ARGUMENT, "dpi must be 1..1200");
        }
        if (jpegQuality < 1 || jpegQuality > 100) {
            throw new HwpException(ErrorCode.INVALID_ARGUMENT, "jpegQuality must be 1..100");
        }
        if (tiffCompression < 0 || tiffCompression > 2) {
            throw new HwpException(ErrorCode.INVALID_ARGUMENT,
                    "tiffCompression must be 0 (none), 1 (LZW) or 2 (PackBits)");
        }
        int f = format.value();
        if (f < 0 || f > 3) {
            throw new HwpException(ErrorCode.INVALID_ARGUMENT, "format must be 0..3");
        }
    }

    /** Deep copy (C++ value semantics). */
    public RenderOptions copy() {
        RenderOptions c = new RenderOptions();
        c.format = format;
        c.dpi = dpi;
        c.jpegQuality = jpegQuality;
        c.tiffCompression = tiffCompression;
        c.background = background;
        c.vectorPdf = vectorPdf;
        return c;
    }
}
