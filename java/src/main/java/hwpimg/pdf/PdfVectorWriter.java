// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.pdf;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.codec.ByteWriter;
import hwpimg.codec.JpegDecoder;
import hwpimg.codec.PngEncoder;
import hwpimg.font.FontFace;
import hwpimg.font.FontSubsetter;
import hwpimg.font.GlyphCache;
import hwpimg.font.TrueTypeFont;
import hwpimg.io.ByteReader;
import hwpimg.io.Deflate;
import hwpimg.raster.Bitmap;
import hwpimg.raster.Path;
import hwpimg.raster.Rasterizer;
import hwpimg.render.VectorSink;
import hwpimg.util.ByteList;
import hwpimg.util.DoubleList;
import hwpimg.util.IntList;
import hwpimg.util.Lists;
import hwpimg.util.LongList;
import hwpimg.util.Maps;
import hwpimg.util.MathUtil;
import hwpimg.util.Pair;
import hwpimg.util.Str;

import java.util.ArrayList;
import java.util.LinkedHashMap;
import java.util.Map;
import java.util.Set;
import java.util.TreeMap;
import java.util.TreeSet;

/**
 * [한글] 글자/선/도형을 그대로 넣는 벡터 PDF 쓰기 (글꼴 포함).
 *
 * PDF 1.4 writer for vector pages: shapes become PDF paths, pictures image
 * XObjects (stored once however often they are drawn), and text real glyphs of
 * subset TrueType fonts embedded as CID fonts with a ToUnicode map, so the text
 * can be searched and copied. Fonts whose licence forbids embedding are drawn as
 * outlines. Written from the PDF 1.4 reference.
 */
public final class PdfVectorWriter extends VectorSink {
    private static final double HU_PER_POINT = 100.0; // 7200 HWPUNIT per inch, 72 points per inch
    private static final double ITALIC_SHEAR = 0.21; // same slant as synthetic italic in GlyphCache

    private ByteWriter out = new ByteWriter();
    private LongList offsets = new LongList(); // byte offset of object i+1
    private IntList pageIds = new IntList();
    private int pagesId = 0;
    private int resourcesId = 0;
    private final StringBuilder content = new StringBuilder();
    private double pageWidth = 0;
    private double pageHeight = 0;
    private State state = new State();
    private TextRun run = new TextRun();
    private ArrayList<State> saved = new ArrayList<>();
    private Map<TrueTypeFont, FontEntry> fonts = new LinkedHashMap<>();
    private int fontCount = 0; // 넣은 글꼴 벌 수 (같은 글꼴의 다른 벌 포함): 글꼴 이름 번호
    private Map<String, Integer> images = new TreeMap<>(); // content key -> object id
    private Map<Integer, String> imageNames = new TreeMap<>();
    private Set<Integer> alphas = new TreeSet<>();

    public static class FontEntry {
        public TrueTypeFont font = null;
        public int objectId = 0;
        public String name = "";
        public Set<Integer> glyphs = new TreeSet<>();
        public Map<Integer, Integer> unicode = new TreeMap<>(); // glyph -> code point
        public Map<Integer, Double> widths = new TreeMap<>(); // glyph -> width written in /W (text space, 1/1000 em)
        public FontEntry next = null; // 같은 글꼴의 다음 벌 (같은 글리프를 다른 글자로 쓸 때)
    }

    /** Glyphs of one run share a text object: BT, one TJ array with spacing adjustments, ET. */
    public static class TextRun {
        public boolean open = false;
        public String font = "";
        public double size = 0;
        public double scaleX = 0;
        public double shear = 0;
        public double bold = 0;
        public int argb = 0;
        public double baseline = 0;
        public double nextX = 0; // pen position after the last glyph, user space
    }

    public static class State {
        public int fill = -1;
        public int stroke = -1;
        public int alpha = 255;

        /** Deep copy (C++ value semantics). */
        public State copy() {
            State c = new State();
            c.fill = fill;
            c.stroke = stroke;
            c.alpha = alpha;
            return c;
        }
    }

    private static String hex4(int v) { return Str.hex4(v & 0xFFFF); }

    private static String utf16Hex(int cp) {
        if (cp >= 0x10000) {
            int v = cp - 0x10000;
            return hex4(0xD800 + (v >> 10)) + hex4(0xDC00 + (v & 0x3FF));
        }
        return hex4(cp);
    }

    private static ByteList bytesOf(String s) { return ByteList.utf8Bytes(s); }

    public PdfVectorWriter() {
        out.ascii("%PDF-1.4\n");
        out.u8('%');
        out.u8(0xE2);
        out.u8(0xE3);
        out.u8(0xCF);
        out.u8(0xD3);
        out.u8('\n');
        pagesId = reserveObject();
        resourcesId = reserveObject();
    }

    private static String num(double v) {
        if (!Double.isFinite(v)) {
            v = 0;
        }
        StringBuilder s = new StringBuilder(Str.fixed(v, 3));
        while (s.length() != 0 && s.charAt(s.length() - 1) == '0') {
            s.setLength(s.length() - 1);
        }
        if (s.length() != 0 && s.charAt(s.length() - 1) == '.') {
            s.setLength(s.length() - 1);
        }
        if (s.toString().equals("-0") || s.length() == 0) {
            Str.set(s, "0");
        }
        return s.toString();
    }

    private int reserveObject() {
        offsets.add(-1);
        return offsets.size();
    }

    private void beginObject(int id) {
        offsets.set(id - 1, out.size());
        out.ascii(String.valueOf(id) + " 0 obj\n");
    }

    private int beginObject() {
        int id = reserveObject();
        beginObject(id);
        return id;
    }

    private void endObject() { out.ascii("\nendobj\n"); }

    private void writeStream(int id, String dict, ByteList data) {
        ByteList packed = Deflate.deflateZlib(data, 6);
        beginObject(id);
        out.ascii("<< " + dict + (dict.isEmpty() ? "" : " ") + "/Filter /FlateDecode /Length "
                + String.valueOf(packed.size()) + " >>\nstream\n");
        out.bytes(packed);
        out.ascii("\nendstream");
        endObject();
    }

    /** Starts a page of the given size in HWPUNIT. */
    public void beginPage(double width, double height) {
        pageWidth = width;
        pageHeight = height;
        state = new State();
        saved.clear();
        // User space in HWPUNIT with y downwards, as the renderer draws.
        content.setLength(0);
        content.append("q ").append(num(1 / HU_PER_POINT)).append(" 0 0 ").append(num(-1 / HU_PER_POINT))
                .append(" 0 ").append(num(height / HU_PER_POINT)).append(" cm\n");
    }

    public void endPage() {
        flushText();
        while (!saved.isEmpty()) {
            popClip();
        }
        content.append("Q\n");
        int contentId = reserveObject();
        writeStream(contentId, "", bytesOf(content.toString()));
        content.setLength(0);
        int pageId = beginObject();
        out.ascii("<< /Type /Page /Parent " + String.valueOf(pagesId) + " 0 R /MediaBox [0 0 "
                + num(pageWidth / HU_PER_POINT) + " " + num(pageHeight / HU_PER_POINT) + "] /Resources "
                + String.valueOf(resourcesId) + " 0 R /Contents " + String.valueOf(contentId) + " 0 R >>");
        endObject();
        pageIds.add(pageId);
    }

    private void path(Path p) {
        IntList verbs = p.verbs();
        DoubleList c = p.coords();
        int k = 0;
        double lastX = 0;
        double lastY = 0;
        double startX = 0;
        double startY = 0;
        for (int k2 = 0; k2 < verbs.size(); k2++) {
            int v = verbs.get(k2);
            switch (v) {
                case Path.MOVE:
                    lastX = startX = c.get(k);
                    lastY = startY = c.get(k + 1);
                    content.append(num(c.get(k))).append(" ").append(num(c.get(k + 1))).append(" m\n");
                    k += 2;
                    break;
                case Path.LINE:
                    lastX = c.get(k);
                    lastY = c.get(k + 1);
                    content.append(num(c.get(k))).append(" ").append(num(c.get(k + 1))).append(" l\n");
                    k += 2;
                    break;
                case Path.QUAD:
                    {
                        // Quadratic to cubic: control points 2/3 of the way to the quadratic one.
                        double qx = c.get(k);
                        double qy = c.get(k + 1);
                        double x = c.get(k + 2);
                        double y = c.get(k + 3);
                        content.append(num(lastX + (qx - lastX) * 2 / 3)).append(" ")
                                .append(num(lastY + (qy - lastY) * 2 / 3)).append(" ")
                                .append(num(x + (qx - x) * 2 / 3)).append(" ").append(num(y + (qy - y) * 2 / 3))
                                .append(" ").append(num(x)).append(" ").append(num(y)).append(" c\n");
                        lastX = x;
                        lastY = y;
                        k += 4;
                        break;
                    }
                case Path.CUBIC:
                    content.append(num(c.get(k))).append(" ").append(num(c.get(k + 1))).append(" ")
                            .append(num(c.get(k + 2))).append(" ").append(num(c.get(k + 3))).append(" ")
                            .append(num(c.get(k + 4))).append(" ").append(num(c.get(k + 5))).append(" c\n");
                    lastX = c.get(k + 4);
                    lastY = c.get(k + 5);
                    k += 6;
                    break;
                default:
                    content.append("h\n");
                    lastX = startX;
                    lastY = startY;
                    break;
            }
        }
    }

    private void setAlpha(int alpha) {
        if (alpha == state.alpha) return;
        alphas.add(alpha);
        content.append("/GS").append(String.valueOf(alpha)).append(" gs\n");
        state.alpha = alpha;
    }

    private void setFill(int argb) {
        setAlpha((argb >> 24) & 0xFF);
        int rgb = argb & 0xFFFFFF;
        if (rgb == state.fill) return;
        content.append(num(((rgb >> 16) & 0xFF) / 255.0)).append(" ").append(num(((rgb >> 8) & 0xFF) / 255.0))
                .append(" ").append(num((rgb & 0xFF) / 255.0)).append(" rg\n");
        state.fill = rgb;
    }

    private void setStroke(int argb) {
        setAlpha((argb >> 24) & 0xFF);
        int rgb = argb & 0xFFFFFF;
        if (rgb == state.stroke) return;
        content.append(num(((rgb >> 16) & 0xFF) / 255.0)).append(" ").append(num(((rgb >> 8) & 0xFF) / 255.0))
                .append(" ").append(num((rgb & 0xFF) / 255.0)).append(" RG\n");
        state.stroke = rgb;
    }

    @Override
    public void fillPath(Path p, int fillRule, int argb) {
        flushText();
        if (p.isEmpty() || ((argb >> 24) & 0xFF) == 0) return;
        setFill(argb);
        path(p);
        content.append(fillRule == Rasterizer.EVEN_ODD ? "f*\n" : "f\n");
    }

    @Override
    public void strokeLine(double x1, double y1, double x2, double y2, double width, int argb, DoubleList dash) {
        flushText();
        if (((argb >> 24) & 0xFF) == 0 || !(width > 0)) return;
        setStroke(argb);
        StringBuilder d = new StringBuilder("[");
        for (int k = 0; k < dash.size(); k++) {
            double v = dash.get(k);
            d.append(num(v) + " ");
        }
        d.append("] 0 d");
        content.append(num(width)).append(" w 0 J ").append(d.toString()).append("\n").append(num(x1)).append(" ")
                .append(num(y1)).append(" m ").append(num(x2)).append(" ").append(num(y2)).append(" l S\n");
    }

    private int imageObject(Bitmap image) {
        // Pictures repeated on many pages (logos, watermarks) are stored once.
        long h = 1469598103934665603L;
        for (int k = 0; k < image.pixels().size(); k++) {
            int p = image.pixels().get(k);
            h ^= p & 0xFFFFFFFFL;
            h *= 1099511628211L;
        }
        String key = String.valueOf(image.width()) + "x" + String.valueOf(image.height()) + ":" + String.valueOf(h);
        Integer found = images.get(key);
        if (found != null) return found;
        int w = image.width();
        int ht = image.height();
        boolean alpha = false;
        for (int k = 0; k < image.pixels().size(); k++) {
            int p = image.pixels().get(k);
            if (((p >> 24) & 0xFF) != 0xFF) {
                alpha = true;
                break;
            }
        }
        ByteList jpeg = image.jpegSource();
        if (!alpha && jpeg != null) {
            // The picture came from a JPEG file: embed those bytes (DCTDecode). This keeps the
            // file small and skips the slow re-compression of large photos.
            String space = JpegDecoder.pdfColorSpace(jpeg);
            if (!space.isEmpty()) {
                int id = beginObject();
                out.ascii("<< /Type /XObject /Subtype /Image /Width " + String.valueOf(w) + " /Height "
                        + String.valueOf(ht) + " /ColorSpace " + space
                        + " /BitsPerComponent 8 /Filter /DCTDecode /Length " + String.valueOf(jpeg.size())
                        + " >>\nstream\n");
                out.bytes(jpeg);
                out.ascii("\nendstream");
                endObject();
                images.put(key, id);
                imageNames.put(id, "/Im" + String.valueOf(id));
                return id;
            }
        }
        int maskId = 0;
        if (alpha) {
            ByteList a = new ByteList();
            for (int k = 0; k < image.pixels().size(); k++) {
                int p = image.pixels().get(k);
                a.add((p >> 24) & 0xFF);
            }
            maskId = reserveObject();
            writeStream(maskId, "/Type /XObject /Subtype /Image /Width " + String.valueOf(w) + " /Height "
                    + String.valueOf(ht) + " /ColorSpace /DeviceGray /BitsPerComponent 8", a);
        }
        ByteList rows = PngEncoder.filterRows(image, false);
        ByteList packed = Deflate.deflateZlib(rows, 6);
        int id = beginObject();
        out.ascii("<< /Type /XObject /Subtype /Image /Width " + String.valueOf(w) + " /Height " + String.valueOf(ht)
                + " /ColorSpace /DeviceRGB /BitsPerComponent 8" + (maskId > 0 ? " /SMask " + String.valueOf(maskId)
                + " 0 R" : "") + " /Filter /FlateDecode /DecodeParms << /Predictor 15 /Colors 3 /BitsPerComponent 8 /Columns " + String.valueOf(w) + " >> /Length " + String.valueOf(packed.size()) + " >>\nstream\n");
        out.bytes(packed);
        out.ascii("\nendstream");
        endObject();
        images.put(key, id);
        imageNames.put(id, "/Im" + String.valueOf(id));
        return id;
    }

    @Override
    public void drawImage(Bitmap image, double sx, double sy, double sw, double sh, double x, double y, double w,
            double h) {
        flushText();
        if (image.width() <= 0 || image.height() <= 0 || !(sw > 0) || !(sh > 0)) return;
        int id = imageObject(image);
        double kx = w / sw;
        double ky = h / sh;
        boolean whole = sx <= 0 && sy <= 0 && sx + sw >= image.width() && sy + sh >= image.height();
        content.append("q\n");
        if (!whole) {
            content.append(num(x)).append(" ").append(num(y)).append(" ").append(num(w)).append(" ").append(num(h))
                    .append(" re W n\n");
        }
        double fw = image.width() * kx;
        double fh = image.height() * ky;
        double fx = x - sx * kx;
        double fy = y - sy * ky;
        // The image's first row goes at the top: flip the unit square in this y-down space.
        content.append(num(fw)).append(" 0 0 ").append(num(-fh)).append(" ").append(num(fx)).append(" ")
                .append(num(fy + fh)).append(" cm ").append(imageNames.getOrDefault(id, "")).append(" Do\nQ\n");
    }

    /** [한글] 도형으로 그린 글자를 보이지 않는 텍스트(3 Tr)로 글자 층에만 넣는다. 굵기 자리에 -1 을 넘겨 구분한다. */
    @Override
    public void drawTextOnly(FontFace face, int glyph, int codePoint, double x, double baseline, double size,
            double scaleX, double advance) {
        drawGlyph(face, glyph, codePoint, x, baseline, size, scaleX, -1.0, 0xFF000000, advance);
    }

    @Override
    public void drawGlyph(FontFace face, int glyph, int codePoint, double x, double baseline, double size,
            double scaleX, double boldWidth, int argb, double advance) {
        if (((argb >> 24) & 0xFF) == 0) return;
        TrueTypeFont tt = face.font();
        // fsType bit 1: restricted licence; bit 9: bitmap embedding only. Draw those as outlines.
        int fsType = tt.embeddingFlags();
        if ((fsType & 0x0002) != 0 || (fsType & 0x0200) != 0) {
            if (boldWidth < 0) return; // 외곽선으로만 쓰는 글꼴은 글자 층에 넣을 수 없다
            fillPath(GlyphCache.glyphPath(face, glyph, size, scaleX, 0).transformed(1, 0, 0, 1, x, baseline),
                    Rasterizer.NONZERO, argb);
            return;
        }
        // [한글] ToUnicode 는 글리프 하나에 글자 하나만 적을 수 있다. 같은 글리프를 다른 글자로도 쓰면(예: 글꼴에 없는
        // 작은 삼각형 ▸ 을 큰 삼각형 ▶ 의 글리프로 넣을 때) 같은 글꼴을 다른 이름으로 한 벌 더 넣어(next) 그 글자로 적는다.
        FontEntry f = fonts.computeIfAbsent(tt, k -> new FontEntry());
        while (f.unicode.containsKey(glyph) && f.unicode.get(glyph) != codePoint) {
            if (f.next == null) f.next = new FontEntry();
            f = f.next;
        }
        if (f.objectId == 0) {
            f.font = tt;
            f.objectId = reserveObject();
            f.name = "/F" + String.valueOf(++fontCount);
        }
        f.glyphs.add(glyph);
        if (!f.unicode.containsKey(glyph)) {
            f.unicode.put(glyph, codePoint);
        }
        double shear = face.syntheticItalic() ? ITALIC_SHEAR * size : 0.0;
        double unit = size * scaleX / 1000.0; // user space per text space unit (glyph widths are /1000)
        // The width given to the glyph is the room the layout gave it the first time (Hancom's own
        // widths and letter spacing differ from the font's); text tools then see no gaps inside words.
        Double known = f.widths.get(glyph);
        double width = 0;
        if (known != null) {
            width = known;
        } else {
            double own = tt.advanceWidth(glyph) * 1000.0 / tt.unitsPerEm();
            width = own;
            if (advance > 0 && unit > 0) {
                double laid = advance / unit;
                if (laid > own * 0.5 && laid < own * 2 + 200) {
                    width = laid;
                }
            }
            width = MathUtil.round(width);
            f.widths.put(glyph, width);
        }
        boolean same = run.open && run.font.equals(f.name) && run.size == size && run.scaleX == scaleX
                && run.shear == shear && run.bold == boldWidth && run.argb == argb
                && Math.abs(run.baseline - baseline) < 0.01 && unit > 0;
        if (same) {
            // The gap between where the last glyph left the pen and this glyph, in text space.
            double adjust = (x - run.nextX) / unit;
            if (Math.abs(adjust) > 0.05) {
                content.append(num(-adjust)).append(" ");
            }
        } else {
            flushText();
            setFill(argb);
            content.append("BT ").append(f.name).append(" 1 Tf ");
            if (boldWidth > 0) {
                setStroke(argb);
                content.append("2 Tr ").append(num(boldWidth)).append(" w 0 j ");
            } else if (boldWidth < 0) {
                content.append("3 Tr "); // 보이지 않는 글자 (글자 층만)
            } else {
                content.append("0 Tr ");
            }
            content.append(num(size * scaleX)).append(" 0 ").append(num(shear)).append(" ").append(num(-size))
                    .append(" ").append(num(x)).append(" ").append(num(baseline)).append(" Tm [");
            run.open = true;
            run.font = f.name;
            run.size = size;
            run.scaleX = scaleX;
            run.shear = shear;
            run.bold = boldWidth;
            run.argb = argb;
            run.baseline = baseline;
        }
        content.append("<").append(hex4(glyph)).append(">");
        run.nextX = x + width * unit;
    }

    /** Closes the open text run, if any. Every other drawing operation calls this first. */
    private void flushText() {
        if (!run.open) return;
        content.append("] TJ ET\n");
        run.open = false;
    }

    @Override
    public void pushClip(double x, double y, double w, double h, Path clip) {
        flushText();
        saved.add(state.copy());
        content.append("q\n");
        if (clip != null) {
            path(clip);
        } else {
            content.append(num(x)).append(" ").append(num(y)).append(" ").append(num(Math.max(0.0, w))).append(" ")
                    .append(num(Math.max(0.0, h))).append(" re\n");
        }
        content.append("W n\n");
    }

    @Override
    public void popClip() {
        flushText();
        if (saved.isEmpty()) return;
        content.append("Q\n");
        state = Lists.back(saved).copy();
        saved.remove(saved.size() - 1);
    }

    private void writeFont(FontEntry f) {
        TrueTypeFont tt = f.font;
        ByteList d = tt.data();
        double em = 1000.0 / tt.unitsPerEm();
        long[] len = {0};
        long head = tt.table("head", len);
        int[] bbox = {0, tt.descender(), tt.unitsPerEm(), tt.ascender()};
        if (head >= 0 && len[0] >= 44) {
            bbox[0] = ByteReader.i16beAt(d, head + 36);
            bbox[1] = ByteReader.i16beAt(d, head + 38);
            bbox[2] = ByteReader.i16beAt(d, head + 40);
            bbox[3] = ByteReader.i16beAt(d, head + 42);
        }
        // Subset tag: six capital letters, different for each font.
        StringBuilder tag = new StringBuilder();
        int n = f.objectId;
        for (int i = 0; i < 6; i++) {
            tag.append((char) ('A' + n % 26 & 0xFF));
            n /= 26;
        }
        String baseName = tag.toString() + "+HwpFont" + String.valueOf(f.objectId);
        ByteList file = FontSubsetter.subset(tt, f.glyphs);
        int fileId = reserveObject();
        writeStream(fileId, "/Length1 " + String.valueOf(file.size()), file);
        int descId = beginObject();
        out.ascii("<< /Type /FontDescriptor /FontName /" + baseName + " /Flags 4 /FontBBox [" + num(bbox[0] * em)
                + " " + num(bbox[1] * em) + " " + num(bbox[2] * em) + " " + num(bbox[3] * em)
                + "] /ItalicAngle 0 /Ascent " + num(tt.ascender() * em) + " /Descent " + num(tt.descender() * em)
                + " /CapHeight " + num(tt.ascender() * em) + " /StemV 80 /FontFile2 " + String.valueOf(fileId)
                + " 0 R >>");
        endObject();
        StringBuilder widths = new StringBuilder();
        for (int g : f.glyphs) {
            Double w = f.widths.get(g);
            widths.append(String.valueOf(g) + " [" + num(w != null ? w : tt.advanceWidth(g) * em) + "] ");
        }
        int cidId = beginObject();
        out.ascii("<< /Type /Font /Subtype /CIDFontType2 /BaseFont /" + baseName
                + " /CIDSystemInfo << /Registry (Adobe) /Ordering (Identity) /Supplement 0 >> /FontDescriptor "
                + String.valueOf(descId) + " 0 R /DW 1000 /W [" + widths.toString() + "] /CIDToGIDMap /Identity >>");
        endObject();
        StringBuilder cmap = new StringBuilder("/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def\n/CMapName /Adobe-Identity-UCS def\n/CMapType 2 def\n1 begincodespacerange\n<0000> <FFFF>\nendcodespacerange\n");
        ArrayList<Pair<Integer, Integer>> pairs = Maps.pairs(f.unicode);
        for (int i = 0; i < pairs.size(); i += 100) {
            int end = Math.min(pairs.size(), i + 100);
            cmap.append(String.valueOf(end - i) + " beginbfchar\n");
            for (int k = i; k < end; k++) {
                cmap.append("<" + hex4(pairs.get(k).first) + "> <" + utf16Hex(pairs.get(k).second) + ">\n");
            }
            cmap.append("endbfchar\n");
        }
        cmap.append("endcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n");
        int cmapId = reserveObject();
        writeStream(cmapId, "", bytesOf(cmap.toString()));
        beginObject(f.objectId);
        out.ascii("<< /Type /Font /Subtype /Type0 /BaseFont /" + baseName
                + " /Encoding /Identity-H /DescendantFonts [" + String.valueOf(cidId) + " 0 R] /ToUnicode "
                + String.valueOf(cmapId) + " 0 R >>");
        endObject();
    }

    /** Writes the fonts, the page tree and the trailer; at least one page is needed. */
    public ByteList finish() {
        if (pageIds.isEmpty()) {
            throw new HwpException(ErrorCode.INVALID_ARGUMENT, "PDF needs at least one page");
        }
        // 글꼴 개체 순서는 개체 번호 순 (포인터 주소 순이면 실행마다 PDF 바이트가 달라진다).
        ArrayList<FontEntry> fonts = new ArrayList<>();
        for (Map.Entry<TrueTypeFont, FontEntry> entry : this.fonts.entrySet()) {
            for (FontEntry f = entry.getValue(); f != null; f = f.next) fonts.add(f);
        }
        Lists.sort(fonts, (a, b) -> a.objectId < b.objectId);
        for (FontEntry f : fonts) {
            writeFont(f);
        }
        StringBuilder res = new StringBuilder("<< /ProcSet [/PDF /Text /ImageC /ImageB]");
        if (!this.fonts.isEmpty()) {
            res.append(" /Font <<");
            for (FontEntry f : fonts) {
                res.append(" " + f.name + " " + String.valueOf(f.objectId) + " 0 R");
            }
            res.append(" >>");
        }
        if (!imageNames.isEmpty()) {
            res.append(" /XObject <<");
            for (Map.Entry<Integer, String> entry : imageNames.entrySet()) {
                res.append(" " + entry.getValue() + " " + String.valueOf(entry.getKey()) + " 0 R");
            }
            res.append(" >>");
        }
        alphas.add(255);
        res.append(" /ExtGState <<");
        for (int a : alphas) {
            res.append(" /GS" + String.valueOf(a) + " << /ca " + num(a / 255.0) + " /CA " + num(a / 255.0) + " >>");
        }
        res.append(" >> >>");
        beginObject(resourcesId);
        out.ascii(res.toString());
        endObject();
        beginObject(pagesId);
        StringBuilder kids = new StringBuilder();
        for (int k = 0; k < pageIds.size(); k++) {
            int id = pageIds.get(k);
            kids.append(String.valueOf(id) + " 0 R ");
        }
        out.ascii("<< /Type /Pages /Kids [" + kids.toString() + "] /Count " + String.valueOf(pageIds.size()) + " >>");
        endObject();
        int infoId = beginObject();
        out.ascii("<< /Producer (hwpimg) >>");
        endObject();
        int catalogId = beginObject();
        out.ascii("<< /Type /Catalog /Pages " + String.valueOf(pagesId) + " 0 R >>");
        endObject();
        long xref = out.size();
        out.ascii("xref\n0 " + String.valueOf(offsets.size() + 1) + "\n0000000000 65535 f \n");
        for (int k = 0; k < offsets.size(); k++) {
            long off = offsets.get(k);
            out.ascii(Str.pad10(off < 0 ? 0 : off) + " 00000 n \n");
        }
        out.ascii("trailer\n<< /Size " + String.valueOf(offsets.size() + 1) + " /Root " + String.valueOf(catalogId)
                + " 0 R /Info " + String.valueOf(infoId) + " 0 R >>\nstartxref\n" + String.valueOf(xref)
                + "\n%%EOF\n");
        return out.take();
    }
}
