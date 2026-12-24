// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.api;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.codec.JpegEncoder;
import hwpimg.codec.PdfWriter;
import hwpimg.codec.PngEncoder;
import hwpimg.codec.TiffWriter;
import hwpimg.raster.Bitmap;
import hwpimg.util.ByteList;

/**
 * [한글] 그린 쪽 그림을 PNG/JPEG/TIFF/PDF 파일이나 버퍼로 저장한다.
 *
 * Turns rendered page bitmaps into PNG, JPEG, TIFF or PDF bytes.
 * Single images: encode(). Multi-page TIFF/PDF: begin(), addPage() per page, finish().
 *
 * namespace codec
 */
public final class ImageExporter {
    private RenderOptions options;
    private TiffWriter tiff;
    private PdfWriter pdf;

    public ImageExporter(RenderOptions options) {
        this.options = options.copy();
        this.options.validate();
        if (this.options.format == ImageFormat.TIFF) {
            tiff = new TiffWriter(this.options.tiffCompression, this.options.dpi);
        } else if (this.options.format == ImageFormat.PDF) {
            pdf = new PdfWriter(this.options.dpi, 0);
        } else {
            throw new HwpException(ErrorCode.INVALID_ARGUMENT, "Multi-page output supports only TIFF and PDF");
        }
    }

    /** One page as a complete file of the configured format. */
    public static ByteList encode(Bitmap bmp, RenderOptions options) {
        options.validate();
        switch (options.format) {
            case PNG:
                return PngEncoder.encode(bmp, options.dpi);
            case JPEG:
                return JpegEncoder.encode(bmp, options.jpegQuality, options.dpi);
            case TIFF:
                {
                    TiffWriter w = new TiffWriter(options.tiffCompression, options.dpi);
                    w.addPage(bmp);
                    return w.finish();
                }
            default:
                {
                    PdfWriter w = new PdfWriter(options.dpi, 0);
                    w.addPage(bmp);
                    return w.finish();
                }
        }
    }

    /** Multi-page output (TIFF or PDF only). */
    public void addPage(Bitmap bmp) {
        if (tiff != null) {
            tiff.addPage(bmp);
        } else {
            pdf.addPage(bmp);
        }
    }

    public ByteList finish() { return tiff != null ? tiff.finish() : pdf.finish(); }
}
