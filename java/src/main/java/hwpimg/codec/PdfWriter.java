// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.codec;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.io.Deflate;
import hwpimg.raster.Bitmap;
import hwpimg.util.ByteList;
import hwpimg.util.IntList;
import hwpimg.util.LongList;
import hwpimg.util.Str;

/**
 * [한글] 쪽 그림을 한 쪽씩 넣는 PDF 쓰기 (쪽 그림 PDF).
 *
 * PDF 1.4 writer that places one image per page, sized to the page at the given DPI.
 * Images are stored losslessly (FlateDecode with PNG predictors) or as JPEG (DCTDecode).
 * Pages are encoded as they are added. Vector text output is a later phase.
 */
public final class PdfWriter {
    private ByteWriter out = new ByteWriter();
    private int dpi;
    private int jpegQuality;
    private LongList offsets = new LongList(); // byte offset of object i+1
    private IntList pageIds = new IntList();
    private int pagesId;

    /** jpegQuality &lt;= 0 stores pages losslessly (Flate); 1..100 stores them as JPEG. */
    public PdfWriter(int dpi, int jpegQuality) {
        this.dpi = dpi > 0 ? dpi : 96;
        this.jpegQuality = jpegQuality;
        pagesId = 0;
        out.ascii("%PDF-1.4\n");
        // Binary marker so transfer tools treat the file as binary.
        out.u8('%');
        out.u8(0xE2);
        out.u8(0xE3);
        out.u8(0xCF);
        out.u8(0xD3);
        out.u8('\n');
        // Reserve object 1 for /Pages; it is written in finish() once all kids are known.
        offsets.add(0);
        pagesId = 1;
    }

    private static String num(double v) {
        StringBuilder s = new StringBuilder(Str.fixed(v, 4));
        while (s.length() != 0 && s.charAt(s.length() - 1) == '0') {
            s.setLength(s.length() - 1);
        }
        if (s.length() != 0 && s.charAt(s.length() - 1) == '.') {
            s.setLength(s.length() - 1);
        }
        return s.toString();
    }

    private int beginObject() {
        offsets.add(out.size());
        int id = offsets.size();
        out.ascii(String.valueOf(id) + " 0 obj\n");
        return id;
    }

    private void endObject() { out.ascii("\nendobj\n"); }

    public void addPage(Bitmap bmp) { append(encodePage(bmp)); }

    /** Compresses a page without touching the file: may run on several threads at once. */
    public EncodedPage encodePage(Bitmap bmp) {
        int w = bmp.width();
        int h = bmp.height();
        EncodedPage page = new EncodedPage();
        page.width = w;
        page.height = h;
        if (jpegQuality > 0) {
            page.parts.add(JpegEncoder.encode(bmp, jpegQuality, dpi));
        } else if (bmp.isOpaque()) {
            page.parts.add(Deflate.deflateZlib(PngEncoder.filterRows(bmp, false), 6));
        } else {
            Bitmap opaque = new Bitmap(w, h, -1);
            IntList src = bmp.pixels();
            IntList dst = opaque.editPixels();
            for (int i = 0; i < src.size(); i++) {
                int p = src.get(i);
                int a = (p >> 24) & 0xFF;
                if (a == 0xFF) {
                    dst.set(i, p);
                } else {
                    int r = (((p >> 16) & 0xFF) * a + 255 * (255 - a) + 127) / 255;
                    int g = (((p >> 8) & 0xFF) * a + 255 * (255 - a) + 127) / 255;
                    int b = ((p & 0xFF) * a + 255 * (255 - a) + 127) / 255;
                    dst.set(i, 0xFF000000 | (r << 16) | (g << 8) | b);
                }
            }
            page.parts.add(Deflate.deflateZlib(PngEncoder.filterRows(opaque, false), 6));
        }
        return page;
    }

    /** Adds a compressed page to the file. */
    public void append(EncodedPage page) {
        int w = page.width;
        int h = page.height;
        double pw = w * 72.0 / dpi;
        double ph = h * 72.0 / dpi;
        // Image XObject
        ByteList data = page.parts.get(0);
        String filter = jpegQuality > 0 ? "/Filter /DCTDecode"
                : "/Filter /FlateDecode /DecodeParms << /Predictor 15 /Colors 3 /BitsPerComponent 8 /Columns "
                        + String.valueOf(w) + " >>";
        int imageId = beginObject();
        out.ascii("<< /Type /XObject /Subtype /Image /Width " + String.valueOf(w) + " /Height " + String.valueOf(h)
                + " /ColorSpace /DeviceRGB /BitsPerComponent 8 " + filter + " /Length " + String.valueOf(data.size())
                + " >>\nstream\n");
        out.bytes(data);
        out.ascii("\nendstream");
        endObject();
        // Content stream
        String content = "q " + num(pw) + " 0 0 " + num(ph) + " 0 0 cm /Im0 Do Q";
        int contentId = beginObject();
        out.ascii("<< /Length " + String.valueOf(content.length()) + " >>\nstream\n" + content + "\nendstream");
        endObject();
        int pageId = beginObject();
        out.ascii("<< /Type /Page /Parent " + String.valueOf(pagesId) + " 0 R /MediaBox [0 0 " + num(pw) + " "
                + num(ph) + "] /Resources << /XObject << /Im0 " + String.valueOf(imageId) + " 0 R >> >> /Contents "
                + String.valueOf(contentId) + " 0 R >>");
        endObject();
        pageIds.add(pageId);
    }

    public ByteList finish() {
        if (pageIds.isEmpty()) {
            throw new HwpException(ErrorCode.INVALID_ARGUMENT, "PDF needs at least one page");
        }
        // Object 1: page tree
        offsets.set(0, out.size());
        StringBuilder kids = new StringBuilder();
        for (int k = 0; k < pageIds.size(); k++) {
            int id = pageIds.get(k);
            kids.append(String.valueOf(id) + " 0 R ");
        }
        out.ascii("1 0 obj\n<< /Type /Pages /Kids [" + kids.toString() + "] /Count " + String.valueOf(pageIds.size())
                + " >>");
        endObject();
        int infoId = beginObject();
        out.ascii("<< /Producer (hwpimg) >>");
        endObject();
        int catalogId = beginObject();
        out.ascii("<< /Type /Catalog /Pages 1 0 R >>");
        endObject();
        long xref = out.size();
        out.ascii("xref\n0 " + String.valueOf(offsets.size() + 1) + "\n0000000000 65535 f \n");
        for (int k = 0; k < offsets.size(); k++) {
            long off = offsets.get(k);
            out.ascii(Str.pad10(off) + " 00000 n \n");
        }
        out.ascii("trailer\n<< /Size " + String.valueOf(offsets.size() + 1) + " /Root " + String.valueOf(catalogId)
                + " 0 R /Info " + String.valueOf(infoId) + " 0 R >>\nstartxref\n" + String.valueOf(xref)
                + "\n%%EOF\n");
        return out.take();
    }
}
