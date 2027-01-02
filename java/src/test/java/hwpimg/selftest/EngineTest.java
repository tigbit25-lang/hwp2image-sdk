// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.selftest;

import static org.junit.Assert.assertEquals;
import static org.junit.Assert.assertTrue;

import hwpimg.ErrorCode;
import hwpimg.HwpException;
import hwpimg.api.DocumentLoader;
import hwpimg.api.DocumentRenderer;
import hwpimg.api.ImageExporter;
import hwpimg.api.ImageFormat;
import hwpimg.api.RenderOptions;
import hwpimg.api.TextExtractor;
import hwpimg.api.TextSampleRenderer;
import hwpimg.codec.ImageDecoder;
import hwpimg.codec.JpegDecoder;
import hwpimg.codec.JpegEncoder;
import hwpimg.codec.PngEncoder;
import hwpimg.codec.TiffWriter;
import hwpimg.crypto.Aes;
import hwpimg.crypto.Des;
import hwpimg.crypto.HwpCrypto;
import hwpimg.crypto.OdfCrypto;
import hwpimg.crypto.Sha;
import hwpimg.equation.EqBox;
import hwpimg.equation.EqLayout;
import hwpimg.equation.EqNode;
import hwpimg.equation.EqParser;
import hwpimg.equation.EqSymbols;
import hwpimg.font.EmbeddedFonts;
import hwpimg.font.FontFace;
import hwpimg.font.FontManager;
import hwpimg.font.FontSet;
import hwpimg.font.FontSubsetter;
import hwpimg.font.HancomMetrics;
import hwpimg.font.TextPainter;
import hwpimg.font.TrueTypeFont;
import hwpimg.hwp3.Hwp3Parser;
import hwpimg.hwp3.Johab;
import hwpimg.io.Checksum;
import hwpimg.io.Cp949;
import hwpimg.io.Deflate;
import hwpimg.io.FileUtil;
import hwpimg.io.Inflate;
import hwpimg.layout.CellPager;
import hwpimg.layout.PageLayout;
import hwpimg.layout.Paginator;
import hwpimg.metafile.EmfPlayer;
import hwpimg.metafile.VtChart;
import hwpimg.metafile.WmfPlayer;
import hwpimg.model.BorderFill;
import hwpimg.model.BorderLine;
import hwpimg.model.Bullet;
import hwpimg.model.ControlKind;
import hwpimg.model.CharShape;
import hwpimg.model.CharShapeRun;
import hwpimg.model.FaceName;
import hwpimg.metafile.SvgPlayer;
import hwpimg.model.Control;
import hwpimg.model.Document;
import hwpimg.model.GenericControl;
import hwpimg.model.Lang;
import hwpimg.model.LineSeg;
import hwpimg.model.NoteShape;
import hwpimg.model.Numbering;
import hwpimg.model.PageDef;
import hwpimg.model.ParaHead;
import hwpimg.model.ParaShape;
import hwpimg.model.ObjectPlacement;
import hwpimg.model.Paragraph;
import hwpimg.model.PictureControl;
import hwpimg.model.Section;
import hwpimg.model.SectionDefControl;
import hwpimg.model.ShapeGeometry;
import hwpimg.model.ShapeMath;
import hwpimg.model.TableCell;
import hwpimg.model.TableControl;
import hwpimg.pdf.PdfVectorWriter;
import hwpimg.raster.AlphaMask;
import hwpimg.raster.Bitmap;
import hwpimg.raster.Canvas;
import hwpimg.raster.Path;
import hwpimg.raster.Rasterizer;
import hwpimg.render.BorderPainter;
import hwpimg.render.CharStyle;
import hwpimg.render.Device;
import hwpimg.render.ObjectRenderer;
import hwpimg.render.LineBreaker;
import hwpimg.render.LineLayout;
import hwpimg.render.PageRenderer;
import hwpimg.render.ParagraphRenderer;
import hwpimg.render.RenderContext;
import hwpimg.render.ShapeRenderer;
import hwpimg.render.TableGeometry;
import hwpimg.render.TableRenderer;
import hwpimg.util.ByteList;
import hwpimg.util.DoubleList;
import hwpimg.util.IntList;
import hwpimg.util.Lists;
import hwpimg.util.LongList;
import hwpimg.util.Str;
import hwpimg.xml.XmlElement;
import hwpimg.xml.XmlParser;

import org.junit.Test;

import java.util.ArrayList;
import java.util.Arrays;
import java.util.Set;
import java.util.TreeSet;
import java.util.function.IntFunction;
import java.util.function.IntPredicate;
import java.util.function.LongFunction;

/**
 * Minimal self-contained test runner (no third-party test framework).
 *   hwpimg_tests &lt;samples-dir&gt;
 */
/** 엔진 부품별 시험. C++ 판의 tests/test_main.cpp와 같은 내용입니다. */
public final class EngineTest {
    private static int g_failed = 0;
    private static int g_passed = 0;

    private interface MakeTableFn {
        TableControl call(int rows, int rowHeight);
    }

    private interface MakeTableFn2 {
        TableControl call(int rows, int rowHeight, int pageBreak);
    }

    private interface InkFn {
        int call(int cp);
    }

    private interface LineFn {
        LineSeg call(int vp);
    }

    private interface ParaFn2 {
        Paragraph call(String text, int vp, int lh, int ls);
    }

    private interface ParaFn3 {
        Paragraph call(String text, int vp, int lh);
    }

    private interface ParaFn {
        Paragraph call(int breakType, int vp);
    }

    private static void check(boolean cond, String what) {
        if (cond) {
            g_passed++;
        } else {
            g_failed++;
            Str.log("FAIL: " + what);
        }
    }

    private static ByteList bytes(IntList v) {
        ByteList out = new ByteList();
        for (int k = 0; k < v.size(); k++) {
            int b = v.get(k);
            out.add(b & 0xFF);
        }
        return out;
    }

    private static void testInflate() {
        // zlib.compress(b"hello hello hello hello", 9)[2:-4] (fixed Huffman with a back-reference)
        ByteList fixed = bytes(IntList.values(0xcb, 0x48, 0xcd, 0xc9, 0xc9, 0x57, 0xc8, 0x40, 0x27, 0x01));
        ByteList out = Inflate.inflateRaw(fixed);
        check(out.utf8(0, out.size()).equals("hello hello hello hello"), "inflate fixed huffman");
        // Stored block: BFINAL=1, BTYPE=00, LEN=3, NLEN=~3, "abc"
        ByteList stored = bytes(IntList.values(0x01, 0x03, 0x00, 0xfc, 0xff, 'a', 'b', 'c'));
        out = Inflate.inflateRaw(stored);
        check(out.utf8(0, out.size()).equals("abc"), "inflate stored block");
        boolean threw = false;
        try {
            Inflate.inflateRaw(bytes(IntList.values(0x07)));
        } catch (RuntimeException e) {
            threw = true;
        }
        check(threw, "inflate rejects invalid block type");
    }

    private static void testXml() {
        String s = "<?xml version=\"1.0\"?><a:root x=\"1&amp;2\"><a:t>A&lt;B<b/>&#xAC00;</a:t><![CDATA[<raw>]]></a:root>";
        XmlElement root = XmlParser.parse(ByteList.utf8Bytes(s));
        check(root.is("root"), "xml root local name");
        check(root.attr("x", "").equals("1&2"), "xml attribute entity");
        XmlElement t = root.child("t");
        check(t != null && t.allText().equals("A<B가"), "xml text, entities and numeric reference");
        check(root.allText().indexOf("<raw>") != -1, "xml CDATA");
    }

    private static void testUtf() {
        String utf8 = "한글 A \uD83D\uDE00";
        String u16 = utf8;
        check(u16.length() == 7, "utf8 -> utf16 length with surrogate pair");
        check(u16.equals(utf8), "utf16 -> utf8 round trip");
    }

    private static void testDeflateRoundTrip() {
        ArrayList<ByteList> inputs = new ArrayList<>();
        inputs.add(new ByteList());
        inputs.add(bytes(IntList.values('a')));
        ByteList text = new ByteList();
        for (int i = 0; i < 200000; i++) {
            text.add("HWP document text ".charAt(i % 18) & 0xFF);
        }
        inputs.add(text.copy());
        ByteList noise = new ByteList();
        int seed = 12345;
        for (int i = 0; i < 150000; i++) {
            seed = seed * 1103515245 + 12345;
            noise.add(seed >>> 16 & 0xFF);
        }
        inputs.add(noise.copy());
        ByteList mixed = noise.sub(0, 70000);
        mixed.addRange(text, 0, 90000);
        inputs.add(mixed);
        // Blank paper with a few marks: long runs of one value, longer than the window and a block.
        ByteList blank = new ByteList(300000, 0);
        for (int i = 0; i < 40; i++) {
            blank.set(i * 7001 + 3, i + 1);
        }
        inputs.add(blank);
        for (int n = 2; n < 20; n++) {
            inputs.add(new ByteList(n, 9)); // runs ending at the end
        }
        for (int level : new int[] {1, 6, 9}) {
            for (ByteList in : inputs) {
                ByteList z = Deflate.deflateRaw(in, level);
                check(Inflate.inflateRaw(z).equals(in), "deflate -> inflate round trip");
            }
        }
        ByteList zl = Deflate.deflateZlib(text, 6);
        check(Inflate.inflateZlib(zl).equals(text), "zlib round trip");
        check(zl.size() < text.size() / 50, "deflate compresses repetitive text");
        // Every cut of a short stream fails cleanly and keeps a correct start.
        ByteList shortIn = noise.sub(0, 300);
        shortIn.addRange(text, 0, 700);
        ByteList whole = Deflate.deflateRaw(shortIn, 6);
        boolean cutsOk = true;
        for (int n = 1; n < whole.size(); n++) {
            boolean[] done = {true};
            ByteList got = Inflate.inflateRawSalvage(whole.sub(0, n), done);
            cutsOk = cutsOk && !done[0] && got.size() <= shortIn.size() && shortIn.sub(0, got.size()).equals(got);
        }
        check(cutsOk, "a deflate stream cut anywhere keeps its decoded start");
        // Adler-32 over all-zero, mixed and odd-length data, against the definition.
        for (ByteList in : new ByteList[] {blank, noise, shortIn}) {
            long a = 1;
            long b = 0;
            for (int i = 5; i < in.size(); i++) {
                a = (a + in.get(i)) % 65521;
                b = (b + a) % 65521;
            }
            check(Checksum.adler32(in, 5, in.size() - 5) == ((b << 16) | a), "Adler-32");
        }
        // A damaged stream keeps the data decoded before the damage.
        ByteList z = Deflate.deflateRaw(text, 6);
        z.resize(z.size() / 2);
        boolean[] complete = {true};
        ByteList part = Inflate.inflateRawSalvage(z, complete);
        check(!complete[0] && part.size() > 1000 && part.size() < text.size()
                && text.sub(0, part.size()).equals(part), "a truncated deflate stream keeps its decoded start");
        // Damaged XML keeps the elements before the damage.
        String x = "<a><b k=\"1\"/><c>text</d><e x=";
        boolean[] damaged = {false};
        XmlElement root = XmlParser.parseSalvage(ByteList.utf8Bytes(x), damaged);
        check(damaged[0] && root.name.equals("a") && root.child("b") != null && root.child("c") != null,
                "damaged XML keeps the elements read before the damage");
    }

    private static void testCellMargins() {
        // A cell without its own margins takes the table's inner margins on all four sides (Hancom 2024).
        TableControl t = new TableControl();
        t.padding[0] = 283;
        t.padding[1] = 283;
        t.padding[2] = 0;
        t.padding[3] = 566;
        TableCell c = new TableCell();
        c.padding[0] = 141;
        c.padding[1] = 141;
        c.padding[2] = 141;
        c.padding[3] = 141;
        Document.applyTableMargins(c, t);
        check(c.padding[0] == 283 && c.padding[1] == 283 && c.padding[2] == 0 && c.padding[3] == 566,
                "cell without own margins takes the table's");
    }

    private static void testVtChart() {
        // 미리보기 없는 옛 차트: 읽은 값으로 WMF 차트를 만든다.
        VtChart.Data d = new VtChart.Data();
        d.categories = new ArrayList<>(Arrays.asList("2010", "2020"));
        d.series = new ArrayList<>(Arrays.asList("A", "B"));
        d.values = new ArrayList<>(Arrays.asList(DoubleList.values(328, 812), DoubleList.values(50, 70)));
        for (int type : new int[] {VtChart.BAR, VtChart.HBAR, VtChart.LINE, VtChart.PIE, VtChart.COMBINATION,
                VtChart.AREA}) {
            d.type = type;
            ByteList wmf = VtChart.toWmf(d, 20000, 15000);
            check(WmfPlayer.isWmf(wmf), "chart becomes a WMF");
        }
        check(VtChart.toWmf(d, 0, 15000).isEmpty(), "chart needs a box");
        VtChart.Data none = new VtChart.Data();
        check(VtChart.toWmf(none, 20000, 15000).isEmpty(), "chart without values draws nothing");
        VtChart.Data out = new VtChart.Data();
        check(!VtChart.parse(new ByteList(64, 0), out), "not an OLE chart");
        // HWPX OOXML 차트
        String x = "<c:chartSpace xmlns:c=\"c\"><c:chart><c:plotArea><c:barChart><c:barDir val=\"col\"/><c:ser><c:tx><c:v>A_x005F_x0041_</c:v></c:tx><c:cat><c:strLit><c:ptCount val=\"2\"/><c:pt idx=\"0\"><c:v>x</c:v></c:pt><c:pt idx=\"1\"><c:v>y</c:v></c:pt></c:strLit></c:cat><c:val><c:numLit><c:ptCount val=\"2\"/><c:pt idx=\"0\"><c:v>1.5</c:v></c:pt><c:pt idx=\"1\"><c:v>2e1</c:v></c:pt></c:numLit></c:val></c:ser></c:barChart></c:plotArea></c:chart></c:chartSpace>";
        VtChart.Data ox = new VtChart.Data();
        check(VtChart.parseOoxml(ByteList.utf8Bytes(x), ox), "OOXML chart parses");
        check(ox.series.size() == 1 && ox.series.get(0).equals("A_x0041_") && ox.categories.size() == 2
                && ox.values.get(0).get(1) == 20, "OOXML chart series, categories and values");
        check(Cp949.encode("가A").equals(Str.latin1(bytes(IntList.values(0xB0, 0xA1, 0x41)), 0, 3)), "CP949 encode");
    }

    /** 빈 바탕을 건너뛰는 빠른 길이 있는 저장기가 화소를 그대로 보존하는지: 단색 구간의 경계(16화소)와 가장자리를 섞은 그림. */
    private static void testEncodersKeepPixels() {
        for (int w : new int[] {1, 15, 16, 17, 33, 70}) {
            Bitmap bmp = new Bitmap(w, 40, -1);
            for (int y = 0; y < 40; y++) {
                for (int x = 0; x < w; x++) {
                    if (y >= 10 && y < 14) bmp.set(x, y, 0xFF204060); // a plain band
                    if (y >= 20 && x % 19 == y % 7) bmp.set(x, y, Bitmap.argb(255, x * 3, y * 5, 90));
                }
            }
            for (int pass = 0; pass < 2; pass++) {
                Bitmap back = ImageDecoder.decode(PngEncoder.encode(bmp, 96));
                boolean same = back.width() == w && back.height() == 40;
                for (int i = 0; same && i < w * 40; i++) {
                    same = back.pixels().get(i) == bmp.pixels().get(i);
                }
                check(same, "PNG keeps every pixel");
                bmp.set(0, 30, 0x40102030); // second pass: RGBA
            }
        }
        // One colour throughout: every block takes the flat path.
        for (int quality : new int[] {75, 95}) {
            Bitmap back = ImageDecoder.decode(JpegEncoder.encode(new Bitmap(40, 40, 0xFFC86432), quality, 96));
            boolean close = true;
            for (int i = 0; i < 40 * 40; i++) {
                int p = back.pixels().get(i);
                close = close && Math.abs(((p >> 16) & 0xFF) - 0xC8) <= 4 && Math.abs(((p >> 8) & 0xFF) - 0x64) <= 4
                        && Math.abs((p & 0xFF) - 0x32) <= 4;
            }
            check(close, "JPEG keeps a plain colour");
        }
    }

    /** 글꼴을 읽지 않고 답하는 표가 실제 글꼴 파일과 같은지. */
    private static void testEmbeddedFontTable() {
        for (int role = 0; role < EmbeddedFonts.ROLE_COUNT; role++) {
            TrueTypeFont f = EmbeddedFonts.get(role);
            check(EmbeddedFonts.available(role) == (f != null), "embedded font availability");
            if (f != null) check(EmbeddedFonts.isBold(role) == f.isBold() && !f.isItalic(), "embedded font weight");
        }
    }

    private static void testEncoders() {
        Bitmap bmp = new Bitmap(37, 23, 0xFF336699);
        bmp.set(5, 5, 0x80FF0000);
        RenderOptions o = new RenderOptions();
        o.format = ImageFormat.PNG;
        ByteList png = ImageExporter.encode(bmp, o);
        check(png.size() > 8 && png.get(0) == 0x89 && png.get(1) == 'P' && png.get(25) == 6,
                "PNG signature, RGBA colour type");
        o.format = ImageFormat.JPEG;
        ByteList jpg = ImageExporter.encode(bmp, o);
        check(jpg.size() > 4 && jpg.get(0) == 0xFF && jpg.get(1) == 0xD8 && jpg.get(jpg.size() - 2) == 0xFF
                && jpg.get(jpg.size() - 1) == 0xD9, "JPEG SOI/EOI markers");
        o.format = ImageFormat.TIFF;
        ByteList tif = ImageExporter.encode(bmp, o);
        check(tif.size() > 8 && tif.get(0) == 'I' && tif.get(1) == 'I' && tif.get(2) == 42, "TIFF header");
        o.format = ImageFormat.PDF;
        ByteList pdf = ImageExporter.encode(bmp, o);
        String pdfText = pdf.utf8(0, pdf.size());
        check(Str.compare(pdfText, 0, 8, "%PDF-1.4") == 0 && pdfText.indexOf("%%EOF") != -1,
                "PDF header and trailer");
        // PackBits: a run and a literal stretch, decoded by hand.
        ByteList row = bytes(IntList.values(7, 7, 7, 7, 1, 2, 3));
        ByteList pb = TiffWriter.packBits(row, 7);
        check(pb.equals(bytes(IntList.values(0xFD, 7, 2, 1, 2, 3))), "PackBits encoding");
        boolean threw = false;
        try {
            o.dpi = 0;
            ImageExporter.encode(bmp, o);
        } catch (RuntimeException error) {
            HwpException e = HwpException.of(error);
            threw = e.code() == ErrorCode.INVALID_ARGUMENT;
        }
        check(threw, "invalid dpi rejected");
    }

    private static void testSample(String dir, String file, String expect) {
        String path = dir + "/" + file;
        String what = "parse " + file;
        try {
            Document doc = DocumentLoader.loadFile(path, "");
            String text = TextExtractor.extract(doc);
            check(!doc.sections.isEmpty(), what);
            String what2 = what + " contains expected text";
            check(text.indexOf(expect) != -1, what2);
        } catch (RuntimeException error) {
            HwpException e = HwpException.of(error);
            Str.log(file + ": " + e.getMessage());
            check(false, what);
        }
    }

    private static void testPageCount(String dir, String file, int pages) {
        try {
            Document doc = DocumentLoader.loadFile(dir + "/" + file, "");
            FontManager fonts = new FontManager();
            DocumentRenderer renderer = new DocumentRenderer(doc, fonts);
            check(renderer.pageCount() == pages, file + " page count");
        } catch (RuntimeException error) {
            HwpException e = HwpException.of(error);
            check(false, file + ": " + e.getMessage());
        }
    }

    private static void testRasterizer() {
        // Half-pixel offset square: interior fully covered, edges half, corners a quarter.
        Path p = new Path();
        p.addRect(1.5, 1.5, 4, 4);
        AlphaMask m = Rasterizer.fill(p, Rasterizer.NONZERO, 0, 0, 10, 10);
        check(m.x() == 1 && m.y() == 1 && m.width() == 5 && m.height() == 5, "rasterizer mask bounds");
        check(m.get(2, 2) == 255, "rasterizer interior coverage");
        check(Math.abs(m.get(0, 2) - 128) <= 1, "rasterizer edge coverage");
        check(Math.abs(m.get(0, 0) - 64) <= 1, "rasterizer corner coverage");
        long total = 0;
        for (int y = 0; y < m.height(); y++) {
            for (int x = 0; x < m.width(); x++) {
                total += m.get(x, y);
            }
        }
        check(Math.abs(total - 16 * 255) <= 8, "rasterizer total area");
        // Two overlapping squares, same direction: nonzero fills the overlap, even-odd leaves a hole.
        Path two = new Path();
        two.addRect(0, 0, 4, 4);
        two.addRect(2, 0, 4, 4);
        AlphaMask nz = Rasterizer.fill(two, Rasterizer.NONZERO, 0, 0, 10, 10);
        AlphaMask eo = Rasterizer.fill(two, Rasterizer.EVEN_ODD, 0, 0, 10, 10);
        check(nz.get(3, 1) == 255 && eo.get(3, 1) == 0 && eo.get(1, 1) == 255, "nonzero and even-odd fill rules");
        // Clipping: a shape larger than the clip still fills the clip correctly.
        Path big = new Path();
        big.addRect(-100, -100, 300, 300);
        AlphaMask c = Rasterizer.fill(big, Rasterizer.NONZERO, 0, 0, 8, 8);
        check(c.width() == 8 && c.get(0, 0) == 255 && c.get(7, 7) == 255, "rasterizer clip");
        // Curves: a circle of radius 20 covers about pi*r^2.
        Path circle = new Path();
        double k = 0.5522847498 * 20;
        circle.moveTo(50, 30);
        circle.cubicTo(50 + k, 30, 70, 50 - k, 70, 50);
        circle.cubicTo(70, 50 + k, 50 + k, 70, 50, 70);
        circle.cubicTo(50 - k, 70, 30, 50 + k, 30, 50);
        circle.cubicTo(30, 50 - k, 50 - k, 30, 50, 30);
        circle.close();
        AlphaMask cm = Rasterizer.fill(circle, Rasterizer.NONZERO, 0, 0, 100, 100);
        double area = 0;
        for (int y = 0; y < cm.height(); y++) {
            for (int x = 0; x < cm.width(); x++) {
                area += cm.get(x, y) / 255.0;
            }
        }
        check(Math.abs(area - 3.14159265 * 400) < 10, "rasterizer circle area (within flattening tolerance)");
    }

    private static void testCanvas() {
        Bitmap b = new Bitmap(4, 4, -1);
        Canvas c = new Canvas(b);
        c.blendPixel(0, 0, Bitmap.argb(255, 0, 0, 0), 128);
        int g = b.get(0, 0) & 0xFF;
        check(g >= 126 && g <= 128 && ((b.get(0, 0) >> 24) & 0xFF) == 255, "canvas 50% black over white");
        c.fillRect(1, 1, 2, 2, Bitmap.argb(255, 255, 0, 0));
        check(b.get(1, 1) == Bitmap.argb(255, 255, 0, 0) && b.get(3, 3) == -1, "canvas fillRect");
        Bitmap t = new Bitmap(1, 1, 0);
        Canvas ct = new Canvas(t);
        ct.blendPixel(0, 0, Bitmap.argb(128, 0, 0, 255), 255);
        check(((t.get(0, 0) >> 24) & 0xFF) == 128 && (t.get(0, 0) & 0xFF) == 255, "canvas over transparent");
    }

    private static void testFonts() {
        check(FontManager.classify("함초롬돋움") == FontManager.CLASS_SANS, "classify 돋움 as sans");
        check(FontManager.classify("함초롬바탕") == FontManager.CLASS_SERIF, "classify 바탕 as serif");
        check(FontManager.classify("Malgun Gothic") == FontManager.CLASS_SANS, "classify Malgun Gothic");
        check(FontManager.classify("Times New Roman") == FontManager.CLASS_SERIF, "classify Times");
        // [한글] 배포할 수 없는 글꼴 이름은 비슷한 오픈소스 글꼴로, 나눔이 더 비슷한 이름은 -1 로 (C++ 시험과 같음).
        check(FontManager.lookAlike("돋움체", false) == EmbeddedFonts.GOTHIC_REGULAR, "look-alike 돋움체");
        check(FontManager.lookAlike("한양중고딕", true) == EmbeddedFonts.GOTHIC_BOLD, "look-alike bold 한양중고딕");
        check(FontManager.lookAlike("한양견고딕", false) == EmbeddedFonts.GOTHIC_BOLD, "look-alike 한양견고딕");
        check(FontManager.lookAlike("HY견고딕", false) == EmbeddedFonts.HEADLINE, "look-alike HY견고딕");
        check(FontManager.lookAlike("HY헤드라인M", false) == EmbeddedFonts.HEADLINE, "look-alike HY헤드라인M");
        check(FontManager.lookAlike("Times New Roman", true) == EmbeddedFonts.TIMES_BOLD, "look-alike bold Times");
        check(FontManager.lookAlike("맑은 고딕", false) == -1 && FontManager.lookAlike("함초롬돋움", false) == -1
                && FontManager.lookAlike("휴먼명조", false) == -1, "faces the Nanum fonts match best");
        if (EmbeddedFonts.get(EmbeddedFonts.GOTHIC_REGULAR) != null) {
            FontManager alike = new FontManager();
            FontSet dotum = alike.resolve("돋움", false, false);
            int[] g = {0};
            check(dotum.find(0xAC00, g) == 0 && g[0] != 0, "돋움 draws Hangul with the look-alike");
            check(dotum.find('.', g) != 0 && dotum.find(' ', g) != 0 && g[0] != 0,
                    "punctuation and spaces stay with the Nanum fonts");
            FontSet arial = alike.resolve("Arial", false, false);
            check(arial.find('A', g) == 0 && g[0] != 0 && arial.find(0xAC00, g) != 0, "Arial look-alike is Latin only");
        }
        // JAR 에는 비슷한 글꼴이 모두 들어 있어야 한다. / The JAR carries every look-alike.
        for (int role = 0; role < EmbeddedFonts.ROLE_COUNT; role++) {
            check(EmbeddedFonts.get(role) != null, EmbeddedFonts.fileName(role));
        }
        check(TrueTypeFont.faceCount(bytes(IntList.values(1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12))) == 0,
                "faceCount rejects non-font");
        FontManager fonts = new FontManager();
        FontSet serif = null;
        try {
            serif = fonts.resolve("함초롬바탕", false, false);
        } catch (RuntimeException error) {
            HwpException e = HwpException.of(error);
            check(false, e.getMessage());
            return;
        }
        check(serif.faces().size() == 4, "embedded serif set has primary and fallbacks");
        TrueTypeFont f = serif.primary().font();
        boolean named = false;
        for (String n : f.familyNames()) {
            if (n.equals("나눔명조") || n.equals("NanumMyeongjo")) {
                named = true;
            }
        }
        check(named, "serif face is Nanum Myeongjo");
        int[] glyph = {0};
        check(serif.find(0xAC00, glyph) == 0 && glyph[0] != 0, "Hangul from primary font");
        check(serif.find(0x6F22, glyph) == 3 && glyph[0] != 0, "Hanja from fallback font");
        Path outline = new Path();
        f.appendOutline(f.glyphIndex(0xAC00), outline);
        check(!outline.isEmpty(), "glyph outline read");
        Path composite = new Path(); // Nanum builds many glyphs from components
        f.appendOutline(f.glyphIndex(0xD55C), composite);
        check(!composite.isEmpty(), "composite glyph outline read");
        FontSet bold = fonts.resolve("돋움", true, false);
        check(bold.primary().font().isBold() && !bold.primary().syntheticBold(), "real bold sans");
        int hanjaFace = bold.find(0x6F22, glyph);
        check(bold.faces().get(hanjaFace).syntheticBold(), "synthetic bold for regular-only fallback");
        double w = TextPainter.measure(serif, "가나", 20, 1.0, 0);
        double w2 = TextPainter.measure(serif, "가나", 20, 0.5, 0);
        check(w > 30 && w < 45 && Math.abs(w2 - w / 2) < 0.01, "measure with horizontal scale");
        Bitmap page = new Bitmap(200, 60, -1);
        Canvas canvas = new Canvas(page);
        TextPainter.drawText(canvas, fonts.glyphCache(), serif, "한글 \u6F22\u5B57", 10, 40, 24, 1.0, 0,
                Bitmap.argb(255, 0, 0, 0));
        int dark = 0;
        for (int k = 0; k < page.editPixels().size(); k++) {
            int p = page.editPixels().get(k);
            if ((p & 0xFF) < 128) {
                dark++;
            }
        }
        check(dark > 200 && dark < 4000, "text drawn on canvas");
        RenderOptions o = new RenderOptions();
        o.dpi = 144;
        Bitmap sample = TextSampleRenderer.render(fonts, "가나다\nabc", "돋움", 10, true, false, o);
        check(sample.height() > 40 && sample.width() > 40, "text sample image sized for two lines at 144 dpi");
        boolean threw = false;
        try {
            TextSampleRenderer.render(fonts, "x", "", 0, false, false, o);
        } catch (RuntimeException e2) {
            threw = true;
        }
        check(threw, "text sample rejects size 0");
    }

    private static Bitmap gradient(int w, int h, boolean alpha) {
        Bitmap b = new Bitmap(w, h, 0);
        for (int y = 0; y < h; y++) {
            for (int x = 0; x < w; x++) {
                b.set(x, y, Bitmap.argb(alpha ? x * 255 / (w - 1) : 255, x * 255 / (w - 1), y * 255 / (h - 1),
                        (x * y) & 0xFF));
            }
        }
        return b;
    }

    private static void testDecoders() {
        Bitmap src = gradient(61, 47, true);
        Bitmap png = ImageDecoder.decode(PngEncoder.encode(src, 96));
        check(png.width() == 61 && png.editPixels().equals(src.editPixels()), "PNG encode -> decode is lossless");
        Bitmap opaque = gradient(61, 47, false);
        for (int c = 0; c < 3; c++) {
            TiffWriter w = new TiffWriter(c, 96);
            w.addPage(opaque);
            Bitmap t = ImageDecoder.decode(w.finish());
            check(t.editPixels().equals(opaque.editPixels()), c == 0 ? "TIFF none round trip" : c == 1
                    ? "TIFF LZW round trip" : "TIFF PackBits round trip");
        }
        Bitmap jpg = ImageDecoder.decode(JpegEncoder.encode(opaque, 95, 96));
        double se = 0;
        for (int i = 0; i < opaque.editPixels().size(); i++) {
            int a = opaque.editPixels().get(i);
            int b = jpg.editPixels().get(i);
            for (int sh = 0; sh < 24; sh += 8) {
                double d = ((a >> sh) & 0xFF) - ((b >> sh) & 0xFF);
                se += d * d;
            }
        }
        double mse = se / (opaque.editPixels().size() * 3.0);
        double psnr = 10 * Math.log10(255.0 * 255.0 / (mse > 0 ? mse : 1e-9));
        check(jpg.width() == 61 && psnr > 35, "JPEG encode -> decode PSNR above 35 dB");
        {
            // A vector PDF embeds a YCbCr JPEG as it is; a changed bitmap drops its JPEG source.
            ByteList file = JpegEncoder.encode(opaque, 95, 96);
            check(JpegDecoder.pdfColorSpace(file).equals("/DeviceRGB"), "JPEG embeds in PDF as DeviceRGB");
            check(JpegDecoder.pdfColorSpace(bytes(IntList.values(1, 2, 3))).isEmpty(), "non-JPEG is not embedded");
            Bitmap copy = jpg.copy();
            copy.setJpegSource(file);
            check(copy.jpegSource() != null, "bitmap keeps its JPEG source");
            copy.set(0, 0, 0);
            check(copy.jpegSource() == null, "editing pixels drops the JPEG source");
        }
        boolean threw = false;
        try {
            ImageDecoder.decode(bytes(IntList.values(1, 2, 3, 4, 5, 6, 7, 8, 9)));
        } catch (RuntimeException error) {
            HwpException e = HwpException.of(error);
            threw = e.code() == ErrorCode.UNSUPPORTED_FORMAT;
        }
        check(threw, "unknown image format rejected");
    }

    /** 열리지 않았거나 아직 다 읽히지 않은(전부 0) 파일은 형식 오류가 아니라 입출력 오류로 보고한다. */
    private static void testUnreadFileIsIoError() {
        String path = FileUtil.tempFile("hwpimg_unread_test.hwp");
        FileUtil.writeAll(path, new ByteList(4096, 0));
        ErrorCode code = ErrorCode.INTERNAL;
        try {
            DocumentLoader.loadFile(path, "");
        } catch (RuntimeException error) {
            HwpException e = HwpException.of(error);
            code = e.code();
        }
        check(code == ErrorCode.IO_ERROR, "all-zero file reported as an I/O error");
        FileUtil.remove(path);
        code = ErrorCode.INTERNAL;
        try {
            DocumentLoader.loadFile(path, "");
        } catch (RuntimeException error) {
            HwpException e = HwpException.of(error);
            code = e.code();
        }
        check(code == ErrorCode.IO_ERROR, "missing file reported as an I/O error");
    }

    /** Share of pixels that are not white. */
    private static double inkRatio(Bitmap bmp) {
        long ink = 0;
        for (int k = 0; k < bmp.pixels().size(); k++) {
            int p = bmp.pixels().get(k);
            if ((p & 0xFFFFFF) != 0xFFFFFF) {
                ink++;
            }
        }
        return (double) ink / (double) bmp.pixels().size();
    }

    private static void testShapeCurrentSize() {
        // A text box that grew taller with its text keeps a stale object height; its current size
        // and matrix give the real one.
        GenericControl g = new GenericControl(ControlKind.SHAPE, 0);
        g.hasPlacement = true;
        g.placement.width = 48403;
        g.placement.height = 1750;
        g.geometry.originalWidth = 31740;
        g.geometry.originalHeight = 2580;
        g.geometry.currentWidth = 48403;
        g.geometry.currentHeight = 3999;
        double[] m = {1.525, 0, 0, 0, 1.550, 0};
        for (int k = 0; k < 6; k++) {
            g.geometry.matrix[k] = m[k];
        }
        g.lists.add(new ArrayList<>());
        Document.adoptCurrentSize(g);
        check(g.placement.height == 3999, "text box takes its current height");
        // A shape scaled as a whole keeps its object size.
        GenericControl s = new GenericControl(ControlKind.SHAPE, 0);
        s.hasPlacement = true;
        s.placement.width = 7312;
        s.placement.height = 1300;
        s.geometry.originalWidth = 30880;
        s.geometry.originalHeight = 6832;
        s.geometry.currentWidth = 30880;
        s.geometry.currentHeight = 6832;
        s.lists.add(new ArrayList<>());
        Document.adoptCurrentSize(s);
        check(s.placement.height == 1300 && s.placement.width == 7312, "scaled shape keeps its size");
    }

    private static void testTableGeometry() {
        // 2 x 2 table where row 0 is one merged cell: column boundaries come from row 1.
        TableControl t = new TableControl();
        t.rows = 2;
        t.cols = 2;
        TableCell a = new TableCell();
        a.col = 0;
        a.row = 0;
        a.colSpan = 2;
        a.width = 3000;
        a.height = 500;
        TableCell b = new TableCell();
        b.col = 0;
        b.row = 1;
        b.width = 1000;
        b.height = 700;
        TableCell c = new TableCell();
        c.col = 1;
        c.row = 1;
        c.width = 2000;
        c.height = 700;
        t.cells = new ArrayList<>(Arrays.asList(a, b, c));
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        TableGeometry g = TableRenderer.geometry(ctx, t);
        check(g.colX.size() == 3 && g.colX.get(1) == 1000 && g.colX.get(2) == 3000,
                "table columns solved from cell widths");
        check(g.rowY.size() == 3 && g.rowY.get(1) == 500 && g.rowY.get(2) == 1200,
                "table rows solved from cell heights");
        // Top row and most others store no height: the row that stores one keeps it, and the empty
        // rows share what the table's height leaves.
        TableControl e = new TableControl();
        e.rows = 5;
        e.cols = 1;
        e.placement.height = 10000;
        for (int r = 0; r < 5; r++) {
            TableCell cell = new TableCell();
            cell.row = r;
            cell.width = 3000;
            cell.height = r == 1 ? 1000 : 0;
            e.cells.add(cell);
        }
        TableGeometry ge = TableRenderer.geometry(ctx, e);
        check(ge.rowY.size() == 6 && Math.abs(ge.rowY.get(2) - ge.rowY.get(1) - 1000) < 1
                && Math.abs(ge.rowY.get(5) - 10000) < 1, "stored row height kept below an empty top row");
        // 한 행의 한 행짜리 칸들이 서로 다른 높이를 저장하면 가장 큰 높이가 행 높이다
        // (첫 칸만 100 작게 저장된 경우). One row whose cells store different heights is as tall
        // as the tallest of them.
        TableControl m = new TableControl();
        m.rows = 2;
        m.cols = 2;
        for (int r = 0; r < 2; r++) {
            for (int col = 0; col < 2; col++) {
                TableCell cell = new TableCell();
                cell.row = r;
                cell.col = col;
                cell.width = 1000;
                cell.height = col == 0 ? 1282 : 1382;
                m.cells.add(cell);
            }
        }
        TableGeometry gm = TableRenderer.geometry(ctx, m);
        check(gm.rowY.size() == 3 && Math.abs(gm.rowY.get(1) - 1382) < 1 && Math.abs(gm.rowY.get(2) - 2764) < 1,
                "row takes the tallest stored cell height");
        check(RenderContext.formatNumber(14, 2).equals("XIV") && RenderContext.formatNumber(3, 5).equals("c"),
                "page number formats");
    }

    private static void testShapes() {
        // Matrix composition: translate after scale.
        double[] m = {1, 0, 100, 0, 1, 50};
        double[] sc = {2, 0, 0, 0, 3, 0};
        ShapeMath.compose(m, sc);
        check(m[0] == 2 && m[4] == 3 && m[2] == 100 && m[5] == 50, "shape matrix compose");
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Bitmap bmp = new Bitmap(100, 100, Bitmap.argb(255, 255, 255, 255));
        Device dev = new Device(bmp, fonts.glyphCache(), 72); // 72 dpi: 100 HWPUNIT per pixel
        // Filled rectangle, 2000 x 1000 own units drawn into a 4000 x 4000 box at (1000, 1000).
        ShapeGeometry rect = new ShapeGeometry();
        rect.type = ShapeGeometry.RECT;
        rect.originalWidth = 2000;
        rect.originalHeight = 1000;
        rect.fill.fillType = 1;
        rect.fill.backgroundColor = 0x0000FF; // COLORREF red
        rect.lineType = 1;
        rect.lineColor = 0;
        double[] bm = new double[6];
        ShapeRenderer.boxMatrix(rect, 1000, 1000, 4000, 4000, bm);
        ShapeRenderer.draw(ctx, dev, rect, bm);
        int inside = bmp.get(30, 30);
        check(((inside >> 16) & 0xFF) > 200 && (inside & 0xFF) < 50, "rectangle filled with its colour");
        check((bmp.get(10, 30) & 0xFF) < 60, "rectangle outline drawn on its left edge");
        check(bmp.get(60, 60) == Bitmap.argb(255, 255, 255, 255), "nothing drawn outside the box");
        // [한글] 2번 선은 한컴처럼 긴 토막(굵기의 7.5배)과 그보다 짧은 간격(4.2배)으로 그린다.
        {
            Bitmap db = new Bitmap(100, 10, Bitmap.argb(255, 255, 255, 255));
            Device ddev = new Device(db, fonts.glyphCache(), 72);
            ddev.drawLine(0, 500, 10000, 500, 200, Bitmap.argb(255, 0, 0, 0), Device.LINE_DASH);
            int runs = 0;
            int inked = 0;
            boolean prev = false;
            for (int x = 0; x < 100; x++) {
                boolean ink = (db.get(x, 5) & 0xFF) < 128;
                if (ink) {
                    inked++;
                }
                if (ink && !prev) {
                    runs++;
                }
                prev = ink;
            }
            check(runs >= 4 && runs <= 5 && inked > 55 && inked < 75,
                    "dashed line drawn as long strokes with shorter gaps");
        }
        // [한글] 가는 점선은 한 주기가 몇 화소보다 짧으면 1화소 점과 1화소 간격으로 촘촘하게 그린다.
        {
            Bitmap db = new Bitmap(100, 10, Bitmap.argb(255, 255, 255, 255));
            Device ddev = new Device(db, fonts.glyphCache(), 72);
            ddev.drawLine(0, 500, 10000, 500, 36, Bitmap.argb(255, 0, 0, 0), Device.LINE_DOT);
            int runs = 0;
            int inked = 0;
            boolean prev = false;
            for (int x = 0; x < 100; x++) {
                boolean ink = (db.get(x, 5) & 0xFF) < 128;
                if (ink) {
                    inked++;
                }
                if (ink && !prev) {
                    runs++;
                }
                prev = ink;
            }
            check(runs >= 45 && inked <= 55, "thin dotted line drawn as dense one-pixel dots");
        }
        // Line with an arrowhead at its end: the head is wider than the line.
        {
            Bitmap ab = new Bitmap(100, 100, Bitmap.argb(255, 255, 255, 255));
            Device adev = new Device(ab, fonts.glyphCache(), 72);
            ShapeGeometry line = new ShapeGeometry();
            line.type = ShapeGeometry.LINE;
            line.originalWidth = 8000;
            line.originalHeight = 0;
            line.points = IntList.values(0, 0, 8000, 0);
            line.lineType = 1;
            line.lineColor = 0;
            line.lineWidth = 28;
            line.tailStyle = 1;
            line.tailSize = 4;
            double[] lm = {1, 0, 1000, 0, 1, 5000};
            ShapeRenderer.draw(ctx, adev, line, lm);
            check((ab.get(82, 47) & 0xFF) < 128, "arrowhead drawn beside the line near its end");
            check(ab.get(30, 47) == Bitmap.argb(255, 255, 255, 255), "no head along the line");
        }
        // Parallel shadow to the lower right, 600 HWPUNIT (6 px here) beyond the body.
        {
            Bitmap sb = new Bitmap(100, 100, Bitmap.argb(255, 255, 255, 255));
            Device sdev = new Device(sb, fonts.glyphCache(), 72);
            ShapeGeometry box = rect;
            box.shadowType = 4;
            box.shadowColor = 0x000000;
            double[] sm = new double[6];
            ShapeRenderer.boxMatrix(box, 1000, 1000, 4000, 4000, sm);
            ShapeRenderer.draw(ctx, sdev, box, sm);
            check((sb.get(53, 53) & 0xFFFFFF) == 0, "shadow drawn beyond the body");
            check((sb.get(5, 53) & 0xFFFFFF) == 0xFFFFFF, "no shadow on the other side");
        }
        // Group member: its matrix places it relative to the group origin.
        ShapeGeometry ell = new ShapeGeometry();
        ell.type = ShapeGeometry.ELLIPSE;
        ell.inGroup = true;
        ell.originalWidth = 1000;
        ell.originalHeight = 1000;
        ell.matrix[2] = 1000; // 10 px right of the group origin
        ell.fill.fillType = 1;
        ell.fill.backgroundColor = 0xFF0000; // blue
        double[] gm = new double[6];
        ShapeRenderer.groupMatrix(ell, 6000, 6000, gm);
        ShapeRenderer.draw(ctx, dev, ell, gm);
        int c = bmp.get(75, 65);
        check((c & 0xFF) > 200 && ((c >> 16) & 0xFF) < 50, "group member drawn at its matrix position");
        check(bmp.get(70, 60) == Bitmap.argb(255, 255, 255, 255), "ellipse corner left empty");
    }

    private static void testEquations() {
        EqNode f = EqParser.parse("{1} over {2}");
        check(f.type == EqNode.FRACTION && f.children.size() == 2, "equation: over makes a fraction");
        EqNode r = EqParser.parse("sqrt {3} of {5}");
        check(r.type == EqNode.ROOT && r.children.size() == 2, "equation: sqrt n of x has an index");
        EqNode sc = EqParser.parse("a_{n}^{2}");
        check(sc.type == EqNode.SCRIPT && sc.children.get(1) != null && sc.children.get(2) != null,
                "equation: sub and sup on one base");
        EqNode fe = EqParser.parse("LEFT ( x RIGHT )");
        check(fe.type == EqNode.FENCE && fe.left.equals("(") && fe.right.equals(")"), "equation: left/right fence");
        EqNode ca = EqParser.parse("cases{a && b # c && d}");
        check(ca.type == EqNode.MATRIX && ca.children.size() == 2 && ca.children.get(0).children.size() == 2,
                "equation: cases rows and columns");
        EqNode gr = EqParser.parse("alpha + SIGMA + Sigma");
        check(gr.type == EqNode.ROW && gr.children.size() == 5 && gr.children.get(2).text.equals("\u03A3")
                && gr.children.get(4).text.equals("\u03A3"), "equation: Greek letters by case");
        // [한글] 한글 수식 규격(1.3)의 명령과 예제.
        EqNode term = EqParser.parse("10a^3 over 2^k x");
        check(term.type == EqNode.ROW && term.children.size() == 2 && term.children.get(0).type == EqNode.FRACTION
                && term.children.get(0).children.get(0).children.size() == 2
                && term.children.get(0).children.get(1).type == EqNode.SCRIPT,
                "equation: letters and digits without a space are one term of a fraction");
        EqNode limits = EqParser.parse("lim_N->inf 1");
        check(limits.children.size() == 2 && limits.children.get(0).type == EqNode.SCRIPT
                && limits.children.get(0).children.get(1).children.size() == 3,
                "equation: a limit runs to the next space");
        EqNode lg = EqParser.parse("logx");
        check(lg.children.size() == 2 && lg.children.get(0).type == EqNode.FUNCTION
                && lg.children.get(1).text.equals("x"), "equation: logx is log x");
        EqNode col = EqParser.parse("COLOR {255,0,128} {3}");
        check(col.type == EqNode.COLOR && col.color == 0xFF0080, "equation: colour command");
        EqNode rel = EqParser.parse("A REL <-> {+2} {-5} B");
        check(rel.children.size() == 3 && rel.children.get(1).type == EqNode.RELATION
                && rel.children.get(1).text.equals("\u2194") && rel.children.get(1).children.get(1) != null,
                "equation: relation arrow with text above and below");
        EqNode cols = EqParser.parse("matrix{col{a#b} rcol{1#2}}");
        check(cols.type == EqNode.MATRIX && cols.children.size() == 2 && cols.children.get(0).children.size() == 2
                && cols.aligns.size() == 2 && cols.aligns.get(1) == 2, "equation: matrix written by columns");
        check(EqParser.parse("image").text.equals("\u2252") && EqParser.parse("ATT").text.equals("\u203B")
                && EqParser.parse("deg").type == EqNode.FUNCTION && EqParser.parse("DEG").text.equals("\u00B0"),
                "equation: symbols of the published table");
        // Malformed scripts must not crash or loop.
        for (String bad : new String[] {"LONGDIV", "LADDER {", "SLADDER{&&#&}", "matrix{col", "matrix{col{col{col}}}",
                "COLOR {1", "scale", "scale 0 scale 9999999999 x", "REL", "bigg", "x LSUB", "LSUP", "over", "_",
                "a over"}) {
            FontManager some = new FontManager();
            FontSet set = some.resolve("바탕", false, false);
            new EqLayout(set, set, set).layout(EqParser.parse(bad), 1000, 0);
        }
        StringBuilder deep = new StringBuilder();
        for (int k = 0; k < 3000; k++) {
            deep.append("scale 90 matrix{col{");
        }
        EqParser.parse(deep.toString());
        EqParser.parse("}}}{{ LEFT RIGHT over over ^ _ sqrt root of matrix{ # & } RIGHT (");
        EqParser.parse("");
        FontManager fonts = new FontManager();
        FontSet roman = fonts.resolve("바탕", false, false);
        FontSet italic = fonts.resolve("바탕", false, true);
        FontSet bold = fonts.resolve("바탕", true, false);
        EqLayout layout = new EqLayout(roman, italic, bold);
        EqBox one = layout.layout(EqParser.parse("x"), 1000, 0);
        EqBox frac = layout.layout(f, 1000, 0);
        check(Math.abs(one.height() - 1020) < 1, "equation: text box height");
        check(frac.height() > 2200 && frac.height() < 2500 && frac.ascent > 1400,
                "equation: fraction box like Hancom's");
    }

    private static void testRenderSample(String dir, String file, int minPages) {
        String what = "render " + file;
        try {
            Document doc = DocumentLoader.loadFile(dir + "/" + file, "");
            DocumentRenderer r = new DocumentRenderer(doc, new FontManager());
            int pages = r.pageCount();
            String w1 = what + ": page count";
            check(pages >= minPages, w1);
            RenderOptions o = new RenderOptions();
            o.dpi = 48;
            double ink = 0;
            for (int i = 0; i < pages; i++) {
                Bitmap bmp = r.renderPage(i, o);
                ink = Math.max(ink, inkRatio(bmp));
                String w2 = what + ": A4 page size";
                check(bmp.width() == 397 && bmp.height() == 561, w2);
            }
            String w3 = what + ": pages have content";
            check(ink > 0.02, w3);
            boolean threw = false;
            try {
                r.renderPage(pages, o);
            } catch (RuntimeException error) {
                HwpException e = HwpException.of(error);
                threw = e.code() == ErrorCode.PAGE_OUT_OF_RANGE;
            }
            String w4 = what + ": page index checked";
            check(threw, w4);
        } catch (RuntimeException error) {
            HwpException e = HwpException.of(error);
            Str.log(file + ": " + e.getMessage());
            check(false, what);
        }
    }

    private static void put16(ByteList v, int x) {
        v.add(x & 0xFF);
        v.add((x >> 8) & 0xFF);
    }

    private static void put32(ByteList v, long x) {
        put16(v, (int) (x & 0xFFFF));
        put16(v, (int) ((x >> 16) & 0xFFFF));
    }

    private static void wmfRecord(ByteList v, int fn, IntList params) {
        put32(v, 3 + (long) params.size());
        put16(v, fn);
        for (int k = 0; k < params.size(); k++) {
            int p = params.get(k);
            put16(v, p);
        }
    }

    private static void emfRecord(ByteList v, long type, LongList params) {
        put32(v, type);
        put32(v, 8 + 4 * (long) params.size());
        for (int k = 0; k < params.size(); k++) {
            long p = params.get(k);
            put32(v, p);
        }
    }

    private static void testMetafiles() {
        check(Cp949.decode(bytes(IntList.values(0xB0, 0xA1, 0x41)), 0, 3).equals("가A"), "cp949 decode");
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        int white = Bitmap.argb(255, 255, 255, 255);
        // WMF: window 0..100, a red brush, a rectangle covering the left half.
        ByteList wmf = new ByteList();
        put16(wmf, 1);
        put16(wmf, 9);
        put16(wmf, 0x300);
        put32(wmf, 0);
        put16(wmf, 2);
        put32(wmf, 0);
        put16(wmf, 0);
        wmfRecord(wmf, 0x020B, IntList.values(0, 0));
        wmfRecord(wmf, 0x020C, IntList.values(100, 100));
        wmfRecord(wmf, 0x02FC, IntList.values(0, 0x00FF, 0x0000, 0)); // solid brush, COLORREF red
        wmfRecord(wmf, 0x012D, IntList.values(0));
        wmfRecord(wmf, 0x02FA, IntList.values(5, 0, 0, 0, 0)); // null pen
        wmfRecord(wmf, 0x012D, IntList.values(1));
        wmfRecord(wmf, 0x041B, IntList.values(100, 50, 0, 0)); // bottom, right, top, left
        wmfRecord(wmf, 0x0000, new IntList());
        check(WmfPlayer.isWmf(wmf), "wmf detected");
        {
            Bitmap bmp = new Bitmap(100, 100, white);
            Device dev = new Device(bmp, fonts.glyphCache(), 72);
            WmfPlayer.play(ctx, dev, wmf, 0, 0, 10000, 10000);
            int left = bmp.get(20, 50);
            check(((left >> 16) & 0xFF) > 200 && (left & 0xFF) < 50, "wmf rectangle filled red");
            check(bmp.get(80, 50) == white, "wmf right half untouched");
        }
        // EMF: frame 0..1000 (0.01 mm) on a 100 px / 10 mm device, a blue ellipse filling it.
        ByteList emf = new ByteList();
        emfRecord(emf, 1, LongList.values(0, 0, 99, 99, 0, 0, 1000, 1000, 0x464D4520, 0x10000, 0, 0, 0, 0, 0, 0, 100,
                100, 10, 10));
        emfRecord(emf, 39, LongList.values(1, 0, 0xFF0000, 0)); // brush #1: COLORREF blue
        emfRecord(emf, 37, LongList.values(1));
        emfRecord(emf, 37, LongList.values(0x80000008L)); // NULL_PEN
        emfRecord(emf, 42, LongList.values(0, 0, 100, 100));
        emfRecord(emf, 14, LongList.values(0, 16, 20));
        check(EmfPlayer.isEmf(emf), "emf detected");
        {
            Bitmap bmp = new Bitmap(100, 100, white);
            Device dev = new Device(bmp, fonts.glyphCache(), 72);
            EmfPlayer.play(ctx, dev, emf, 0, 0, 10000, 10000);
            int centre = bmp.get(50, 50);
            check((centre & 0xFF) > 200 && ((centre >> 16) & 0xFF) < 50, "emf ellipse filled blue");
            check(bmp.get(2, 2) == white, "emf ellipse leaves the corner");
        }
    }

    // [한글] 한 줄짜리 문단을 높이가 같은 여러 줄로 나눈다. 본문의 반보다 높은 글줄은 한컴이 쓴 배치로 보지 않기 때문이다.
    // Splits a one-line paragraph into lines of equal height: a text line over half a body high is not a layout of Hancom's.
    private static void splitLine(Paragraph p, int parts) {
        LineSeg whole = p.lineSegs.get(0);
        p.lineSegs.clear();
        p.text += Str.repeat('x', parts - 1);
        for (int i = 0; i < parts; i++) {
            LineSeg seg = whole.copy();
            seg.textStart = i;
            seg.lineHeight = whole.lineHeight / parts;
            seg.textHeight = seg.lineHeight;
            seg.vertPos = whole.vertPos + i * seg.lineHeight;
            if (i + 1 < parts) {
                seg.lineSpacing = 0;
            }
            p.lineSegs.add(seg);
        }
    }

    private static void testKeepWithNextMovesWithNextLine() {
        // [한글] '다음 문단과 함께' 문단은 다음 문단 첫 줄과 같은 쪽에 놓인다 (C++ 시험과 같음).
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        Section sec = doc.sections.get(0);
        sec.pageDef.height = 20000;
        sec.pageDef.marginTop = 0;
        sec.pageDef.marginBottom = 0;
        sec.pageDef.marginHeader = 0;
        sec.pageDef.marginFooter = 0;
        ParaShape plain = new ParaShape();
        ParaShape keep = new ParaShape();
        keep.attr1 = 1L << 17;
        doc.docInfo.paraShapes.add(plain);
        doc.docInfo.paraShapes.add(keep);
        String[] texts = {"A", "B", "C"};
        int[] shapes = {0, 1, 0};
        int[] vs = {0, 16000, 17000};
        int[] hs = {16000, 1000, 3500};
        for (int i = 0; i < 3; i++) {
            Paragraph p = new Paragraph();
            p.text = texts[i];
            p.paraShapeId = shapes[i];
            LineSeg seg = new LineSeg();
            seg.vertPos = vs[i];
            seg.lineHeight = hs[i];
            seg.textHeight = hs[i];
            seg.segmentWidth = 10000;
            p.lineSegs.add(seg);
            sec.paragraphs.add(p);
        }
        splitLine(sec.paragraphs.get(0), 4);
        RenderContext ctx = new RenderContext(doc, new FontManager());
        ArrayList<PageLayout> pages = new Paginator(ctx).paginate();
        check(pages.size() == 2 && pages.get(0).lines.size() == 4 && pages.get(1).lines.size() == 2,
                "a keep-with-next paragraph goes to the next page with the next paragraph's first line");
        sec.paragraphs.get(2).lineSegs.get(0).vertPos = 1000;
        pages = new Paginator(ctx).paginate();
        boolean stacked = pages.size() == 2 && pages.get(1).lines.size() == 2;
        if (stacked) {
            stacked = Math.abs(pages.get(1).lines.get(0).y - pages.get(1).bodyY) < 1
                    && Math.abs(pages.get(1).lines.get(1).y - pages.get(1).bodyY - 1000) < 1;
        }
        check(stacked, "a moved keep-with-next paragraph sits right above the next paragraph's stored line");
    }

    private static void testEndnotes() {
        // One body line with an endnote mark; the note flows after the body below a separator.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        Section sec = doc.sections.get(0);
        sec.endnoteShape.aboveLine = 1000;
        sec.endnoteShape.belowLine = 500;
        Paragraph body = new Paragraph();
        body.text = "A" + Document.FIELD_CHAR;
        LineSeg seg = new LineSeg();
        seg.textStart = 0;
        seg.vertPos = 0;
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.lineSpacing = 600;
        seg.segmentWidth = 10000;
        body.lineSegs.add(seg.copy());
        GenericControl note = new GenericControl(ControlKind.ENDNOTE, Document.ctrlId('e', 'n', ' ', ' '));
        Paragraph noteText = new Paragraph();
        noteText.text = "note";
        noteText.lineSegs.add(seg);
        note.lists.add(new ArrayList<>(Arrays.asList(noteText)));
        body.controls.add(note);
        sec.paragraphs.add(body);
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Paginator pager = new Paginator(ctx);
        ArrayList<PageLayout> pages = pager.paginate();
        check(pages.size() == 1 && pages.get(0).lines.size() == 2, "endnote line placed after the body");
        if (pages.size() == 1 && pages.get(0).lines.size() == 2) {
            PageLayout.Line l = pages.get(0).lines.get(1);
            check(l.noteNumber == 1, "endnote line carries its number");
            check(Math.abs(l.y - pages.get(0).bodyY - (1000 + 1000 + 500)) < 1,
                    "endnote below body, gap and separator");
            check(pages.get(0).rules.size() == 1, "endnote separator rule");
        }
    }

    // [한글] 칸 자리와 크기로 표를 만든다. / A table from cell places and sizes: {row, col, rowSpan, colSpan, width, height}.
    private static TableControl tableOf(int rows, int cols, int width, int height, int[][] cells) {
        TableControl t = new TableControl();
        t.rows = rows;
        t.cols = cols;
        t.placement.width = width;
        t.placement.height = height;
        for (int[] v : cells) {
            TableCell c = new TableCell();
            c.row = v[0]; c.col = v[1]; c.rowSpan = v[2]; c.colSpan = v[3]; c.width = v[4]; c.height = v[5];
            t.cells.add(c);
        }
        return t;
    }

    private static void testTableStoredBoundaries() {
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        // 행마다 열 폭이 어긋나면 모든 칸이 저장 폭을 갖는 경계를 쓴다.
        // Rows that disagree about the columns: every cell gets at least its stored width.
        TableControl odd = tableOf(3, 3, 2500, 3000, new int[][] {{0, 0, 1, 1, 1000, 1000}, {0, 1, 1, 2, 1500, 1000},
                {1, 0, 1, 2, 1000, 1000}, {1, 2, 1, 1, 500, 1000}, {2, 0, 1, 2, 2000, 1000}, {2, 2, 1, 1, 500, 1000}});
        TableGeometry go = TableRenderer.geometry(ctx, odd);
        check(go.colX.size() == 4 && Math.abs(go.colX.get(1) - 1000) < 1 && Math.abs(go.colX.get(2) - 2000) < 1
                && Math.abs(go.colX.get(3) - 2500) < 1, "conflicting columns: every cell keeps its stored width");
        // 표 폭에 1% 이내로 모자라면 마지막 열이 채운다. 더 모자라면 그대로 둔다.
        TableControl shortBy = tableOf(1, 2, 10050, 1000, new int[][] {{0, 0, 1, 1, 4000, 1000}, {0, 1, 1, 1, 6000, 1000}});
        check(Math.abs(TableRenderer.geometry(ctx, shortBy).colX.back() - 10050) < 1, "last column reaches the table's width");
        TableControl farShort = tableOf(1, 2, 12000, 1000, new int[][] {{0, 0, 1, 1, 4000, 1000}, {0, 1, 1, 1, 6000, 1000}});
        check(Math.abs(TableRenderer.geometry(ctx, farShort).colX.back() - 10000) < 1, "a much narrower table keeps its columns");
    }

    private static void testInlineTableSpanHeight() {
        // 글자처럼 취급한 표의 높이가 행 합보다 크고, 두 행에 걸친 칸이 그만큼 더 크게 저장돼 있으면 걸친 마지막 행만 먼저 커진다.
        // The spanning cell's last row takes the height its rows lack first; the rest is shared in proportion.
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        TableControl t = tableOf(2, 2, 2000, 4000, new int[][] {{0, 0, 2, 1, 1000, 3000}, {0, 1, 1, 1, 1000, 500},
                {1, 1, 1, 1, 1000, 1500}});
        t.placement.attr = 1;
        Paragraph p = new Paragraph();
        LineSeg seg = new LineSeg();
        seg.lineHeight = 500;
        seg.textHeight = 500;
        seg.segmentWidth = 1000;
        p.lineSegs.add(seg);
        t.lists.add(new ArrayList<>(Arrays.asList(p)));
        t.cells.get(0).listIndex = 0;
        TableGeometry g = TableRenderer.geometry(ctx, t);
        // 행 500 + 2500 이 된 뒤, 남은 높이는 같은 비율로 늘어난다 (3000 -> 4000).
        check(g.rowY.size() == 3 && Math.abs(g.rowY.get(1) - 2000.0 / 3) < 1 && Math.abs(g.rowY.get(2) - 4000) < 1,
                "a spanning cell's last row takes the missing height first");
    }

    // [한글] 글 문단, 표를 품은 문단, 글 문단을 배치한 첫 쪽. / First page of a text, a table and a text paragraph.
    private static PageLayout pageWithTables(ArrayList<TableControl> tables, boolean stored, int nextStored) {
        Document doc = new Document();
        doc.sections.add(new Section());
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 10000;
        Paragraph first = new Paragraph();
        first.text = "a";
        Paragraph owner = new Paragraph();
        for (TableControl t : tables) {
            owner.text += Document.OBJECT_CHAR;
            owner.controls.add(t);
        }
        Paragraph next = new Paragraph();
        next.text = "b";
        if (stored) {
            first.lineSegs.add(seg.copy());
            seg.vertPos = 1000;
            seg.segmentWidth = 0;
            owner.lineSegs.add(seg.copy());
            seg.vertPos = nextStored;
            seg.segmentWidth = 10000;
            next.lineSegs.add(seg.copy());
        }
        doc.sections.get(0).paragraphs = new ArrayList<>(Arrays.asList(first, owner, next));
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        return new Paginator(ctx).paginate().get(0);
    }

    private static void testFloatingTablePlaces() {
        TableControl t = tableOf(1, 1, 10000, 5000, new int[][] {{0, 0, 1, 1, 10000, 5000}});
        final long belowText = (2L << 3) | (1L << 21); // 문단 기준, 위아래 배치
        // 다음 문단이 표 높이만큼만 아래에 저장돼 있으면 세로 위치를 쓰지 않은 배치다.
        t.placement.attr = belowText;
        t.placement.vertOffset = 700;
        PageLayout unused = pageWithTables(new ArrayList<>(Arrays.asList(t)), true, 6000);
        check(unused.blocks.size() == 1 && Math.abs(unused.blocks.get(0).y - unused.bodyY - 1000) < 1, "table offset the stored layout did not use");
        PageLayout used = pageWithTables(new ArrayList<>(Arrays.asList(t)), true, 6700);
        check(used.blocks.size() == 1 && Math.abs(used.blocks.get(0).y - used.bodyY - 1700) < 1, "table offset the stored layout used");
        // 쪽 안으로 제한한 표는 문단 위로 올라가지 않는다.
        t.placement.attr = belowText | (1L << 13);
        t.placement.vertOffset = -600;
        PageLayout clamped = pageWithTables(new ArrayList<>(Arrays.asList(t)), true, 6000);
        check(clamped.blocks.size() == 1 && Math.abs(clamped.blocks.get(0).y - clamped.bodyY - 1000) < 1,
                "a table kept in the page stays below its paragraph's top");
        // 본문 위 기준 표는 위 바깥 여백만큼 내려간다.
        t.placement.attr = (1L << 3) | (1L << 21);
        t.placement.vertOffset = 2000;
        t.placement.outerMargin[2] = 300;
        PageLayout body = pageWithTables(new ArrayList<>(Arrays.asList(t)), true, 7000);
        check(body.blocks.size() == 1 && Math.abs(body.blocks.get(0).y - body.bodyY - 2300) < 1, "a table placed from the body keeps its top margin");
    }

    private static void testCellZoneBorder() {
        // 셀 영역의 테두리는 영역 둘레에만 긋고 안쪽 칸 경계에는 긋지 않는다.
        // A cell zone's borders run around the zone, not along the cell edges inside it.
        Document doc = new Document();
        BorderFill none = new BorderFill();
        BorderFill frame = new BorderFill();
        for (BorderLine l : new BorderLine[] {frame.left, frame.right, frame.top, frame.bottom}) {
            l.type = 1;
            l.width = 10;
            l.color = 0;
        }
        doc.docInfo.borderFills = new ArrayList<>(Arrays.asList(none, frame));
        TableControl t = tableOf(1, 2, 8000, 4000, new int[][] {{0, 0, 1, 1, 4000, 4000}, {0, 1, 1, 1, 4000, 4000}});
        for (TableCell c : t.cells) c.borderFillId = 1;
        TableControl.Zone z = new TableControl.Zone();
        z.row0 = 0; z.col0 = 0; z.row1 = 0; z.col1 = 1; z.borderFillId = 2;
        t.zones.add(z);
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Bitmap bmp = new Bitmap(100, 60, Bitmap.argb(255, 255, 255, 255));
        Device dev = new Device(bmp, fonts.glyphCache(), 72);
        TableRenderer.draw(ctx, dev, t, 1000, 1000);
        IntPredicate darkAt = x -> {
            boolean dark = false;
            for (int d = -1; d <= 1; d++) dark = dark || (bmp.get(x + d, 30) & 0xFF) < 200;
            return dark;
        };
        check(darkAt.test(10) && darkAt.test(90) && !darkAt.test(50), "a cell zone's border runs around the zone only");
    }

    private static void testRowsWithoutHeightKeepStoredOnes() {
        // 높이를 저장하지 않은 행 아래의 저장 높이도, 저장·내용 높이의 합이 표 높이와 같으면 지킨다.
        // A stored row height below rows that store none is kept when stored and content heights add up to the table.
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        TableControl t = tableOf(5, 1, 2000, 7000, new int[][] {{0, 0, 1, 1, 2000, 1000}, {1, 0, 1, 1, 2000, 0},
                {2, 0, 1, 1, 2000, 0}, {3, 0, 1, 1, 2000, 3000}, {4, 0, 1, 1, 2000, 0}});
        Paragraph p = new Paragraph();
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 2000;
        p.lineSegs.add(seg);
        for (int i = 0; i < 5; i++) {
            t.lists.add(new ArrayList<>(Arrays.asList(p.copy())));
            t.cells.get(i).listIndex = i;
        }
        TableGeometry g = TableRenderer.geometry(ctx, t);
        check(g.rowY.size() == 6 && Math.abs(g.rowY.get(1) - 1000) < 1 && Math.abs(g.rowY.get(3) - 3000) < 1
                && Math.abs(g.rowY.get(4) - 6000) < 1 && Math.abs(g.rowY.get(5) - 7000) < 1,
                "a stored row height below rows that store none is kept");
        // 개체가 닿는 끝에는 위아래 바깥 여백이 모두 들어간다.
        PictureControl pic = new PictureControl();
        pic.placement.attr = (2 << 3) | (1L << 21);
        pic.placement.width = 1000;
        pic.placement.height = 4000;
        pic.placement.outerMargin[2] = 300;
        pic.placement.outerMargin[3] = 200;
        Paragraph q = p.copy();
        q.text = String.valueOf(Document.OBJECT_CHAR);
        q.controls.add(pic);
        check(Math.abs(ParagraphRenderer.floatExtent(ctx, new ArrayList<>(Arrays.asList(q)), 2000, true) - 4500) < 1,
                "an object's reach includes its top outer margin");
    }

    private static void testCellFillsMeetWithoutSeam() {
        // 화소 중간에서 맞닿은 같은 색 칸 사이에 옅은 금이 생기지 않는다.
        // No pale line between two cells of one colour that meet inside a pixel.
        Document doc = new Document();
        BorderFill gray = new BorderFill();
        gray.fillType = 1;
        gray.backgroundColor = 0x808080;
        doc.docInfo.borderFills = new ArrayList<>(Arrays.asList(gray));
        TableControl t = tableOf(1, 2, 8000, 4000, new int[][] {{0, 0, 1, 1, 4050, 4000}, {0, 1, 1, 1, 3950, 4000}});
        for (TableCell c : t.cells) c.borderFillId = 1;
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Bitmap bmp = new Bitmap(100, 60, Bitmap.argb(255, 255, 255, 255));
        Device dev = new Device(bmp, fonts.glyphCache(), 72);
        TableRenderer.draw(ctx, dev, t, 1000, 1000);
        boolean even = true;
        for (int x = 45; x < 56; x++) even = even && (bmp.get(x, 30) & 0xFF) == 0x80;
        check(even, "cells of one colour meet without a pale line");
    }

    private static void testConnectorRoutes() {
        // 연결선은 점 목록을 따른다 (시작점과 끝점이 목록과 달라도). 꺾인 연결선은 안쪽 점을 지나고, 곡선 연결선은 그 점을 모서리로 둥글게 돈다. 직선은 두 점뿐이다.
        // A connector follows its list of points, even where its plain ends differ. A bent one passes its
        // inner points; a curved one rounds them; a straight one has none.
        java.util.function.Supplier<ShapeGeometry> line = () -> {
            ShapeGeometry g = new ShapeGeometry();
            g.type = ShapeGeometry.LINE;
            g.points = IntList.values(0, 0, 1000, 600);
            return g;
        };
        ShapeGeometry bent = line.get();
        bent.setConnector(1, IntList.values(0, 90, 500, 90, 500, 690, 1000, 690));
        check(bent.points.equals(IntList.values(0, 90, 500, 90, 500, 690, 1000, 690)) && bent.segmentTypes.isEmpty(), "bent connector points");
        ShapeGeometry straight = line.get();
        straight.setConnector(0, IntList.values(0, 90, 500, 90, 1000, 90));
        check(straight.points.equals(IntList.values(0, 90, 1000, 90)), "straight connector keeps two points");
        ShapeGeometry curved = line.get();
        curved.setConnector(2, IntList.values(0, 0, 500, 0, 500, 600, 1000, 600));
        Path path = ShapeRenderer.outline(curved);
        DoubleList c = path.coords();
        check(path.verbs().size() == 3 && c.size() == 14 && c.get(6) == 500 && c.get(7) == 300 && c.get(12) == 1000 && c.get(13) == 600,
                "curved connector joins two quarter ellipses at the middle");
    }

    private static void testParagraphFollowsLastTablePart() {
        // 다음 쪽으로 이어진 표의 마지막 조각 뒤 문단이 옛 저장 위치에서는 자기 표가 이 쪽에 들어가지 않지만
        // 조각 바로 아래로 올리면 들어가면, 한컴 2024처럼 조각 바로 아래에 놓는다.
        // The paragraph after the last part of a continued table, stored so far down that its own
        // table would not fit on the page, follows the part directly.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        Section sec = doc.sections.get(0);
        MakeTableFn makeTable = (rows, rowHeight) -> {
            TableControl t = new TableControl();
            t.rows = rows;
            t.cols = 1;
            t.pageBreak = 1; // 행 경계에서 나눔
            t.placement.attr = (2L << 3) | (1L << 21); // 문단 기준, 위아래 배치
            t.placement.width = 10000;
            t.placement.height = rows * rowHeight;
            for (int r = 0; r < rows; r++) {
                TableCell cell = new TableCell();
                cell.row = r;
                cell.width = 10000;
                cell.height = rowHeight;
                t.cells.add(cell);
            }
            return t;
        };
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.lineSpacing = 600;
        seg.segmentWidth = 10000;
        Paragraph owner = new Paragraph();
        owner.text = Str.repeat(Document.OBJECT_CHAR, 1);
        owner.controls.add(makeTable.call(2, 40000)); // 한 쪽에 한 행씩 들어간다
        owner.lineSegs.add(seg.copy());
        Paragraph next = new Paragraph();
        next.text = Str.repeat(Document.OBJECT_CHAR, 1) + "x";
        next.controls.add(makeTable.call(1, 20000));
        seg.vertPos = 50000; // 옛 행 높이로 놓였던 자리 (표가 이 쪽에 들어가지 않는다)
        next.lineSegs.add(seg);
        sec.paragraphs = new ArrayList<>(Arrays.asList(owner, next));
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Paginator pager = new Paginator(ctx);
        ArrayList<PageLayout> pages = pager.paginate();
        boolean ok = pages.size() == 2 && pages.get(1).lines.size() == 1;
        if (ok) {
            ok = pages.get(1).lines.get(0).y - pages.get(1).bodyY < 45000;
        }
        check(ok, "paragraph after the last part of a continued table follows it");
    }

    private static void testLineMovedByNextLineRestartGoesToNextPage() {
        // [한글] 쪽 아래 끝을 넘는 줄 다음 줄이 새 쪽 맨 위에서 한 줄 몫 아래에 저장돼 있으면, 그 줄은
        // 다음 쪽 맨 위로 간다 (저장한 쪽 나눔이 이미 옮긴 줄).
        Document doc = new Document();
        Section sec = new Section();
        doc.sections.add(sec);
        LineSeg seg = new LineSeg();
        seg.lineHeight = 60000;
        seg.textHeight = 60000;
        seg.segmentWidth = 10000;
        Paragraph first = new Paragraph();
        first.text = "x";
        first.lineSegs.add(seg.copy());
        splitLine(first, 4);
        Paragraph two = new Paragraph();
        two.text = "ab";
        seg.lineHeight = 1400;
        seg.textHeight = 1400;
        seg.lineSpacing = 1820;
        seg.vertPos = 64800; // 본문(65764) 아래로 넘침
        two.lineSegs.add(seg.copy());
        seg.vertPos = 3220; // 새 쪽 맨 위에서 한 줄 몫 아래
        seg.textStart = 1;
        two.lineSegs.add(seg.copy());
        sec.paragraphs = new ArrayList<>(Arrays.asList(first, two));
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Paginator pager = new Paginator(ctx);
        ArrayList<PageLayout> pages = pager.paginate();
        boolean ok = pages.size() == 2 && pages.get(0).lines.size() == 4 && pages.get(1).lines.size() == 2
                && Math.abs(pages.get(1).lines.get(0).y - pages.get(1).bodyY) < 1
                && Math.abs(pages.get(1).lines.get(1).y - pages.get(1).bodyY - 3220) < 1;
        check(ok, "a line whose next line restarts one pitch below the top goes to the next page");
    }

    private static void testParagraphWithStackedTablesFollowsPart() {
        // 칸 안에서 나뉜 표의 마지막 조각 뒤 문단에 위아래 배치 표가 둘 쌓여 있으면 두 표를 합쳐서는 한 쪽에
        // 들어가지 않아도, 첫 표가 조각 바로 아래에서 들어가면 한컴 2024처럼 조각 바로 아래에 놓는다.
        // The paragraph after the last part of a table split inside its row, holding two stacked
        // tables that together never fit on a page, follows the part when its first table fits there.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        Section sec = doc.sections.get(0);
        MakeTableFn2 makeTable = (rows, rowHeight, pageBreak) -> {
            TableControl t = new TableControl();
            t.rows = rows;
            t.cols = 1;
            t.pageBreak = pageBreak;
            t.placement.attr = (2L << 3) | (1L << 21); // 문단 기준, 위아래 배치
            t.placement.width = 10000;
            t.placement.height = rows * rowHeight;
            for (int r = 0; r < rows; r++) {
                TableCell cell = new TableCell();
                cell.row = r;
                cell.width = 10000;
                cell.height = rowHeight;
                t.cells.add(cell);
            }
            return t;
        };
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.lineSpacing = 600;
        seg.segmentWidth = 10000;
        Paragraph owner = new Paragraph();
        owner.text = Str.repeat(Document.OBJECT_CHAR, 1);
        // 한 행(줄 90개)이 칸 안에서 두 쪽으로 나뉜다
        TableControl split = makeTable.call(1, 90000, 2);
        Paragraph cellPara = new Paragraph();
        for (int i = 0; i < 90; i++) {
            LineSeg ls = seg.copy();
            ls.textStart = i;
            ls.vertPos = i * 1000;
            ls.lineSpacing = 0;
            cellPara.text += "a";
            cellPara.lineSegs.add(ls);
        }
        split.lists.add(new ArrayList<>(Arrays.asList(cellPara)));
        split.cells.get(0).listIndex = 0;
        owner.controls.add(split);
        owner.lineSegs.add(seg.copy());
        Paragraph next = new Paragraph();
        next.text = Str.repeat(Document.OBJECT_CHAR, 2) + "x";
        next.controls.add(makeTable.call(1, 20000, 1));
        next.controls.add(makeTable.call(1, 50000, 1)); // 둘째 표: 첫 표와 합치면 한 쪽보다 크다
        seg.vertPos = 50000; // 옛 자리 (첫 표가 이 쪽에 들어가지 않는다)
        next.lineSegs.add(seg);
        sec.paragraphs = new ArrayList<>(Arrays.asList(owner, next));
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Paginator pager = new Paginator(ctx);
        ArrayList<PageLayout> pages = pager.paginate();
        boolean ok = pages.size() >= 2 && pages.get(1).lines.size() == 1;
        if (ok) {
            ok = pages.get(1).lines.get(0).y - pages.get(1).bodyY < 40000;
        }
        check(ok, "paragraph with stacked tables follows the last part of a table split inside a row");
    }

    private static void testRowSplitTableLeavesOuterMargins() {
        // 행 경계에서만 나누는 표는 이어지는 쪽에서 표 위·아래 바깥 여백과 1pt(100)를 남기고 자른다.
        // A table split at row boundaries leaves both outer margins and 1 pt free on a continuation page.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        TableControl t = new TableControl();
        t.rows = 300;
        t.cols = 1;
        t.pageBreak = 1;
        t.placement.attr = (2L << 3) | (1L << 21); // 문단 기준, 위아래 배치
        t.placement.width = 10000;
        t.placement.height = 300 * 500;
        for (int i = 0; i < 4; i++) {
            t.placement.outerMargin[i] = 141;
        }
        for (int r = 0; r < 300; r++) {
            TableCell cell = new TableCell();
            cell.row = r;
            cell.width = 10000;
            cell.height = 500;
            t.cells.add(cell);
        }
        Paragraph host = new Paragraph();
        host.text = Str.repeat(Document.OBJECT_CHAR, 1);
        host.controls.add(t);
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 10000;
        host.lineSegs.add(seg);
        doc.sections.get(0).paragraphs = new ArrayList<>(Arrays.asList(host));
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Paginator pager = new Paginator(ctx);
        ArrayList<PageLayout> pages = pager.paginate();
        boolean ok = pages.size() >= 3 && !pages.get(1).blocks.isEmpty();
        if (ok) {
            PageLayout.Block b = pages.get(1).blocks.get(0);
            double h = b.sliceBottom - b.sliceTop;
            // 본문 65764 - 141 - 141 - 100 = 65382 → 500 행 130개 (65000). 아래 여백만 남기면 131개.
            ok = b.sliceTop > 0 && Math.abs(h - 65000) < 1;
        }
        check(ok, "row-split table leaves both outer margins and 1 pt on a continuation page");
    }

    private static void testParagraphFollowsPartAfterPageLoop() {
        // 앞 문단의 표가 칸 안에서 나뉘어 둘째·셋째 쪽에 걸치고, 다음 문단의 저장 위치가 그 표를 품은 문단보다
        // 위(옛 배치에서 새 쪽)라 쪽을 넘기는 반복으로 셋째 쪽에 오는 경우에도, 첫 표가 조각 바로 아래에
        // 들어가면 조각 바로 아래로 끌어올린다.
        // The paragraph after a table split inside its row over three pages, reaching the last page
        // through the page loop (stored above its owner), still follows the last part directly.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        Section sec = doc.sections.get(0);
        MakeTableFn2 makeTable = (rows, rowHeight, pageBreak) -> {
            TableControl t = new TableControl();
            t.rows = rows;
            t.cols = 1;
            t.pageBreak = pageBreak;
            t.placement.attr = (2L << 3) | (1L << 21); // 문단 기준, 위아래 배치
            t.placement.width = 10000;
            t.placement.height = rows * rowHeight;
            for (int r = 0; r < rows; r++) {
                TableCell cell = new TableCell();
                cell.row = r;
                cell.width = 10000;
                cell.height = rowHeight;
                t.cells.add(cell);
            }
            return t;
        };
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.lineSpacing = 600;
        seg.segmentWidth = 10000;
        Paragraph lead = new Paragraph(); // 첫 쪽을 거의 채우는 글 (줄 63개)
        for (int i = 0; i < 63; i++) {
            LineSeg ls = seg.copy();
            ls.textStart = i;
            ls.vertPos = i * 1000;
            ls.lineSpacing = 0;
            lead.text += "x";
            lead.lineSegs.add(ls);
        }
        // 줄 67개짜리 한 행: 첫 쪽 끝 줄 아래라 둘째 쪽에서 시작해 셋째 쪽까지 이어진다
        TableControl split = makeTable.call(1, 67000, 2);
        Paragraph cellPara = new Paragraph();
        for (int i = 0; i < 67; i++) {
            LineSeg ls = seg.copy();
            ls.textStart = i;
            ls.vertPos = i * 1000;
            ls.lineSpacing = 0;
            cellPara.text += "a";
            cellPara.lineSegs.add(ls);
        }
        split.lists.add(new ArrayList<>(Arrays.asList(cellPara)));
        split.cells.get(0).listIndex = 0;
        split.placement.vertOffset = 1307; // 표는 자기 줄 아래에서 시작
        for (int k = 0; k < 4; k++) {
            split.placement.outerMargin[k] = 283;
        }
        Paragraph owner = new Paragraph();
        owner.text = Str.repeat(Document.OBJECT_CHAR, 1);
        owner.controls.add(split);
        seg.vertPos = 63525;
        owner.lineSegs.add(seg.copy());
        Paragraph next = new Paragraph();
        next.text = Str.repeat(Document.OBJECT_CHAR, 2) + "x";
        for (int h : new int[] {57527, 63502}) { // 위아래로 쌓이는 표 둘 (합치면 한 쪽보다 크다)
            TableControl nt = makeTable.call(1, h, 2);
            nt.placement.vertOffset = 1307;
            for (int k = 0; k < 4; k++) {
                nt.placement.outerMargin[k] = 283;
            }
            next.controls.add(nt);
        }
        seg.vertPos = 33694; // 표를 품은 문단보다 위 (옛 배치에서는 다음 쪽)
        next.lineSegs.add(seg);
        sec.paragraphs = new ArrayList<>(Arrays.asList(lead, owner, next));
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Paginator pager = new Paginator(ctx);
        ArrayList<PageLayout> pages = pager.paginate();
        boolean ok = pages.size() >= 3 && pages.get(2).lines.size() == 1 && !pages.get(2).blocks.isEmpty()
                && pages.get(2).blocks.get(0).sliceTop > 0;
        // 조각(2000) + 바깥 여백(283) 바로 아래. 끌어올리지 않으면 저장 위치 33694에 남는다.
        if (ok) {
            ok = pages.get(2).lines.get(0).y - pages.get(2).bodyY < 5000;
        }
        check(ok, "paragraph reached through the page loop follows the last part of a table");
    }

    private static void testGuideTextReflow() {
        // 누름틀 안내문을 뺀 문단은 저장된 줄 나눔 대신 줄을 새로 나눈다.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        Paragraph para = new Paragraph();
        para.text = "AB";
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 10000;
        para.lineSegs.add(seg);
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        check(!ctx.synthesized(para), "stored lines used");
        para.reflow = true;
        RenderContext ctx2 = new RenderContext(doc, fonts);
        check(ctx2.synthesized(para), "guide text removed: lines broken again");
    }

    private static void testCellPictureGrowsRow() {
        // A picture placed above and below text in a cell, taller than the stored cell height, grows
        // the row, whatever height the table stores.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        TableControl table = new TableControl();
        table.placement.width = 10000;
        table.placement.height = 5000;
        table.rows = 1;
        table.cols = 1;
        TableCell cell = new TableCell();
        cell.width = 10000;
        cell.height = 1000;
        cell.listIndex = 0;
        table.cells.add(cell);
        PictureControl pic = new PictureControl();
        pic.placement.attr = (2 << 3) | (1L << 21) | (1L << 13); // relative to the paragraph, top and bottom
        pic.placement.width = 8000;
        pic.placement.height = 4000;
        Paragraph p = new Paragraph();
        p.text = Str.repeat(Document.OBJECT_CHAR, 1);
        p.controls.add(pic);
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 10000;
        p.lineSegs.add(seg);
        table.lists.add(new ArrayList<>(Arrays.asList(p)));
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        double h = TableRenderer.geometry(ctx, table).rowY.back();
        check(h >= 4000 - 1 && h <= 5000 + 1, "a cell picture grows its row within the table height");
        table.placement.height = 1000; // the stored table height does not hold the row back (Hancom 2024)
        RenderContext ctx2 = new RenderContext(doc, fonts);
        double h2 = TableRenderer.geometry(ctx2, table).rowY.back();
        check(h2 >= 4000 - 1, "a cell picture grows its row past the table's stored height");
    }

    private static int[] inkBox(FontManager fonts, FontSet set, int cp) {
        Bitmap b = new Bitmap(80, 80, -1);
        Canvas c = new Canvas(b);
        TextPainter.drawCodePoint(c, fonts.glyphCache(), set, cp, 5, 60, 60, 1.0, Bitmap.argb(255, 0, 0, 0));
        int x0 = 80, x1 = -1, y0 = 80, y1 = -1;
        for (int y = 0; y < 80; y++) {
            for (int x = 0; x < 80; x++) {
                if ((b.get(x, y) & 0xFF) < 128) {
                    x0 = Math.min(x0, x);
                    x1 = Math.max(x1, x);
                    y0 = Math.min(y0, y);
                    y1 = Math.max(y1, y);
                }
            }
        }
        return new int[] {x1 - x0 + 1, y1 - y0 + 1};
    }

    private static void testBorderCornerReach() {
        // [한글] 위·아래 가로선은 왼쪽·오른쪽 세로선 굵기의 절반만큼 모서리 밖으로 늘린다 (C++ 시험과 같음).
        BorderFill bf = new BorderFill();
        bf.top.type = 1;
        bf.top.width = 0; // 0.1mm
        bf.left.type = 1;
        bf.left.width = 9; // 0.7mm = 198 HWPUNIT
        bf.right.type = 1;
        bf.right.width = 9;
        Bitmap bmp = new Bitmap(600, 300, 0xFFFFFFFF);
        FontManager fonts = new FontManager();
        Device dev = new Device(bmp, fonts.glyphCache(), 720); // 1px = 10 HWPUNIT
        BorderPainter.borders(dev, bf, 1000, 1000, 4000, 1000);
        // (세로선은 y=100px 에서 시작하므로 그 바로 위 y=99px 는 가로선만 덮는다)
        check((bmp.get(92, 99) & 0xFFFFFF) != 0xFFFFFF && (bmp.get(85, 99) & 0xFFFFFF) == 0xFFFFFF,
                "a top line reaches half the left line's width past the corner");
    }

    private static void testFullNumberFormat() {
        // [한글] 번호 형식 ^N 은 윗단계 번호를 모두 이어 쓴 번호다 (C++ 시험과 같음).
        ParaHead[] levels = new ParaHead[3];
        for (int i = 0; i < 3; i++) {
            levels[i] = new ParaHead();
            levels[i].format = "^N";
        }
        int[] counters = {7, 1, 0};
        check(RenderContext.formatParaHead(levels, 3, 0, counters).equals("7."), "a first-level ^N number is 7.");
        check(RenderContext.formatParaHead(levels, 3, 1, counters).equals("7.1."), "a second-level ^N number is 7.1.");
    }

    private static void testSmallTriangleShape() {
        // [한글] 글꼴에 없는 작은 검은 삼각형(▸ ▴)은 한컴 2024처럼 작게 그리고 큰 삼각형의 폭을 쓴다 (C++ 시험과 같음).
        // Small black triangles the fonts lack are drawn small, keeping the big triangle's advance.
        FontManager fonts = new FontManager();
        FontSet set = fonts.resolve("Batang", false, false);
        int[] r = inkBox(fonts, set, 0x25B8);
        // 60px 글자: 긴 변 0.39em = 23px, 짧은 변 0.285em = 17px
        check(Math.abs(r[1] - 23) <= 2 && Math.abs(r[0] - 17) <= 2, "a small right-pointing triangle is drawn small");
        int[] u = inkBox(fonts, set, 0x25B4);
        check(Math.abs(u[0] - 23) <= 2 && Math.abs(u[1] - 17) <= 2, "a small up-pointing triangle is drawn small");
        check(Math.abs(TextPainter.advance(set, 0x25B8, 60, 1.0) - TextPainter.advance(set, 0x25B6, 60, 1.0)) < 0.01,
                "a small triangle keeps the big triangle's advance");
    }

    private static void testSmallTriangleStaysInPdfText() {
        // [한글] 벡터 PDF: 도형으로 그린 작은 삼각형(▸)도 글자 층에는 그 글자로 남는다 (C++ 시험과 같음).
        // Vector PDF: a small triangle drawn as a shape still goes into the text layer as that character.
        final int[] seen = {0, 0, 0}; // 도형 수, 글자 층 수, 글자
        hwpimg.render.VectorSink sink = new hwpimg.render.VectorSink() {
            @Override public void fillPath(Path path, int fillRule, int argb) { seen[0]++; }
            @Override public void strokeLine(double x1, double y1, double x2, double y2, double width, int argb,
                    DoubleList dash) { }
            @Override public void drawImage(Bitmap image, double sx, double sy, double sw, double sh, double x,
                    double y, double w, double h) { }
            @Override public void drawGlyph(FontFace face, int glyph, int codePoint, double x, double baseline,
                    double size, double scaleX, double boldWidth, int argb, double advance) { }
            @Override public void drawTextOnly(FontFace face, int glyph, int codePoint, double x, double baseline,
                    double size, double scaleX, double advance) {
                seen[1]++;
                seen[2] = codePoint;
            }
            @Override public void pushClip(double x, double y, double w, double h, Path path) { }
            @Override public void popClip() { }
        };
        FontManager fonts = new FontManager();
        FontSet set = fonts.resolve("Batang", false, false);
        Device dev = new Device(sink, fonts.glyphCache(), 72);
        dev.drawChar(set, 0x25B8, 1000, 10000, 1000, 1.0, 0xFF000000, 0);
        check(seen[0] == 1 && seen[1] == 1 && seen[2] == 0x25B8,
                "a small triangle drawn as a shape stays in the PDF text layer");
    }

    private static void testBallotBoxMark() {
        // A checked ballot box the fonts lack is drawn as a square with a check mark, not an empty square.
        FontManager fonts = new FontManager();
        FontSet set = fonts.resolve("Batang", false, false);
        InkFn ink = (cp) -> {
            Bitmap b = new Bitmap(60, 60, -1);
            Canvas c = new Canvas(b);
            TextPainter.drawCodePoint(c, fonts.glyphCache(), set, cp, 5, 48, 48, 1.0, Bitmap.argb(255, 0, 0, 0));
            int n = 0;
            for (int y = 0; y < 60; y++) {
                for (int x = 0; x < 60; x++) {
                    n += b.get(x, y) != -1 ? 1 : 0;
                }
            }
            return n;
        };
        int empty = ink.call(0x2610);
        check(empty > 0, "an empty ballot box is drawn");
        check(ink.call(0x2611) > empty + 40, "a checked ballot box shows its check mark");
        check(ink.call(0x2612) > empty + 40, "a crossed ballot box shows its cross");
        // Hancom's boxed part-of-speech marks (private use) are drawn as a square with the syllable inside.
        int syllable = ink.call(0xBA85);
        int boxed = ink.call(0xF00C3);
        check(syllable > 0 && boxed > syllable, "a boxed syllable mark shows a square and its syllable");
        check(Math.abs(TextPainter.advance(set, 0xF00C3, 48, 1.0) - 48) < 0.01, "a boxed mark is one em wide");
        // [한글] 한 자리 네모 숫자(U+F02B4)도 네모 안에 숫자로 그린다. 가운뎃점으로 쓰는 U+2024 는 빈칸이 아니다.
        check(ink.call(0xF02B4) > ink.call('4'), "a boxed digit shows a square and its digit");
        // [한글] 한컴의 도장 표시(U+F012B)는 원 안에 "인"을 그린다.
        check(FontSet.boxedSyllable(0xF012B) == 0xC778 && ink.call(0xF012B) > ink.call(0xC778),
                "the seal mark shows a circle around its syllable");
        int[] dotGlyph = {0};
        set.find(0x2024, dotGlyph);
        check(dotGlyph[0] != 0, "one dot leader falls back to a middle dot");
    }

    private static void testColumnSeparatorLine() {
        // [한글] 단 구분선: 두 단 사이 간격 가운데에, 구역 위에서 가장 아래 줄 아래 끝까지 세로선.
        Document doc = new Document();
        doc.sections.add(new Section());
        Section sec = doc.sections.get(0);
        ParaFn para = (breakType, vp) -> {
            Paragraph p = new Paragraph();
            p.text = "x";
            p.breakType = breakType;
            LineSeg seg = new LineSeg();
            seg.vertPos = vp;
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.lineSpacing = 600;
            seg.segmentWidth = 10000;
            p.lineSegs.add(seg);
            return p;
        };
        Paragraph first = para.call(0, 0);
        GenericControl cold = new GenericControl(ControlKind.COLUMN_DEF, Document.ctrlId('c', 'o', 'l', 'd'));
        cold.columnCount = 2;
        cold.columnGap = 1000;
        cold.columnLineType = 1;
        cold.columnLineWidth = 2;
        first.controls.add(cold);
        sec.paragraphs.add(first);
        sec.paragraphs.add(para.call(8, 0)); // column break: right column
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        ArrayList<PageLayout> pages = new Paginator(ctx).paginate();
        check(pages.size() == 1, "two columns stay on one page");
        if (pages.size() == 1) {
            PageLayout pg = pages.get(0);
            int vertical = 0;
            for (PageLayout.Rule r : pg.rules) {
                if (!r.vertical) continue;
                vertical++;
                check(Math.abs(r.x - (pg.bodyX + pg.bodyWidth / 2)) < 1, "separator sits in the middle of the gap");
                check(Math.abs(r.y - pg.bodyY) < 1 && Math.abs(r.length - 1000) < 1,
                        "separator runs from the region top to the bottom of the lowest line");
                check(r.lineType == 1 && r.lineWidth == 2, "separator keeps its line type and width");
            }
            check(vertical == 1, "one separator between two columns");
        }
        // Without a line type no separator is drawn.
        cold.columnLineType = 0;
        ArrayList<PageLayout> none = new Paginator(ctx).paginate();
        check(!none.isEmpty() && none.get(0).rules.isEmpty(), "no separator without a line type");
    }

    private static void testParallelColumns() {
        // Parallel columns: the left column runs over two pages; after a column break the right
        // column starts back on the first page, and its page break goes to the second page.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        Section sec = doc.sections.get(0);
        LineFn line = (vp) -> {
            LineSeg seg = new LineSeg();
            seg.vertPos = vp;
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.lineSpacing = 600;
            seg.segmentWidth = 10000;
            return seg;
        };
        ParaFn para = (breakType, vp) -> {
            Paragraph p = new Paragraph();
            p.text = "x";
            p.breakType = breakType;
            p.lineSegs.add(line.call(vp));
            return p;
        };
        Paragraph first = para.call(0, 0);
        GenericControl cold = new GenericControl(ControlKind.COLUMN_DEF, Document.ctrlId('c', 'o', 'l', 'd'));
        cold.columnCount = 2;
        cold.columnGap = 1000;
        cold.columnType = 2;
        first.controls.add(cold);
        sec.paragraphs.add(first); // left, page 1
        Paragraph second = para.call(4, 0);
        GenericControl foot = new GenericControl(ControlKind.FOOTER, Document.ctrlId('f', 'o', 'o', 't'));
        second.controls.add(foot);
        sec.paragraphs.add(second); // left, page 2, defines a footer
        sec.paragraphs.add(para.call(8, 0)); // right, page 1
        sec.paragraphs.add(para.call(4, 0)); // right, page 2
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Paginator pager = new Paginator(ctx);
        ArrayList<PageLayout> pages = pager.paginate();
        check(pages.size() == 2, "parallel columns keep two pages");
        if (pages.size() == 2) {
            check(pages.get(0).lines.size() == 2 && pages.get(1).lines.size() == 2,
                    "each page has a left and a right line");
            if (pages.get(0).lines.size() == 2) {
                check(pages.get(0).lines.get(1).para == sec.paragraphs.get(2)
                        && pages.get(0).lines.get(1).x > pages.get(0).lines.get(0).x,
                        "right column starts back on the first page");
            }
            if (pages.get(1).lines.size() == 2) {
                check(pages.get(1).lines.get(1).para == sec.paragraphs.get(3), "right column page 2");
            }
            check(pages.get(0).footer == null && pages.get(1).footer == foot,
                    "a footer defined on page 2 does not reach page 1 when the right column returns to it");
        }
    }

    private static void testImageAdjust() {
        // Watermark-like settings wash a dark blue out to a light one; grey keeps one channel value.
        Bitmap img = new Bitmap(1, 1, Bitmap.argb(255, 40, 70, 150));
        Bitmap w = BorderPainter.adjust(img, 80, -55, 0);
        int p = w.get(0, 0);
        check(((p >> 16) & 0xFF) > 180 && (p & 0xFF) > 230 && (p & 0xFF) > ((p >> 16) & 0xFF), "watermark lightens");
        Bitmap g = BorderPainter.adjust(img, 0, 0, 1);
        int q = g.get(0, 0);
        check(((q >> 16) & 0xFF) == (q & 0xFF), "grey effect");
    }

    private static void testObjectNumbers() {
        // Table captions number their tables in document order; a new number restarts the count.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        ArrayList<GenericControl> nums = new ArrayList<>();
        for (int i = 0; i < 3; i++) {
            Paragraph para = new Paragraph();
            if (i == 2) {
                GenericControl nn = new GenericControl(ControlKind.NEW_NUMBER, 0);
                nn.numberType = 4;
                nn.newNumber = 10;
                para.controls.add(nn);
            }
            TableControl table = new TableControl();
            GenericControl an = new GenericControl(ControlKind.AUTO_NUMBER, 0);
            an.numberType = 4;
            Paragraph cap = new Paragraph();
            cap.controls.add(an);
            table.lists.add(new ArrayList<>(Arrays.asList(cap)));
            table.caption.list = 0;
            para.controls.add(table);
            doc.sections.get(0).paragraphs.add(para);
            nums.add(an);
        }
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        check(LineLayout.fieldText(ctx, nums.get(0)).equals("1") && LineLayout.fieldText(ctx, nums.get(1)).equals("2")
                && LineLayout.fieldText(ctx, nums.get(2)).equals("10"), "caption numbers count tables");
    }

    private static String chars(char c, int count) {
        StringBuilder out = new StringBuilder();
        for (int i = 0; i < count; i++) out.append(c);
        return out.toString();
    }

    // --- 새 공개 문서 시험(new100)에서 찾은 겹침·번호 오류 / overlaps and numbers found with new documents ---

    private static double defaultBodyHeight(Section sec) {
        return sec.pageDef.paperHeight() - sec.pageDef.marginTop - sec.pageDef.marginBottom - sec.pageDef.marginHeader -
               sec.pageDef.marginFooter;
    }

    // rows x 1 table; attr bits as in ObjectPlacement.
    private static TableControl plainTable(int rows, int width, int rowHeight, long attr) {
        TableControl t = new TableControl();
        t.rows = rows;
        t.cols = 1;
        t.pageBreak = 2;
        t.placement.attr = attr;
        t.placement.width = width;
        t.placement.height = rows * rowHeight;
        for (int r = 0; r < rows; r++) {
            TableCell c = new TableCell();
            c.row = r;
            c.width = width;
            c.height = rowHeight;
            t.cells.add(c);
        }
        return t;
    }

    private static Paragraph linePara(String text, int vertPos, int lineHeight, int width) {
        Paragraph p = new Paragraph();
        p.text = text;
        LineSeg seg = new LineSeg();
        seg.vertPos = vertPos;
        seg.lineHeight = lineHeight;
        seg.textHeight = lineHeight;
        seg.segmentWidth = width;
        p.lineSegs.add(seg);
        return p;
    }

    private static final long PARA_TOP_BOTTOM = (2L << 3) | (1L << 13) | (1L << 21);  // 문단 기준, 위아래 배치

    // --- new100 의 나머지 오류 (수식 문제집, HWP 3.x, 반각 겹낫표, 표 배경, 칸마다 나눈 표) / the rest of those faults ---

    // 첫 쪽을 72dpi 로 그려 y0 ~ y1 (pt) 에서 어두운 화소가 있는 첫 줄과 마지막 줄. / First and last dark rows of a page.
    private static int[] inkRows(Document doc, int y0, int y1) {
        RenderContext ctx = new RenderContext(doc, new FontManager());
        ArrayList<PageLayout> pages = new Paginator(ctx).paginate();
        Bitmap bmp = PageRenderer.render(ctx, pages.get(0), 72, Bitmap.argb(255, 255, 255, 255));
        int[] rows = {-1, -1};
        for (int y = Math.max(0, y0); y < Math.min(bmp.height(), y1); y++) {
            for (int x = 0; x < bmp.width(); x++) {
                if ((bmp.get(x, y) & 0xFF) >= 128) continue;
                if (rows[0] < 0) rows[0] = y;
                rows[1] = y;
            }
        }
        return rows;
    }

    private static void testRelativeSizeKeepsBaseline() {
        // [한글] 상대 크기 200% 인 문제 번호가 저장된 기준선을 아래로 밀지 않는다.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        CharShape cs = new CharShape();
        cs.baseSize = 900;
        Arrays.fill(cs.relSizes, 200);
        doc.docInfo.charShapes.add(cs);
        Paragraph p = linePara("12", 0, 900, 20000);
        p.lineSegs.get(0).baselineGap = 765;
        doc.sections.get(0).paragraphs.add(p);
        // 본문 위 끝 99.2pt + 7.65pt = 106.9pt 가 기준선이다.
        int[] rows = inkRows(doc, 60, 200);
        check(rows[1] >= 104 && rows[1] <= 108, "a larger relative size keeps the stored baseline");
    }

    private static void testMultiplicationSignAndHalfBrackets() {
        check(HancomMetrics.width(17, 0xD7) == 1000 && HancomMetrics.width(17, 0xF7) == 1000,
              "the multiplication sign is a full em wide in HumanMyeongjo");
        check(HancomMetrics.width(-1, 0xF0854) == 500 && HancomMetrics.width(17, 0xF0855) == 500,
              "Hancom's half-width white corner brackets take half an em");
        RenderContext ctx = new RenderContext(new Document(), new FontManager());
        CharStyle st = ctx.style(0, Lang.LANG_HANGUL);
        int[][] glyph = new int[4][1];
        st.fonts.find(0xF0854, glyph[0]);
        st.fonts.find(0x300E, glyph[1]);
        st.fonts.find(0xF0855, glyph[2]);
        st.fonts.find(0x300F, glyph[3]);
        check(glyph[0][0] == glyph[1][0] && glyph[2][0] == glyph[3][0], "the half-width brackets use the corner bracket glyphs");
        check(st.fonts.hasGlyph(0x2023) || st.fonts.smallTriangle(0x2023) == 0, "the triangular bullet is drawn as a small triangle");
    }

    private static void testTightLineSpacingOverlapsLines() {
        // [한글] 줄 정보가 없는 문단의 100% 미만 줄 간격은 다음 문단을 그만큼 위로 당긴다.
        Document doc = new Document();
        ParaShape shape = new ParaShape();
        shape.lineSpacing = 80;
        doc.docInfo.paraShapes.add(shape);
        doc.docInfo.charShapes.add(new CharShape());
        ArrayList<Paragraph> list = new ArrayList<>(Arrays.asList(new Paragraph(), new Paragraph()));
        list.get(0).text = "a";
        list.get(1).text = "b";
        RenderContext ctx = new RenderContext(doc, new FontManager());
        ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, 10000, null);
        double step = tops.get(1).get(0) - tops.get(0).get(0);
        check(Math.abs(step - 800) <= 10, "line spacing below 100% pulls the next paragraph up");
    }

    private static void testTableOwnBackground() {
        // [한글] 칸에 배경이 없으면 표 자체의 배경이 보인다.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        BorderFill bf = new BorderFill();
        bf.fillType = 1;
        bf.backgroundColor = 0x000000;
        doc.docInfo.borderFills.add(bf);
        Paragraph p = linePara(chars(Document.OBJECT_CHAR, 1), 0, 5000, 10000);
        TableControl t = plainTable(1, 10000, 5000, 1);
        t.borderFillId = 1;
        p.controls.add(t);
        doc.sections.get(0).paragraphs.add(p);
        int[] rows = inkRows(doc, 60, 200);
        check(rows[0] >= 98 && rows[0] <= 100 && rows[1] >= 147 && rows[1] <= 150, "a table's own background is painted");
    }

    private static void testTopPageNumberAtTopOfHeader() {
        // [한글] 위쪽 쪽 번호는 머리말 영역 맨 위에 놓인 한 줄이다 (기준선 = 위 여백 56.7pt + 8.5pt).
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        GenericControl pn = new GenericControl(ControlKind.PAGE_NUMBER_POS, 0);
        pn.pageNumberPosition = 7;
        Paragraph p = linePara(chars(Document.OBJECT_CHAR, 1), 0, 1000, 10000);
        p.controls.add(pn);
        doc.sections.get(0).paragraphs.add(p);
        int[] rows = inkRows(doc, 40, 98);
        check(rows[0] >= 56 && rows[1] >= 63 && rows[1] <= 66, "a top page number is a line at the top of the header area");
    }

    private static void testProtectedTableKeepsRows() {
        // [한글] '크기 고정'한 표는 글이 넘쳐도 저장된 행 높이를 지킨다.
        for (int fixed = 0; fixed < 2; fixed++) {
            Document doc = new Document();
            Lists.resize(doc.sections, 1, Section::new);
            TableControl t = plainTable(2, 10000, 2000, PARA_TOP_BOTTOM | (fixed != 0 ? 1L << 20 : 0));
            t.cells.get(0).listIndex = 0;
            t.lists.add(new ArrayList<>(Arrays.asList(linePara("a", 0, 1000, 9000), linePara("b", 1600, 1000, 9000),
                    linePara("c", 3200, 1000, 9000))));
            RenderContext ctx = new RenderContext(doc, new FontManager());
            double height = TableRenderer.geometry(ctx, t).rowY.back();
            check(fixed != 0 ? Math.abs(height - 4000) <= 1 : height > 5000,
                  fixed != 0 ? "a table of protected size keeps its rows" : "other rows grow with their text");
        }
        // [한글] 칸(높이 20pt, 119pt 에서 끝남) 아래로 넘친 셋째 줄(131pt ~)도 잘리지 않고 그려진다.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        Paragraph p = linePara(chars(Document.OBJECT_CHAR, 1), 0, 2000, 10000);
        TableControl t = plainTable(1, 10000, 2000, PARA_TOP_BOTTOM | (1L << 20));
        t.cells.get(0).listIndex = 0;
        t.lists.add(new ArrayList<>(Arrays.asList(linePara("a", 0, 1000, 9000), linePara("b", 1600, 1000, 9000),
                linePara("c", 3200, 1000, 9000))));
        p.controls.add(t);
        doc.sections.get(0).paragraphs.add(p);
        check(inkRows(doc, 125, 160)[0] >= 0, "text running over a protected table's cell is not clipped");
    }

    private static void addLines(ArrayList<Paragraph> out, int from, int count) {
        for (int i = 0; i < count; i++) out.add(linePara("x", from + i * 1600, 1000, 9000));
    }

    private static void testTableSplitCellByCell() {
        // [한글] 저장된 줄 위치가 칸마다 다른 곳에서 되돌아간 표는 칸마다 그 줄부터 다음 쪽에 놓는다. 다음 행이 들어가지 않으면
        // 앞 행이 쪽 끝까지 늘어나고, 가운데 정렬한 칸은 조각마다 그 안에서 가운데에 놓인다.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        TableControl t = plainTable(2, 20000, 0, PARA_TOP_BOTTOM);
        t.cols = 2;
        t.cells.clear();
        for (int k = 0; k < 4; k++) {
            t.lists.add(new ArrayList<>());
            TableCell cell = new TableCell();
            cell.row = k / 2;
            cell.col = k % 2;
            cell.width = 10000;
            cell.height = k < 2 ? 82000 : 56000;
            cell.vertAlign = 1;
            cell.listIndex = k;
            t.cells.add(cell);
        }
        addLines(t.lists.get(0), 0, 40);
        addLines(t.lists.get(0), 300, 5);
        addLines(t.lists.get(1), 0, 39);
        addLines(t.lists.get(1), 0, 10);
        addLines(t.lists.get(2), 0, 35);
        addLines(t.lists.get(3), 0, 1);
        t.placement.height = 138000;
        Paragraph p = linePara(chars(Document.OBJECT_CHAR, 1), 0, 1000, 20000);
        p.controls.add(t);
        doc.sections.get(0).paragraphs.add(p);
        RenderContext ctx = new RenderContext(doc, new FontManager());
        new Paginator(ctx).paginate();
        DoubleList ends = ctx.cellPages.get(t);
        check(ends != null && ends.size() == 3, "a table stored split cell by cell is planned in three parts");
        if (ends == null || ends.size() != 3) return;
        DoubleList rowY = TableRenderer.geometry(ctx, t).rowY;
        check(Math.abs(rowY.get(1) - ends.get(1)) <= 1, "the row before one that does not fit reaches the page end");
        ArrayList<DoubleList> left = ctx.cellTops.get(t.lists.get(0));
        ArrayList<DoubleList> right = ctx.cellTops.get(t.lists.get(1));
        double cut = ends.get(0);
        check(left.get(39).get(0) < cut && left.get(40).get(0) >= cut && right.get(38).get(0) < cut && right.get(39).get(0) >= cut,
              "each cell goes on at its own stored restart");
        // 둘째 조각의 가운데: 왼쪽 5줄(300 ~ 7700)과 오른쪽 10줄(0 ~ 15400)의 가운데가 같다 (저장된 위 간격 300 은 내용에 든다).
        double leftMiddle = (left.get(40).get(0) - 300 + left.get(44).get(0) + 1000) / 2;
        double rightMiddle = (right.get(39).get(0) + right.get(48).get(0) + 1000) / 2;
        check(Math.abs(leftMiddle - rightMiddle) <= 1 && right.get(39).get(0) > cut + 1000,
              "each part of a centred cell is centred in it");
    }

    private static void u16(ByteList v, int x) {
        v.add(x & 0xFF);
        v.add((x >> 8) & 0xFF);
    }

    private static void u32(ByteList v, int x) {
        u16(v, x & 0xFFFF);
        u16(v, x >>> 16);
    }

    private static void zeros(ByteList v, int n) {
        for (int i = 0; i < n; i++) v.add(0);
    }

    private static void append(ByteList v, ByteList more) {
        for (int i = 0; i < more.size(); i++) v.add(more.get(i));
    }

    private static void hwp3ParaHead(ByteList v, int chars, int lines) {
        v.add(0);
        u16(v, chars);
        u16(v, lines);
        zeros(v, 7);
        u16(v, 250); // 글자 크기 10pt
        zeros(v, 29);
        zeros(v, 187); // 문단 모양
    }

    // 문단 하나(그리기 글상자 하나와 글 두 줄)짜리 HWP 3.x 문서를 만든다. 둘째 줄은 개체 옆에서 좁아졌다.
    // An HWP 3.x document of one paragraph: a drawing with a text box, and two lines, the second narrowed.
    private static ByteList smallHwp3(int paraFlags) {
        ByteList boxText = new ByteList();
        hwp3ParaHead(boxText, 2, 0);
        u16(boxText, 'B');
        u16(boxText, 13);
        zeros(boxText, 43);

        ByteList head = new ByteList(88, 0);
        head.set(0, 2);           // 사각형
        head.set(13, 4);          // 폭 1024
        head.set(17, 2);          // 높이 512
        head.set(84 + 2, 1 << 3); // 비트 19: 글상자
        u32(head, 0);
        u32(head, boxText.size());
        append(head, boxText);
        ByteList drawing = new ByteList();
        u32(drawing, 24);
        zeros(drawing, 24);
        u32(drawing, head.size());
        append(drawing, head);
        u32(drawing, 0);
        u32(drawing, 0);

        ByteList out = new ByteList();
        for (char c : "HWP Document File V3.00 \u001a\u0001\u0002\u0003\u0004\u0005".toCharArray()) out.add(c);
        zeros(out, 6);
        // 용지 높이·폭, 위·아래 여백, 왼쪽·오른쪽 여백: 단 폭 10882
        for (int v : new int[] {21047, 14882, 1000, 1000, 2000, 2000}) u16(out, v);
        ByteList di = new ByteList(128 - 18, 0); // 문서 정보의 나머지
        di.set(100 - 18, 5); // 각주 시작 번호
        di.set(104 - 18, 100); // 본문과 구분선, 구분선과 각주, 각주와 각주 사이
        di.set(106 - 18, 50);
        di.set(108 - 18, 25);
        append(out, di);
        zeros(out, 1008);
        zeros(out, 7 * 2 + 2); // 글꼴 이름과 스타일 없음
        int bodyPara = out.size();
        hwp3ParaHead(out, 4 + 4 + 1, 2);
        out.set(bodyPara + 6, paraFlags);
        for (int v : new int[] {0, 0, 250, 0, 0, 0, 10881, 6, 0, 250, 400, 0, 0, 7000}) u16(out, v);
        u16(out, 11); // 그림 개체
        u32(out, 0);
        u16(out, 11);
        ByteList info = new ByteList(348, 0);
        info.set(0, drawing.size() & 0xFF);
        info.set(1, drawing.size() >> 8);
        info.set(74, 3);
        append(out, info);
        append(out, drawing);
        zeros(out, 43); // 캡션
        for (char c : "abcd".toCharArray()) u16(out, c);
        u16(out, 13);
        zeros(out, 43);
        return out;
    }

    private static void testHwp3LineEdgeAndInnerTextBox() {
        Document doc = Hwp3Parser.parse(smallHwp3(0), "");
        ArrayList<Paragraph> paras = doc.sections.get(0).paragraphs;
        boolean two = paras.size() == 1 && paras.get(0).lineSegs.size() == 2;
        check(two, "the small HWP 3.x document has one paragraph of two lines");
        if (!two) return;
        check(paras.get(0).lineSegs.get(0).segmentWidth >= 10881 * 4 && paras.get(0).lineSegs.get(1).segmentWidth == 7000 * 4,
              "an HWP 3.x line beside an object ends at its stored right edge");
        boolean text = false;
        for (Control c : paras.get(0).controls) {
            for (Control child : c.children) {
                text = text || (child.lists.size() == 1 && child.lists.get(0).size() == 1 && child.lists.get(0).get(0).text.equals("B"));
            }
        }
        check(text, "an HWP 3.x text box stored inside the object header keeps its text");
    }

    private static void testNewNumberRestartsFootnotes() {
        // [한글] 각주 '새 번호로 시작'은 그 뒤 첫 각주부터 적용된다.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        ArrayList<GenericControl> notes = new ArrayList<>();
        for (int i = 0; i < 4; i++) {
            Paragraph p = linePara("x" + chars(Document.FIELD_CHAR, 1), i * 1600, 1000, 10000);
            if (i == 2) {
                GenericControl nn = new GenericControl(ControlKind.NEW_NUMBER, 0);
                nn.numberType = 1;
                nn.newNumber = 1;
                Lists.back(doc.sections.get(0).paragraphs).controls.add(nn);
            }
            GenericControl note = new GenericControl(ControlKind.FOOTNOTE, Document.ctrlId('f', 'n', ' ', ' '));
            note.lists.add(new ArrayList<>(Arrays.asList(linePara("n", 0, 900, 10000))));
            p.controls.add(note);
            doc.sections.get(0).paragraphs.add(p);
            notes.add(note);
        }
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Paginator pager = new Paginator(ctx);
        pager.paginate();
        check(ctx.noteNumbers.get(notes.get(0)) == 1 && ctx.noteNumbers.get(notes.get(1)) == 2 &&
                  ctx.noteNumbers.get(notes.get(2)) == 1 && ctx.noteNumbers.get(notes.get(3)) == 2,
              "a new footnote number restarts the notes after it");
    }

    private static void testPageNumberStartsAtZero() {
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        Paragraph first = linePara("x", 0, 1000, 10000);
        GenericControl nn = new GenericControl(ControlKind.NEW_NUMBER, 0);
        nn.numberType = 0;
        nn.newNumber = 0;
        first.controls.add(nn);
        Paragraph second = linePara("y", 0, 1000, 10000);
        second.breakType = 4;
        doc.sections.get(0).paragraphs.addAll(Arrays.asList(first, second));
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Paginator pager = new Paginator(ctx);
        ArrayList<PageLayout> pages = pager.paginate();
        check(pages.size() == 2 && pages.get(0).pageNumber == 0 && pages.get(1).pageNumber == 1, "a new page number of 0 stays 0");
        check(RenderContext.formatNumber(0, 0).equals("0"), "number 0 prints as 0");
    }

    private static void testPageHideInsideGroupedTextBox() {
        // [한글] 묶은 개체 속 글상자에 든 '쪽 번호 감추기'도 그 쪽에 적용된다.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        GenericControl hide = new GenericControl(ControlKind.PAGE_HIDE, 0);
        hide.hideFlags = 32;
        Paragraph inner = linePara("t", 0, 1000, 5000);
        inner.controls.add(hide);
        GenericControl box = new GenericControl(ControlKind.SHAPE, 0);
        box.lists.add(new ArrayList<>(Arrays.asList(inner)));
        GenericControl group = new GenericControl(ControlKind.SHAPE, 0);
        group.hasPlacement = true;
        group.placement.attr = 1;
        group.placement.width = 5000;
        group.placement.height = 1000;
        group.children.add(box);
        Paragraph p = linePara(chars(Document.OBJECT_CHAR, 1), 0, 1000, 10000);
        p.controls.add(group);
        doc.sections.get(0).paragraphs.add(p);
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Paginator pager = new Paginator(ctx);
        ArrayList<PageLayout> pages = pager.paginate();
        check(pages.size() == 1 && (pages.get(0).hideFlags & 32) != 0,
                "a page-number hide inside a grouped text box applies to its page");
    }

    private static void testFullPageLinesAtSameSpotTakeTwoPages() {
        // [한글] 쪽 높이만 한 줄이 '문단 위 여백' 자리에 거듭 저장돼 있으면 쪽마다 하나씩 놓는다.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        ParaShape shape = new ParaShape();
        shape.spacingBefore = 284;
        doc.docInfo.paraShapes.add(shape);
        final int h = (int) (defaultBodyHeight(doc.sections.get(0))) - 284;
        for (int i = 0; i < 2; i++) {
            Paragraph p = linePara(chars(Document.OBJECT_CHAR, 1), 284, h, 10000);
            p.controls.add(plainTable(1, 10000, h, 1));
            doc.sections.get(0).paragraphs.add(p);
        }
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Paginator pager = new Paginator(ctx);
        ArrayList<PageLayout> pages = pager.paginate();
        check(pages.size() == 2 && pages.get(0).lines.size() == 1 && pages.get(1).lines.size() == 1,
              "page-high lines stored at the same spot take a page each");
    }

    private static void testOwnTablesStoredStackedDoNotOverlap() {
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        Paragraph p = linePara(chars(Document.OBJECT_CHAR, 2) + "x", 9000, 1000, 10000);
        p.controls.add(plainTable(1, 10000, 4000, PARA_TOP_BOTTOM | (1L << 14)));
        p.controls.add(plainTable(1, 10000, 5000, PARA_TOP_BOTTOM | (1L << 14)));
        doc.sections.get(0).paragraphs.add(p);
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Paginator pager = new Paginator(ctx);
        ArrayList<PageLayout> pages = pager.paginate();
        check(pages.size() == 1 && pages.get(0).blocks.size() == 2 && pages.get(0).blocks.get(1).y >= pages.get(0).blocks.get(0).y + 4000 - 1,
              "tables stored one below the other do not overlap even when overlap is allowed");
    }

    private static void testRestartedTableDoesNotStartOverEarlierObject() {
        // [한글] 앞 문단의 표가 쪽을 거의 채우면, 새 쪽에서 시작하게 저장된 나눌 수 있는 표를 그 위에 겹쳐 시작하지 않는다.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        final int bodyH = (int) (defaultBodyHeight(doc.sections.get(0)));
        Paragraph a = linePara(chars(Document.OBJECT_CHAR, 1) + "x", 0, 40000, 10000);
        TableControl big = plainTable(1, 10000, bodyH - 46000, PARA_TOP_BOTTOM);
        big.placement.vertOffset = 43000;
        a.controls.add(big);
        Paragraph b = linePara(chars(Document.OBJECT_CHAR, 1), 0, 1000, 10000);
        b.controls.add(plainTable(10, 10000, 2000, PARA_TOP_BOTTOM | (1L << 14)));
        doc.sections.get(0).paragraphs.addAll(Arrays.asList(a, b));
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Paginator pager = new Paginator(ctx);
        ArrayList<PageLayout> pages = pager.paginate();
        check(pages.size() == 2 && pages.get(0).blocks.size() == 1 && pages.get(1).blocks.size() == 1,
              "a table stored on the next page does not start over an earlier paragraph's table");
    }

    private static void testInlineTablesAtTopOfCellFollowEachOther() {
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        ArrayList<Paragraph> list = new ArrayList<>();
        for (int i = 0; i < 2; i++) {
            Paragraph p = linePara(chars(Document.OBJECT_CHAR, 1), 0, 5000, 10000);
            p.controls.add(plainTable(1, 10000, 5000, 1));
            list.add(p);
        }
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, 10000, null);
        check(tops.size() == 2 && tops.get(1).size() == 1 && tops.get(1).get(0) >= tops.get(0).get(0) + 5000 - 1,
              "inline tables both stored at the top of a cell follow each other");
    }

    private static void testRowGrowsForLoneNestedTable() {
        // [한글] 글 없이 위아래 배치 표만 품은 칸은 저장 높이가 낡았으면 그 표에 맞춰 커진다.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        TableControl outer = new TableControl();
        outer.rows = 1;
        outer.cols = 1;
        outer.placement.attr = PARA_TOP_BOTTOM;
        outer.placement.width = 20000;
        outer.placement.height = 4333;
        TableCell cell = new TableCell();
        cell.width = 20000;
        cell.height = 4333;
        cell.listIndex = 0;
        outer.cells.add(cell);
        Paragraph p = linePara(chars(Document.OBJECT_CHAR, 1), 0, 1100, 20000);
        p.controls.add(plainTable(17, 19000, 1282, PARA_TOP_BOTTOM));
        outer.lists.add(new ArrayList<>(Arrays.asList(p)));
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        check(TableRenderer.geometry(ctx, outer).rowY.back() >= 17 * 1282, "a row grows to hold the only table of its cell");
    }

    private static void testWideTableSkipsCoveredColumn() {
        // [한글] 두 단을 덮은 표 다음의, 두 단 폭 표를 품은 문단은 둘째 단이 아니라 다음 쪽 첫 단에서 시작한다.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        final long square = (2L << 3) | (1L << 13);
        final int bodyH = (int) (defaultBodyHeight(doc.sections.get(0)));
        Paragraph a = linePara(chars(Document.OBJECT_CHAR, 1), bodyH - 1200, 1000, 20000);
        GenericControl cold = new GenericControl(ControlKind.COLUMN_DEF, Document.ctrlId('c', 'o', 'l', 'd'));
        cold.columnCount = 2;
        cold.columnGap = 1000;
        a.controls.add(cold);
        TableControl t1 = plainTable(1, 42000, bodyH - 3000, square);
        a.controls.add(t1);
        Paragraph b = linePara(chars(Document.OBJECT_CHAR, 1), 0, 1000, 0);
        TableControl t2 = plainTable(1, 42000, 7000, square);
        b.controls.add(t2);
        doc.sections.get(0).paragraphs.addAll(Arrays.asList(a, b));
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Paginator pager = new Paginator(ctx);
        ArrayList<PageLayout> pages = pager.paginate();
        check(pages.size() == 2 && pages.get(0).blocks.size() == 1 && pages.get(1).blocks.size() == 1 &&
                  pages.get(1).blocks.get(0).control == t2,
              "a table wider than its column skips a column that is already covered");
    }

    private static void testLongFootnoteWithoutRoomMovesWhole() {
        // [한글] 앞 각주 아래에 첫 줄도 못 들어가는 긴 각주는 통째로 다음 쪽으로 간다.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        final int bodyH = (int) (defaultBodyHeight(doc.sections.get(0)));
        final int longLines = bodyH / 3 / 1000;
        Paragraph p = linePara("x" + chars(Document.FIELD_CHAR, 2), 0, 1000, 10000);
        for (int n = 0; n < 2; n++) {
            GenericControl note = new GenericControl(ControlKind.FOOTNOTE, Document.ctrlId('f', 'n', ' ', ' '));
            ArrayList<Paragraph> list = new ArrayList<>();
            for (int i = 0; i < (n == 0 ? 3 : longLines); i++) list.add(linePara("n", i * 1000, 1000, 10000));
            note.lists.add(list);
            p.controls.add(note);
        }
        NoteShape ns = doc.sections.get(0).footnoteShape;
        p.lineSegs.get(0).vertPos = bodyH - 1000 - (ns.aboveLine + ns.belowLine + 3000) - ns.betweenNotes - 500;
        doc.sections.get(0).paragraphs.add(linePara("x", 0, p.lineSegs.get(0).vertPos, 10000)); // 첫 줄은 쪽 맨 위에서 시작
        splitLine(Lists.back(doc.sections.get(0).paragraphs), 4);
        doc.sections.get(0).paragraphs.add(p);
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Paginator pager = new Paginator(ctx);
        ArrayList<PageLayout> pages = pager.paginate();
        check(pages.size() == 2 && pages.get(0).notes.size() == 1 && pages.get(1).notes.size() == 1 && pages.get(1).notes.get(0).number == 2,
              "a long footnote with no room for a line moves whole to the next page");
    }

    private static void testParaHeads() {
        // Outline numbers count per level and restart deeper levels; bullets show their character.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        doc.sections.get(0).outlineNumberingId = 1;
        Numbering nb = new Numbering();
        nb.levels[0].format = "^1.";
        nb.levels[1].format = "^2.";
        nb.levels[1].numberFormat = 8; // Hangul syllables
        nb.levels[2].format = "(^3)"; // 이 수준 번호만 (^N 은 윗단계를 이어 쓴 번호: testFullNumberFormat)
        nb.levels[2].numberFormat = 1; // circled digits
        doc.docInfo.numberings.add(nb);
        Bullet bullet = new Bullet();
        bullet.bulletChar = (char) 0xF06C; // symbol-font black circle
        doc.docInfo.bullets.add(bullet);
        int[] levels = {0, 1, 1, 2, 0, 1};
        for (int level : levels) {
            ParaShape ps = new ParaShape();
            ps.attr1 = (1L << 23) | ((long) level << 25);
            doc.docInfo.paraShapes.add(ps);
        }
        ParaShape bulletShape = new ParaShape();
        bulletShape.attr1 = 3L << 23;
        bulletShape.numberingId = 1;
        doc.docInfo.paraShapes.add(bulletShape);
        for (int i = 0; i < 7; i++) {
            Paragraph para = new Paragraph();
            para.text = "x";
            para.paraShapeId = i;
            doc.sections.get(0).paragraphs.add(para);
        }
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        String[] want = {"1.", "가.", "나.", "(\u2460)", "2.", "가.", "\u25CF"};
        boolean ok = true;
        for (int i = 0; i < 7; i++) {
            RenderContext.ParaHeadText h = ctx.paraHead(doc.sections.get(0).paragraphs.get(i));
            if (h == null || !h.text.equals(want[i])) {
                ok = false;
            }
        }
        check(ok, "outline numbers and bullets");
        check(RenderContext.formatNumber(3, 12).equals("삼") && RenderContext.formatNumber(12,
                13).equals("\u5341\u4E8C"), "Hangul and ideograph number words");
    }

    private static void testVerticalSectionSwapsBody() {
        // [한글] 세로쓰기 구역의 쪽은 본문 폭과 높이를 바꿔 배치하고, 여백은 한컴 2024처럼 돌아간다.
        // 다음 가로쓰기 구역의 쪽은 원래대로다.
        Document doc = new Document();
        Lists.resize(doc.sections, 2, Section::new);
        SectionDefControl def = new SectionDefControl();
        def.textDirection = 1;
        doc.sections.get(0).sectionDef = def;
        doc.sections.get(1).sectionDef = new SectionDefControl();
        Paragraph para = new Paragraph();
        para.text = "a";
        doc.sections.get(0).paragraphs = new ArrayList<>(Arrays.asList(para));
        doc.sections.get(1).paragraphs = new ArrayList<>(Arrays.asList(para));
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Paginator pager = new Paginator(ctx);
        ArrayList<PageLayout> pages = pager.paginate();
        PageDef pd = doc.sections.get(0).pageDef;
        boolean ok = pages.size() == 2 && pages.get(0).vertical && !pages.get(1).vertical
                && Math.abs(pages.get(0).bodyWidth - (pd.paperHeight() - pd.marginLeft - pd.marginGutter
                        - pd.marginRight - pd.marginHeader - pd.marginFooter)) < 1
                && Math.abs(pages.get(0).bodyHeight - (pd.paperWidth() - pd.marginTop - pd.marginBottom)) < 1
                && Math.abs(pages.get(0).bodyX - pd.marginBottom) < 1
                && Math.abs(pages.get(0).bodyY - (pd.marginLeft + pd.marginGutter + pd.marginHeader)) < 1
                && Math.abs(pages.get(1).bodyX - (pd.marginLeft + pd.marginGutter)) < 1;
        check(ok, "a vertically written section swaps the body for layout");
    }

    private static void testMasterPages() {
        // Odd pages take the odd master page, even pages fall back to the one for every page;
        // a later section without master pages keeps them.
        Document doc = new Document();
        Lists.resize(doc.sections, 2, Section::new);
        SectionDefControl def = new SectionDefControl();
        Lists.resize(def.lists, 2, () -> new ArrayList<>());
        def.masterPageTypes = IntList.values(0, 2);
        doc.sections.get(0).sectionDef = def;
        Paragraph first = new Paragraph();
        first.text = "a";
        Paragraph second = first.copy();
        second.breakType = 4; // new page
        doc.sections.get(0).paragraphs = new ArrayList<>(Arrays.asList(first, second.copy()));
        doc.sections.get(1).paragraphs = new ArrayList<>(Arrays.asList(second));
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Paginator pager = new Paginator(ctx);
        ArrayList<PageLayout> pages = pager.paginate();
        check(pages.size() == 3 && pages.get(0).masterPage == def.lists.get(1)
                && pages.get(1).masterPage == def.lists.get(0) && pages.get(2).masterPage == def.lists.get(1),
                "master pages by page parity, kept across sections");
    }

    private static boolean headerApplied(boolean emptyText) {
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        GenericControl header = new GenericControl(ControlKind.HEADER, 0);
        Paragraph cellPara = new Paragraph();
        if (!emptyText) cellPara.text = Str.repeat(Document.OBJECT_CHAR, 1);
        cellPara.controls.add(header);
        TableControl table = new TableControl();
        table.rows = 1;
        table.cols = 1;
        table.placement.attr = 1; // 글자처럼
        table.placement.width = 10000;
        table.placement.height = 1000;
        TableCell cell = new TableCell();
        cell.width = 10000;
        cell.height = 1000;
        cell.listIndex = 0;
        table.cells.add(cell);
        table.lists.add(new ArrayList<>(Arrays.asList(cellPara)));
        Paragraph body = new Paragraph();
        body.text = Str.repeat(Document.OBJECT_CHAR, 1);
        body.controls.add(table);
        doc.sections.get(0).paragraphs = new ArrayList<>(Arrays.asList(body));
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        ArrayList<PageLayout> pages = new Paginator(ctx).paginate();
        return !pages.isEmpty() && pages.get(0).header != null;
    }

    private static void testHeaderInEmptyCellParagraphIgnored() {
        // [한글] 표 칸 속 빈 문단(글자 없음)에 딸린 머리말은 쓰지 않는다. 글자가 있는 칸 속 문단의 머리말은 쓴다.
        check(!headerApplied(true) && headerApplied(false), "a header of an empty paragraph in a cell is not applied");
    }

    private static void testStoredFirstPartHeight() {
        // [한글] 나뉘는 표의 저장된 개체 높이가 표 전체보다 작고 행 경계와 맞으면, 첫 쪽 조각은 그 높이에서 끝난다.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        TableControl table = new TableControl();
        table.rows = 80;
        table.cols = 1;
        table.pageBreak = 1;
        table.placement.attr = (2L << 3) | (1L << 21); // 문단 기준, 위아래 배치
        table.placement.width = 40000;
        table.placement.height = 62000; // 62번째 행 경계 (쪽에는 65행쯤 들어감)
        for (int r = 0; r < 80; r++) {
            TableCell cell = new TableCell();
            cell.row = r;
            cell.width = 40000;
            cell.height = 1000;
            table.cells.add(cell);
        }
        Paragraph host = new Paragraph();
        host.text = Str.repeat(Document.OBJECT_CHAR, 1);
        host.controls.add(table);
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 42520;
        host.lineSegs.add(seg);
        doc.sections.get(0).paragraphs = new ArrayList<>(Arrays.asList(host));
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        ArrayList<PageLayout> pages = new Paginator(ctx).paginate();
        boolean ok = pages.size() >= 2 && !pages.get(0).blocks.isEmpty()
                && Math.abs(pages.get(0).blocks.get(0).sliceBottom - 62000) < 1;
        check(ok, "a split table's first part ends at its stored height on a row boundary");
    }

    private static Document cellSplitDoc(int om3) {
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        TableControl table = new TableControl();
        table.rows = 60;
        table.cols = 1;
        table.pageBreak = 2;
        table.placement.attr = (2L << 3) | (1L << 21); // 문단 기준, 위아래 배치
        table.placement.width = 40000;
        table.placement.height = 60 * 2000;
        table.placement.outerMargin[3] = om3;
        for (int r = 0; r < 60; r++) {
            TableCell cell = new TableCell();
            cell.row = r;
            cell.width = 40000;
            cell.height = 2000;
            cell.vertAlign = 1;
            cell.padding[2] = 138;
            cell.padding[3] = 138;
            cell.listIndex = r;
            Paragraph p = new Paragraph();
            p.text = "x";
            LineSeg seg = new LineSeg();
            seg.lineHeight = 1100;
            seg.textHeight = 1100;
            seg.segmentWidth = 38000;
            p.lineSegs.add(seg);
            table.lists.add(new ArrayList<>(Arrays.asList(p)));
            table.cells.add(cell);
        }
        Paragraph host = new Paragraph();
        host.text = Str.repeat(Document.OBJECT_CHAR, 1);
        host.controls.add(table);
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 42520;
        host.lineSegs.add(seg);
        doc.sections.get(0).paragraphs = new ArrayList<>(Arrays.asList(host));
        return doc;
    }

    private static TableControl inconsistentTable(int tableHeight) {
        TableControl t = new TableControl();
        t.rows = 2;
        t.cols = 2;
        t.placement.width = 2000;
        t.placement.height = tableHeight;
        int[][] spec = {{0, 0, 1, 1000}, {1, 0, 1, 1000}, {0, 1, 2, 2500}}; // 행, 열, 걸친 행 수, 높이
        t.cells = new ArrayList<>();
        for (int[] v : spec) {
            TableCell cell = new TableCell();
            cell.row = v[0];
            cell.col = v[1];
            cell.rowSpan = v[2];
            cell.width = 1000;
            cell.height = v[3];
            t.cells.add(cell);
        }
        return t;
    }

    private static void testInconsistentCellHeightsFollowTableHeight() {
        // [한글] 칸들의 저장 높이가 서로 맞지 않을 때, 모든 칸이 저장 높이를 갖도록 내려 잡은 행 경계가 표의
        // 저장 높이와 같으면 그 경계를 쓴다. 표 높이와 다르면 먼저 정한 경계를 둔다 (C++ 시험과 같음).
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        TableGeometry g = TableRenderer.geometry(ctx, inconsistentTable(2500));
        check(Math.abs(g.rowY.back() - 2500) < 1, "pushed rows are used when they give the table's height");
        check(Math.abs(g.rowY.get(1) - 1000) < 1, "the first row keeps its stored height");
        TableGeometry g2 = TableRenderer.geometry(ctx, inconsistentTable(3000));
        check(Math.abs(g2.rowY.back() - 2000) < 1, "rows stay when pushing does not give the table's height");
    }

    private static TableControl widthTable(int tableWidth) {
        TableControl t = new TableControl();
        t.rows = 2;
        t.cols = 2;
        t.placement.width = tableWidth;
        t.placement.height = 2000;
        int[][] spec = {{0, 0, 1, 1000}, {0, 1, 1, 1000}, {1, 0, 2, 2500}}; // 행, 열, 걸친 열 수, 폭
        t.cells = new ArrayList<>();
        for (int[] v : spec) {
            TableCell cell = new TableCell();
            cell.row = v[0];
            cell.col = v[1];
            cell.colSpan = v[2];
            cell.width = v[3];
            cell.height = 1000;
            t.cells.add(cell);
        }
        return t;
    }

    private static void testInconsistentCellWidthsFollowTableWidth() {
        // [한글] 칸 폭의 합이 행마다 다를 때, 모든 칸이 자기 폭을 갖도록 민 끝 경계가 표 폭과 같으면 그 경계를
        // 쓴다 (C++ 시험과 같음).
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        TableGeometry g = TableRenderer.geometry(ctx, widthTable(2500));
        check(Math.abs(g.colX.back() - 2500) < 1, "pushed columns are used when they give the table's width");
        check(Math.abs(g.colX.get(1) - 1000) < 1, "the first column keeps its stored width");
        TableGeometry g2 = TableRenderer.geometry(ctx, widthTable(3000));
        check(Math.abs(g2.colX.back() - 2000) < 1, "columns stay when pushing does not give the table's width");
    }

    private static void testOwnZeroCellMarginsKept() {
        // [한글] 칸 자체 여백을 쓴다고 표시한 칸은 여백이 모두 0이어도 표 안쪽 여백을 쓰지 않는다 (C++ 시험과 같음).
        TableControl t = new TableControl();
        t.padding[0] = t.padding[1] = t.padding[2] = t.padding[3] = 141;
        TableCell cell = new TableCell();
        check(TableRenderer.padding(t, cell)[2] == 141, "a cell without margins uses the table's");
        cell.ownMargins = true;
        check(TableRenderer.padding(t, cell)[2] == 0, "a cell with its own zero margins keeps them");
    }

    private static void testAreaFloatKeepsTopMargin() {
        // [한글] 머리말·꼬리말 영역 위로 올라가는 떠 있는 표는 영역 위 끝에서 위 바깥 여백만큼 내려 놓는다
        // (C++ 시험과 같음).
        TableControl table = new TableControl();
        table.rows = 1;
        table.cols = 1;
        table.placement.attr = (2L << 3) | (1L << 21); // 문단 기준, 위아래 배치
        table.placement.width = 10000;
        table.placement.height = 2000;
        table.placement.vertOffset = -5000; // 영역 위로 올라감
        table.placement.outerMargin[2] = 1000;
        TableCell cell = new TableCell();
        cell.width = 10000;
        cell.height = 2000;
        table.cells = new ArrayList<>(Arrays.asList(cell));
        Paragraph para = new Paragraph();
        para.text = Str.repeat(Document.OBJECT_CHAR, 1);
        para.controls.add(table);
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        ctx.floatMinY = 10000; // 꼬리말 영역 위 끝
        ArrayList<ParagraphRenderer.FloatSpot> spots = ParagraphRenderer.floatSpots(ctx, para, 10000, 0, 40000);
        check(spots.size() == 1 && Math.abs(spots.get(0).y - 11000) < 1,
                "a floating table in the footer area keeps its top outer margin from the area top");
    }

    private static void testNestedTableKeepsStoredRows() {
        // [한글] 표 칸 안의 칸 나눔 표는 내용보다 큰 저장 행 높이를 그대로 쓴다 (C++ 시험과 같음).
        TableControl inner = new TableControl();
        inner.rows = 1;
        inner.cols = 1;
        inner.pageBreak = 2;
        inner.placement.attr = (2L << 3) | (1L << 21);
        inner.placement.width = 40000;
        inner.placement.height = 20000;
        TableCell cell = new TableCell();
        cell.width = 40000;
        cell.height = 20000;
        cell.listIndex = 0;
        cell.padding[2] = 141;
        cell.padding[3] = 141;
        Paragraph p = new Paragraph();
        p.text = "x";
        LineSeg seg = new LineSeg();
        seg.lineHeight = 12000;
        seg.textHeight = 12000;
        seg.segmentWidth = 38000;
        p.lineSegs.add(seg);
        inner.lists.add(new ArrayList<>(Arrays.asList(p)));
        inner.cells.add(cell);

        TableControl outer = new TableControl();
        outer.rows = 1;
        outer.cols = 1;
        outer.placement.width = 42000;
        outer.placement.height = 22000;
        TableCell oc = new TableCell();
        oc.width = 42000;
        oc.height = 22000;
        oc.listIndex = 0;
        Paragraph holder = new Paragraph();
        holder.text = Str.repeat(Document.OBJECT_CHAR, 1);
        holder.controls.add(inner);
        outer.lists.add(new ArrayList<>(Arrays.asList(holder)));
        outer.cells.add(oc);

        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        Paragraph host = new Paragraph();
        host.text = Str.repeat(Document.OBJECT_CHAR, 1);
        host.controls.add(outer);
        doc.sections.get(0).paragraphs = new ArrayList<>(Arrays.asList(host));
        RenderContext ctx = new RenderContext(doc, new FontManager());
        check(ctx.nestedInCell(inner) && !ctx.nestedInCell(outer), "a table inside a cell is known as nested");
        TableGeometry g = TableRenderer.geometry(ctx, inner);
        check(Math.abs(g.rowY.back() - 20000) < 1, "a cell-split table inside a cell keeps its stored row height");
    }

    private static void testInlineObjectUnderline() {
        // [한글] 밑줄 글자 모양을 가진 글자처럼 놓인 표는 개체 상자(바깥 여백 포함) 아래 끝에 밑줄 (C++ 시험과 같음).
        Document doc = new Document();
        CharShape cs = new CharShape();
        cs.attr = 1L << 2; // 밑줄 (아래)
        cs.underlineColor = 0x0000FF; // COLORREF 빨강
        doc.docInfo.charShapes.add(cs);
        TableControl table = new TableControl();
        table.rows = 1;
        table.cols = 1;
        table.placement.attr = 0x1; // 글자처럼 취급
        table.placement.width = 5000;
        table.placement.height = 3000;
        table.placement.outerMargin[3] = 500;
        TableCell cell = new TableCell();
        cell.width = 5000;
        cell.height = 3000;
        table.cells.add(cell);
        Paragraph para = new Paragraph();
        para.text = Str.repeat(Document.OBJECT_CHAR, 1);
        para.controls.add(table);
        LineSeg seg = new LineSeg();
        seg.lineHeight = 3500;
        seg.textHeight = 3500;
        seg.baselineGap = 3000;
        seg.segmentWidth = 20000;
        para.lineSegs.add(seg);
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Bitmap bmp = new Bitmap(100, 60, -1);
        Device dev = new Device(bmp, fonts.glyphCache(), 72); // 100 HWPUNIT per pixel
        ParagraphRenderer.drawLine(ctx, dev, para, para.lineSegs, 0, 0, 0, 20000);
        java.util.function.BiPredicate<Integer, Integer> red = (x, y) -> {
            int c = bmp.get(x, y);
            return ((c >> 16) & 0xFF) > 150 && (c & 0xFF) < 100;
        };
        check(red.test(25, 35) || red.test(25, 34), "an underlined inline table is underlined at its box bottom");
        check(!red.test(25, 20) && !red.test(25, 45), "the underline is only at the box bottom");
    }

    private static void testDotLeaderDrawsMiddleDots() {
        // [한글] 점선 탭 채움은 밑줄 높이의 선이 아니라 글자 가운데 높이의 가운뎃점으로 그린다 (C++ 시험과 같음).
        Document doc = new Document();
        CharShape cs = new CharShape();
        cs.baseSize = 2000;
        doc.docInfo.charShapes.add(cs);
        hwpimg.model.ParaShape ps = new hwpimg.model.ParaShape();
        ps.tabDefId = 0;
        doc.docInfo.paraShapes.add(ps);
        hwpimg.model.TabDef td = new hwpimg.model.TabDef();
        hwpimg.model.TabStop stop = new hwpimg.model.TabStop();
        stop.position = 18000;
        stop.leader = 3; // 점선
        td.stops.add(stop);
        doc.docInfo.tabDefs.add(td);
        Paragraph para = new Paragraph();
        para.text = "\tB";
        LineSeg seg = new LineSeg();
        seg.lineHeight = 2000;
        seg.textHeight = 2000;
        seg.baselineGap = 1700;
        seg.segmentWidth = 20000;
        para.lineSegs.add(seg);
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Bitmap bmp = new Bitmap(220, 25, -1);
        Device dev = new Device(bmp, fonts.glyphCache(), 72); // 100 HWPUNIT per pixel
        ParagraphRenderer.drawLine(ctx, dev, para, para.lineSegs, 0, 0, 0, 20000);
        java.util.function.BiFunction<Integer, Integer, Integer> inkRows = (y0, y1) -> {
            int n = 0;
            for (int y = y0; y < y1; y++) {
                for (int x = 20; x < 160; x++) {
                    if ((bmp.get(x, y) & 0xFF) < 128) n++;
                }
            }
            return n;
        };
        check(inkRows.apply(15, 18) == 0, "no leader line near the baseline");
        check(inkRows.apply(6, 15) > 10, "middle dots drawn at mid height");
    }

    private static void testUnstoredLines() {
        // [한글] 줄 배치가 저장되지 않은 문단: 상대 크기와 줄 높이, 탭 너비, 다시 잰 수식 상자 (C++ 시험과 같음).
        Document doc = new Document();
        for (int rel : new int[] {140, 100}) {
            CharShape cs = new CharShape();
            cs.baseSize = 1000;
            java.util.Arrays.fill(cs.relSizes, rel);
            doc.docInfo.charShapes.add(cs);
        }
        ParaShape ps = new ParaShape();
        ps.tabDefId = 0;
        doc.docInfo.paraShapes.add(ps);
        hwpimg.model.TabDef td = new hwpimg.model.TabDef();
        for (int k = 1; k <= 4; k++) {
            hwpimg.model.TabStop stop = new hwpimg.model.TabStop();
            stop.position = 6000 * k;
            td.stops.add(stop);
        }
        doc.docInfo.tabDefs.add(td);
        RenderContext ctx = new RenderContext(doc, new FontManager());

        Paragraph para = new Paragraph();
        para.text = "가나";
        java.util.ArrayList<LineSeg> lines = LineBreaker.breakLines(ctx, para, 20000);
        check(lines.size() == 1 && lines.get(0).lineHeight == 1000, "relative size does not change the line height");

        CharShapeRun plain = new CharShapeRun();
        plain.charShapeId = 1;
        Paragraph tabbed = new Paragraph();
        tabbed.charShapeRuns.add(plain);
        tabbed.text = "a\tb\tc\td"; // d ends near 18500
        check(LineBreaker.breakLines(ctx, tabbed, 19500).size() == 1, "tabs up to their stops fit in the line");
        check(LineBreaker.breakLines(ctx, tabbed, 18050).size() == 2, "tabs count with their real width");

        Paragraph math = new Paragraph();
        math.charShapeRuns.add(plain);
        math.text = String.valueOf((char) Document.OBJECT_CHAR);
        hwpimg.model.EquationControl eq = new hwpimg.model.EquationControl();
        eq.script = "x";
        eq.fontSize = 1000;
        eq.baseline = 85;
        eq.placement.attr = 1;
        eq.placement.width = 9000;
        eq.placement.height = 5000;
        math.controls.add(eq);
        lines = LineBreaker.breakLines(ctx, math, 20000);
        ObjectPlacement box = ctx.refitted(eq);
        check(box != null && box.width < 2000 && box.height < 2000, "a wrong equation box is measured again");
        check(lines.size() == 1 && lines.get(0).lineHeight < 2000, "the line takes the equation's own height");
        // [한글] 글자 폭은 4 HWPUNIT 단위다. Characters are measured in units of 4 HWPUNIT.
        CharStyle st = new CharStyle();
        st.metrics = HancomMetrics.find("함초롬바탕");
        check(Math.abs(LineLayout.advance(st, 0xAC00, 1000) - 972) < 0.01, "an advance is rounded to 4 HWPUNIT");
        check(Math.abs(LineLayout.advance(st, 0xAC00, 1400) - 1360) < 0.01, "half a unit rounds up");
        check(Math.abs(LineLayout.advance(st, ' ', 1100) - 548) < 0.01, "a space of half the font size is cut down");
        st.scaleX = 0.95;
        check(Math.abs(LineLayout.advance(st, 0xAC00, 900) - 828) < 0.01, "the scaled font width is cut down first");

        // [한글] 줄 끝 글자의 자간은 세지 않는다. 빈칸을 줄이는 문단도 줄에 걸친 낱말까지만 넣는다.
        // The last character's letter spacing does not count; shrinking spaces only admits the word crossing the end.
        CharShape tight = new CharShape();
        tight.baseSize = 1000;
        java.util.Arrays.fill(tight.relSizes, 100);
        java.util.Arrays.fill(tight.spacings, -10);
        doc.docInfo.charShapes.add(tight);
        RenderContext ctx2 = new RenderContext(doc, new FontManager());
        CharShapeRun narrow = new CharShapeRun();
        narrow.charShapeId = 2;
        Paragraph word = new Paragraph();
        word.charShapeRuns.add(narrow);
        word.text = "가나 다라";
        double total = LineLayout.advance(ctx2.styleFor(2, 0xAC00), 0xAC00, 1000);
        for (int k = 0; k + 1 < word.text.length(); k++) {
            total += LineLayout.charWidth(ctx2.styleFor(2, word.text.charAt(k)), word.text.charAt(k));
        }
        check(LineBreaker.breakLines(ctx2, word, total).size() == 1, "the line holds the word up to its last character");
        check(LineBreaker.breakLines(ctx2, word, total - 4).size() == 2,
                "the last character counts without its spacing");

        ps.attr1 |= 50L << 9; // spaces may shrink to half
        RenderContext ctx3 = new RenderContext(doc, new FontManager());
        Paragraph three = new Paragraph();
        three.charShapeRuns.add(plain);
        three.text = "가나 다라 마";
        double cell = LineLayout.advance(ctx3.styleFor(1, 0xAC00), 0xAC00, 1000);
        lines = LineBreaker.breakLines(ctx3, three, cell * 4 + 300);
        check(lines.size() == 2 && lines.get(1).textStart == 6,
                "shrunken spaces make room for the word that crosses the end");
        three.text = "가 나 다 라 마 바 사"; // the last word fits with every space halved
        check(LineBreaker.breakLines(ctx3, three, cell * 6 + 2504).size() == 1, "a word starts in a line not yet full");
        check(LineBreaker.breakLines(ctx3, three, cell * 6 + 2500).size() == 2,
                "no new word starts after the text fills the line");

        check(EqSymbols.upper("Over").equals("OVER") && EqSymbols.upper("oVer").equals("oVer"),
                "equation commands in mixed case are plain letters");
    }

    private static void testUnderlineStopsAtLineEnd() {
        // [한글] 밑줄은 줄의 글 영역(줄 정보 폭) 오른쪽 끝을 넘지 않는다 (C++ 시험과 같음).
        Document doc = new Document();
        CharShape cs = new CharShape();
        cs.attr = 1L << 2; // 밑줄 (아래)
        cs.underlineColor = 0x0000FF; // COLORREF 빨강
        cs.baseSize = 1000;
        doc.docInfo.charShapes.add(cs);
        Paragraph para = new Paragraph();
        para.text = "          "; // 빈칸 10개 (약 5000 폭)
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.baselineGap = 850;
        seg.segmentWidth = 2000; // 글 영역은 2000 까지
        para.lineSegs.add(seg);
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Bitmap bmp = new Bitmap(100, 20, -1);
        Device dev = new Device(bmp, fonts.glyphCache(), 72); // 100 HWPUNIT per pixel
        ParagraphRenderer.drawLine(ctx, dev, para, para.lineSegs, 0, 0, 0, 2000);
        java.util.function.IntPredicate redRow = x -> {
            for (int y = 5; y < 15; y++) {
                int c = bmp.get(x, y);
                if (((c >> 16) & 0xFF) > 150 && (c & 0xFF) < 100) return true;
            }
            return false;
        };
        check(redRow.test(10), "underline drawn inside the line's text area");
        check(!redRow.test(30), "underline does not run past the line's text area");
    }

    private static void testCellSplitFirstPartLeavesMargin() {
        // [한글] 칸 안에서 나누는 표의 첫 조각은 쪽 끝에서 아래 바깥 여백만큼 덜 쓰고, 그 자리가 행 안이면
        // 1pt(100) 더 위에서 끝난다 (C++ 시험과 같음).
        FontManager fonts = new FontManager();
        ArrayList<PageLayout> probe = new Paginator(new RenderContext(cellSplitDoc(0), fonts)).paginate();
        if (probe.isEmpty() || probe.get(0).blocks.isEmpty()) {
            check(false, "cell-split probe table placed");
            return;
        }
        double space = probe.get(0).bodyY + probe.get(0).bodyHeight - probe.get(0).blocks.get(0).y;
        // 아래 바깥 여백을 뺀 자리가 어느 행의 1900 지점(줄은 그 행의 약 1550 에서 끝남)에 오게 한다.
        int om3 = (int) ((space - 1900) % 2000.0);
        if (om3 < 50) om3 += 2000;
        ArrayList<PageLayout> pages = new Paginator(new RenderContext(cellSplitDoc(om3), fonts)).paginate();
        boolean ok = pages.size() >= 2 && !pages.get(0).blocks.isEmpty()
                && Math.abs(pages.get(0).blocks.get(0).sliceBottom - (space - om3 - 100)) < 1;
        check(ok, "a cell-split table's first part ends 1 pt above the bottom outer margin inside a row");
        // [한글] 첫 조각이 끝난 행의 나머지(줄 아래 빈 자리)가 아래 여백보다 크면 다음 쪽은 그 행 아래 경계에서 시작한다.
        boolean skip = ok && !pages.get(1).blocks.isEmpty()
                && Math.abs(pages.get(1).blocks.get(0).sliceTop % 2000.0) < 1
                && pages.get(1).blocks.get(0).sliceTop > pages.get(0).blocks.get(0).sliceBottom;
        check(skip, "the next page starts below the empty rest of the first part's row");
    }

    private static void testContinuedCellDrawsTopBorder() {
        // [한글] 행 안에서 앞 조각에 이어지는 칸은 조각 맨 위에 칸의 위 테두리를 긋는다 (C++ 시험과 같음).
        // A cell continued from the previous part is drawn with its top border at the part's top.
        Document doc = new Document();
        BorderFill bf = new BorderFill();
        for (BorderLine l : new BorderLine[] {bf.top, bf.bottom, bf.left, bf.right}) {
            l.type = 1;
            l.width = 8;
        }
        doc.docInfo.borderFills.add(bf);
        TableControl t = oneCellSplitTable(0, 1, false);
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Bitmap bmp = new Bitmap(200, 200, 0xFFFFFFFF);
        Device dev = new Device(bmp, fonts.glyphCache(), 72);
        // 조각은 행 안 5000~8000 (조각 위 = 그림 y 20px, 아래 = 50px).
        TableRenderer.drawSlice(ctx, dev, t, 0, 2000, 5000, 8000, 0);
        check((bmp.get(50, 20) & 0xFFFFFF) != 0xFFFFFF, "a continued cell draws its top border at the part's top");
    }

    private static void testNextPartSkipsEmptyRestBesideSpan() {
        // [한글] 여러 행에 걸친 칸이 있어도, 조각이 끝난 행의 나머지가 비어 있으면 다음 조각은 그 행 아래 경계에서
        // 시작한다 (C++ 시험과 같음).
        // An empty rest of a row is skipped even when a cell spanning rows crosses it.
        TableControl t = new TableControl();
        t.rows = 2;
        t.cols = 2;
        t.pageBreak = 2;
        t.placement.width = 20000;
        t.placement.height = 8000;
        for (int i = 0; i < 3; i++) {
            TableCell c = new TableCell();
            if (i == 0) {
                c.rowSpan = 2;
                c.height = 8000;
            } else {
                c.row = i - 1;
                c.col = 1;
                c.height = 4000;
            }
            c.width = 10000;
            c.listIndex = i;
            t.cells.add(c);
            Paragraph p = new Paragraph();
            p.text = "x";
            LineSeg seg = new LineSeg();
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.segmentWidth = 9000;
            p.lineSegs.add(seg);
            ArrayList<Paragraph> list = new ArrayList<>();
            list.add(p);
            t.lists.add(list);
        }
        RenderContext ctx = new RenderContext(new Document(), new FontManager());
        check(Math.abs(TableRenderer.nextPartTop(ctx, t, 2500) - 4000) < 0.5,
                "the empty rest of a row beside a spanning cell is skipped");
        // [한글] 걸친 칸이 그 행에서 끝나는데 줄이 남았으면 건너뛰지 않는다. 건너뛰면 그 줄이 어느 쪽에도 없다.
        // A line left in a spanning cell that ends with the row keeps the rest, or no page would show it.
        LineSeg low = new LineSeg();
        low.lineHeight = 1000;
        low.textHeight = 1000;
        low.segmentWidth = 9000;
        low.textStart = 1;
        low.vertPos = 6000;
        t.lists.get(0).get(0).text = "xy";
        t.lists.get(0).get(0).lineSegs.add(low);
        RenderContext ctx2 = new RenderContext(new Document(), new FontManager());
        check(Math.abs(TableRenderer.nextPartTop(ctx2, t, 2500) - 4000) < 0.5,
                "a line further down in the spanning cell does not keep an empty rest");
        check(Math.abs(TableRenderer.nextPartTop(ctx2, t, 5500) - 5500) < 0.5,
                "a line left in a spanning cell ending with the row keeps the rest");
    }

    private static void testInlineTableFittingPageKeepsStoredRows() {
        // 글자처럼 놓인 칸 나눔 표가 한 쪽에 들어가면 위쪽 정렬 칸의 저장 행 높이를 줄이지 않는다 (C++ 시험과 같음)
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        TableControl table = new TableControl();
        table.rows = 2;
        table.cols = 1;
        table.pageBreak = 2;
        table.placement.attr = 0x1; // 글자처럼 취급
        table.placement.width = 40000;
        table.placement.height = 22000;
        for (int r = 0; r < 2; r++) {
            TableCell cell = new TableCell();
            cell.row = r;
            cell.width = 40000;
            cell.height = r == 0 ? 2000 : 20000;
            cell.listIndex = r;
            cell.padding[2] = 141;
            cell.padding[3] = 141;
            Paragraph p = new Paragraph();
            p.text = "x";
            LineSeg seg = new LineSeg();
            seg.lineHeight = r == 0 ? 1000 : 12000;
            seg.textHeight = seg.lineHeight;
            seg.segmentWidth = 38000;
            p.lineSegs.add(seg);
            table.lists.add(new ArrayList<>(Arrays.asList(p)));
            table.cells.add(cell);
        }
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        TableGeometry g = TableRenderer.geometry(ctx, table);
        check(Math.abs((g.rowY.get(2) - g.rowY.get(1)) - 20000) < 1, "an inline cell-split table that fits a page keeps its stored row height");
    }

    private static TableControl unsplitRowTable(boolean savedSplit, boolean below) {
        TableControl table = new TableControl();
        table.rows = below ? 2 : 1;
        table.cols = 1;
        table.pageBreak = 2;
        table.placement.attr = (2L << 3) | (1L << 21); // 문단 기준, 위아래 배치
        table.placement.width = 40000;
        table.placement.height = 14000;
        TableCell cell = new TableCell();
        cell.width = 40000;
        cell.height = 14000;
        cell.listIndex = 0;
        Arrays.fill(cell.padding, 0);
        ArrayList<Paragraph> lines = new ArrayList<>();
        for (int k = 0; k < 10; k++) {
            Paragraph p = new Paragraph();
            p.text = "x";
            LineSeg seg = new LineSeg();
            // 쪽에 나뉘어 저장된 행은 여섯째 줄부터 세로 위치가 다시 0에서 시작한다.
            seg.vertPos = (savedSplit && k >= 5 ? k - 5 : k) * 1200;
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.lineSpacing = 200;
            seg.segmentWidth = 39000;
            p.lineSegs.add(seg);
            lines.add(p);
        }
        table.lists.add(lines);
        table.cells.add(cell);
        if (below) {
            TableCell next = new TableCell();
            next.row = 1;
            next.width = 40000;
            next.height = 1000;
            next.listIndex = -1;
            Arrays.fill(next.padding, 0);
            table.cells.add(next);
        }
        return table;
    }

    private static void testUnsplitSavedRowKeepsStoredHeight() {
        // [한글] 쪽에 나뉘어 저장된 흔적이 없는 행은 저장 높이를 지키고, 흔적이 있으면 내용 높이로 줄인다. 다만 표의 마지막 행은
        // 저장 높이를 지킨다: 마지막 조각이 앞 쪽들에서 쓴 만큼을 뺀 나머지를 쓴다 (C++ 시험과 같음)
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        TableControl last = unsplitRowTable(true, false);
        double keptH = TableRenderer.geometry(ctx, unsplitRowTable(false, true)).rowY.get(1);
        double shrunkH = TableRenderer.geometry(ctx, unsplitRowTable(true, true)).rowY.get(1);
        check(Math.abs(keptH - 14000) < 1, "a row saved without a page split keeps its stored height");
        check(shrunkH < 13000, "a row saved split across pages shrinks to its content");
        check(Math.abs(TableRenderer.geometry(ctx, last).rowY.back() - 14000) < 1, "a split last row keeps its stored height");
        // 첫 조각이 6000 까지 그리고 1500 을 더 썼으면 마지막 조각은 14000 - 1500 까지다. 남은 줄보다 짧아지지는 않는다.
        check(Math.abs(TableRenderer.tailBottom(ctx, last, 6000, null, 1500) - 12500) < 1, "the last part takes the rest of the stored height");
        check(TableRenderer.tailBottom(ctx, last, 6000, null, 9000) > 11700, "the last part still holds its remaining lines");
        check(Math.abs(TableRenderer.usedRest(ctx, last, 0, 6000, 1500, 6000) - 1500) < 1, "a filled part counts the filled room as used");
    }

    private static void testRowSplitTableKeepsMergedCellWhole() {
        // [한글] 행 단위로 나누는 표는 여러 행을 합친 칸 안에서 자르지 않는다 (C++ 시험과 같음)
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        TableControl table = new TableControl();
        table.rows = 4;
        table.cols = 2;
        table.pageBreak = 1;
        table.placement.attr = (2L << 3) | (1L << 21); // 문단 기준, 위아래 배치
        table.placement.width = 40000;
        table.placement.height = 40000;
        int[][] cells = {{0, 0, 1}, {1, 0, 2}, {3, 0, 1}, {0, 1, 1}, {1, 1, 1}, {2, 1, 1}, {3, 1, 1}};
        for (int[] rc : cells) {
            TableCell cell = new TableCell();
            cell.row = rc[0];
            cell.col = rc[1];
            cell.rowSpan = rc[2];
            cell.width = 20000;
            cell.height = 10000 * rc[2];
            cell.listIndex = table.lists.size();
            Paragraph p = new Paragraph();
            p.text = "x";
            LineSeg seg = new LineSeg();
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.segmentWidth = 18000;
            p.lineSegs.add(seg);
            table.lists.add(new ArrayList<>(Arrays.asList(p)));
            table.cells.add(cell);
        }
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        double at = TableRenderer.cut(ctx, table, 0, 25000, 60000);
        check(Math.abs(at - 10000) < 1, "a row-split table is not cut through a merged cell");
        double at2 = TableRenderer.cut(ctx, table, 0, 35000, 60000);
        check(Math.abs(at2 - 30000) < 1, "a row-split table is cut below a merged cell");
    }

    private static void testStaleSpanKeepsOneRowHeights() {
        // [한글] 옛 높이가 남은 걸친 칸은 아래 행 높이를 줄이지 않는다 (C++ 시험과 같음)
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        TableControl table = new TableControl();
        table.rows = 4;
        table.cols = 2;
        table.placement.width = 20000;
        table.placement.height = 5265;
        int[][] cells = {{0, 0, 1, 1000}, {1, 0, 1, 1000}, {2, 0, 1, 0}, {0, 1, 3, 1500}, {3, 0, 1, 1765}, {3, 1, 1, 1765}};
        for (int[] rc : cells) {
            TableCell cell = new TableCell();
            cell.row = rc[0];
            cell.col = rc[1];
            cell.rowSpan = rc[2];
            cell.width = 10000;
            cell.height = rc[3];
            cell.listIndex = -1;
            table.cells.add(cell);
        }
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        TableGeometry g = TableRenderer.geometry(ctx, table);
        check(g.rowY.size() == 5 && Math.abs((g.rowY.get(4) - g.rowY.get(3)) - 1765) < 1, "a stale spanning cell does not shrink the row below it");
    }

    private static void testMovedTableKeepsTopMargin() {
        // [한글] 앞 쪽에 들어가지 않아 다음 쪽 맨 위로 통째로 넘어간 표는 본문 위에서 위 바깥 여백(141)만큼
        // 내려 그린다 (C++ 시험과 같음).
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        TableControl[] tables = new TableControl[2];
        int[] rowsOf = {43, 2}; // 64500 (첫 쪽에 1500 보다 적게 남김), 3000
        for (int t = 0; t < 2; t++) {
            TableControl table = new TableControl();
            table.rows = rowsOf[t];
            table.cols = 1;
            table.pageBreak = 2;
            table.placement.attr = (2L << 3) | (1L << 21); // 문단 기준, 위아래 배치
            table.placement.width = 40000;
            table.placement.height = rowsOf[t] * 1500;
            table.placement.outerMargin[2] = 141;
            table.placement.outerMargin[3] = 141;
            for (int r = 0; r < rowsOf[t]; r++) {
                TableCell cell = new TableCell();
                cell.row = r;
                cell.width = 40000;
                cell.height = 1500;
                table.cells.add(cell);
            }
            tables[t] = table;
        }
        ArrayList<Paragraph> paras = new ArrayList<>();
        for (int t = 0; t < 2; t++) {
            Paragraph host = new Paragraph();
            host.text = Str.repeat(Document.OBJECT_CHAR, 1);
            host.controls.add(tables[t]);
            LineSeg seg = new LineSeg();
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.segmentWidth = 42520;
            seg.vertPos = t == 0 ? 0 : 64800; // 둘째 문단의 줄은 첫 쪽 끝에 저장되어 있다
            host.lineSegs.add(seg);
            paras.add(host);
        }
        doc.sections.get(0).paragraphs = paras;
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        ArrayList<PageLayout> pages = new Paginator(ctx).paginate();
        double offset = -1;
        if (pages.size() >= 2) {
            for (PageLayout.Block b : pages.get(1).blocks) {
                if (b.control == tables[1]) offset = b.y - pages.get(1).bodyY;
            }
        }
        check(Math.abs(offset - 141) < 1, "a table moved to the next page is drawn its top outer margin below the body top");
    }

    private static void testCellSplitTableKeepsTopMargin() {
        // [한글] 칸 단위로 나누는 표(pageBreak 2)도 이어지는 쪽에서 행 경계로 자를 때 위·아래 바깥 여백을 모두
        // 남긴다 (C++ 시험과 같음: 1490짜리 행 44개 대신 43개).
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        TableControl table = new TableControl();
        table.rows = 200;
        table.cols = 1;
        table.pageBreak = 2;
        table.placement.attr = (2L << 3) | (1L << 21); // 문단 기준, 위아래 배치
        table.placement.width = 40000;
        table.placement.height = 200 * 1490;
        table.placement.outerMargin[2] = 141;
        table.placement.outerMargin[3] = 141;
        for (int r = 0; r < 200; r++) {
            TableCell cell = new TableCell();
            cell.row = r;
            cell.width = 40000;
            cell.height = 1490;
            table.cells.add(cell);
        }
        Paragraph host = new Paragraph();
        host.text = Str.repeat(Document.OBJECT_CHAR, 1);
        host.controls.add(table);
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 42520;
        host.lineSegs.add(seg);
        doc.sections.get(0).paragraphs = new ArrayList<>(Arrays.asList(host));
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        ArrayList<PageLayout> pages = new Paginator(ctx).paginate();
        double rows = -1;
        if (pages.size() >= 3 && !pages.get(1).blocks.isEmpty()) {
            rows = (pages.get(1).blocks.get(0).sliceBottom - pages.get(1).blocks.get(0).sliceTop) / 1490.0;
        }
        check(Math.abs(rows - 43) < 0.01, "a cell-split table keeps both outer margins free on a continuation page");
    }

    private static void testContinuedTitledPartLeavesTopMargin() {
        // [한글] 칸 단위로 나뉘는 표가 제목 행을 반복하며 새 쪽에서 이어지면 본문 위에서 위 바깥 여백(141)만큼
        // 내려 놓인다 (C++ 시험과 같음).
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        TableControl t = new TableControl();
        t.rows = 301;
        t.cols = 1;
        t.pageBreak = 2;
        t.repeatHeader = true;
        t.placement.attr = (2L << 3) | (1L << 21); // 문단 기준, 위아래 배치
        t.placement.width = 10000;
        t.placement.height = 1000 + 300 * 500;
        for (int i = 0; i < 4; i++) t.placement.outerMargin[i] = 141;
        for (int r = 0; r < 301; r++) {
            TableCell cell = new TableCell();
            cell.row = r;
            cell.width = 10000;
            cell.height = r == 0 ? 1000 : 500;
            cell.header = r == 0;
            t.cells.add(cell);
        }
        Paragraph host = new Paragraph();
        host.text = Str.repeat(Document.OBJECT_CHAR, 1);
        host.controls.add(t);
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 10000;
        host.lineSegs.add(seg);
        doc.sections.get(0).paragraphs = new ArrayList<>(Arrays.asList(host));
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        ArrayList<PageLayout> pages = new Paginator(ctx).paginate();
        boolean ok = pages.size() >= 3 && !pages.get(1).blocks.isEmpty();
        if (ok) {
            PageLayout.Block b = pages.get(1).blocks.get(0);
            ok = b.sliceTop > 0 && Math.abs(b.y - pages.get(1).bodyY - 141) < 1;
        }
        check(ok, "a continued part with title rows starts the top outer margin below the body top");
    }

    private static TableControl linesTable(int lines, int height) {
        TableControl t = new TableControl();
        t.rows = 1;
        t.cols = 1;
        t.pageBreak = 2;
        t.placement.width = 10000;
        t.placement.height = height;
        TableCell c = new TableCell();
        c.width = 10000;
        c.height = height;
        c.listIndex = 0;
        for (int i = 0; i < 4; i++) c.padding[i] = 0;
        t.cells.add(c);
        ArrayList<Paragraph> list = new ArrayList<>();
        for (int i = 0; i < lines; i++) {
            Paragraph p = new Paragraph();
            p.text = "x";
            LineSeg seg = new LineSeg();
            seg.vertPos = i * 1600;
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.lineSpacing = 600;
            seg.segmentWidth = 9000;
            p.lineSegs.add(seg);
            list.add(p);
        }
        t.lists.add(list);
        return t;
    }

    private static void testPartStoredTableKeepsSpanHeight() {
        // [한글] 쪽을 넘어가는 표는 첫 쪽 조각 높이만 표 높이로 저장한다. 그 아래에서 여러 행에 걸친 칸의 저장
        // 높이가 걸친 행 높이 합보다 크면, 첫 조각 경계가 그대로인 한 아래 행을 늘려 그 높이를 지킨다 (C++ 시험과 같음).
        // A table storing only its first part's height still gives spanning cells below it their stored height.
        Document doc = new Document();
        TableControl t = new TableControl();
        t.rows = 3;
        t.cols = 2;
        t.pageBreak = 2;
        t.placement.width = 10000;
        t.placement.height = 1000; // 첫 조각(0행)의 높이만 저장
        int[][] cells = {{0, 0, 1, 1000}, {1, 0, 1, 1000}, {0, 1, 2, 2500}, {1, 1, 1, 1000}, {1, 2, 1, 1000}};
        for (int[] v : cells) {
            TableCell c = new TableCell();
            c.col = v[0]; c.row = v[1]; c.rowSpan = v[2]; c.width = 5000; c.height = v[3]; c.listIndex = -1;
            t.cells.add(c);
        }
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        TableGeometry g = TableRenderer.geometry(ctx, t);
        boolean ok = g.rowY.size() == 4 && Math.abs(g.rowY.get(1) - 1000) < 1 && Math.abs(g.rowY.get(3) - 3500) < 1;
        check(ok, "a table storing only its first part keeps the stored height of a spanning cell below it");
    }

    private static void testCellGrowsForNestedTableInSplitTable() {
        // [한글] 쪽을 넘는 셀 나눔 표는 첫 조각의 높이만 저장한다. 한 줄 높이로 저장된 칸 속에 위아래 배치 표가 있으면 한컴
        // 2024처럼 행을 그 표에 맞춰 키운다. 전에는 표가 한 줄 높이로 눌려 다음 행의 글과 겹쳤다.
        // A row stored one line tall grows to hold the table in its cell when the outer table crosses pages.
        Document doc = new Document();
        TableControl t = new TableControl();
        t.rows = 2;
        t.cols = 1;
        t.pageBreak = 2;
        t.placement.width = 20000;
        t.placement.height = 30000; // 첫 조각의 높이
        TableControl inner = new TableControl();
        inner.rows = 1;
        inner.cols = 1;
        inner.placement.width = 15000;
        inner.placement.height = 17000;
        inner.placement.attr = (2L << 3) | (1L << 21) | (1L << 13); // 문단 기준, 위아래 배치
        TableCell held = new TableCell();
        held.width = 15000;
        held.height = 17000;
        held.listIndex = -1;
        inner.cells.add(held);
        Paragraph para = new Paragraph();
        para.text = String.valueOf(Document.OBJECT_CHAR);
        LineSeg seg = new LineSeg(); // 칸 속 표 문단은 한 줄 높이로 저장돼 있다
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.baselineGap = 850;
        seg.segmentWidth = 19000;
        para.lineSegs.add(seg);
        para.controls.add(inner);
        t.lists.add(new ArrayList<>(Arrays.asList(para)));
        for (int r = 0; r < 2; r++) {
            TableCell c = new TableCell();
            c.row = r;
            c.width = 20000;
            c.height = r == 0 ? 1383 : 60000;
            c.listIndex = r == 0 ? 0 : -1;
            t.cells.add(c);
        }
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        ctx.bodyHeight = 45000;
        TableGeometry g = TableRenderer.geometry(ctx, t);
        boolean ok = g.rowY.size() == 3 && g.rowY.get(1) >= 17000 && Math.abs(g.rowY.get(2) - g.rowY.get(1) - 60000) < 1;
        check(ok, "a row of a table crossing pages grows to hold the table in its cell");
    }

    private static void testPulledPartEndBesideSpanningCell() {
        // [한글] 왼쪽 칸이 여러 행에 걸쳐 있어도, 그 칸의 줄이 늘리는 끝 아래까지 내려오지 않으면 빈 자리에서 끊긴 조각은
        // 늘리는 끝에서 끝난다 (C++ 시험과 같음).
        // A spanning cell beside the cut does not keep the part end when its lines stay above the filled end.
        Document doc = new Document();
        TableControl t = new TableControl();
        t.rows = 2;
        t.cols = 2;
        t.pageBreak = 2;
        t.placement.width = 10000;
        t.placement.height = 10000;
        IntFunction<Paragraph> line = v -> {
            Paragraph p = new Paragraph();
            p.text = "x";
            LineSeg seg = new LineSeg();
            seg.vertPos = v;
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.lineSpacing = 300;
            seg.segmentWidth = 4000;
            p.lineSegs.add(seg);
            return p;
        };
        TableCell span = new TableCell();
        span.col = 0; span.row = 0; span.rowSpan = 2; span.width = 5000; span.height = 10000; span.listIndex = 0;
        span.padding = new int[] {0, 0, 0, 0};
        t.cells.add(span);
        t.lists.add(new ArrayList<>(Arrays.asList(line.apply(0)))); // 왼쪽 칸: 맨 위 한 줄 (0~1000)
        for (int r = 0; r < 2; r++) {
            TableCell c = new TableCell();
            c.col = 1; c.row = r; c.width = 5000; c.height = 5000; c.listIndex = r + 1;
            c.padding = new int[] {0, 0, 0, 0};
            t.cells.add(c);
            t.lists.add(new ArrayList<>(Arrays.asList(line.apply(0)))); // 오른쪽 칸: 행 맨 위 한 줄
        }
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        // 둘째 행(5000~10000) 안 빈 자리 8000 에서 끊김, 늘리는 끝 7800: 그리는 줄은 6000 에서 끝나므로 7800 으로 올린다.
        check(Math.abs(TableRenderer.pulledPartEnd(ctx, t, 0, 8000, 7800) - 7800) < 1,
                "a part cut in empty space beside a spanning cell ends at the filled end");
    }


    private static void testPartCutNearPageEndEndsAtFilledEnd() {
        // [한글] 행 안에서 쪽 끝 바로 위(늘려 그리는 끝 아래)에서 끊긴 조각은 늘려 그리는 끝에서 끝난다 (C++ 시험과 같음).
        Document doc = new Document();
        FontManager fonts = new FontManager();
        TableControl t = new TableControl();
        t.rows = 1;
        t.cols = 1;
        t.pageBreak = 2;
        t.placement.width = 10000;
        t.placement.height = 20000;
        TableCell c = new TableCell();
        c.width = 10000;
        c.height = 20000;
        c.listIndex = 0;
        for (int i = 0; i < 4; i++) c.padding[i] = 0;
        t.cells.add(c);
        ArrayList<Paragraph> list = new ArrayList<>();
        for (int i = 0; i < 10; i++) {
            Paragraph p = new Paragraph();
            p.text = "x";
            LineSeg seg = new LineSeg();
            seg.vertPos = i * 1300; // 줄 0~1000, 1300~2300, 2600~3600, 3900~4900, ...
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.lineSpacing = 300;
            seg.segmentWidth = 9000;
            p.lineSegs.add(seg);
            list.add(p);
        }
        t.lists.add(list);
        RenderContext ctx = new RenderContext(doc, fonts);
        check(Math.abs(TableRenderer.pulledPartEnd(ctx, t, 0, 3900, 3800) - 3800) < 1,
                "a part cut below the filled end ends at the filled end");
        check(Math.abs(TableRenderer.pulledPartEnd(ctx, t, 0, 3900, 3500) - 3900) < 1,
                "a part whose drawn line reaches below the filled end keeps its end");
        check(Math.abs(TableRenderer.pulledPartEnd(ctx, t, 0, 3900, 4000) - 3900) < 1,
                "a part cut above the filled end keeps its end");

        // [한글] 쪽 나누기에서: 둘째 쪽(이어지는 조각) 본문 끝 17 위에서 시작하는 줄이 넘어가면, 그 조각은 본문
        // 아래에서 100 위에서 끝나고 셋째 쪽 조각이 거기서 시작한다.
        Document doc2 = new Document();
        Lists.resize(doc2.sections, 1, Section::new);
        TableControl table = new TableControl();
        table.rows = 1;
        table.cols = 2; // 칸이 하나뿐인 표는 규칙이 달라 빈 칸을 하나 더 둔다
        table.pageBreak = 2;
        table.placement.attr = (2L << 3) | (1L << 21); // 문단 기준, 위아래 배치
        table.placement.width = 40000;
        table.placement.height = 180000;
        TableCell cell = new TableCell();
        cell.width = 20000;
        cell.height = table.placement.height;
        cell.listIndex = 0;
        for (int i = 0; i < 4; i++) cell.padding[i] = 0;
        table.cells.add(cell);
        TableCell blank = new TableCell();
        blank.col = 1;
        blank.width = 20000;
        blank.height = table.placement.height;
        blank.listIndex = 1;
        for (int i = 0; i < 4; i++) blank.padding[i] = 0;
        table.cells.add(blank);
        Paragraph host = new Paragraph();
        host.text = Str.repeat(Document.OBJECT_CHAR, 1);
        host.controls.add(table);
        LineSeg hostSeg = new LineSeg();
        hostSeg.lineHeight = 1000;
        hostSeg.textHeight = 1000;
        hostSeg.segmentWidth = 42520;
        host.lineSegs.add(hostSeg);
        ArrayList<Paragraph> paras = new ArrayList<>();
        paras.add(host);
        doc2.sections.get(0).paragraphs = paras;
        // 첫 쪽 한계는 줄 사이 간격에 오게 하고, 줄 50 의 높이로 뒤 줄들을 옮겨 둘째 쪽 한계보다 17 위에 줄을 둔다.
        fillPullLines(table, 747, 0);
        double[] probe = pullParts(doc2, fonts, table);
        double limit2 = probe[0] + probe[3];
        double top51 = 747 + 51 * 1300.0;
        fillPullLines(table, (int) (limit2 - 17 - top51) % 1300);
        double[] r = pullParts(doc2, fonts, table);
        check(Math.abs(r[0] - probe[0]) < 1 && Math.abs(r[1] - (limit2 - 100)) < 1,
                "a continued part cut just above the page end ends 1 pt above the body bottom");
        check(Math.abs(r[2] - r[1]) < 1, "the next part starts where the pulled part ends");
        // [한글] 둘째 쪽 한계보다 20 위에서 끝나는 줄은 다음 쪽으로 넘어간다 (C++ 시험과 같음).
        fillPullLines(table, (int) (limit2 - 1020 - top51) % 1300);
        double[] moved = pullParts(doc2, fonts, table);
        check(Math.abs(moved[0] - probe[0]) < 1 && Math.abs(moved[1] - (limit2 - 1020)) < 1,
                "a line ending within 1 pt of the page end moves on to the next page");
    }

    private static void testNearEndRecutUsesFilledEnd() {
        // [한글] 넘어가는 줄 때문에 자르는 위치가 쪽 한계보다 위에 있어도, 늘리는 끝을 한계로 다시 자른다 (C++ 시험과 같음).
        FontManager fonts = new FontManager();
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        TableControl table = new TableControl();
        table.rows = 1;
        table.cols = 2;
        table.pageBreak = 2;
        table.placement.attr = (2L << 3) | (1L << 21); // 문단 기준, 위아래 배치
        table.placement.width = 40000;
        table.placement.height = 180000;
        for (int col = 0; col < 2; col++) {
            TableCell cell = new TableCell();
            cell.col = col;
            cell.width = 20000;
            cell.height = table.placement.height;
            cell.listIndex = col;
            for (int i = 0; i < 4; i++) cell.padding[i] = 0;
            table.cells.add(cell);
        }
        Paragraph host = new Paragraph();
        host.text = Str.repeat(Document.OBJECT_CHAR, 1);
        host.controls.add(table);
        LineSeg hostSeg = new LineSeg();
        hostSeg.lineHeight = 1000;
        hostSeg.textHeight = 1000;
        hostSeg.segmentWidth = 42520;
        host.lineSegs.add(hostSeg);
        ArrayList<Paragraph> paras = new ArrayList<>();
        paras.add(host);
        doc.sections.get(0).paragraphs = paras;
        fillTwoColumnLines(table, 0, 0);
        double[] probe = pullParts(doc, fonts, table);
        double limit2 = probe[0] + probe[3];
        double top51 = 747 + 51 * 1300.0;
        fillTwoColumnLines(table, (int) (limit2 - 50 - top51) % 1300, (int) (limit2 - 1060 - top51) % 1300);
        double[] r = pullParts(doc, fonts, table);
        check(Math.abs(r[0] - probe[0]) < 1 && r[1] < limit2 - 1000, "a recut near the page end uses the filled end as its limit");
    }

    /** 칸 두 개: 줄 0 은 높이 1000 + 747, 줄 50 은 높이 1000 + extra, 나머지 1000, 줄 간격 300. */
    private static void fillTwoColumnLines(TableControl table, int extra0, int extra1) {
        table.lists.clear();
        for (int col = 0; col < 2; col++) {
            ArrayList<Paragraph> lines = new ArrayList<>();
            int v = 0;
            for (int k = 0; v < table.placement.height - 4000; k++) {
                Paragraph p = new Paragraph();
                p.text = "x";
                LineSeg seg = new LineSeg();
                seg.vertPos = v;
                seg.lineHeight = 1000 + (k == 0 ? 747 : 0) + (k == 50 ? (col == 0 ? extra0 : extra1) : 0);
                seg.textHeight = 1000;
                seg.lineSpacing = 300;
                seg.segmentWidth = 19000;
                p.lineSegs.add(seg);
                lines.add(p);
                v += seg.lineHeight + seg.lineSpacing;
            }
            table.lists.add(lines);
            // [한글] 칸 높이는 내용 높이로 둔다 (쪽 나눔 흔적이 없는 행은 저장 높이를 지키므로, C++ 시험과 같음).
            table.cells.get(col).height = v - 300;
        }
    }

    private static void testContinuedRowKeepsFirstLineAtPageEnd() {
        // [한글] 이어지는 조각에서 쪽 끝에 새로 시작하는 행의 칸 첫 줄은 줄 간격이 넘쳐도 이 쪽에 둔다 (C++ 시험과 같음).
        Document doc = new Document();
        FontManager fonts = new FontManager();
        TableControl t = new TableControl();
        t.rows = 2;
        t.cols = 1;
        t.pageBreak = 2;
        t.placement.width = 10000;
        t.placement.height = 10000;
        for (int r = 0; r < 2; r++) {
            TableCell c = new TableCell();
            c.row = r;
            c.width = 10000;
            c.height = 5000;
            c.listIndex = r;
            for (int i = 0; i < 4; i++) c.padding[i] = 0;
            t.cells.add(c);
            ArrayList<Paragraph> list = new ArrayList<>();
            list.add(oneLinePara(0));
            t.lists.add(list);
        }
        RenderContext ctx = new RenderContext(doc, fonts);
        check(TableRenderer.cut(ctx, t, 100, 6100, 70000) > 6000, "a row starting at the page end keeps its first line");
        t.lists.get(1).add(oneLinePara(1300));
        RenderContext ctx2 = new RenderContext(doc, fonts);
        // 이 조각에서 시작한 행이면 마지막 줄의 줄 간격(300)이 한계를 넘쳐도 남고, 앞 쪽에서 이어진 행이면 넘어간다.
        check(TableRenderer.cut(ctx2, t, 100, 7300, 70000) >= 7300,
                "the last line of a row starting in this part stays without its spacing");
        check(TableRenderer.cut(ctx2, t, 5100, 2300, 70000) < 6400,
                "a later last line still needs its spacing in a continuation part");
    }

    private static Paragraph oneLinePara(int vertPos) {
        Paragraph p = new Paragraph();
        p.text = "x";
        LineSeg seg = new LineSeg();
        seg.vertPos = vertPos;
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.lineSpacing = 300;
        seg.segmentWidth = 9000;
        p.lineSegs.add(seg);
        return p;
    }

    /** 줄 0 은 높이 1000 + first, 줄 50 은 높이 1000 + extra, 나머지는 1000, 줄 간격은 모두 300. */
    private static void fillPullLines(TableControl table, int first, int extra) {
        ArrayList<Paragraph> lines = new ArrayList<>();
        int v = 0;
        for (int k = 0; v < table.placement.height - 4000; k++) {
            Paragraph p = new Paragraph();
            p.text = "x";
            LineSeg seg = new LineSeg();
            seg.vertPos = v;
            seg.lineHeight = 1000 + (k == 0 ? first : 0) + (k == 50 ? extra : 0);
            seg.textHeight = 1000;
            seg.lineSpacing = 300;
            seg.segmentWidth = 39000;
            p.lineSegs.add(seg);
            lines.add(p);
            v += seg.lineHeight + seg.lineSpacing;
        }
        table.lists.clear();
        table.lists.add(lines);
        table.lists.add(new ArrayList<>(Arrays.asList(new Paragraph())));
    }

    private static void fillPullLines(TableControl table, int extra) {
        fillPullLines(table, 747, extra);
    }

    /** 둘째 쪽 조각의 시작과 끝, 셋째 쪽 조각의 시작, 둘째 쪽 본문 높이. */
    private static double[] pullParts(Document doc, FontManager fonts, TableControl table) {
        RenderContext ctx = new RenderContext(doc, fonts);
        ArrayList<PageLayout> pages = new Paginator(ctx).paginate();
        double[] r = {-1, -1, -1, 0};
        if (pages.size() < 3) return r;
        r[3] = pages.get(1).bodyHeight;
        for (PageLayout.Block b : pages.get(1).blocks) {
            if (b.control == table) {
                r[0] = b.sliceTop;
                r[1] = b.sliceBottom;
            }
        }
        for (PageLayout.Block b : pages.get(2).blocks) {
            if (b.control == table) r[2] = b.sliceTop;
        }
        return r;
    }

    private static void testCenteredRowKeepsEmptyRest() {
        // [한글] 가운데 정렬 칸만 걸친 행의 남은 빈 자리가 줄 하나보다 크면 다음 조각에 둔다 (C++ 시험과 같음).
        Document doc = new Document();
        FontManager fonts = new FontManager();
        TableControl centred = centredRestTable(1, true);
        RenderContext ctx = new RenderContext(doc, fonts);
        check(Math.abs(TableRenderer.nextPartTop(ctx, centred, 18000) - 18000) < 1,
                "the empty rest of a centred row taller than a line stays for the next part");
        check(Math.abs(TableRenderer.nextPartTop(ctx, centred, 19000) - 20000) < 1,
                "the empty rest of a centred row shorter than a line is skipped");
        TableControl top = centredRestTable(0, true);
        RenderContext ctx2 = new RenderContext(doc, fonts);
        check(Math.abs(TableRenderer.nextPartTop(ctx2, top, 18000) - 20000) < 1,
                "the empty rest of a top-aligned row is skipped");
        TableControl last = centredRestTable(1, false);
        RenderContext ctx3 = new RenderContext(doc, fonts);
        check(Math.abs(TableRenderer.nextPartTop(ctx3, last, 18000) - 20000) < 1,
                "the empty rest of the last row does not start a part of its own");
    }

    private static TableControl centredRestTable(int vertAlign, boolean rowBelow) {
        TableControl t = new TableControl();
        t.rows = 1;
        t.cols = 1;
        t.pageBreak = 2;
        t.placement.width = 10000;
        t.placement.height = 20000;
        TableCell c = new TableCell();
        c.width = 10000;
        c.height = 20000;
        c.listIndex = 0;
        c.vertAlign = vertAlign;
        for (int i = 0; i < 4; i++) c.padding[i] = 0;
        t.cells.add(c);
        ArrayList<Paragraph> list = new ArrayList<>();
        for (int i = 0; i < 3; i++) {
            Paragraph p = new Paragraph();
            p.text = "x";
            LineSeg seg = new LineSeg();
            seg.vertPos = i * 1300;
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.lineSpacing = 300;
            seg.segmentWidth = 9000;
            p.lineSegs.add(seg);
            list.add(p);
        }
        t.lists.add(list);
        if (rowBelow) {
            t.rows = 2;
            t.placement.height = 25000;
            TableCell below = new TableCell();
            below.row = 1;
            below.width = 10000;
            below.height = 5000;
            below.listIndex = 1;
            below.vertAlign = vertAlign;
            for (int i = 0; i < 4; i++) below.padding[i] = 0;
            t.cells.add(below);
            t.lists.add(new ArrayList<>(Arrays.asList(list.get(0))));
        }
        return t;
    }

    private static void testOverflowingBlankMovesInColumns() {
        // [한글] 여러 단 구역에서 저장 위치가 0 인 빈 문단이 본문 아래로 넘치면 다음 쪽으로 넘긴다 (C++ 시험과 같음).
        // In a multi-column region an empty paragraph stored at vertPos 0 that runs past the bottom moves on.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        Section sec = doc.sections.get(0);
        sec.paragraphs = new ArrayList<>();
        java.util.function.IntFunction<LineSeg> line = vp -> {
            LineSeg seg = new LineSeg();
            seg.vertPos = vp;
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.lineSpacing = 600;
            seg.segmentWidth = 20000;
            return seg;
        };
        java.util.function.IntFunction<GenericControl> columns = n -> {
            GenericControl cold = new GenericControl(ControlKind.COLUMN_DEF, Document.ctrlId('c', 'o', 'l', 'd'));
            cold.columnCount = n;
            cold.columnGap = 1000;
            return cold;
        };
        for (int i = 0; i < 3; i++) {
            Paragraph lead = new Paragraph();
            lead.text = "a";
            lead.lineSegs.add(line.apply(0));
            sec.paragraphs.add(lead);
        }
        TableControl table = new TableControl();
        table.rows = 250;
        table.cols = 1;
        table.pageBreak = 2;
        table.placement.attr = (2L << 3) | (3L << 8) | (1L << 13) | (1L << 21); // 문단 기준, 위아래 배치
        table.placement.width = 20000;
        table.placement.height = 30000;
        for (int r = 0; r < 250; r++) {
            TableCell cell = new TableCell();
            cell.row = r;
            cell.width = 20000;
            cell.height = 1000;
            table.cells.add(cell);
        }
        Paragraph tp = new Paragraph();
        tp.text = String.valueOf(Document.OBJECT_CHAR);
        tp.controls.add(columns.apply(2));
        tp.controls.add(table);
        tp.lineSegs.add(line.apply(0));
        sec.paragraphs.add(tp);
        Paragraph blank = new Paragraph();
        blank.text = " ";
        blank.lineSegs.add(line.apply(0));
        sec.paragraphs.add(blank);
        Paragraph next = new Paragraph();
        next.text = "y";
        next.controls.add(columns.apply(1));
        next.lineSegs.add(line.apply(0));
        sec.paragraphs.add(next);
        ArrayList<PageLayout> pages = new Paginator(new RenderContext(doc, new FontManager())).paginate();
        int blankPage = -1;
        int nextPage = -2;
        double blankY = 0;
        double nextY = 0;
        for (int i = 0; i < pages.size(); i++) {
            for (PageLayout.Line l : pages.get(i).lines) {
                if (l.para == blank) {
                    blankPage = i;
                    blankY = l.y;
                }
                if (l.para == next) {
                    nextPage = i;
                    nextY = l.y;
                }
            }
        }
        check(blankPage >= 1 && blankPage == nextPage && nextY > blankY + 500,
                "an overflowing empty line stored at a new page top moves to the next page");
    }

    private static void testFilledPartTopUsesRowSlack() {
        // [한글] 늘려 그린 조각 다음 조각의 시작 위치 (C++ 시험과 같음).
        Document doc = new Document();
        FontManager fonts = new FontManager();
        TableControl t = linesTable(5, 20000);
        RenderContext ctx = new RenderContext(doc, fonts);
        check(Math.abs(TableRenderer.filledPartTop(ctx, t, 3000, 5000) - 4199) < 1,
                "the part after a filled part starts above the line still to draw");
        check(Math.abs(TableRenderer.filledPartTop(ctx, t, 3000, 0) - 3000) < 1, "an unfilled part leaves the next start");
        TableControl s = linesTable(5, 8000);
        RenderContext ctx2 = new RenderContext(doc, fonts);
        check(Math.abs(TableRenderer.filledPartTop(ctx2, s, 3000, 5000) - 3600) < 1,
                "the part after a filled part moves down by no more than the row's spare height");
        // [한글] 내려 그리는 줄부터 내용 끝까지가 남은 행에 들어가야 한다 (C++ 시험과 같음).
        check(Math.abs(TableRenderer.filledPartTop(ctx2, s, 3500, 5000) - 3800) < 1,
                "the part after a filled part leaves room for the carried lines down to the content end");
    }

    private static void testFilledPartCarriesSkippedLine() {
        // [한글] 늘려 그린 이어지는 조각 다음 조각은 늘린 끝에서 시작하고, 다 그리지 못한 줄은 carry 로 넘긴다
        // (C++ 시험과 같음). carry 를 넘기지 않는 첫 조각은 전처럼 넘어가는 줄 아래 끝(4199) 위에서 시작한다.
        // A filled continuation part is followed by a part at the filled end; the skipped line is carried.
        TableControl t = linesTable(5, 20000);
        RenderContext ctx = new RenderContext(new Document(), new FontManager());
        double[] carry = {-1.0};
        double top = TableRenderer.filledPartTop(ctx, t, 3000, 5000, carry);
        check(Math.abs(top - 8000) < 1, "the part after a filled continuation part starts at the filled end");
        TableRenderer.carryCrossing(ctx, t, 3000, top, carry);
        check(Math.abs(carry[0] - 3200) < 0.5, "the line skipped by the filled start is carried");
        check(Math.abs(TableRenderer.filledPartTop(ctx, t, 3000, 5000) - 4199) < 1,
                "a first part without a carry list still starts above the line");
    }

    private static void testSplitRowFillsEachCell() {
        // [한글] 한 행 안에서 자를 때 칸마다 쪽 한계까지 줄을 채운다 (C++ 시험과 같음).
        Document doc = new Document();
        FontManager fonts = new FontManager();
        TableControl t = new TableControl();
        t.rows = 1;
        t.cols = 2;
        t.pageBreak = 2;
        t.placement.width = 10000;
        t.placement.height = 20000;
        for (int col = 0; col < 2; col++) {
            TableCell c = new TableCell();
            c.col = col;
            c.width = 5000;
            c.height = 20000;
            c.listIndex = col;
            for (int i = 0; i < 4; i++) c.padding[i] = 0;
            t.cells.add(c);
            ArrayList<Paragraph> list = new ArrayList<>();
            for (int i = 0; i < 8; i++) {
                Paragraph p = new Paragraph();
                p.text = "x";
                LineSeg seg = new LineSeg();
                seg.vertPos = i * (col == 0 ? 1300 : 1600);
                seg.lineHeight = 1000;
                seg.textHeight = 1000;
                seg.lineSpacing = col == 0 ? 300 : 600;
                seg.segmentWidth = 4000;
                p.lineSegs.add(seg);
                list.add(p);
            }
            t.lists.add(list);
        }
        RenderContext ctx = new RenderContext(doc, fonts);
        double at = TableRenderer.cut(ctx, t, 0, 4500, 70000);
        check(Math.abs(at - 4200) < 1, "a split row keeps each cell's lines that fit above the limit");
    }

    private static void testMultiColumnParagraphEndKeepsSpacing() {
        // [한글] 열이 둘 이상인 표의 이어지는 조각에서는 두 줄 이상인 문단의 끝 줄도 줄 간격까지 들어가야 둔다.
        // 한 줄짜리 문단과 한 칸짜리 표는 그 줄을 둔다 (C++ 시험과 같음).
        Document doc = new Document();
        FontManager fonts = new FontManager();
        for (int mode = 0; mode < 3; mode++) {
            int cols = mode == 0 ? 1 : 2;
            boolean twoLines = mode != 2;
            TableControl t = new TableControl();
            t.rows = 1;
            t.cols = cols;
            t.pageBreak = 2;
            t.placement.width = 10000;
            t.placement.height = 20000;
            for (int col = 0; col < cols; col++) {
                TableCell c = new TableCell();
                c.col = col;
                c.width = 10000 / cols;
                c.height = 20000;
                c.listIndex = col;
                for (int i = 0; i < 4; i++) c.padding[i] = 0;
                t.cells.add(c);
                ArrayList<Paragraph> list = new ArrayList<>();
                int line = 0;
                while (line < 9) {
                    Paragraph p = new Paragraph();
                    // 첫 문단은 한 줄, 그 뒤는 두 줄씩 (twoLines) 또는 한 줄씩
                    int n = (line == 0 || !twoLines) ? 1 : 2;
                    p.text = n == 2 ? "xy" : "x";
                    for (int j = 0; j < n; j++, line++) {
                        LineSeg seg = new LineSeg();
                        seg.vertPos = line * 1600;
                        seg.textStart = j;
                        seg.lineHeight = 1000;
                        seg.textHeight = 1000;
                        seg.lineSpacing = 600;
                        seg.segmentWidth = 4000;
                        p.lineSegs.add(seg);
                    }
                    list.add(p);
                }
                t.lists.add(list);
            }
            RenderContext ctx = new RenderContext(doc, fonts);
            double at = TableRenderer.cut(ctx, t, 100, 4400, 70000);
            if (mode == 1) check(at <= 3200 + 1, "a continued multi-column part moves the end of a paragraph of two lines whose spacing does not fit");
            else if (mode == 2) check(at >= 4200 - 1, "a continued multi-column part keeps a one-line paragraph inside the limit");
            else check(at >= 4200 - 1, "a continued one-column part keeps a paragraph end inside the cell");
        }
    }

    private static void testContinuedPartKeepsLastLineSpacing() {
        // [한글] 이어지는 조각에서는 칸의 마지막 줄 아래 줄 간격까지 들어가야 그 줄을 둔다 (C++ 시험과 같음).
        Document doc = new Document();
        FontManager fonts = new FontManager();
        TableControl t = linesTable(4, 20000);
        RenderContext ctx = new RenderContext(doc, fonts);
        double cont = TableRenderer.cut(ctx, t, 100, 5900, 70000);
        check(cont <= 4800 + 1, "a continuation part moves a cell's last line whose spacing does not fit");
        double first = TableRenderer.cut(ctx, t, 0, 6000, 70000);
        check(first >= 5800 - 1, "a first part keeps a last line whose spacing does not fit");
    }

    private static Document loneObjectDoc(boolean leadText) {
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        PictureControl pic = new PictureControl();
        pic.placement.attr = (2L << 3) | (1L << 13) | (1L << 21); // 문단 기준, 쪽 안으로, 위아래 배치
        pic.placement.width = 8000;
        pic.placement.height = 50000;
        pic.placement.vertOffset = 20000;
        Paragraph host = new Paragraph();
        host.text = Str.repeat(Document.OBJECT_CHAR, 1);
        host.controls.add(pic);
        if (leadText) {
            Paragraph lead = new Paragraph();
            lead.text = "lead";
            doc.sections.get(0).paragraphs = new ArrayList<>(Arrays.asList(lead, host));
        } else {
            doc.sections.get(0).paragraphs = new ArrayList<>(Arrays.asList(host));
        }
        return doc;
    }

    private static void testOverflowingObjectOnLonePageStays() {
        // [한글] 쪽에 그 문단밖에 없으면 넘치는 개체를 세로 오프셋 없이 그 자리에 둔다 (C++ 시험과 같음).
        FontManager fonts = new FontManager();
        ArrayList<PageLayout> pages = new Paginator(new RenderContext(loneObjectDoc(false), fonts)).paginate();
        boolean ok = !pages.isEmpty() && pages.get(0).blocks.size() == 1
                && pages.get(0).blocks.get(0).y - pages.get(0).bodyY < 5000;
        check(ok, "an overflowing object on a page holding only its paragraph stays, without its offset");
        ArrayList<PageLayout> pages2 = new Paginator(new RenderContext(loneObjectDoc(true), fonts)).paginate();
        check(pages2.size() >= 2 && pages2.get(0).blocks.isEmpty(),
                "an overflowing object after other text still moves to the next page");
    }

    private static void testFloatAnchorBeforeSpacing() {
        // [한글] 글 앞 개체(문단 기준)만 있는 문단은 개체 위치를 문단 위 간격 앞(문단 위 끝)에서 잰다 (한컴 2024).
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        ParaShape spaced = new ParaShape();
        spaced.spacingBefore = 400;
        doc.docInfo.paraShapes.add(spaced);
        TableControl t = new TableControl();
        t.rows = 1;
        t.cols = 1;
        t.placement.attr = (2L << 3) | (3L << 21); // 문단 기준, 글 앞
        t.placement.vertOffset = 56;
        t.placement.height = 2000;
        Paragraph para = new Paragraph();
        para.text = Str.repeat(Document.OBJECT_CHAR, 1);
        para.controls.add(t);
        LineSeg seg = new LineSeg();
        seg.vertPos = 400;
        seg.lineHeight = 1000;
        para.lineSegs.add(seg);
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        check(Math.abs(ParagraphRenderer.floatAnchorTop(ctx, para, 400, 0, false)) < 1,
                "an object in front of text counts from the paragraph's top, before its spacing");
    }

    private static void testBottomPageNumberOnFooterBottom() {
        // [한글] 아래쪽 쪽 번호는 한컴 2024처럼 꼬리말 영역 맨 아래에 글자 아래를 맞춘다 (C++ 시험과 같음).
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        GenericControl pn = new GenericControl(ControlKind.PAGE_NUMBER_POS, 0);
        pn.pageNumberPosition = 5;
        pn.sideChar = '-';
        Paragraph body = new Paragraph();
        body.text = Str.repeat(Document.OBJECT_CHAR, 1) + "y";
        body.controls.add(pn);
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 42520;
        body.lineSegs.add(seg);
        doc.sections.get(0).paragraphs = new ArrayList<>(Arrays.asList(body));
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        ArrayList<PageLayout> pages = new Paginator(ctx).paginate();
        Bitmap bmp = PageRenderer.render(ctx, pages.get(0), 72, Bitmap.argb(255, 255, 255, 255));
        int lowest = -1;
        for (int y = bmp.height() / 2; y < bmp.height(); y++) {
            for (int x = 0; x < bmp.width(); x++) {
                if ((bmp.get(x, y) & 0xFF) < 128) lowest = y;
            }
        }
        check(lowest >= 794 && lowest <= 800, "a bottom page number rests on the bottom of the footer area");
    }

    private static void testSameLookBordersJoin() {
        // [한글] 선이 같고 실제로 칠해지는 배경이 같은 두 테두리는 보기에 같다 (C++ 시험과 같음).
        BorderFill a = new BorderFill();
        a.left.type = 3;
        a.right.type = 3;
        a.top.type = 3;
        a.bottom.type = 3;
        a.left.width = 1;
        a.right.width = 1;
        a.top.width = 1;
        a.bottom.width = 1;
        BorderFill b = new BorderFill();
        b.left.type = 3;
        b.right.type = 3;
        b.top.type = 3;
        b.bottom.type = 3;
        b.left.width = 1;
        b.right.width = 1;
        b.top.width = 1;
        b.bottom.width = 1;
        b.fillType = 1;
        b.backgroundColor = -1;
        BorderFill c = new BorderFill();
        c.left.type = 3;
        c.right.type = 3;
        c.top.type = 3;
        c.bottom.type = 1;
        c.left.width = 1;
        c.right.width = 1;
        c.top.width = 1;
        c.bottom.width = 1;
        check(BorderPainter.sameLook(a, b) && !BorderPainter.sameLook(a, c),
                "border fills with the same lines and no visible fill look the same");
    }

    private static void testRoundRectFollowsCurrentSize() {
        // [한글] 둥근 사각형의 둥근 정도는 그려지는 크기의 짧은 변 기준이다 (C++ 시험과 같음).
        ShapeGeometry g = new ShapeGeometry();
        g.type = ShapeGeometry.RECT;
        g.roundRate = 50;
        g.originalWidth = 2825;
        g.originalHeight = 1274;
        g.currentWidth = 8427;
        g.currentHeight = 1133;
        hwpimg.raster.Path p = ShapeRenderer.outline(g);
        double firstX = p.coords().size() == 0 ? -1 : p.coords().get(0);
        check(Math.abs(firstX - 566.5 * 2825 / 8427) < 2, "a stretched rounded rectangle keeps round ends");
    }

    private static void testFooterParagraphBorderLine() {
        // [한글] 꼬리말 문단의 테두리 선(위 선)은 그린다 (한컴 2024). 칸·글상자 속 문단은 배경만 그린다.
        // A footer paragraph's border line is drawn, as Hancom 2024 does.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        BorderFill bf = new BorderFill();
        bf.top.type = 1;
        bf.top.width = 3;
        doc.docInfo.borderFills.add(bf);
        doc.docInfo.paraShapes.add(new ParaShape());
        ParaShape boxed = new ParaShape();
        boxed.borderFillId = 1;
        doc.docInfo.paraShapes.add(boxed);
        GenericControl footer = new GenericControl(ControlKind.FOOTER, 0);
        Paragraph line = new Paragraph();
        line.text = "x";
        line.paraShapeId = 1;
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 42520;
        line.lineSegs.add(seg);
        footer.lists.add(new ArrayList<>(Arrays.asList(line)));
        Paragraph body = new Paragraph();
        body.text = Str.repeat(Document.OBJECT_CHAR, 1) + "y";
        body.controls.add(footer);
        body.lineSegs.add(seg.copy());
        doc.sections.get(0).paragraphs = new ArrayList<>(Arrays.asList(body));
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        ArrayList<PageLayout> pages = new Paginator(ctx).paginate();
        Bitmap bmp = PageRenderer.render(ctx, pages.get(0), 72, Bitmap.argb(255, 255, 255, 255));
        int best = 0;
        for (int y = bmp.height() / 2; y < bmp.height(); y++) {
            int dark = 0;
            for (int x = 0; x < bmp.width(); x++) {
                if ((bmp.get(x, y) & 0xFF) < 128) dark++;
            }
            best = Math.max(best, dark);
        }
        check(best > 300, "a footer paragraph draws its top border line");
    }

    private static void testVerticalCellText() {
        // [한글] 세로쓰기 칸: 글자를 위에서 아래로 쌓고, 행은 커지지 않는다 (C++ 시험의 행 높이 부분; 글자 자리 검사는
        // Java 판에 글자 기록 장치가 없어 C++ 시험만 한다).
        // A cell written vertically stacks its characters down the cell and does not grow its row.
        TableControl t = new TableControl();
        t.rows = 1; t.cols = 1;
        t.placement.width = 3000; t.placement.height = 8000;
        TableCell c = new TableCell();
        c.width = 3000; c.height = 8000; c.listIndex = 0; c.vertAlign = 1; c.textDirection = 1;
        t.cells.add(c);
        Paragraph p = new Paragraph();
        p.text = "\uAC00\uB098\uB2E4";
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000; seg.textHeight = 1000; seg.baselineGap = 500; seg.segmentWidth = 8000;
        p.lineSegs.add(seg);
        t.lists.add(new ArrayList<>(Arrays.asList(p)));
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Bitmap bmp = new Bitmap(200, 200, Bitmap.argb(255, 255, 255, 255));
        Device dev = new Device(bmp, fonts.glyphCache(), 72);
        TableRenderer.drawSlice(ctx, dev, t, 1000, 1000, 0, 8000); // 그리기가 멈추지 않는지만 본다
        check(Math.abs(TableRenderer.geometry(ctx, t).rowY.back() - 8000) < 1, "vertical cell keeps its row height");
    }

    private static void testSpreadComposeInFrame() {
        // [한글] 네모 안에 나란히 쓰는 두 글자('10')는 전각 한 칸을 차지한다 (C++ 시험의 폭 부분).
        // Two characters spread inside a rectangle take one full-width cell.
        GenericControl g = new GenericControl(ControlKind.COMPOSE, 0);
        g.composeText = "10";
        g.composeFrame = 3;
        g.composeSpread = true;
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        double size = ctx.style(0, Lang.LANG_HANGUL).size;
        check(Math.abs(LineLayout.composeWidth(ctx, 0, g) - size) < 1, "spread characters take a full-width cell");
        g.composeSpread = false;
        check(!LineLayout.spreadInFrame(g), "overlapping characters are not spread");
    }

    private static void testFollowingFloatKeepsBelow() {
        // [한글] 첫 문단의 표가 다음 문단까지의 빈칸을 채우면, 다음 문단의 표는 그 빈칸이 아니라 자기 줄 자리에 놓인다.
        // The room the first paragraph's table fills is not taken for the next paragraph's table.
        java.util.function.BiFunction<Integer, Integer, Paragraph> para = (vert, height) -> {
            Paragraph p = new Paragraph();
            p.text = String.valueOf(Document.OBJECT_CHAR);
            TableControl t = new TableControl();
            t.rows = 1; t.cols = 1;
            t.placement.width = 5000; t.placement.height = height;
            t.placement.attr = (1L << 21) | (2L << 3) | (2L << 8);
            TableCell c = new TableCell();
            c.width = 5000; c.height = height; c.listIndex = 0;
            t.cells.add(c);
            t.lists.add(new ArrayList<>(Arrays.asList(new Paragraph())));
            p.controls.add(t);
            LineSeg seg = new LineSeg();
            seg.vertPos = vert; seg.lineHeight = 100; seg.textHeight = 100; seg.baselineGap = 85; seg.segmentWidth = 9000;
            p.lineSegs.add(seg);
            return p;
        };
        ArrayList<Paragraph> list = new ArrayList<>(Arrays.asList(para.apply(0, 7000), para.apply(7000, 6500)));
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        DoubleList at = ParagraphRenderer.floatTops(ctx, list, 9000, ParagraphRenderer.lineTops(ctx, list, 9000, null));
        check(at.size() == 2 && Math.abs(at.get(1) - 7000) < 1, "a table below another paragraph's table keeps its own place");
    }

    private static void testLineAlignmentBaseline() {
        // [한글] 문단 세로 정렬은 속성 1 의 20~21 비트다. 글자 자리 검사는 Java 판에 글자 기록 장치가 없어 C++ 시험만 한다.
        // The paragraph's line alignment comes from bits 20-21 of its first attribute.
        ParaShape ps = new ParaShape();
        ps.attr1 = (2L << 20) | 0xFF;
        check(ps.lineAlign() == 2, "line alignment is read from bits 20-21");
        ps.attr1 = 1L << 20;
        check(ps.lineAlign() == 1, "top line alignment");
    }

    private static void testPageBackgroundFirstPageOnPaper() {
        // [한글] 쪽 배경: '채울 영역'이 종이면 종이 전체에, '첫 쪽에만'이면 구역 첫 쪽에만 그린다 (한컴 2024).
        // The page background fills the whole paper and only the section's first page.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        BorderFill bf = new BorderFill();
        bf.fillType = 1;
        bf.backgroundColor = 0x0000FF; // COLORREF red
        doc.docInfo.borderFills.add(bf);
        SectionDefControl def = new SectionDefControl();
        def.firstPageOnly = 16;
        doc.sections.get(0).sectionDef = def;
        doc.sections.get(0).pageBorder.borderFillId = 1;
        doc.sections.get(0).pageBorder.fillArea = 0;
        Paragraph first = new Paragraph();
        first.text = "a";
        Paragraph second = first.copy();
        second.breakType = 4; // new page
        doc.sections.get(0).paragraphs = new ArrayList<>(Arrays.asList(first, second));
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Paginator pager = new Paginator(ctx);
        ArrayList<PageLayout> pages = pager.paginate();
        check(pages.size() == 2 && (pages.get(0).hideFlags & 16) == 0 && (pages.get(1).hideFlags & 16) != 0,
                "background shown on the section's first page only");
        Bitmap one = PageRenderer.render(ctx, pages.get(0), 20, Bitmap.argb(255, 255, 255, 255));
        Bitmap two = PageRenderer.render(ctx, pages.get(1), 20, Bitmap.argb(255, 255, 255, 255));
        // [한글] 종이 모서리(본문·테두리 바깥)까지 채워진다.
        check((one.get(1, 1) & 0xFFFFFF) == 0xFF0000 && (two.get(1, 1) & 0xFFFFFF) == 0xFFFFFF,
                "background fills the paper corner on the first page only");
    }

    private static void testNestedTableHeaderRepeats() {
        // [한글] 칸 속 표가 제목 행 반복을 켜 두었고 조각 경계가 그 표를 가로지르면, 이어지는 조각 맨 위에
        // 그 표의 제목 행을 다시 그린다 (한컴 2024).
        TableControl inner = new TableControl();
        inner.rows = 10;
        inner.cols = 1;
        inner.pageBreak = 2;
        inner.repeatHeader = true;
        inner.placement.attr = (2L << 3) | (1L << 21); // 문단 기준, 위아래 배치
        inner.placement.width = 30000;
        inner.placement.height = 30000;
        for (int r = 0; r < 10; r++) {
            TableCell c = new TableCell();
            c.row = r;
            c.width = 30000;
            c.height = 3000;
            c.header = r == 0;
            inner.cells.add(c);
        }
        Paragraph host = new Paragraph();
        host.text = Str.repeat(Document.OBJECT_CHAR, 1) + "x";
        host.controls.add(inner);
        LineSeg s = new LineSeg();
        s.lineHeight = 1000;
        s.textHeight = 1000;
        s.segmentWidth = 30000;
        host.lineSegs.add(s);
        TableControl outer = new TableControl();
        outer.rows = 1;
        outer.cols = 1;
        outer.pageBreak = 2;
        outer.placement.attr = (2L << 3) | (1L << 21);
        outer.placement.width = 30000;
        outer.placement.height = 32000;
        TableCell cell = new TableCell();
        cell.width = 30000;
        cell.height = 32000;
        cell.listIndex = 0;
        outer.cells = new ArrayList<>(Arrays.asList(cell));
        outer.lists.add(new ArrayList<>(Arrays.asList(host)));
        Document doc = new Document();
        RenderContext ctx = new RenderContext(doc, new FontManager());
        TableRenderer.NestedHeader at = TableRenderer.nestedHeader(ctx, outer, 15000);
        check(at.titles.size() == 1 && at.titles.get(0).table == inner && Math.abs(at.height - 3000) < 1,
                "a nested table repeats its title rows");
        // [한글] 나란한 두 칸에 반복 표가 하나씩 있으면 둘 다 반복한다.
        TableControl pair = new TableControl();
        pair.rows = 1;
        pair.cols = 2;
        pair.pageBreak = 2;
        pair.placement.attr = outer.placement.attr;
        pair.placement.width = 60000;
        pair.placement.height = 32000;
        TableCell second = new TableCell();
        second.col = 1;
        second.width = 30000;
        second.height = 32000;
        second.listIndex = 1;
        pair.cells = new ArrayList<>(Arrays.asList(cell, second));
        pair.lists.add(new ArrayList<>(Arrays.asList(host)));
        pair.lists.add(new ArrayList<>(Arrays.asList(host)));
        TableRenderer.NestedHeader both = TableRenderer.nestedHeader(new RenderContext(doc, new FontManager()), pair, 15000);
        check(both.titles.size() == 2, "tables in cells side by side both repeat");
        check(TableRenderer.nestedHeader(ctx, outer, 2000).height <= 0,
                "nothing repeats when the cut is inside the nested title rows");
        check(TableRenderer.nestedHeader(ctx, outer, 0).height <= 0, "the first part repeats nothing");
        inner.repeatHeader = false;
        check(TableRenderer.nestedHeader(new RenderContext(doc, new FontManager()), outer, 15000).height <= 0,
                "a nested table without repeat keeps its title rows once");
    }

    private static void testOldHciFaceUsesSubstitute() {
        // [한글] 한컴 2024에 없는 옛 HCI 글꼴은 문서가 적어 둔 대체 글꼴 너비로 영문 글자를 잰다. 공백은 바꾸지 않는다.
        Document doc = new Document();
        hwpimg.model.FaceName latin = new hwpimg.model.FaceName();
        latin.name = "HCI Poppy";
        latin.substituteName = "한컴바탕";
        latin.substituteType = 1;
        hwpimg.model.FaceName hangul = new hwpimg.model.FaceName();
        hangul.name = "휴먼명조";
        doc.docInfo.faceNames[Lang.LANG_HANGUL].add(hangul);
        doc.docInfo.faceNames[Lang.LANG_LATIN].add(latin);
        doc.docInfo.charShapes.add(new hwpimg.model.CharShape());
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        check(ctx.style(0, Lang.LANG_LATIN).metrics == HancomMetrics.find("한컴바탕"),
                "an old HCI face uses the substitute's widths");
        check(ctx.styleFor(0, 0x20).metrics == HancomMetrics.find("HCI Poppy"),
                "a space keeps the old HCI face's width");
        latin.substituteName = "";
        check(new RenderContext(doc, fonts).style(0, Lang.LANG_LATIN).metrics == HancomMetrics.find("HCI Poppy"),
                "an old HCI face without a substitute stays");
        check(HancomMetrics.width(HancomMetrics.find("한양신명조"), 0xB7) == 386,
                "the old HFT faces' middle dot is 0.386 em");
        FontSet serif = fonts.resolve("바탕", false, false);
        check(FontSet.symbolLookAlike(0xF06D) == 0x274D, "Wingdings 0x6D is a shadowed white circle");
        // 작은 검은 삼각형 ▸ 는 내장 글꼴에 없어도 ▶ 글리프로 그린다
        int[] gs = new int[1], gb = new int[1];
        serif.find(0x25B8, gs);
        serif.find(0x25B6, gb);
        check(gs[0] != 0 && gs[0] == gb[0], "a small black triangle is drawn with the black triangle glyph");
        int[] g1 = new int[1];
        int[] g2 = new int[1];
        boolean same = serif.find(0x274D, g1) == serif.find(0x25CB, g2) && g1[0] == g2[0];
        check(serif.markOver(0xF06D) == (same ? 3 : 0), "a shadowed white circle drawn as a white circle gets a shadow");
    }

    private static void testParaRelativeObjectUsesParaMargins() {
        // [한글] 문단 기준(가로) 개체는 문단의 왼쪽·오른쪽 여백 안쪽에서 잰다 (C++ 시험과 같음).
        Document doc = new Document();
        ParaShape ps = new ParaShape();
        ps.leftMargin = 2331;
        ps.rightMargin = 1000;
        doc.docInfo.paraShapes.add(ps);
        PictureControl left = new PictureControl();
        left.placement.attr = (2L << 3) | (3L << 8) | (1L << 21); // 문단 기준, 왼쪽, 위아래 배치
        left.placement.width = 10000;
        left.placement.height = 2000;
        PictureControl right = new PictureControl();
        right.placement.attr = (2L << 3) | (3L << 8) | (2L << 10) | (1L << 21); // 문단 기준, 오른쪽
        right.placement.width = 10000;
        right.placement.height = 2000;
        Paragraph para = new Paragraph();
        para.text = Str.repeat(Document.OBJECT_CHAR, 2);
        para.controls.add(left);
        para.controls.add(right);
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 40000;
        para.lineSegs.add(seg);
        RenderContext ctx = new RenderContext(doc, new FontManager());
        ArrayList<ParagraphRenderer.FloatSpot> spots = ParagraphRenderer.floatSpots(ctx, para, 0, 1000, 40000, 0);
        double lx = -1;
        double rx = -1;
        for (ParagraphRenderer.FloatSpot sp : spots) {
            if (sp.control == left) lx = sp.x;
            else rx = sp.x;
        }
        check(spots.size() == 2 && Math.abs(lx - 3331) < 1, "a paragraph-placed object starts after the paragraph's left margin");
        check(Math.abs(rx - (1000 + 40000 - 1000 - 10000)) < 1, "a right-aligned paragraph-placed object ends at the paragraph's right margin");
    }

    private static void testCellObjectsStayBelowCellTop() {
        // [한글] 칸 맨 앞 문단의 위로 비켜 놓은 그림은 칸 위 끝보다 위로 나가지 않는다 (한컴 2024 표지).
        Document doc = new Document();
        ParaShape ps = new ParaShape();
        ps.spacingBefore = 200;
        doc.docInfo.paraShapes.add(ps);
        PictureControl logo = new PictureControl();
        logo.placement.attr = (2L << 3) | (1L << 21); // 문단 기준, 위아래 배치
        logo.placement.vertOffset = -1559;
        logo.placement.width = 12600;
        logo.placement.height = 3240;
        PictureControl back = new PictureControl();
        back.placement.attr = (2L << 3) | (2L << 21); // 문단 기준, 글 뒤로
        back.placement.vertOffset = -1774;
        back.placement.width = 40000;
        back.placement.height = 19794;
        Paragraph first = new Paragraph();
        first.text = Str.repeat(Document.OBJECT_CHAR, 2) + "x";
        first.controls.add(back);
        first.controls.add(logo);
        LineSeg seg = new LineSeg();
        seg.vertPos = 3240;
        seg.lineHeight = 1100;
        seg.textHeight = 1100;
        seg.segmentWidth = 40000;
        first.lineSegs.add(seg);
        ArrayList<Paragraph> list = new ArrayList<>(Arrays.asList(first));
        RenderContext ctx = new RenderContext(doc, new FontManager());
        ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, 40000, null);
        DoubleList anchors = ParagraphRenderer.floatTops(ctx, list, 40000, tops);
        check(anchors.size() == 1 && Math.abs(anchors.get(0)) < 1,
                "a first paragraph pushed below raised objects starts at the top");
        ArrayList<ParagraphRenderer.FloatSpot> spots = ParagraphRenderer.floatSpots(ctx, first, anchors.get(0), 0, 40000, 0);
        boolean below = spots.size() == 2;
        for (ParagraphRenderer.FloatSpot sp : spots) below = below && sp.y >= -0.5 && sp.y < 1;
        check(below, "objects of a cell do not go above the cell's top");
        check(Math.abs(ParagraphRenderer.layeredExtent(ctx, list, 40000, true) - 19794) < 1,
                "a cell measures objects from its top");
    }

    private static void testCellKeepsHeightForPictureBehindText() {
        // [한글] 쪽 경계에서 나뉘는 표(pageBreak 2)의 긴 행은 내용 높이로 줄이지만, 칸 속 글 뒤 그림이 닿는
        // 높이는 필요한 높이로 친다 (한컴 2024).
        TableControl table = new TableControl();
        table.rows = 2;
        table.cols = 1;
        table.pageBreak = 2;
        table.placement.attr = (2L << 3) | (1L << 21); // 문단 기준, 위아래 배치
        table.placement.width = 40000;
        table.placement.height = 22000;
        ArrayList<Paragraph> cover = new ArrayList<>();
        for (int k = 0; k < 12; k++) { // 12000 높이의 글 (줄이기 규칙의 대상)
            Paragraph p = new Paragraph();
            p.text = "x";
            LineSeg s = new LineSeg();
            s.lineHeight = 1000;
            s.textHeight = 1000;
            s.segmentWidth = 40000;
            s.vertPos = k * 1000;
            p.lineSegs.add(s);
            cover.add(p);
        }
        PictureControl pic = new PictureControl();
        pic.placement.attr = (2L << 3) | (2L << 21) | (1L << 13); // 문단 기준, 글 뒤로
        pic.placement.width = 40000;
        pic.placement.height = 20000;
        cover.get(0).text = Str.repeat(Document.OBJECT_CHAR, 1) + "x";
        cover.get(0).controls.add(pic);
        TableCell top = new TableCell();
        top.row = 0;
        top.width = 40000;
        top.height = 282;
        top.listIndex = 0;
        top.padding[2] = 141;
        top.padding[3] = 141;
        TableCell band = new TableCell();
        band.row = 1;
        band.width = 40000;
        band.height = 1765;
        band.listIndex = 1;
        table.cells = new ArrayList<>(Arrays.asList(top, band));
        Paragraph empty = new Paragraph();
        empty.text = "y";
        LineSeg s = new LineSeg();
        s.lineHeight = 1000;
        s.textHeight = 1000;
        s.segmentWidth = 40000;
        empty.lineSegs.add(s);
        table.lists.add(cover);
        table.lists.add(new ArrayList<>(Arrays.asList(empty)));
        Document doc = new Document();
        RenderContext ctx = new RenderContext(doc, new FontManager());
        TableGeometry g = TableRenderer.geometry(ctx, table);
        check(g.rowY.size() == 3 && g.rowY.get(1) >= 20000 + 282 - 1, "a cell keeps the height of the picture behind its text");
        // [한글] 쪽 영역 안으로 제한하지 않은 그림이 넘쳐도 칸은 저장 높이를 지킨다 (표가 아래로 밀리지 않음).
        // A cell keeps its stored height under a picture that is not restricted to the page body.
        pic.placement.attr &= ~(1L << 13);
        table.cells.get(0).height = 15000;
        TableGeometry g2 = TableRenderer.geometry(new RenderContext(doc, new FontManager()), table);
        check(g2.rowY.size() == 3 && Math.abs(g2.rowY.get(1) - 15000) < 1,
                "a stored cell height is not grown for a layered picture");
    }

    private static void testTextBelowGrownTable() {
        // A table placed above and below text comes out taller than the stored layout had it;
        // the next paragraph moves below it instead of overlapping it.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        Section sec = doc.sections.get(0);
        TableControl table = new TableControl();
        table.placement.attr = (2 << 3) | (1L << 21); // relative to the paragraph, top and bottom
        table.placement.width = 10000;
        table.placement.height = 2000;
        table.rows = 1;
        table.cols = 1;
        TableCell cell = new TableCell();
        cell.width = 10000;
        cell.height = 20000; // the row is taller than the stored object height
        table.cells.add(cell);
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.lineSpacing = 600;
        seg.segmentWidth = 10000;
        Paragraph anchor = new Paragraph();
        anchor.text = Str.repeat(Document.OBJECT_CHAR, 1);
        anchor.controls.add(table);
        anchor.lineSegs.add(seg.copy());
        Paragraph after = new Paragraph();
        after.text = "after";
        seg.vertPos = 3000; // stored just below the stored table height
        after.lineSegs.add(seg);
        sec.paragraphs = new ArrayList<>(Arrays.asList(anchor, after));
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Paginator pager = new Paginator(ctx);
        ArrayList<PageLayout> pages = pager.paginate();
        boolean ok = !pages.isEmpty() && pages.get(0).lines.size() == 2 && pages.get(0).blocks.size() == 1;
        if (ok) {
            double tableBottom = pages.get(0).blocks.get(0).y + 20000;
            ok = pages.get(0).lines.get(1).y >= tableBottom - 1;
        }
        check(ok, "text after a grown table goes below it");
    }

    private static void testSplitListPositions() {
        // A cell list whose stored positions start again at 0 where the authoring program split it
        // across pages runs on after the previous line.
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        ArrayList<Paragraph> list = Lists.filled(3, Paragraph::new);
        int[] vps = {0, 1300, 0};
        for (int i = 0; i < 3; i++) {
            LineSeg seg = new LineSeg();
            seg.vertPos = vps[i];
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.lineSpacing = 300;
            list.get(i).text = "x";
            list.get(i).lineSegs.add(seg);
        }
        ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, 10000, null);
        check(tops.size() == 3 && tops.get(2).size() == 1 && Math.abs(tops.get(2).get(0) - 2600) < 0.5,
                "split list positions run on");
        check(Math.abs(ParagraphRenderer.listHeight(ctx, list, 10000) - 3600) < 0.5, "split list height");
    }

    private static void testNestedTableCutAtRows() {
        // 여러 쪽에 걸친 칸 안의 한 쪽보다 긴 표는 글만 있는 행의 위 경계에서 잘린다 (행 가운데를
        // 가로지르지 않는다). A table taller than a page inside a page-spanning cell is cut at the top
        // of the text row crossing the page end.
        TableControl inner = new TableControl();
        inner.rows = 40;
        inner.cols = 1;
        inner.placement.attr = (2L << 3) | (1L << 21); // 문단 기준, 위아래 배치
        inner.placement.width = 3000;
        inner.placement.height = 40000;
        for (int r = 0; r < 40; r++) {
            TableCell cell = new TableCell();
            cell.row = r;
            cell.width = 3000;
            cell.height = 1000;
            inner.cells.add(cell);
        }
        Paragraph host = new Paragraph();
        host.text = Str.repeat(Document.OBJECT_CHAR, 1);
        host.controls.add(inner);
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 4000;
        seg.vertPos = 1600;
        host.lineSegs.add(seg.copy());
        // 칸 맨 위의 개체는 자르는 위치 계산에서 빠지므로 앞에 글 한 줄을 둔다.
        Paragraph lead = new Paragraph();
        lead.text = "x";
        seg.vertPos = 0;
        lead.lineSegs.add(seg);
        TableControl outer = new TableControl();
        outer.rows = 1;
        outer.cols = 1;
        outer.pageBreak = 2;
        outer.placement.width = 5000;
        outer.placement.height = 45000;
        TableCell big = new TableCell();
        big.width = 5000;
        big.height = 45000;
        big.listIndex = 0;
        outer.cells = new ArrayList<>(Arrays.asList(big));
        outer.lists.add(new ArrayList<>(Arrays.asList(lead, host)));
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        double a = TableRenderer.cut(ctx, outer, 0, 10500, 20000);
        double b = TableRenderer.cut(ctx, outer, 0, 10530, 20000);
        check(Math.abs(a - b) < 0.5 && a < 10500 - 0.5, "table in a page-spanning cell is cut at its row boundary");
    }

    private static TableControl rowsTable(int... heights) {
        TableControl t = new TableControl();
        t.rows = heights.length;
        t.cols = 1;
        t.pageBreak = 2;
        t.placement.width = 5000;
        Arrays.fill(t.padding, 141);
        int total = 0;
        for (int r = 0; r < heights.length; r++) {
            TableCell c = new TableCell();
            c.row = r;
            c.width = 5000;
            c.height = heights[r];
            c.listIndex = r;
            t.cells.add(c);
            Paragraph p = new Paragraph();
            p.text = "x";
            LineSeg seg = new LineSeg();
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.segmentWidth = 4000;
            p.lineSegs.add(seg);
            t.lists.add(new ArrayList<>(Arrays.asList(p)));
            total += heights[r];
        }
        t.placement.height = total;
        return t;
    }

    private static void testNestedInlineTableGrowsCell() {
        // [한글] 칸 안 문단의 마지막 줄에 글자처럼 취급한 표가 있고 그 표가 저장된 줄 높이보다 크면
        // (저장 뒤 커진 경우) 칸의 내용 높이에 그만큼 더해 바깥 행을 키운다. 그러지 않으면 안쪽 표가
        // 한 행 높이로 잘려 나머지 행이 보이지 않는다.
        // A table placed like a character in the last line of a cell, taller than its stored line,
        // makes the cell content (and so the outer row) as tall as it is.
        Document doc = new Document();
        doc.sections.add(new Section());
        TableControl inner = new TableControl();
        inner.rows = 8;
        inner.cols = 1;
        inner.placement.attr = 1;  // 글자처럼 취급
        inner.placement.width = 8000;
        inner.placement.height = 1000;
        for (int r = 0; r < 8; r++) {
            TableCell cell = new TableCell();
            cell.row = r; cell.width = 8000; cell.height = 1000;
            inner.cells.add(cell);
        }
        Paragraph p = new Paragraph();
        p.text = Str.repeat(Document.OBJECT_CHAR, 1);
        p.controls.add(inner);
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000;  // 한 행 높이로 저장된 줄
        seg.textHeight = 1000;
        seg.segmentWidth = 9000;
        p.lineSegs.add(seg.copy());
        TableControl outer = new TableControl();
        outer.rows = 1;
        outer.cols = 1;
        outer.placement.width = 10000;
        outer.placement.height = 1000;
        TableCell oc = new TableCell();
        oc.width = 10000;
        oc.height = 1000;
        oc.listIndex = 0;
        outer.cells.add(oc);
        outer.lists.add(new ArrayList<>(Arrays.asList(p)));
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        double h = TableRenderer.geometry(ctx, outer).rowY.back();
        check(h >= 8000 - 1, "a nested table placed like a character grows its cell past the stored line");
    }

    private static void testCellFloatingTableGrowsRow() {
        // [한글] 칸 안 문단에 위아래 배치(문단 기준)로 놓인 표가 저장된 칸 높이보다 아래까지 닿고, 바깥 표의
        // 저장 높이가 행들의 합보다 크면(표를 놓은 뒤 저장된 높이) 그 범위 안에서 행을 키운다. 그림과 같은 규칙.
        // 그러지 않으면 안쪽 표가 칸 밖으로 잘려 첫 행만 보인다.
        // A table placed above and below text in a cell, reaching below the stored cell height, grows
        // the row within the outer table's stored height, as a picture does.
        Document doc = new Document();
        doc.sections.add(new Section());
        TableControl inner = new TableControl();
        inner.rows = 4;
        inner.cols = 1;
        inner.placement.attr = (2L << 3) | (1L << 21) | (1L << 13);  // 문단 기준, 위아래 배치
        inner.placement.width = 8000;
        inner.placement.height = 4000;
        for (int r = 0; r < 4; r++) {
            TableCell cell = new TableCell();
            cell.row = r; cell.width = 8000; cell.height = 1000;
            inner.cells.add(cell);
        }
        Paragraph p = new Paragraph();
        p.text = Str.repeat(Document.OBJECT_CHAR, 1);
        p.controls.add(inner);
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 0;
        p.lineSegs.add(seg.copy());
        TableControl outer = new TableControl();
        outer.rows = 1;
        outer.cols = 1;
        outer.placement.width = 10000;
        outer.placement.height = 6000;  // 행 합(1000)보다 큰 저장 높이
        TableCell oc = new TableCell();
        oc.width = 10000;
        oc.height = 1000;
        oc.listIndex = 0;
        outer.cells.add(oc);
        outer.lists.add(new ArrayList<>(Arrays.asList(p)));
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        double h = TableRenderer.geometry(ctx, outer).rowY.back();
        check(h >= 4000 - 1 && h <= 6000 + 1, "a floating table in a cell grows its row within the table height");
    }

    private static void testEmptyRowLeavesPictureSlack() {
        // [한글] 높이를 저장하지 않은 행(칸 높이 0)이 있는 표에서도, 칸 안의 위아래 배치 표가 먼저 표의 남는
        // 높이를 쓰고 빈 행은 그 나머지만 받는다. 그렇지 않으면 빈 행이 남는 높이를 다 가져가 안쪽 표가
        // 잘리고 표 전체가 아래로 밀린다.
        // A row that stores no height takes only what a floating table in another row leaves.
        Document doc = new Document();
        doc.sections.add(new Section());
        TableControl inner = new TableControl();
        inner.rows = 4;
        inner.cols = 1;
        inner.placement.attr = (2L << 3) | (1L << 21) | (1L << 13);  // 문단 기준, 위아래 배치
        inner.placement.width = 8000;
        inner.placement.height = 4000;
        for (int r = 0; r < 4; r++) {
            TableCell cell = new TableCell();
            cell.row = r; cell.width = 8000; cell.height = 1000;
            inner.cells.add(cell);
        }
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        Paragraph p = new Paragraph();
        p.text = Str.repeat(Document.OBJECT_CHAR, 1);
        p.controls.add(inner);
        p.lineSegs.add(seg.copy());
        Paragraph empty = new Paragraph();
        empty.lineSegs.add(seg.copy());
        TableControl outer = new TableControl();
        outer.rows = 2;
        outer.cols = 1;
        outer.placement.width = 10000;
        outer.placement.height = 6000;
        TableCell top = new TableCell();  // 높이 0 (저장 안 함)
        top.row = 0; top.width = 10000; top.height = 0; top.listIndex = 0;
        TableCell body = new TableCell();
        body.row = 1; body.width = 10000; body.height = 1000; body.listIndex = 1;
        outer.cells.add(top);
        outer.cells.add(body);
        outer.lists.add(new ArrayList<>(Arrays.asList(empty)));
        outer.lists.add(new ArrayList<>(Arrays.asList(p)));
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        TableGeometry g = TableRenderer.geometry(ctx, outer);
        check(g.rowY.size() == 3 && g.rowY.get(1) <= 2000 + 1 && g.rowY.get(2) - g.rowY.get(1) >= 4000 - 1,
              "an empty row leaves the table height to a floating table in the next row");
    }

    private static void testSquareObjectAnchorsAtParagraphTop() {
        // [한글] 폭이 넓어 옆에 글이 못 오는 어울림 개체는 저장된 배치가 문단의 첫 줄을 그 아래로 내린다.
        // 개체는 첫 줄이 아니라 문단이 시작한 곳(앞 문단 끝)에 놓인다. 그렇지 않으면 개체가 아래 문단 위에 겹친다.
        // A square-wrapped object too wide for text beside it sits where its paragraph starts, above
        // the first line the stored layout moved below it.
        Document doc = new Document();
        doc.sections.add(new Section());
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 10000;
        Paragraph first = new Paragraph();
        first.text = "x";
        first.lineSegs.add(seg.copy());
        TableControl table = new TableControl();
        table.rows = 1;
        table.cols = 1;
        table.placement.attr = (2L << 3);  // 문단 기준, 어울림(0)
        table.placement.width = 10000;
        table.placement.height = 3000;
        TableCell cell = new TableCell();
        cell.width = 10000; cell.height = 3000;
        table.cells.add(cell);
        Paragraph second = new Paragraph();
        second.text = Str.repeat(Document.OBJECT_CHAR, 1) + "y";
        second.controls.add(table);
        seg.vertPos = 1000 + 3000;  // 첫 줄은 개체 아래
        second.lineSegs.add(seg.copy());
        ArrayList<Paragraph> paras = new ArrayList<>(Arrays.asList(first, second));
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, paras, 10000, null);
        DoubleList anchors = ParagraphRenderer.floatTops(ctx, paras, 10000, tops);
        check(anchors.size() == 2 && Math.abs(anchors.get(1) - 1000) < 1, "a wide square-wrapped object sits at its paragraph's top");
    }

    private static void testNarrowRowDoesNotShrinkLastColumn() {
        // [한글] 표보다 좁게 저장된 행이 있어도 표 전체 폭에 걸친 칸이 끝 열 경계를 정한다 (마지막 열이
        // 좁아져 글이 잘리지 않게).
        // A row stored narrower than the table does not set the last column boundary.
        TableControl t = new TableControl();
        t.rows = 3;
        t.cols = 3;
        t.placement.width = 30000;
        t.placement.height = 3000;
        // 행, 열, 열 수, 폭. 둘째 줄은 좁게 저장된 행(합 25000), 마지막은 표 전체 폭.
        int[][] spec = {{1, 0, 1, 10000}, {1, 1, 2, 15000}, {2, 0, 2, 20000}, {2, 2, 1, 10000}, {0, 0, 3, 30000}};
        for (int[] v : spec) {
            TableCell c = new TableCell();
            c.row = v[0]; c.col = v[1]; c.colSpan = v[2]; c.width = v[3]; c.height = 1000;
            t.cells.add(c);
        }
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        TableGeometry g = TableRenderer.geometry(ctx, t);
        check(g.colX.size() == 4 && Math.abs(g.colX.back() - 30000) < 0.5 && Math.abs(g.colX.get(2) - 20000) < 0.5,
              "a narrower row does not shrink the table's last column");
    }

    private static void testEmphasisMarkStyle() {
        // [한글] 글자 모양의 강조점 비트(21-24)는 글자 스타일의 강조점 종류가 된다.
        Document doc = new Document();
        CharShape cs = new CharShape();
        cs.attr = 2L << 21; // 위 고리
        doc.docInfo.charShapes.add(cs);
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        check(ctx.style(0, Lang.LANG_HANGUL).emphasis == 2, "emphasis mark bits reach the character style");
    }

    private static void testSvgPicture() {
        // [한글] SVG 그림: viewBox 를 상자에 맞추고 rect, path(원호 포함), 그룹 변환·불투명도를 그린다.
        String text = "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 100 100'>"
                + "<rect x='0' y='0' width='50' height='100' fill='#FF0000'/>"
                + "<g transform='translate(50,0)' style='fill:#0000ff'>"
                + "<path d='M25 25a25 25 0 1 0 0.01 0z'/></g></svg>";
        ByteList data = new ByteList();
        for (byte b : text.getBytes(java.nio.charset.StandardCharsets.UTF_8)) data.add(b);
        check(SvgPlayer.isSvg(data), "SVG data recognised");
        ByteList png = new ByteList();
        png.add((byte) 0x89);
        png.add((byte) 'P');
        png.add((byte) 'N');
        png.add((byte) 'G');
        check(!SvgPlayer.isSvg(png), "PNG data is not SVG");
        FontManager fonts = new FontManager();
        Bitmap bmp = new Bitmap(100, 100, Bitmap.argb(255, 255, 255, 255));
        Device dev = new Device(bmp, fonts.glyphCache(), 72);
        SvgPlayer.play(dev, data, 0, 0, 10000, 10000);
        int left = bmp.get(20, 50);
        int circle = bmp.get(75, 50);
        int corner = bmp.get(98, 2);
        check(((left >> 16) & 0xFF) > 200 && (left & 0xFF) < 50, "SVG rect filled");
        check((circle & 0xFF) > 200 && ((circle >> 16) & 0xFF) < 50, "SVG arc path filled with the group's colour");
        check(corner == Bitmap.argb(255, 255, 255, 255), "nothing drawn outside the SVG shapes");
    }

    private static void testTrackChangeRanges() {
        // [한글] 변경 추적 범위: 글자 위치마다 넣음(1)·지움(2)·없음(0).
        Paragraph p = new Paragraph();
        p.text = "ABCD";
        p.trackChanges.add(new Paragraph.TrackChange(0, 2, 2));
        p.trackChanges.add(new Paragraph.TrackChange(2, 3, 1));
        Paragraph c = p.copy();
        check(c.trackChangeAt(0) == 2 && c.trackChangeAt(1) == 2 && c.trackChangeAt(2) == 1 && c.trackChangeAt(3) == 0,
                "tracked change ranges by character");
    }

    private static void testVideoPlayMark() {
        // [한글] 동영상 미리보기 위 재생 표시: 가운데 흰 삼각형, 고리 안쪽은 비어 있다.
        FontManager fonts = new FontManager();
        Bitmap bmp = new Bitmap(100, 100, Bitmap.argb(255, 0, 0, 0));
        Device dev = new Device(bmp, fonts.glyphCache(), 72);
        ObjectRenderer.drawPlayMark(dev, 0, 0, 10000, 10000);
        int middle = bmp.get(50, 50);
        int inside = bmp.get(50, 32);
        check((middle & 0xFF) > 200 && (inside & 0xFF) < 60, "a video gets a play mark over its preview");
    }

    private static void testFixedWidthSpaceIsQuarterEm() {
        // [한글] 고정폭 빈칸(U+2007)은 글꼴과 관계없이 글자 크기의 1/4 폭이다 (한컴 2024).
        // A fixed-width space is a quarter of the font size wide.
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        CharStyle st = ctx.style(0, Lang.LANG_LATIN);
        double w = LineLayout.advance(st, 0x2007, 1000);
        check(Math.abs(w - 248) < 0.5, "a fixed-width space is a quarter of the font size wide, cut down to 4 HWPUNIT");
    }

    private static void testSpaceAndLetterSpacingWidths() {
        // [한글] '글꼴에 어울리는 빈칸'을 끈 글자의 빈칸은 글자 크기의 절반이고, 켜면 글꼴의 빈칸 폭이다.
        // 자간은 글자 크기가 아니라 그 글자 폭에 대한 비율이다 (한컴 2024, C++ 시험과 같음).
        Document doc = new Document();
        FaceName face = new FaceName();
        face.name = "\ub9d1\uc740 \uace0\ub515"; // 맑은 고딕 (빈칸 0.351 em)
        for (int l = 0; l < Lang.LANG_COUNT; l++) {
            doc.docInfo.faceNames[l].add(face);
        }
        CharShape plain = new CharShape();
        CharShape fontSpace = new CharShape();
        fontSpace.attr = 1L << 25;
        CharShape tight = new CharShape();
        for (int l = 0; l < Lang.LANG_COUNT; l++) {
            tight.spacings[l] = -10;
        }
        doc.docInfo.charShapes.add(plain);
        doc.docInfo.charShapes.add(fontSpace);
        doc.docInfo.charShapes.add(tight);
        RenderContext ctx = new RenderContext(doc, new FontManager());
        int malgun = HancomMetrics.find(face.name);
        check(HancomMetrics.width(malgun, ' ') == 351, "Malgun Gothic's own space is 0.351 em");
        check(Math.abs(LineLayout.charWidth(ctx.styleFor(0, ' '), ' ') - 500) < 0.5,
                "a space is half an em without use-font-space");
        check(Math.abs(LineLayout.charWidth(ctx.styleFor(1, ' '), ' ') - 352) < 0.5,
                "use-font-space keeps the font's space");
        double digit = HancomMetrics.width(malgun, '0');
        check(Math.abs(LineLayout.charWidth(ctx.styleFor(2, '0'), '0') - digit * 0.9) <= 4,
                "letter spacing is a share of the glyph's width");
        check(Math.abs(LineLayout.charWidth(ctx.styleFor(2, 0xAC00), 0xAC00) - 900) < 0.5,
                "letter spacing on a full-width glyph");
    }

    private static void testClosingMarkStaysOnForcedBreak() {
        // [한글] 나눌 자리가 없는 낱말을 글자 단위로 자를 때 닫는 괄호는 다음 줄 맨 앞으로 넘기지 않는다.
        Document doc = new Document();
        doc.docInfo.charShapes.add(new CharShape());
        doc.docInfo.paraShapes.add(new ParaShape());
        RenderContext ctx = new RenderContext(doc, new FontManager());
        Paragraph para = new Paragraph();
        para.text = "(10:00~13:00)";
        double total = 0;
        for (int i = 0; i < para.text.length(); i++) {
            char c = para.text.charAt(i);
            total += LineLayout.charWidth(ctx.styleFor(0, c), c);
        }
        double close = LineLayout.charWidth(ctx.styleFor(0, ')'), ')');
        ArrayList<LineSeg> segs = LineBreaker.breakLines(ctx, para, total - close / 2);
        check(segs.size() == 1, "a closing mark stays on the line it would overflow");
        segs = LineBreaker.breakLines(ctx, para, total / 2);
        check(segs.size() >= 2 && para.text.charAt(segs.get(1).textStart) != ')',
                "a narrow line still breaks inside the word");
    }

    private static TableControl oneRowInlineTable(boolean stored) {
        TableControl table = new TableControl();
        table.rows = 1;
        table.cols = 1;
        table.placement.attr = 1; // 글자처럼 취급
        table.placement.width = 10000;
        table.placement.height = 10000;
        Paragraph p = new Paragraph();
        p.text = "x";
        if (stored) {
            LineSeg seg = new LineSeg();
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.segmentWidth = 9000;
            p.lineSegs.add(seg);
        }
        TableCell cell = new TableCell();
        cell.width = 10000;
        cell.height = 282;
        cell.listIndex = 0;
        table.cells.add(cell);
        table.lists.add(new ArrayList<>(Arrays.asList(p)));
        return table;
    }

    private static void testOneRowTableWithoutStoredLines() {
        // [한글] 글자처럼 놓인 한 행 표는 칸에 저장된 줄 배치가 있을 때만 표의 저장 높이를 따른다 (C++ 시험과 같음).
        Document doc = new Document();
        doc.sections.add(new Section());
        doc.docInfo.charShapes.add(new CharShape());
        doc.docInfo.paraShapes.add(new ParaShape());
        RenderContext ctx = new RenderContext(doc, new FontManager());
        check(Math.abs(TableRenderer.geometry(ctx, oneRowInlineTable(true)).rowY.back() - 10000) < 1,
                "a one-row inline table with stored lines takes the table's height");
        check(TableRenderer.geometry(ctx, oneRowInlineTable(false)).rowY.back() < 5000,
                "without stored lines the row follows its content");
    }

    private static void testDiscardedLinesKeepBreaks() {
        // [한글] 세로 위치가 낡아 버린 저장 줄 정보라도 줄 너비가 같으면 줄을 나눈 자리는 그대로 쓴다 (C++ 시험과 같음).
        Document doc = new Document();
        doc.docInfo.charShapes.add(new CharShape());
        doc.docInfo.paraShapes.add(new ParaShape());
        RenderContext ctx = new RenderContext(doc, new FontManager());
        Paragraph para = new Paragraph();
        para.text = "abcde fghij";
        for (int start : new int[] {0, 6}) {
            LineSeg seg = new LineSeg();
            seg.textStart = start;
            seg.vertPos = start == 0 ? 50000 : 51600; // 낡은 세로 위치
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.lineSpacing = 600;
            seg.segmentWidth = 40000;
            para.lineSegs.add(seg);
        }
        ctx.discardStoredLines(para);
        ArrayList<LineSeg> segs = ctx.lineSegs(para, 40000);
        check(segs.size() == 2 && segs.get(1).textStart == 6, "discarded stored lines keep their breaks");
        check(!segs.isEmpty() && segs.get(0).vertPos < 1000, "discarded stored lines get new positions");
    }

    private static void testDanglingStoredLineRelaid() {
        // [한글] 저장된 줄 가운데 글이 끝난 자리에서 시작하는 빈 줄이 있으면 줄을 다시 나눈다 (C++ 시험과 같음).
        // A stored line left past the end of the text makes the paragraph break again.
        Document doc = new Document();
        doc.docInfo.charShapes.add(new CharShape());
        doc.docInfo.paraShapes.add(new ParaShape());
        RenderContext ctx = new RenderContext(doc, new FontManager());
        Paragraph para = new Paragraph();
        para.text = "\uAC00\uB098\uB2E4\uB77C\uB9C8\uBC14\uC0AC"; // 한글 7자: 줄 너비 5500 에 다 들지 않는다
        for (int start : new int[] {0, 7}) {
            LineSeg seg = new LineSeg();
            seg.textStart = start;
            seg.vertPos = start == 0 ? 0 : 1600;
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.lineSpacing = 600;
            seg.segmentWidth = 5500;
            para.lineSegs.add(seg);
        }
        ArrayList<LineSeg> segs = ctx.lineSegs(para, 5500);
        check(segs.size() == 2 && segs.get(1).textStart > 0 && segs.get(1).textStart < 7,
                "a dangling stored line makes the paragraph break again");
    }

    private static TableControl oneCellSplitTable(int vertAlign, int borderFillId, boolean withText) {
        TableControl t = new TableControl();
        t.rows = 1;
        t.cols = 1;
        t.pageBreak = 2;
        t.placement.width = 10000;
        t.placement.height = 10000;
        TableCell c = new TableCell();
        c.width = 10000;
        c.height = 10000;
        c.listIndex = withText ? 0 : -1;
        c.vertAlign = vertAlign;
        c.borderFillId = borderFillId;
        for (int i = 0; i < 4; i++) c.padding[i] = 0;
        t.cells.add(c);
        if (withText) {
            ArrayList<Paragraph> list = new ArrayList<>();
            for (int i = 0; i < 2; i++) {
                Paragraph p = new Paragraph();
                p.text = "x";
                LineSeg seg = new LineSeg();
                seg.vertPos = i * 1600;
                seg.lineHeight = 1000;
                seg.textHeight = 1000;
                seg.segmentWidth = 9000;
                p.lineSegs.add(seg);
                list.add(p);
            }
            t.lists.add(list);
        }
        return t;
    }

    private static void testSplitCellAlignsInPart() {
        // [한글] 가운데 정렬 칸이 쪽에서 나뉘면 이 조각에 든 줄들을 조각 안에서 가운데로 놓는다 (C++ 시험과 같음).
        // A centred cell split across parts centres its lines inside each part.
        TableControl t = oneCellSplitTable(1, 0, true);
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Bitmap bmp = new Bitmap(200, 200, 0xFFFFFFFF);
        Device dev = new Device(bmp, fonts.glyphCache(), 72);
        // 앞 조각 0~5000 에 두 줄(0~2600)이 든다: 가운데로 1200 내려간다 (1px = 100).
        TableRenderer.drawSlice(ctx, dev, t, 0, 0, 0, 5000);
        int top = -1;
        for (int y = 0; y < 200 && top < 0; y++) {
            for (int x = 0; x < 100; x++) {
                if ((bmp.get(x, y) & 0xFFFFFF) != 0xFFFFFF) {
                    top = y;
                    break;
                }
            }
        }
        check(top > 10, "a centred split cell centres its lines inside the part");
    }

    private static void testRightAlignedObjectKeepsOuterMargin() {
        // [한글] 단 기준으로 오른쪽에 맞춘 개체는 오른쪽 바깥 여백만큼 안쪽에 놓인다 (C++ 시험과 같음).
        // A right-aligned object relative to the column stays its right outer margin inside.
        RenderContext ctx = new RenderContext(new Document(), new FontManager());
        ObjectPlacement pl = new ObjectPlacement();
        pl.attr = (2L << 3) | (2L << 8) | (2L << 10); // 문단 기준 세로, 단 기준 가로, 오른쪽 맞춤
        pl.width = 5000;
        pl.height = 3000;
        pl.horzOffset = 283;
        for (int i = 0; i < 4; i++) pl.outerMargin[i] = 140;
        double[] x = new double[1];
        double[] y = new double[1];
        ObjectRenderer.floatPosition(ctx, pl, 0, 1000, 40000, x, y);
        check(Math.abs(x[0] - 35577) < 0.5, "a right-aligned object keeps its right outer margin inside the column");
        pl.attr = (2L << 3) | (2L << 10); // 용지 기준 가로
        ObjectRenderer.floatPosition(ctx, pl, 0, 1000, 40000, x, y);
        check(Math.abs(x[0] - (ctx.paperWidth - 5000 - 283)) < 0.5,
                "a right-aligned object relative to the paper ignores its outer margin");
    }

    private static void testCenteredCellCountsLayeredObject() {
        // [한글] 가운데 정렬 칸은 글 앞에 놓인 문단 기준 개체가 닿는 깊이(세로 오프셋 + 높이)까지를 내용으로 보고
        // 가운데에 둔다 (C++ 시험과 같음). 글 줄 위는 약 23px, 줄 높이만 내용으로 보면 약 44px.
        // A centred cell centres its content down to the bottom of an object in front of the text.
        TableControl t = new TableControl();
        t.rows = 1;
        t.cols = 1;
        t.pageBreak = 2;
        t.placement.width = 11190;
        t.placement.height = 15300;
        TableCell c = new TableCell();
        c.width = 11190;
        c.height = 15300;
        c.listIndex = 0;
        c.vertAlign = 1;
        for (int i = 0; i < 4; i++) c.padding[i] = 140;
        t.cells.add(c);
        PictureControl pic = new PictureControl();
        pic.placement.attr = (2L << 3) | (3L << 21); // 문단 기준, 글 앞
        pic.placement.vertOffset = 450;
        pic.placement.horzOffset = 1593;
        pic.placement.width = 7748;
        pic.placement.height = 10328;
        Paragraph p = new Paragraph();
        p.text = Str.repeat(Document.OBJECT_CHAR, 1) + "x";
        p.controls.add(pic);
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 10900;
        p.lineSegs.add(seg);
        ArrayList<Paragraph> list = new ArrayList<>();
        list.add(p);
        t.lists.add(list);
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Bitmap bmp = new Bitmap(200, 200, 0xFFFFFFFF);
        Device dev = new Device(bmp, fonts.glyphCache(), 72);
        TableRenderer.drawSlice(ctx, dev, t, 0, 0, 0, 15300);
        int top = -1;
        for (int y = 0; y < 200 && top < 0; y++) {
            for (int x = 0; x < 112; x++) {
                if ((bmp.get(x, y) & 0xFFFFFF) != 0xFFFFFF) {
                    top = y;
                    break;
                }
            }
        }
        check(top > 15 && top < 33, "a centred cell centres its content down to an object in front of the text");
    }

    private static int firstInkRow(TableControl t) {
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Bitmap bmp = new Bitmap(200, 200, 0xFFFFFFFF);
        Device dev = new Device(bmp, fonts.glyphCache(), 72);
        TableRenderer.drawSlice(ctx, dev, t, 0, 0, 0, 5000);
        for (int y = 0; y < 200; y++) {
            for (int x = 0; x < 100; x++) {
                if ((bmp.get(x, y) & 0xFFFFFF) != 0xFFFFFF) return y;
            }
        }
        return -1;
    }

    private static int lastInkRow(TableControl t, double[] carry) {
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Bitmap bmp = new Bitmap(200, 200, 0xFFFFFFFF);
        Device dev = new Device(bmp, fonts.glyphCache(), 72);
        TableRenderer.drawSlice(ctx, dev, t, 0, 0, 5000, 9000, 0, carry);
        int last = -1;
        for (int y = 0; y < 200; y++) {
            for (int x = 5; x < 95; x++) {
                if ((bmp.get(x, y) & 0xFFFFFF) != 0xFFFFFF) last = y;
            }
        }
        return last;
    }

    private static void testFilledPartDrawsEndingCellWhole() {
        // [한글] 쪽 끝까지 늘려 그리는 조각(fill)에서, 조각 아래 경계에서 끝나는 가운데 정렬 칸은 늘린 높이 안에서 정렬한
        // 글을 늘린 아래 끝까지 온전히 그린다 (C++ 시험과 같음). 칸 4000 에 줄 셋, 늘린 높이 7000: 마지막 줄은
        // 4000~5000(40~50px)에 놓인다. 조각 아래(40px)에서 자르면 이 줄이 없다.
        // A cell ending at the bottom of a filled part draws its aligned text whole, down to the filled end.
        TableControl t = new TableControl();
        t.rows = 2;
        t.cols = 1;
        t.pageBreak = 2;
        t.placement.width = 10000;
        t.placement.height = 8000;
        for (int r = 0; r < 2; r++) {
            TableCell c = new TableCell();
            c.row = r; c.width = 10000; c.height = 4000; c.listIndex = r; c.vertAlign = 1;
            for (int i = 0; i < 4; i++) c.padding[i] = 0;
            t.cells.add(c);
        }
        ArrayList<Paragraph> list = new ArrayList<>();
        for (int i = 0; i < 3; i++) {
            Paragraph p = new Paragraph();
            p.text = "x";
            LineSeg seg = new LineSeg();
            seg.vertPos = i * 1000;
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.segmentWidth = 9000;
            p.lineSegs.add(seg);
            list.add(p);
        }
        t.lists.add(list);
        t.lists.add(new ArrayList<>());
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(new Document(), fonts);
        Bitmap bmp = new Bitmap(200, 200, 0xFFFFFFFF);
        Device dev = new Device(bmp, fonts.glyphCache(), 72);
        TableRenderer.drawSlice(ctx, dev, t, 0, 0, 0, 4000, 3000);
        boolean ink = false;
        for (int y = 42; y < 52; y++) {
            for (int x = 0; x < 100; x++) ink = ink || (bmp.get(x, y) & 0xFFFFFF) != 0xFFFFFF;
        }
        check(ink, "a cell ending at a filled part's bottom keeps all its lines");
    }

    private static void testNegativeHeightCellKeepsRow() {
        // [한글] 높이가 음수로 저장된 한 행짜리 칸도 내용 높이만큼 행 높이로 친다 (C++ 시험과 같음). 행 셋(1500), 첫 열은
        // 세 행에 걸친 칸(4500), 셋째 행 둘째 열 칸은 높이 -1500 에 줄 둘(내용 2300).
        // A one-row cell stored with a negative height still keeps its row tall enough for its text.
        TableControl t = new TableControl();
        t.rows = 3;
        t.cols = 3;
        t.placement.width = 9000;
        t.placement.height = 4500;
        int[][] cells = {{0, 0, 3, 4500, 1}, {0, 1, 1, 1500, 1}, {0, 2, 1, 1500, 1}, {1, 1, 1, 1500, 1}, {1, 2, 1, 1500, 1},
                {2, 1, 1, -1500, 2}, {2, 2, 1, 1500, 1}};
        for (int[] d : cells) {
            TableCell c = new TableCell();
            c.row = d[0]; c.col = d[1]; c.rowSpan = d[2]; c.width = 3000; c.height = d[3];
            c.listIndex = t.lists.size();
            for (int i = 0; i < 4; i++) c.padding[i] = 0;
            t.cells.add(c);
            Paragraph p = new Paragraph();
            p.text = d[4] == 2 ? "xy" : "x";
            for (int i = 0; i < d[4]; i++) {
                LineSeg seg = new LineSeg();
                seg.textStart = i;
                seg.vertPos = i * 1300;
                seg.lineHeight = 1000;
                seg.textHeight = 1000;
                seg.lineSpacing = 300;
                seg.segmentWidth = 3000;
                p.lineSegs.add(seg);
            }
            ArrayList<Paragraph> l = new ArrayList<>();
            l.add(p);
            t.lists.add(l);
        }
        RenderContext ctx = new RenderContext(new Document(), new FontManager());
        TableGeometry g = TableRenderer.geometry(ctx, t);
        check(g.rowY.size() == 4 && g.rowY.get(3) - g.rowY.get(2) >= 2300 - 0.5, "a negative-height cell keeps its row tall enough");
    }

    private static void testIndentWiderThanCellIsDropped() {
        // [한글] 내어쓰기가 줄 너비 이상이면 둘째 줄을 들이지 않는다 (C++ 시험과 같음). 칸 2000(20px), 내어쓰기 3000:
        // 들이면 둘째 줄(13~23px)이 칸 밖으로 나가 잘린다.
        // An indent as wide as the line is not applied, or the line sits outside the cell.
        TableControl t = new TableControl();
        t.rows = 1;
        t.cols = 1;
        t.placement.width = 2000;
        t.placement.height = 3000;
        TableCell c = new TableCell();
        c.width = 2000; c.height = 3000; c.listIndex = 0;
        for (int i = 0; i < 4; i++) c.padding[i] = 0;
        t.cells.add(c);
        Paragraph p = new Paragraph();
        p.text = "xy";
        p.paraShapeId = 0;
        for (int i = 0; i < 2; i++) {
            LineSeg seg = new LineSeg();
            seg.textStart = i;
            seg.vertPos = i * 1300;
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.lineSpacing = 300;
            seg.segmentWidth = 2000;
            p.lineSegs.add(seg);
        }
        ArrayList<Paragraph> l = new ArrayList<>();
        l.add(p);
        t.lists.add(l);
        Document doc = new Document();
        ParaShape ps = new ParaShape();
        ps.indent = -3000;
        doc.docInfo.paraShapes.add(ps);
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Bitmap bmp = new Bitmap(200, 200, 0xFFFFFFFF);
        Device dev = new Device(bmp, fonts.glyphCache(), 72);
        TableRenderer.drawSlice(ctx, dev, t, 0, 0, 0, 3000);
        boolean ink = false;
        for (int y = 14; y < 26; y++) {
            for (int x = 0; x < 20; x++) ink = ink || (bmp.get(x, y) & 0xFFFFFF) != 0xFFFFFF;
        }
        check(ink, "a line indented past the cell width is drawn inside the cell");
    }

    private static void testCharTableRowsFillTableHeight() {
        // [한글] 글자처럼 취급한 여러 행 표의 행이 표의 저장 높이까지 같은 비율로 늘어난다 (C++ 시험과 같음).
        // A multi-row character table taller than its rows: the rows grow in proportion.
        TableControl t = new TableControl();
        t.rows = 3;
        t.cols = 1;
        t.placement.attr = 1; // 글자처럼 취급
        t.placement.width = 10000;
        t.placement.height = 6000;
        for (int r = 0; r < 3; r++) {
            TableCell c = new TableCell();
            c.row = r;
            c.width = 10000;
            c.height = 282;
            c.listIndex = r;
            for (int i = 0; i < 4; i++) c.padding[i] = 141;
            t.cells.add(c);
            Paragraph p = new Paragraph();
            p.text = "x";
            LineSeg seg = new LineSeg();
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.lineSpacing = 600;
            seg.segmentWidth = 9000;
            p.lineSegs.add(seg);
            ArrayList<Paragraph> list = new ArrayList<>();
            list.add(p);
            t.lists.add(list);
        }
        RenderContext ctx = new RenderContext(new Document(), new FontManager());
        TableGeometry g = TableRenderer.geometry(ctx, t);
        check(g.rowY.size() == 4 && Math.abs(g.rowY.get(1) - 2000) < 1 && Math.abs(g.rowY.get(3) - 6000) < 1,
                "rows of a character table grow to its stored height");
    }

    private static void testRowWithNothingDrawnMovesWhole() {
        // [한글] 행 안에서 자를 때 그 행에서 시작하는 칸의 첫 줄이 하나도 안 들어가면 행 위 경계에서 자른다 (C++ 시험과 같음).
        // A row none of whose cells has its first line above the cut moves whole to the next part.
        TableControl t = new TableControl();
        t.rows = 2;
        t.cols = 2;
        t.pageBreak = 2;
        t.placement.width = 10000;
        t.placement.height = 12000;
        for (int r = 0; r < 2; r++) {
            for (int col = 0; col < 2; col++) {
                TableCell c = new TableCell();
                c.row = r;
                c.col = col;
                c.width = 5000;
                c.height = r == 0 ? 2000 : 10000;
                c.listIndex = t.lists.size();
                for (int i = 0; i < 4; i++) c.padding[i] = 0;
                t.cells.add(c);
                ArrayList<Paragraph> list = new ArrayList<>();
                int lines = r == 0 ? 1 : 3 - col;
                for (int i = 0; i < lines; i++) {
                    Paragraph p = new Paragraph();
                    p.text = "x";
                    LineSeg seg = new LineSeg();
                    seg.vertPos = r == 0 ? 0 : 200 + i * 1600;
                    seg.lineHeight = 1000;
                    seg.textHeight = 1000;
                    seg.lineSpacing = 600;
                    seg.segmentWidth = 4000;
                    p.lineSegs.add(seg);
                    list.add(p);
                }
                t.lists.add(list);
            }
        }
        RenderContext ctx = new RenderContext(new Document(), new FontManager());
        check(Math.abs(TableRenderer.cut(ctx, t, 0, 2900, 0) - 2000) < 0.5, "a row with no first line above the cut moves whole");
        check(TableRenderer.cut(ctx, t, 0, 3500, 0) > 2000.5, "a row whose first line fits is still split");
    }

    private static void testCarriedLinesFitTheirRow() {
        // [한글] 다음 조각 맨 위로 내려 그릴 줄부터 칸 내용 끝까지가 남은 행에 들어가지 않으면 다음 조각을 그만큼 위에서
        // 시작한다 (C++ 시험과 같음). 행 5000, 줄 0·1300·2600·3900: 앞 조각이 2250 에서 끝나면 1400 에서 시작한다.
        // The next part starts higher when the lines moved down to its top would not fit in their row.
        TableControl t = new TableControl();
        t.rows = 2;
        t.cols = 1;
        t.pageBreak = 2;
        t.placement.width = 10000;
        t.placement.height = 7000;
        for (int r = 0; r < 2; r++) {
            TableCell c = new TableCell();
            c.row = r; c.width = 10000; c.height = r == 0 ? 5000 : 2000; c.listIndex = r;
            for (int i = 0; i < 4; i++) c.padding[i] = 0;
            t.cells.add(c);
        }
        ArrayList<Paragraph> list = new ArrayList<>();
        for (int i = 0; i < 4; i++) {
            Paragraph p = new Paragraph();
            p.text = "x";
            LineSeg seg = new LineSeg();
            seg.vertPos = i * 1300;
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.lineSpacing = 300;
            seg.segmentWidth = 9000;
            p.lineSegs.add(seg);
            list.add(p);
        }
        t.lists.add(list);
        t.lists.add(new ArrayList<>());
        RenderContext ctx = new RenderContext(new Document(), new FontManager());
        double top = TableRenderer.carryFitTop(ctx, t, 2250, 2250, null);
        check(Math.abs(top - 1400) < 0.5, "the next part starts where the moved-down lines fit their row");
    }

    private static void testPushedLineStartsNextPart() {
        // [한글] 이어지는 조각에서 앞 조각에 걸친 줄을 맨 위로 내려 그리면 칸의 아래 줄들도 함께 밀린다. 밀려서 조각 끝
        // 아래로 나가 그려지지 않는 줄은 원래 자리로는 조각 안이라도 다음 조각 맨 위에 그린다 (C++ 시험과 같음).
        // 줄 1000, 간격 300 (0, 1300, ...): 조각 1500~5000 은 3900 줄을 5100 까지 밀어 다음 조각이 그 줄부터 그린다.
        // A line pushed below the part end by the line moved down to the part top starts the next part.
        TableControl t = new TableControl();
        t.rows = 1;
        t.cols = 1;
        t.pageBreak = 2;
        t.placement.width = 10000;
        t.placement.height = 20000;
        TableCell c = new TableCell();
        c.width = 10000; c.height = 20000; c.listIndex = 0;
        for (int i = 0; i < 4; i++) c.padding[i] = 0;
        t.cells.add(c);
        ArrayList<Paragraph> list = new ArrayList<>();
        for (int i = 0; i < 6; i++) {
            Paragraph p = new Paragraph();
            p.text = "x";
            LineSeg seg = new LineSeg();
            seg.vertPos = i * 1300;
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.lineSpacing = 300;
            seg.segmentWidth = 9000;
            p.lineSegs.add(seg);
            list.add(p);
        }
        t.lists.add(list);
        RenderContext ctx = new RenderContext(new Document(), new FontManager());
        double[] carry = TableRenderer.carriedLines(ctx, t, 1500, 5000, null);
        check(carry.length == 1 && Math.abs(carry[0] - 3900) < 0.5, "the line pushed below the part end is carried");
        // 넘겨받은 줄을 그리면 세 줄(아래 끝 약 36px), 아니면 두 줄(약 25px)만 그려진다.
        int with = lastInkRow(t, carry);
        int without = lastInkRow(t, null);
        check(with > 27 && without > 0 && without <= 27, "the next part draws the carried line at its top");
    }

    private static void testSplitCellWithNegativePaddingAligns() {
        // [한글] 칸 안 여백이 음수(−1)로 저장된 가운데 정렬 칸이 나뉘어도 한 줄짜리 내용은 조각 가운데에 놓인다
        // (C++ 시험과 같음: 조각 0~5000 에 줄 1000 이면 약 20px 아래).
        TableControl t = oneCellSplitTable(1, 0, true);
        for (int i = 0; i < 4; i++) t.cells.get(0).padding[i] = -1;
        t.lists.get(0).remove(1);
        check(firstInkRow(t) > 15, "a split centred cell with negative padding centres its line in the part");
    }

    private static void testSplitCellCentresFromContentTop() {
        // [한글] 나뉜 가운데 정렬 칸의 첫 줄이 이 조각에 있으면, 가운데로 놓을 내용은 첫 줄 앞 간격(vertPos)부터
        // 잡는다 (나뉘지 않은 칸과 같이, C++ 시험과 같음). 두 줄을 1000 내리면(줄 1000~3600) 내용 0~3600 을
        // 0~5000 가운데에 두어 첫 줄 위가 1200 에서 1700 으로 5px 내려간다 (첫 줄 위로 잡으면 그대로 1200).
        TableControl base = oneCellSplitTable(1, 0, true);
        TableControl lead = oneCellSplitTable(1, 0, true);
        for (Paragraph p : lead.lists.get(0)) p.lineSegs.get(0).vertPos += 1000;
        int a = firstInkRow(base);
        int b = firstInkRow(lead);
        check(a > 0 && b - a >= 4, "a split centred cell centres its content from the content top, leading space included");
    }

    private static void testSplitRowFillsToPageEnd() {
        // [한글] 행 안에서 나뉜 조각은 나뉜 칸을 쪽 끝(fill 만큼 아래)까지 늘려 그린다 (C++ 시험과 같음).
        // A part split inside a row draws the split cells down to the end of the page.
        Document doc = new Document();
        BorderFill bf = new BorderFill();
        bf.fillType = 1;
        bf.backgroundColor = 0x0000FF; // COLORREF red
        doc.docInfo.borderFills.add(bf);
        TableControl t = oneCellSplitTable(0, 1, false);
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Bitmap bmp = new Bitmap(200, 200, 0xFFFFFFFF);
        Device dev = new Device(bmp, fonts.glyphCache(), 72);
        // 조각은 0~5000 (50px), 쪽 끝은 그보다 2000 (20px) 아래.
        TableRenderer.drawSlice(ctx, dev, t, 0, 0, 0, 5000, 2000);
        check((bmp.get(50, 65) & 0xFFFFFF) == 0xFF0000 && (bmp.get(50, 75) & 0xFFFFFF) == 0xFFFFFF,
                "a part split inside a row fills down to the end of the page");
    }

    private static void testLineGridCentersLines() {
        // [한글] 줄 격자 구역에서 "줄 격자 사용" 문단의 줄은 격자 칸의 가운데에 놓인다 (C++ 시험과 같음).
        // 격자 1600, 줄 높이 1100 + 간격 880 = 1980 -> 칸 3200, (3200 - 1980) / 2 = 610 만큼 아래.
        LineSeg probe = new LineSeg();
        probe.lineHeight = 1100;
        probe.lineSpacing = 880;
        check(Math.abs(Paginator.gridLineOffset(probe, 1600) - 610) < 0.01, "grid offset of a 1980 pitch in a 1600 grid");
        check(Paginator.gridLineOffset(new LineSeg(), 0) == 0, "no grid, no offset");

        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        SectionDefControl def = new SectionDefControl();
        def.lineGrid = 1600;
        doc.sections.get(0).sectionDef = def;
        ParaShape plain = new ParaShape();
        ParaShape snap = new ParaShape();
        snap.attr1 = 1L << 8;
        doc.docInfo.paraShapes.add(plain);
        doc.docInfo.paraShapes.add(snap);
        int[] shapes = {1, 0};
        int[] vs = {0, 3200};
        for (int i = 0; i < 2; i++) {
            Paragraph p = new Paragraph();
            p.paraShapeId = shapes[i];
            p.text = "A";
            LineSeg seg = new LineSeg();
            seg.vertPos = vs[i];
            seg.lineHeight = 1100;
            seg.textHeight = 1100;
            seg.lineSpacing = 880;
            seg.segmentWidth = 10000;
            p.lineSegs.add(seg);
            doc.sections.get(0).paragraphs.add(p);
        }
        RenderContext ctx = new RenderContext(doc, new FontManager());
        ArrayList<PageLayout> pages = new Paginator(ctx).paginate();
        check(pages.size() == 1 && pages.get(0).lines.size() == 2, "grid doc: two lines on one page");
        if (pages.size() == 1 && pages.get(0).lines.size() == 2) {
            PageLayout pg = pages.get(0);
            check(Math.abs(pg.lines.get(0).y - pg.bodyY - 610) < 1, "grid line centred in its cell");
            check(Math.abs(pg.lines.get(1).y - pg.bodyY - 3200) < 1, "non-grid line keeps its position");
        }
    }

    private static void testSpanSplitFillsRowsAbove() {
        // [한글] 행 경계에서 끊겼어도 여러 행을 합친 칸(왼쪽)이 그 경계를 가로지르면, 경계 위 행의 칸(오른쪽 위)도
        // 쪽 끝까지 늘려 그린다 (C++ 시험과 같음).
        // A part cut on a row edge that a spanning cell crosses fills the cells above the edge too.
        Document doc = new Document();
        BorderFill bf = new BorderFill();
        bf.fillType = 1;
        bf.backgroundColor = 0x0000FF; // COLORREF red
        doc.docInfo.borderFills.add(bf);
        TableControl t = new TableControl();
        t.rows = 2;
        t.cols = 2;
        t.pageBreak = 2;
        t.placement.width = 10000;
        t.placement.height = 10000;
        TableCell span = new TableCell();
        span.col = 0; span.row = 0; span.rowSpan = 2; span.width = 5000; span.height = 10000;
        t.cells.add(span);
        for (int r = 0; r < 2; r++) {
            TableCell c = new TableCell();
            c.col = 1; c.row = r; c.width = 5000; c.height = 5000; c.borderFillId = 1;
            t.cells.add(c);
        }
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        // 늘릴 양: 끝은 본문 아래(20000)보다 1pt + 아래 바깥 여백(283) 위.
        t.placement.outerMargin[3] = 283;
        double fill = TableRenderer.partFill(ctx, t, 5000, 15000, 20000);
        check(Math.abs(fill - (20000 - 100 - 283 - 15000)) < 0.5, "a part cut on a row edge crossed by a spanning cell is filled");
        Bitmap bmp = new Bitmap(200, 200, 0xFFFFFFFF);
        Device dev = new Device(bmp, fonts.glyphCache(), 72);
        // 조각은 0~5000 (첫 행까지), 2000 (20px) 늘린다: 오른쪽 위 칸이 70px 까지 칠해진다.
        TableRenderer.drawSlice(ctx, dev, t, 0, 0, 0, 5000, 2000);
        check((bmp.get(75, 65) & 0xFFFFFF) == 0xFF0000 && (bmp.get(75, 75) & 0xFFFFFF) == 0xFFFFFF,
                "the cell ending at the cut is drawn down to the end of the page");
    }

    /** [한글] 시험용 문단 한 줄. / A one-line paragraph for the part tests. */
    private static Paragraph partTestLine(int vertPos, int height, int spacing) {
        Paragraph p = new Paragraph();
        p.text = "x";
        LineSeg seg = new LineSeg();
        seg.vertPos = vertPos;
        seg.lineHeight = height;
        seg.textHeight = height;
        seg.lineSpacing = spacing;
        seg.segmentWidth = 9000;
        p.lineSegs.add(seg);
        return p;
    }

    /** [한글] 행 높이가 heights 인 한 열짜리 셀 나눔 표. / A cell-split table of one column with these row heights. */
    private static TableControl partTestTable(int... heights) {
        TableControl t = new TableControl();
        t.rows = heights.length;
        t.cols = 1;
        t.pageBreak = 2;
        t.placement.width = 10000;
        for (int r = 0; r < t.rows; r++) {
            TableCell c = new TableCell();
            c.row = r;
            c.width = 10000;
            c.height = heights[r];
            c.listIndex = r;
            Arrays.fill(c.padding, 0);
            t.cells.add(c);
            t.placement.height += c.height;
            t.lists.add(new ArrayList<>(Arrays.asList(partTestLine(0, 1000, 300))));
        }
        return t;
    }

    /** [한글] 칸을 복사한다 (C++ 의 값 복사와 같음). / A copy of a cell. */
    private static TableCell partTestCell(TableCell from) {
        TableCell c = new TableCell();
        c.row = from.row;
        c.col = from.col;
        c.rowSpan = from.rowSpan;
        c.colSpan = from.colSpan;
        c.width = from.width;
        c.height = from.height;
        c.listIndex = from.listIndex;
        c.vertAlign = from.vertAlign;
        c.borderFillId = from.borderFillId;
        c.header = from.header;
        c.padding = from.padding.clone();
        return c;
    }

    private static void testPartEndsWithoutGapWhenNotAdjusted() {
        // [한글] 크기를 고정한 표(noAdjust)의 조각은 쪽 끝에서 1pt 를 남기지 않는다. 행 경계에서 끊긴 조각이 그 끝보다 아래로
        // 내려오면 마지막 행을 줄인다 (글이 들어갈 높이보다는 줄이지 않는다) (C++ 시험과 같음).
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(new Document(), fonts);
        TableControl t = partTestTable(10000, 30000);
        t.placement.outerMargin[3] = 141;
        check(Math.abs(TableRenderer.partFill(ctx, t, 20000, 15000, 20000) - (5000 - 100 - 141)) < 0.5, "a filled part leaves 1 pt");
        t.noAdjust = true;
        check(Math.abs(TableRenderer.partFill(ctx, t, 20000, 15000, 20000) - (5000 - 141)) < 0.5, "a noAdjust part leaves no gap");
        check(Math.abs(TableRenderer.partFill(ctx, t, 10000, 19950, 20000) + 91) < 0.5, "a row below the filled end is shortened");
        t.lists.set(0, new ArrayList<>(Arrays.asList(partTestLine(0, 9980, 0))));
        RenderContext ctx2 = new RenderContext(new Document(), fonts);
        check(Math.abs(TableRenderer.partFill(ctx2, t, 10000, 19950, 20000) + 20) < 0.5, "a row is not shortened below its text");
    }

    private static TableControl oneCellLinesTable(int spacing, int restartAt) {
        TableControl t = partTestTable(60000);
        t.cells.get(0).padding[2] = 500;
        t.cells.get(0).padding[3] = 500;
        t.lists.get(0).clear();
        int v = 0;
        for (int k = 0; k < 20; k++) {
            if (k == restartAt) v = 0;
            t.lists.get(0).add(partTestLine(v, 1000, spacing));
            v += 1000 + spacing;
        }
        return t;
    }

    private static void testOneCellTableSplitsByLines() {
        // [한글] 칸이 하나뿐인 표의 조각은 마지막 줄 아래(칸 아래 여백까지)에서 끝나고, 다음 조각은 첫 줄 위(칸 위 여백)에서
        // 시작한다. 저장된 줄의 세로 위치가 되돌아간 줄이 자르는 위치 바로 위에 있으면 그 줄부터 넘긴다 (C++ 시험과 같음).
        FontManager fonts = new FontManager();
        {
            // 줄 k 는 500 + 2000k ~ 1500 + 2000k. 줄 5(10500)가 안 들어가면 끝은 줄 4 아래 + 500, 다음은 줄 5 위 - 500.
            RenderContext ctx = new RenderContext(new Document(), fonts);
            TableControl t = oneCellLinesTable(1000, -1);
            double[] end = {11000};
            double[] next = {0};
            double[][] carry = {new double[0]};
            check(TableRenderer.oneCellPart(ctx, t, 0, end, next, carry) && Math.abs(end[0] - 10000) < 1
                    && Math.abs(next[0] - 10000) < 1 && carry[0].length == 0,
                    "a one-cell part ends below its last line");
        }
        {
            // 줄 사이(200)가 위 여백보다 좁으면 앞 줄이 다음 조각에 걸치므로 다음 조각의 첫 줄을 적어 둔다.
            RenderContext ctx = new RenderContext(new Document(), fonts);
            TableControl t = oneCellLinesTable(200, -1);
            double[] end = {7000};
            double[] next = {0};
            double[][] carry = {new double[0]};
            boolean split = TableRenderer.oneCellPart(ctx, t, 0, end, next, carry);
            check(split && Math.abs(end[0] - 6800) < 1 && Math.abs(next[0] - 6000) < 1 && carry[0].length == 1
                    && Math.abs(carry[0][0] - 6500) < 1,
                    "the next part notes its first line when the last one reaches into it");
            // 걸친 앞 줄은 이 조각에서 다시 그리지 않으므로 남은 줄이 밀리지 않고, 마지막 줄까지 표 안에 든다.
            check(Math.abs(TableRenderer.tailBottom(ctx, t, next[0], carry[0]) - (500 + 19 * 1200 + 1000 + 500)) < 1,
                    "the last part ends below its last line");
        }
        {
            RenderContext ctx = new RenderContext(new Document(), fonts);
            TableControl t = oneCellLinesTable(1000, 4);
            double[] end = {11000};
            double[] next = {0};
            double[][] carry = {new double[0]};
            check(TableRenderer.oneCellPart(ctx, t, 0, end, next, carry) && Math.abs(end[0] - 8000) < 1
                    && Math.abs(next[0] - 8000) < 1,
                    "a one-cell part ends where the stored positions start over");
        }
        {
            RenderContext ctx = new RenderContext(new Document(), fonts);
            TableControl t = partTestTable(20000, 20000);
            double[] end = {11000};
            double[] next = {0};
            double[][] carry = {new double[0]};
            check(!TableRenderer.oneCellPart(ctx, t, 0, end, next, carry) && end[0] == 11000,
                    "tables of several cells keep their cut");
        }
    }

    private static void testNestedCutFollowsHeaderAndStoredLines() {
        // [한글] 칸 속 표는 반복하는 제목 행이 다 들어가지 않으면 통째로 넘어가고, 저장된 줄 위치가 되돌아간 줄 위에서 나뉜다
        // (C++ 시험과 같음).
        FontManager fonts = new FontManager();
        {
            RenderContext ctx = new RenderContext(new Document(), fonts);
            TableControl t = partTestTable(3000, 3000, 3000);
            t.repeatHeader = true;
            t.cells.get(0).header = true;
            t.lists.set(0, new ArrayList<>(Arrays.asList(partTestLine(0, 1000, 300), partTestLine(1300, 1000, 300))));
            check(TableRenderer.nestedCut(ctx, t, 2000, 50000) <= 1, "a nested table whose title does not fit moves whole");
            check(TableRenderer.nestedCut(ctx, t, 6500, 50000) >= 6000 - 1, "a nested table with room for rows splits");
        }
        RenderContext ctx = new RenderContext(new Document(), fonts);
        TableControl t = partTestTable(3000, 20000);
        t.lists.get(1).clear();
        for (int k = 0; k < 10; k++) t.lists.get(1).add(partTestLine(k < 4 ? k * 1500 : (k - 4) * 1500, 1000, 500));
        check(Math.abs(TableRenderer.nestedCut(ctx, t, 11000, 50000) - 9000) < 1,
                "a nested table splits where the stored lines start over");
    }

    private static void testSpanningCellKeepsStoredHeight() {
        // [한글] 두 행에 걸친 칸의 저장 높이가 두 행보다 크면 마지막 행이 나머지를 갖고, 앞 쪽에서 더 쓴 만큼 다시 줄어든다
        // (C++ 시험과 같음).
        RenderContext ctx = new RenderContext(new Document(), new FontManager());
        TableControl t = partTestTable(10000, 5000, 5000);
        t.cols = 2;
        TableCell side = partTestCell(t.cells.get(0));
        side.col = 1;
        side.rowSpan = 2;
        side.height = 18000;
        side.listIndex = 3;
        t.cells.add(side);
        t.lists.add(new ArrayList<>(Arrays.asList(partTestLine(0, 1000, 300))));
        TableCell last = partTestCell(t.cells.get(2));
        last.col = 1;
        t.cells.add(last);
        DoubleList before = TableRenderer.geometry(ctx, t).rowY;
        check(before.size() == 4 && Math.abs(before.get(1) - 10000) < 1 && Math.abs(before.get(2) - 18000) < 1
                && Math.abs(before.get(3) - 23000) < 1,
                "the last spanned row takes the rest of a spanning cell's stored height");
        TableRenderer.settleSpans(ctx, t, 8000, 8000, 1200);
        DoubleList after = TableRenderer.geometry(ctx, t).rowY;
        check(Math.abs(after.get(1) - 10000) < 1 && Math.abs(after.get(2) - 16800) < 1 && Math.abs(after.get(3) - 21800) < 1,
                "a filled part's extra height comes off the last spanned row");
        TableRenderer.settleSpans(ctx, t, 8000, 8000, 9000);
        check(Math.abs(TableRenderer.geometry(ctx, t).rowY.get(2) - 15000) < 1,
                "the last spanned row never shrinks below its own height");
    }

    private static void testSpanningCellDrawsIntoFilledRoom() {
        // [한글] 행 경계에서 끊겨 쪽 끝까지 늘어난 조각에서, 그 경계를 가로지르는 칸은 늘린 자리에 온전히 들어가는 줄까지 이 쪽에
        // 두고 다음 조각은 그다음 줄에서 시작한다 (C++ 시험과 같음).
        RenderContext ctx = new RenderContext(new Document(), new FontManager());
        TableControl t = partTestTable(5000, 15000);
        t.cols = 2;
        TableCell side = partTestCell(t.cells.get(0));
        side.col = 1;
        side.rowSpan = 2;
        side.height = 20000;
        side.listIndex = 2;
        t.cells.add(side);
        ArrayList<Paragraph> lines = new ArrayList<>();
        for (int k = 0; k < 10; k++) lines.add(partTestLine(k * 1600, 1000, 600));
        t.lists.add(lines);
        // 줄 k 는 1600k ~ 1600k + 1000. 5000 에서 끊겨 3000 늘어나면 줄 4(6400 ~ 7400)까지 들어간다.
        double[] next = {-1};
        check(Math.abs(TableRenderer.filledCellEnd(ctx, t, 2, 0, 5000, 3000, next) - 7400) < 1 && Math.abs(next[0] - 8000) < 1,
                "a spanning cell draws the lines that fit in the filled room");
        double[] carry = TableRenderer.carryFilled(ctx, t, 0, 5000, 3000, 5000, new double[0]);
        check(carry.length == 3 && carry[0] < 0 && carry[1] < 0 && Math.abs(carry[2] - 8000) < 1,
                "the next part goes on at the line after them");
        check(Math.abs(TableRenderer.filledCellEnd(ctx, t, 2, 0, 4000, 3000, null) - 4000) < 1, "a cut inside a row keeps its lines");
    }

    private static void testRowGrownForSpanTextGivesBackFill() {
        // [한글] 걸친 칸의 글 때문에 커진 마지막 행도, 행들의 합이 그 칸의 저장 높이와 같으면 앞 쪽에서 더 쓴 만큼 줄어든다
        // (C++ 시험과 같음).
        RenderContext ctx = new RenderContext(new Document(), new FontManager());
        TableControl t = partTestTable(10000, 5000, 5000);
        t.cols = 2;
        TableCell side = partTestCell(t.cells.get(0));
        side.col = 1;
        side.rowSpan = 2;
        side.height = 18000;
        side.listIndex = 3;
        t.cells.add(side);
        t.lists.add(new ArrayList<>(Arrays.asList(partTestLine(0, 18000, 0))));
        check(Math.abs(TableRenderer.geometry(ctx, t).rowY.get(2) - 18000) < 1, "the last spanned row grows for the text");
        TableRenderer.settleSpans(ctx, t, 8000, 8000, 1200);
        check(Math.abs(TableRenderer.geometry(ctx, t).rowY.get(2) - 16800) < 1, "it gives back the height the earlier part used");
    }

    private static double tightEndAt(FontManager fonts, boolean restart, double target, double from) {
        RenderContext ctx = new RenderContext(new Document(), fonts);
        TableControl t = partTestTable(3000, 20000);
        t.cells.get(1).padding[3] = 141;
        t.lists.get(1).clear();
        for (int k = 0; k < 8; k++) t.lists.get(1).add(partTestLine(restart && k >= 2 ? (k - 2) * 1600 : k * 1600, 1000, 600));
        return TableRenderer.tightCut(ctx, t, from, 7200, target); // 셋째 줄은 6200 ~ 7200
    }

    private static void testTightLastLineFollowsStoredRestart() {
        // [한글] 조각의 마지막 줄 아래에 칸 아래 여백도 들어가지 않을 때, 저장된 줄 위치가 그 줄에서 되돌아갔으면 그 줄부터
        // 넘긴다 (C++ 시험과 같음).
        FontManager fonts = new FontManager();
        check(Math.abs(tightEndAt(fonts, true, 7250, 0) - 6200) < 1, "a tight last line where the stored positions start over moves on");
        check(Math.abs(tightEndAt(fonts, false, 7250, 0) - 7200) < 1, "without a restart the tight line stays");
        check(Math.abs(tightEndAt(fonts, true, 7600, 0) - 7200) < 1, "a line with room for the padding stays");
        check(Math.abs(tightEndAt(fonts, true, 7250, 4000) - 7200) < 1, "a cell continued from the page before is left alone");
    }

    private static void testCentredRestCarriesBesideOtherCells() {
        // [한글] 가운데 정렬 칸이 있는 행의 빈 나머지는 위쪽 정렬 칸이 섞여 있어도 다음 조각에 둔다 (C++ 시험과 같음).
        FontManager fonts = new FontManager();
        for (int align : new int[] {1, 0}) {
            RenderContext ctx = new RenderContext(new Document(), fonts);
            TableControl t = partTestTable(10000, 5000);
            t.cols = 2;
            TableCell side = partTestCell(t.cells.get(0));
            side.col = 1;
            side.vertAlign = align;
            side.listIndex = 2;
            t.cells.add(side);
            t.lists.add(new ArrayList<>(Arrays.asList(partTestLine(0, 1000, 300))));
            double next = TableRenderer.nextPartTop(ctx, t, 6000);
            check(Math.abs(next - (align == 1 ? 6000 : 10000)) < 1, "the empty rest is kept only beside a centred cell");
        }
    }

    private static void testHeaderFitsPageWidth() {
        // [한글] 본문 폭이 다른 쪽에 이어 쓰인 한 줄짜리 머리말은 그 쪽의 본문 폭으로 놓는다. 저장된 문단은 바꾸지 않는다
        // (C++ 시험과 같음).
        Document doc = new Document();
        doc.docInfo.paraShapes.add(new ParaShape());
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        GenericControl header = new GenericControl(ControlKind.HEADER, Document.ctrlId('h', 'e', 'a', 'd'));
        header.lists.add(new ArrayList<>(Arrays.asList(partTestLine(0, 1000, 300))));
        PageLayout page = new PageLayout();
        page.header = header;
        page.bodyX = 5000;
        for (double width : new double[] {9000.0, 40000.0}) {
            page.bodyWidth = width;
            PageRenderer.render(ctx, page, 20, Bitmap.argb(255, 255, 255, 255));
            int count = 0;
            ArrayList<Paragraph> fittedList = null;
            for (java.util.Map<Integer, ArrayList<Paragraph>> m : ctx.marginLists.values()) {
                for (ArrayList<Paragraph> l : m.values()) {
                    count++;
                    fittedList = l;
                }
            }
            boolean fitted = count == 1 && fittedList.get(0).lineSegs.get(0).segmentWidth == 40000;
            check(width < 10000 ? count == 0 : fitted, "a header line takes the width of its page");
        }
        check(header.lists.get(0).get(0).lineSegs.get(0).segmentWidth == 9000, "the stored header line is unchanged");
    }

    private static void testNestedTableCentredInFilledPart() {
        // [한글] 가운데 정렬 칸이 칸 속 표의 행 경계에서 끊기고 쪽 끝까지 늘어나면, 그 표의 조각도 늘린 높이 가운데에 놓인다
        // (C++ 시험과 같음).
        FontManager fonts = new FontManager();
        for (int align : new int[] {1, 0}) {
            Document doc = new Document();
            BorderFill bf = new BorderFill();
            bf.fillType = 1;
            bf.backgroundColor = 0x0000FF; // 빨강
            doc.docInfo.borderFills.add(bf);
            TableControl inner = partTestTable(5000, 5000);
            for (TableCell c : inner.cells) c.borderFillId = 1;
            inner.placement.attr = (2L << 3) | (1L << 21); // 문단 기준, 위아래 배치
            TableControl t = partTestTable(10000);
            t.cells.get(0).vertAlign = align;
            Paragraph holder = partTestLine(0, 1000, 0);
            holder.lineSegs.get(0).vertPos = 10000;
            holder.text = Str.repeat(Document.OBJECT_CHAR, 1);
            holder.controls.add(inner);
            t.lists.set(0, new ArrayList<>(Arrays.asList(holder)));
            RenderContext ctx = new RenderContext(doc, fonts);
            Bitmap bmp = new Bitmap(120, 120, Bitmap.argb(255, 255, 255, 255));
            Device dev = new Device(bmp, fonts.glyphCache(), 72);
            TableRenderer.drawSlice(ctx, dev, t, 0, 0, 0, 5000, 2000); // 늘린 2000 의 절반(10px)만큼 내려온다
            check(((bmp.get(50, 5) & 0xFFFFFF) == 0xFFFFFF) == (align == 1), "a nested table's part is centred in the filled part");
            check((bmp.get(50, 30) & 0xFFFFFF) == 0xFF0000, "the nested part is drawn");
        }
    }

    private static TableControl sideBySideFill(TableControl t, int cell, int... rows) {
        TableControl inner = partTestTable(rows);
        inner.placement.attr = (2L << 3) | (1L << 21); // 문단 기준, 위아래 배치
        for (int k = 0; k < rows.length; k++) inner.lists.set(k, new ArrayList<>(Arrays.asList(partTestLine(0, rows[k], 0))));
        Paragraph holder = partTestLine(0, 1000, 0);
        holder.text = Str.repeat(Document.OBJECT_CHAR, 1);
        holder.controls.add(inner);
        t.lists.set(cell, new ArrayList<>(Arrays.asList(holder, partTestLine(0, 1000, 600)))); // 표 다음 글은 새 쪽에서 시작
        return inner;
    }

    private static void testSideBySideCellsSplitOnTheirOwn() {
        // [한글] 나란한 두 칸이 저마다 여러 쪽짜리 표를 품으면 칸마다 따로 쪽을 나눈다: 칸 속 표는 행 경계에서 나뉘어 다음 쪽
        // 맨 위에서 이어지고, 저장된 줄 위치가 되돌아간 글은 다음 쪽 맨 위에 온다 (C++ 시험과 같음).
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        TableControl t = partTestTable(100000);
        t.cols = 2;
        TableCell side = partTestCell(t.cells.get(0));
        side.col = 1;
        side.listIndex = 1;
        t.cells.add(side);
        t.lists.add(new ArrayList<>());
        TableControl left = sideBySideFill(t, 0, 12000, 12000, 12000, 12000, 12000);
        TableControl right = sideBySideFill(t, 1, 9000, 9000, 9000, 9000, 9000, 9000);
        DoubleList before = TableRenderer.geometry(ctx, t).rowY.copy();
        check(CellPager.partEnd(ctx, t, 0) < 0, "a table is not split cell by cell before it is planned");
        check(CellPager.plan(ctx, t, 30000, 30000), "side-by-side cells with long tables are split on their own");
        // 왼쪽은 두 행씩(24000), 오른쪽은 세 행씩(27000) 들어가고, 둘 다 다음 쪽 조각의 맨 위에서 이어진다.
        ArrayList<RenderContext.NestedPart> l = ctx.nestedParts.get(left);
        ArrayList<RenderContext.NestedPart> r = ctx.nestedParts.get(right);
        check(l != null && l.size() == 3 && Math.abs(l.get(0).to - 24000) < 1 && Math.abs(l.get(1).from - 24000) < 1
                && Math.abs(l.get(1).y - 30000) < 1 && Math.abs(l.get(2).from - 48000) < 1 && Math.abs(l.get(2).y - 60000) < 1,
                "the left table goes on by whole rows at the top of each part");
        check(r != null && r.size() == 2 && Math.abs(r.get(0).to - 27000) < 1 && Math.abs(r.get(1).y - 30000) < 1,
                "the right table is split at its own rows");
        double after0 = ParagraphRenderer.lineTops(ctx, t.lists.get(0), 5000, null).get(1).get(0);
        double after1 = ParagraphRenderer.lineTops(ctx, t.lists.get(1), 5000, null).get(1).get(0);
        check(Math.abs(after0 - 90000) < 1 && Math.abs(after1 - 60000) < 1, "text stored at the top goes to the next part of its cell");
        check(Math.abs(CellPager.partEnd(ctx, t, 30000) - 60000) < 1, "every part uses the whole room");

        // 한 칸에만 긴 표가 있으면 전처럼 표 전체를 한 높이에서 자른다.
        // With a long table in one cell only the table is cut at one height as before.
        RenderContext ctx2 = new RenderContext(doc, fonts);
        t.lists.set(1, new ArrayList<>(Arrays.asList(partTestLine(0, 1000, 600))));
        DoubleList again = null;
        boolean planned = CellPager.plan(ctx2, t, 30000, 30000);
        again = TableRenderer.geometry(ctx2, t).rowY;
        boolean same = again.size() == before.size();
        for (int k = 0; same && k < again.size(); k++) same = again.get(k) == before.get(k);
        check(!planned && ctx2.cellPages.isEmpty() && same, "a long table in one cell only is left to the usual split");
    }

    private static void testRowGrowsForMovedLines() {
        // [한글] 내려 그릴 줄이 남은 행에 들어가지 않는데 시작을 올리면 이미 그린 줄이 다시 나오는 경우에는 행을 키운다
        // (C++ 시험과 같음).
        RenderContext ctx = new RenderContext(new Document(), new FontManager());
        ctx.bodyHeight = 50000;
        TableControl t = partTestTable(5000, 2000);
        t.lists.get(0).clear();
        for (int k = 0; k < 4; k++) t.lists.get(0).add(partTestLine(k * 1300, 1000, 300));
        // 둘째 칸의 줄(1500 ~ 2300)은 이 조각에 그렸으므로 시작을 2300 위로 올릴 수 없다.
        TableCell side = partTestCell(t.cells.get(0));
        side.col = 1;
        side.listIndex = 2;
        t.cols = 2;
        t.cells.add(side);
        t.lists.add(new ArrayList<>(Arrays.asList(partTestLine(1500, 800, 0))));
        double top = TableRenderer.carryFitTop(ctx, t, 2400, 2400, new double[] {1300, -1, -1});
        check(Math.abs(top - 2400) < 1 && TableRenderer.geometry(ctx, t).rowY.get(1) >= 2400 + (4900 - 1300) - 1,
                "the row grows when lines moved to the next part do not fit");
    }

    private static void testColumnDefDoesNotHideRestart() {
        // [한글] 칸 첫 문단에 단 정의가 붙어 있어도, 같은 저장 위치의 다음 문단은 겹치지 않고 그 아래로 간다 (C++ 시험과 같음).
        RenderContext ctx = new RenderContext(new Document(), new FontManager());
        ArrayList<Paragraph> list = new ArrayList<>(Arrays.asList(partTestLine(0, 1000, 300), partTestLine(0, 1000, 300)));
        list.get(0).controls.add(new GenericControl(ControlKind.COLUMN_DEF, Document.ctrlId('c', 'o', 'l', 'd')));
        ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, 9000, null);
        check(Math.abs(tops.get(1).get(0) - 1300) < 1, "a paragraph stored at the same place as the one before follows it");
    }

    private static double restartCutAt(FontManager fonts, boolean restart) {
        RenderContext ctx = new RenderContext(new Document(), fonts);
        TableControl t = partTestTable(20000);
        t.cols = 2;
        TableCell side = partTestCell(t.cells.get(0));
        side.col = 1;
        side.listIndex = 1;
        t.cells.add(side);
        t.lists.add(new ArrayList<>(Arrays.asList(partTestLine(0, 1000, 300))));
        Paragraph two = partTestLine(1600, 1000, 600);
        two.text = "xy";
        LineSeg second = new LineSeg();
        LineSeg first = two.lineSegs.get(0);
        second.lineHeight = first.lineHeight;
        second.textHeight = first.textHeight;
        second.lineSpacing = first.lineSpacing;
        second.segmentWidth = first.segmentWidth;
        second.textStart = 1;
        second.vertPos = 3200;
        two.lineSegs.add(second);
        t.lists.set(0, new ArrayList<>(Arrays.asList(partTestLine(0, 1000, 600), two,
                partTestLine(restart ? 0 : 4800, 1000, 600), partTestLine(restart ? 1600 : 6400, 1000, 600))));
        return TableRenderer.cut(ctx, t, 1300, 3200, 50000); // 이어지는 조각, 끝 줄은 3200 ~ 4200
    }

    private static void testLastLineStaysBeforeStoredRestart() {
        // [한글] 다음 문단의 저장 위치가 처음으로 돌아가면, 줄 간격이 쪽 끝을 넘어도 문단의 끝 줄은 이 쪽에 남는다
        // (C++ 시험과 같음).
        FontManager fonts = new FontManager();
        check(restartCutAt(fonts, true) >= 4200 - 1, "the last line before a stored restart stays on the page");
        check(restartCutAt(fonts, false) < 4200 - 1, "without a restart the last line needs its spacing");
    }

    private static Paragraph floatHolder(int vertPos, int... rows) {
        TableControl t = partTestTable(rows);
        t.pageBreak = 1;
        t.placement.attr = (2L << 3) | (1L << 13) | (1L << 21); // 문단 기준, 쪽 안으로 제한, 위아래 배치
        Paragraph p = partTestLine(vertPos, 1000, 600);
        p.text = Str.repeat(Document.OBJECT_CHAR, 1);
        p.controls.add(t);
        return p;
    }

    private static void testFloatFollowsContinuedTable() {
        // [한글] 앞 문단의 표가 다음 쪽으로 이어지면 뒤 문단의 표는 그 위에 겹쳐 그려지지 않는다: 앞 표가 끝난 자리 아래에
        // 통째로 들어가면 거기에, 아니면 그다음 쪽에 놓는다 (C++ 시험과 같음).
        FontManager fonts = new FontManager();
        for (int h : new int[] {10000, 45000}) {
            Document doc = new Document();
            Lists.resize(doc.sections, 1, Section::new);
            doc.sections.get(0).paragraphs = new ArrayList<>(Arrays.asList(floatHolder(0, 30000, 30000, 30000), floatHolder(1600, h)));
            RenderContext ctx = new RenderContext(doc, fonts);
            boolean apart = true;
            int blocks = 0;
            for (PageLayout page : new Paginator(ctx).paginate()) {
                double bottom = 0;
                for (PageLayout.Block b : page.blocks) {
                    apart = apart && b.y >= bottom - 1;
                    bottom = b.y + (b.sliceBottom < 0 ? (double) h : b.sliceBottom - Math.max(0.0, b.sliceTop));
                    blocks++;
                }
            }
            check(apart && blocks >= 3, "a table does not cover the rest of the table before it");
        }
    }

    private static void testBreakBeforeParagraphShape() {
        // [한글] 문단 모양의 "문단 앞에서 항상 쪽 나눔"(속성 19번 비트)이 켜진 본문 문단은 새 쪽에서 시작한다 (C++ 시험은 HWPX
        // 견본의 문단 모양을 바꿔 읽는다. 여기서는 같은 규칙을 합성 문서로 본다).
        Document doc = new Document();
        ParaShape plain = new ParaShape();
        ParaShape breaks = new ParaShape();
        breaks.attr1 |= 1L << 19;
        doc.docInfo.paraShapes.add(plain);
        doc.docInfo.paraShapes.add(breaks);
        Lists.resize(doc.sections, 1, Section::new);
        Paragraph a = partTestLine(0, 1000, 300);
        Paragraph b = partTestLine(1300, 1000, 300);
        b.paraShapeId = 1;
        doc.sections.get(0).paragraphs = new ArrayList<>(Arrays.asList(a, b));
        DocumentLoader.applyBreakBefore(doc);
        check((a.breakType & 4) == 0 && (b.breakType & 4) != 0, "a paragraph shape with a page break before starts a page");
    }

    private static void testRowWithInlinePictureMovesWhole() {
        // [한글] 첫 줄도 들어가지 않는 행은 글자처럼 놓인 그림을 품었어도 통째로 다음 쪽으로 넘어간다 (C++ 시험과 같음).
        RenderContext ctx = new RenderContext(new Document(), new FontManager());
        TableControl t = partTestTable(10000, 20000);
        PictureControl pic = new PictureControl();
        pic.placement.attr = 1; // 글자처럼
        pic.placement.width = 5000;
        pic.placement.height = 8000;
        Paragraph holder = partTestLine(1300, 8000, 300);
        holder.text = Str.repeat(Document.OBJECT_CHAR, 1);
        holder.controls.add(pic);
        t.lists.set(1, new ArrayList<>(Arrays.asList(partTestLine(0, 1000, 300), holder)));
        check(Math.abs(TableRenderer.cut(ctx, t, 0, 10500, 50000) - 10000) < 1, "a row with an inline picture moves whole");
        check(Math.abs(TableRenderer.cut(ctx, t, 0, 12000, 50000) - 11300) < 1, "its text line stays when it fits");
    }

    private static void testSavedSplitPartFillsToStoredHeight() {
        // [한글] 쪽에 나뉜 채 저장된 표(표 높이 < 행 높이 합)의 첫 쪽 조각은 쪽 끝이 아니라 표의 저장 높이까지만 늘린다.
        // 이어지는 조각은 전처럼 쪽 끝까지 늘린다. 칸이 하나뿐인 표는 이어지는 조각도 늘리지 않는다 (C++ 시험과 같음).
        // The first part of a table saved split is filled down to the stored table height only.
        Document doc = new Document();
        IntFunction<TableControl> make = cols -> {
            TableControl t = new TableControl();
            t.rows = 1;
            t.cols = cols;
            t.pageBreak = 2;
            t.placement.width = 10000;
            t.placement.height = 18000; // 첫 쪽 조각 높이 (칸 높이 40000 보다 작음)
            for (int k = 0; k < cols; k++) {
                TableCell c = new TableCell();
                c.col = k; c.width = 10000 / cols; c.height = 40000;
                t.cells.add(c);
            }
            return t;
        };
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        TableControl two = make.apply(2);
        double first = TableRenderer.partFill(ctx, two, 15000, 15000, 20000);
        check(Math.abs(first - 3000) < 0.5, "the first part of a table saved split is filled to its stored height");
        double later = TableRenderer.partFill(ctx, two, 30000, 15000, 20000);
        check(Math.abs(later - (20000 - 100 - 15000)) < 0.5, "a later part is filled down to the page end");
        TableControl one = make.apply(1);
        check(Math.abs(TableRenderer.partFill(ctx, one, 15000, 15000, 20000) - 3000) < 0.5,
                "a single-cell table saved split is filled to its stored height");
        check(TableRenderer.partFill(ctx, one, 30000, 15000, 20000) == 0, "a later part of a single-cell table is not filled");
    }


    private static void testStaleRowsShrinkToTableHeight() {
        // [한글] 저장된 칸 높이로 정한 행 높이의 합이 표의 저장 높이를 조금 넘으면, 내용보다 큰 마지막 행을
        // 줄여 표 높이에 맞춘다 (한컴 2024). 글만 담은 행만 줄인다.
        // Stored rows adding up to a little more than the table's stored height shrink to it.
        Document doc = new Document();
        doc.sections.add(new Section());
        TableControl table = new TableControl();
        table.rows = 2;
        table.cols = 1;
        table.placement.attr = (2L << 3) | (1L << 21);
        table.placement.width = 10000;
        table.placement.height = 10000;
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 9000;
        Paragraph p = new Paragraph();
        p.text = "x";
        p.lineSegs.add(seg.copy());
        for (int r = 0; r < 2; r++) {
            TableCell cell = new TableCell();
            cell.row = r; cell.width = 10000; cell.height = r == 0 ? 2000 : 8400;  // 합 10400 > 10000
            cell.listIndex = r;
            table.cells.add(cell);
            table.lists.add(new ArrayList<>(Arrays.asList(p)));
        }
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        TableGeometry g = TableRenderer.geometry(ctx, table);
        check(Math.abs(g.rowY.back() - 10000) < 1 && Math.abs(g.rowY.get(1) - 2000) < 1, "stale rows shrink to the table's stored height");
    }

    private static void testCutInTopPaddingMovesRowWhole() {
        // [한글] 자르는 위치가 행의 위 여백 안이면(그 행의 첫 줄도 안 들어감) 행 위 경계에서 자른다.
        // 위 여백만 앞 단에 남기면 같은 행이 두 조각 끝과 맨 위에 두 번 보인다.
        // A cut inside a row's top padding moves to the row's top.
        TableControl t = rowsTable(1848, 1848, 1848);
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        double at = TableRenderer.cut(ctx, t, 0, 3696 + 100, 40000);
        check(Math.abs(at - 3696) < 0.5, "a cut inside a row's top padding moves to the row's top");
    }

    private static void testEmptyRowRestIsSkipped() {
        // [한글] 조각이 행 안에서 끝났는데 그 행에 남은 줄이 없으면(저장된 행 높이의 빈 자리뿐) 다음 조각은
        // 그 행 아래 경계에서 시작한다. The next part skips the empty rest of the row.
        TableControl t = rowsTable(1848, 6000, 1848);
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        check(Math.abs(TableRenderer.nextPartTop(ctx, t, 1848 + 3000) - 7848) < 0.5,
              "the next part starts below a row whose rest is empty");
        check(Math.abs(TableRenderer.nextPartTop(ctx, t, 1848 + 500) - 2348) < 0.5,
              "the next part starts at the cut while the row still has lines below it");
    }

    private static void testNestedBoxSplitsBetweenLines() {
        // [한글] 여러 쪽에 걸친 칸 안에 나뉘어도 되는(pageBreak 2) 한 행짜리 상자 표가 쪽 끝에 걸리면
        // 한컴 2024는 상자를 통째로 다음 쪽으로 넘기지 않고 상자 안의 줄 사이에서 자른다.
        // A splittable one-row box table inside a page-spanning cell is cut between its lines.
        TableControl inner = new TableControl();
        inner.rows = 1;
        inner.cols = 1;
        inner.pageBreak = 2;
        inner.placement.attr = (2L << 3) | (1L << 21);  // 문단 기준, 위아래 배치
        inner.placement.width = 4000;
        inner.placement.height = 20000;
        Paragraph text = new Paragraph();
        text.text = "x";
        LineSeg line = new LineSeg();
        line.lineHeight = 1000;
        line.textHeight = 1000;
        line.segmentWidth = 3000;
        for (int i = 0; i < 20; i++) {
            line.vertPos = i * 1000;
            line.textStart = 0;
            text.lineSegs.add(line.copy());
        }
        TableCell boxCell = new TableCell();
        boxCell.width = 4000; boxCell.height = 20000; boxCell.listIndex = 0;
        inner.cells = new ArrayList<>(Arrays.asList(boxCell));
        inner.lists.add(new ArrayList<>(Arrays.asList(text)));
        Paragraph host = new Paragraph();
        host.text = Str.repeat(Document.OBJECT_CHAR, 1);
        host.controls.add(inner);
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 5000;
        seg.vertPos = 1600;
        host.lineSegs.add(seg.copy());
        Paragraph lead = new Paragraph();
        lead.text = "x";
        seg.vertPos = 0;
        lead.lineSegs.add(seg.copy());
        TableControl outer = new TableControl();
        outer.rows = 1;
        outer.cols = 1;
        outer.pageBreak = 2;
        outer.placement.width = 6000;
        outer.placement.height = 30000;
        TableCell big = new TableCell();
        big.width = 6000; big.height = 30000; big.listIndex = 0;
        outer.cells = new ArrayList<>(Arrays.asList(big));
        outer.lists.add(new ArrayList<>(Arrays.asList(lead, host)));
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        double at = TableRenderer.cut(ctx, outer, 0, 10500, 40000);
        check(at > 5000, "a splittable box in a page-spanning cell is cut between its lines, not moved whole");
    }

    private static void testCenteredOneLineRowMovesWhole() {
        // [한글] 칸마다 한 줄뿐인 가운데 정렬 행이 쪽 끝에 걸쳐 그 줄이(정렬된 자리에서) 쪽에 다 들어가지
        // 않으면 행을 나누지 않고 통째로 다음 쪽으로 넘긴다 (한컴 2024). 줄이 여럿인 행은 전처럼 나눈다.
        // A row of one-line centred cells whose line does not fit above the page end moves whole.
        IntFunction<TableControl> make = lines -> {
            TableControl t = new TableControl();
            t.rows = 2;
            t.cols = 1;
            t.pageBreak = 2;
            t.placement.width = 10000;
            t.placement.height = 6000;
            for (int row = 0; row < 2; row++) {
                TableCell c = new TableCell();
                c.row = row; c.width = 10000; c.height = 3000; c.listIndex = row; c.vertAlign = 1;
                t.cells.add(c);
                ArrayList<Paragraph> list = new ArrayList<>();
                for (int i = 0; i < (row == 1 ? lines : 1); i++) {
                    Paragraph p = new Paragraph();
                    p.text = "x";
                    LineSeg seg = new LineSeg();
                    seg.vertPos = i * 1000;
                    seg.lineHeight = 1000;
                    seg.textHeight = 1000;
                    seg.segmentWidth = 9000;
                    p.lineSegs.add(seg.copy());
                    list.add(p);
                }
                t.lists.add(list);
            }
            return t;
        };
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        // 둘째 행 3000~6000: 줄을 맨 위에 두면 3000~4000 이다. 쪽 끝 3800 에는 안 들어가고 4600 에는 들어간다.
        TableControl one = make.apply(1);
        check(TableRenderer.cut(ctx, one, 0, 4600, 40000) > 4000 - 0.5, "a centred one-line row is shortened to the page end");
        double at = TableRenderer.cut(ctx, one, 0, 3800, 40000);
        check(Math.abs(at - 3000) < 0.5, "a centred one-line row crossing the page end moves whole");
        TableControl two = make.apply(2);
        at = TableRenderer.cut(ctx, two, 0, 4600, 40000);
        check(at > 3000.5, "a row of several lines still splits between its lines");
    }

    private static void testNestedTableCutInsideSpannedCell() {
        // [한글] 한 쪽보다 긴 칸 속 표를 행 경계에서 자를 때, 여러 행에 걸친 칸이 걸려도 그 칸 맨 위까지
        // 올리지 않고 걸친 행의 위 경계에서 자른다 (한컴 2024는 걸친 칸을 나눈다).
        // A nested table cut at its rows is not cut at the top of a cell spanning several rows.
        TableControl inner = new TableControl();
        inner.rows = 40;
        inner.cols = 2;
        inner.placement.attr = (2L << 3) | (1L << 21);  // 문단 기준, 위아래 배치
        inner.placement.width = 4000;
        inner.placement.height = 40000;
        TableCell span = new TableCell();
        span.row = 5; span.col = 0; span.rowSpan = 10; span.width = 1000; span.height = 10000; span.listIndex = 0;
        inner.cells.add(span);
        Paragraph name = new Paragraph();
        name.text = "a";
        inner.lists.add(new ArrayList<>(Arrays.asList(name)));
        for (int r = 0; r < 40; r++) {
            if (r < 5 || r >= 15) {
                TableCell left = new TableCell();
                left.row = r; left.col = 0; left.width = 1000; left.height = 1000;
                inner.cells.add(left);
            }
            TableCell cell = new TableCell();
            cell.row = r; cell.col = 1; cell.width = 3000; cell.height = 1000;
            inner.cells.add(cell);
        }
        Paragraph host = new Paragraph();
        host.text = Str.repeat(Document.OBJECT_CHAR, 1);
        host.controls.add(inner);
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 4000;
        seg.vertPos = 1600;
        host.lineSegs.add(seg.copy());
        Paragraph lead = new Paragraph();
        lead.text = "x";
        seg.vertPos = 0;
        lead.lineSegs.add(seg.copy());
        TableControl outer = new TableControl();
        outer.rows = 1;
        outer.cols = 1;
        outer.pageBreak = 2;
        outer.placement.width = 5000;
        outer.placement.height = 45000;
        TableCell big = new TableCell();
        big.width = 5000; big.height = 45000; big.listIndex = 0;
        outer.cells = new ArrayList<>(Arrays.asList(big));
        outer.lists.add(new ArrayList<>(Arrays.asList(lead, host)));
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        double at = TableRenderer.cut(ctx, outer, 0, 10500, 20000);
        double innerTop = at - (at % 1.0);
        check(innerTop > 1600 + 5000 + 500 && at < 10500, "a nested table is cut at the crossing row, not at the top of a spanning cell");
    }

    private static void testSpannedCellLineCutAtRowEdge() {
        // [한글] 여러 행에 걸친 칸의 줄이 쪽 끝에 걸리면 그 줄 위와 쪽 끝 사이의 행 경계에서 자른다
        // (다른 칸의 행은 이 쪽에 두고 걸린 줄만 다음 쪽으로 넘긴다).
        // A spanning cell's line crossing the cut moves the cut to the row edge below the line's top.
        TableControl t = new TableControl();
        t.rows = 3;
        t.cols = 2;
        t.pageBreak = 2;
        t.placement.width = 6000;
        t.placement.height = 3000;
        IntFunction<Paragraph> line = vp -> {
            Paragraph p = new Paragraph();
            p.text = "x";
            LineSeg seg = new LineSeg();
            seg.vertPos = vp;
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.segmentWidth = 2000;
            p.lineSegs.add(seg.copy());
            return p;
        };
        TableCell span = new TableCell();
        span.row = 0; span.col = 0; span.rowSpan = 3; span.width = 3000; span.height = 3000; span.listIndex = 0;
        t.lists.add(new ArrayList<>(Arrays.asList(line.apply(0), line.apply(1500))));
        for (int r = 0; r < 3; r++) {
            TableCell c = new TableCell();
            c.row = r; c.col = 1; c.width = 3000; c.height = 1000; c.listIndex = r + 1;
            t.cells.add(c);
            t.lists.add(new ArrayList<>(Arrays.asList(line.apply(0))));
        }
        t.cells.add(span);  // 걸친 칸을 나중에 본다
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        double at = TableRenderer.cut(ctx, t, 0, 2100, 40000);
        check(Math.abs(at - 2000) < 0.5, "a spanning cell's crossing line moves the cut to the row edge");
    }

    private static void testLayeredObjectExtent() {
        // [한글] 글 앞·글 뒤 배치로 문단 기준에 놓인 개체가 목록 맨 위에서 닿는 깊이. 칸·글상자의 가운데·아래
        // 정렬은 이 깊이가 칸 아래를 넘지 않을 만큼만 내린다 (한컴 2024). 위아래 배치 개체는 세지 않는다.
        // Objects in front of or behind the text reach this far; other wraps do not count.
        LongFunction<ArrayList<Paragraph>> make = wrap -> {
            TableControl box = new TableControl();
            box.rows = 1;
            box.cols = 1;
            box.placement.attr = (2L << 3) | (wrap << 21);  // 문단 기준
            box.placement.vertOffset = 500;
            box.placement.width = 3000;
            box.placement.height = 5000;
            TableCell c = new TableCell();
            c.width = 3000; c.height = 5000; c.listIndex = 0;
            box.cells.add(c);
            box.lists.add(new ArrayList<>(Arrays.asList(new Paragraph())));
            Paragraph p = new Paragraph();
            p.text = Str.repeat(Document.OBJECT_CHAR, 1);
            p.controls.add(box);
            LineSeg seg = new LineSeg();
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.segmentWidth = 9000;
            p.lineSegs.add(seg.copy());
            return new ArrayList<>(Arrays.asList(p));
        };
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        double front = ParagraphRenderer.layeredExtent(ctx, make.apply(3), 10000);
        check(Math.abs(front - 5500) < 0.5, "an object in front of the text reaches its offset plus height");
        double behind = ParagraphRenderer.layeredExtent(ctx, make.apply(2), 10000);
        check(Math.abs(behind - 5500) < 0.5, "an object behind the text counts too");
        double square = ParagraphRenderer.layeredExtent(ctx, make.apply(1), 10000);
        check(square == 0, "an object placed above and below the text does not count");
    }

    private static void testNestedSplittableTableCutBetweenLines() {
        // [한글] 한 쪽보다 긴 칸 속 표가 행 안에서 나뉘는 표(pageBreak 2)면 쪽 끝의 행을 통째로 넘기지 않고
        // 그 행의 줄 사이에서 자른다. 행 단위로 나뉘는 표(pageBreak 1)는 전처럼 행 위 경계에서 자른다.
        // A nested table longer than a page that splits inside rows is cut between the lines of the row.
        IntFunction<TableControl> make = pageBreak -> {
            TableControl inner = new TableControl();
            inner.rows = 30;
            inner.cols = 1;
            inner.pageBreak = pageBreak;
            inner.placement.attr = (2L << 3) | (1L << 21);  // 문단 기준, 위아래 배치
            inner.placement.width = 4000;
            inner.placement.height = 60000;
            for (int r = 0; r < 30; r++) {
                TableCell c = new TableCell();
                c.row = r; c.width = 4000; c.height = 2000; c.listIndex = r;
                inner.cells.add(c);
                Paragraph p = new Paragraph();
                p.text = "xy";
                for (int i = 0; i < 2; i++) {
                    LineSeg seg = new LineSeg();
                    seg.textStart = i;
                    seg.vertPos = i * 1000;
                    seg.lineHeight = 1000;
                    seg.textHeight = 1000;
                    seg.segmentWidth = 3000;
                    p.lineSegs.add(seg.copy());
                }
                inner.lists.add(new ArrayList<>(Arrays.asList(p)));
            }
            Paragraph host = new Paragraph();
            host.text = Str.repeat(Document.OBJECT_CHAR, 1);
            host.controls.add(inner);
            LineSeg seg = new LineSeg();
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.segmentWidth = 4000;
            seg.vertPos = 1600;
            host.lineSegs.add(seg.copy());
            Paragraph lead = new Paragraph();  // 칸 맨 위에 붙은 개체는 자르는 위치를 옮기지 않으므로 앞 문단을 둔다
            lead.text = "x";
            seg.vertPos = 0;
            lead.lineSegs.add(seg.copy());
            TableControl outer = new TableControl();
            outer.rows = 1;
            outer.cols = 1;
            outer.pageBreak = 2;
            outer.placement.width = 5000;
            outer.placement.height = 61000;
            TableCell big = new TableCell();
            big.width = 5000; big.height = 61000; big.listIndex = 0;
            outer.cells = new ArrayList<>(Arrays.asList(big));
            outer.lists.add(new ArrayList<>(Arrays.asList(lead, host)));
            return outer;
        };
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        TableControl rows = make.apply(1);
        TableControl lines = make.apply(2);
        double atRows = TableRenderer.cut(ctx, rows, 0, 13400, 20000);
        double atLines = TableRenderer.cut(ctx, lines, 0, 13400, 20000);
        check(atLines > atRows + 500 && atLines <= 13400, "a nested table splitting inside rows is cut between the row's lines");
    }

    private static TableControl nestedLabelTable(boolean centredLabel) {
        return nestedLabelTable(centredLabel, 0, 0);
    }

    // [한글] innerBorder: 칸 속 표 칸의 테두리 번호, innerMarginBottom: 칸 속 표의 아래 바깥 여백 (C++ 와 같음).
    private static TableControl nestedLabelTable(boolean centredLabel, int innerBorder, int innerMarginBottom) {
        TableControl inner = new TableControl();
        inner.rows = 30;
        inner.cols = 2;
        inner.pageBreak = 2;
        inner.placement.attr = (2L << 3) | (1L << 21);  // 문단 기준, 위아래 배치
        inner.placement.width = 6000;
        inner.placement.height = 60000;
        inner.placement.outerMargin[3] = innerMarginBottom;
        for (int r = 0; r < 30; r++) {
            for (int col = 0; col < 2; col++) {
                TableCell c = new TableCell();
                c.row = r; c.col = col; c.width = 3000; c.height = 2000;
                c.listIndex = inner.lists.size();
                c.vertAlign = (col == 0 && centredLabel) ? 1 : 0;
                c.borderFillId = innerBorder;
                inner.cells.add(c);
                Paragraph p = new Paragraph();
                p.text = col == 0 ? "x" : "xy";
                for (int i = 0; i < (col == 0 ? 1 : 2); i++) {
                    LineSeg seg = new LineSeg();
                    seg.textStart = i;
                    seg.vertPos = i * 1000;
                    seg.lineHeight = 1000;
                    seg.textHeight = 1000;
                    seg.segmentWidth = 2500;
                    p.lineSegs.add(seg.copy());
                }
                inner.lists.add(new ArrayList<>(Arrays.asList(p)));
            }
        }
        Paragraph host = new Paragraph();
        host.text = Str.repeat(Document.OBJECT_CHAR, 1);
        host.controls.add(inner);
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 6000;
        seg.vertPos = 1600;
        host.lineSegs.add(seg.copy());
        Paragraph lead = new Paragraph();  // 칸 맨 위에 붙은 개체는 자르는 위치를 옮기지 않으므로 앞 문단을 둔다
        lead.text = "x";
        seg.vertPos = 0;
        lead.lineSegs.add(seg.copy());
        TableControl outer = new TableControl();
        outer.rows = 1;
        outer.cols = 1;
        outer.pageBreak = 2;
        outer.placement.width = 7000;
        outer.placement.height = 61000;
        TableCell big = new TableCell();
        big.width = 7000; big.height = 61000; big.listIndex = 0;
        outer.cells = new ArrayList<>(Arrays.asList(big));
        outer.lists.add(new ArrayList<>(Arrays.asList(lead, host)));
        return outer;
    }

    private static void testTopNestedTableCutBetweenLines() {
        // [한글] 칸 맨 위에 개체 문자만 있는 문단으로 놓인 칸 속 셀 나눔 표(여러 행, 한 쪽보다 짧음)는 바깥 표를 통째로
        // 넘기지 않고 그 표의 규칙대로 줄 사이에서 자른다 (C++ 시험과 같음).
        // A cell-split table at the very top of a cell is cut between its own lines.
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        TableControl outer = nestedLabelTable(false);
        outer.lists.get(0).remove(0); // 앞 문단을 빼 칸 속 표를 칸 맨 위에 둔다
        outer.lists.get(0).get(0).lineSegs.get(0).vertPos = 0;
        double at = TableRenderer.cut(ctx, outer, 0, 13400, 80000);
        // 쪽 한계(13400)는 칸 속 표의 줄에 걸린다: 줄 사이(그 아래 경계 13000 이하)에서 잘라야 한다.
        check(at > 5000 && at < 13300, "a nested cell-split table at the top of a cell is cut between its lines");
    }


    private static void testNestedSliceStretchesInFilledCell() {
        // [한글] 쪽 끝까지 늘려 그린 나뉜 칸 속의 셀 나눔 표도 나뉜 행을 늘린 칸 끝(칸 아래 안쪽 여백과 칸 속 표의 아래
        // 바깥 여백만큼 위)까지 늘려 그린다 (C++ 시험과 같음).
        // A nested cell-split table in a filled split cell stretches down to the filled end too.
        Document doc = new Document();
        BorderFill bf = new BorderFill();
        for (BorderLine l : new BorderLine[] {bf.top, bf.bottom, bf.left, bf.right}) {
            l.type = 1;
            l.width = 8;
        }
        doc.docInfo.borderFills.add(bf);
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        TableControl outer = nestedLabelTable(true, 1, 500);
        double cutAt = TableRenderer.cut(ctx, outer, 0, 13400, 20000);
        double fill = 4000;
        int[] pad = TableRenderer.padding(outer, outer.cells.get(0));
        double innerEnd = cutAt + fill - pad[3] - 500;
        Bitmap bmp = new Bitmap(100, 220, 0xFFFFFFFF);
        Device dev = new Device(bmp, fonts.glyphCache(), 72);  // 1 화소 = 100
        TableRenderer.drawSlice(ctx, dev, outer, 0, 0, 0, cutAt, fill);
        java.util.function.DoublePredicate inkRow = yy -> {
            int py = (int) (yy / 100);
            for (int px = 0; px < 100; px++) {
                if ((bmp.get(px, py) & 0xFFFFFF) != 0xFFFFFF) return true;
            }
            return false;
        };
        check(innerEnd > cutAt + 1500, "nested fill test setup leaves room below the cut");
        check(inkRow.test(cutAt + 1000), "a nested slice in a filled cell draws its column lines below the part end");
        check(!inkRow.test(innerEnd + 250), "the nested slice stops its bottom outer margin above the filled end");
    }

    private static void testNestedTableCutThroughCenteredCell() {
        // [한글] 칸 속 셀 나눔 표의 쪽 끝 행에 가운데 정렬 칸이 있어도 줄 사이에서 자른다 (C++ 시험과 같음)
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        double atPlain = TableRenderer.cut(ctx, nestedLabelTable(false), 0, 13400, 20000);
        double atCentred = TableRenderer.cut(ctx, nestedLabelTable(true), 0, 13400, 20000);
        check(Math.abs(atCentred - atPlain) < 1, "a nested row with a centred cell is cut between lines like a plain row");
    }

    private static void testSpannedRowSplitsWhenFirstLineFits() {
        // [한글] 쪽 끝에 걸친 한 줄짜리 가운데 정렬 행이라도, 그 행에서 시작해 아래 행까지 합친 한 줄짜리 칸의 줄이 위에
        // 붙여 놓았을 때 줄 간격까지 쪽 끝 위에 들어가면 행을 통째로 넘기지 않고 나눈다 (한컴 2024). 줄 간격이
        // 쪽 끝을 넘으면 전처럼 통째로 넘긴다.
        // A centred one-line row with a cell spanning down splits when that cell's first line fits at the top.
        IntFunction<TableControl> make = spacing -> {
            TableControl t = new TableControl();
            t.rows = 3;
            t.cols = 2;
            t.pageBreak = 2;
            t.placement.width = 10000;
            t.placement.height = 9000;
            int[][] cells = {{0, 0, 1}, {0, 1, 1}, {1, 0, 2}, {1, 1, 1}, {2, 1, 1}};
            for (int[] rc : cells) {
                TableCell c = new TableCell();
                c.row = rc[0]; c.col = rc[1]; c.rowSpan = rc[2]; c.width = 5000; c.height = 3000 * rc[2];
                c.vertAlign = 1;
                c.listIndex = t.lists.size();
                t.cells.add(c);
                Paragraph p = new Paragraph();
                p.text = "x";
                LineSeg seg = new LineSeg();
                seg.lineHeight = 1000;
                seg.textHeight = 1000;
                seg.lineSpacing = spacing;
                seg.segmentWidth = 4000;
                p.lineSegs.add(seg);
                t.lists.add(new ArrayList<>(Arrays.asList(p)));
            }
            return t;
        };
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        // 둘째 행 3000~6000: 오른쪽 칸의 가운데 줄 4000~5000 은 쪽 끝 4600 에 걸치지만, 합친 왼쪽 칸의 첫 줄을
        // 위에 붙이면 3000~4000 이라 들어간다.
        double at = TableRenderer.cut(ctx, make.apply(0), 0, 4600, 40000);
        check(at > 3000.5, "a row with a cell spanning down splits when that cell's first line fits");
        check(TableRenderer.cut(ctx, make.apply(700), 0, 4600, 40000) > 3000.5, "the first line's spacing need not fit");
        at = TableRenderer.cut(ctx, make.apply(700), 0, 3800, 40000);
        check(Math.abs(at - 3000) < 0.5, "the row moves whole when the first line does not fit");
    }

    private static double sectionGapRegionTop(int breakType) {
        Document doc = new Document();
        doc.sections.add(new Section());
        Section sec = doc.sections.get(0);
        SectionDefControl def = new SectionDefControl();
        def.columnGap = 1134;
        sec.sectionDef = def;
        IntFunction<Paragraph> para = vp -> {
            Paragraph p = new Paragraph();
            p.text = "x";
            LineSeg seg = new LineSeg();
            seg.vertPos = vp;
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.lineSpacing = 600;
            seg.segmentWidth = 10000;
            p.lineSegs.add(seg);
            return p;
        };
        sec.paragraphs.add(para.apply(0));
        sec.paragraphs.add(para.apply(1600));
        Paragraph next = para.apply(0);
        next.breakType = breakType;
        GenericControl cold = new GenericControl(ControlKind.COLUMN_DEF, Document.ctrlId('c', 'o', 'l', 'd'));
        cold.columnCount = 2;
        cold.columnGap = 1000;
        next.controls.add(cold);
        sec.paragraphs.add(next);
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        ArrayList<PageLayout> pages = new Paginator(ctx).paginate();
        if (pages.size() != 1 || pages.get(0).lines.size() != 3) return -1;
        return pages.get(0).lines.get(2).y - pages.get(0).bodyY;
    }

    private static void testColumnRegionUsesSectionGap() {
        // [한글] 나누기 표시 없이 문단 안에서 단 정의가 바뀌고 저장된 첫 줄 위치가 0으로 다시 시작하면, 새 단 구역은
        // 앞 줄의 아래 끝(줄 간격은 빼고)에서 구역 정의의 '단 사이 간격'만큼 아래에서 시작한다 (한컴 2024).
        // 다단 나누기로 시작한 구역도 같다.
        // A column region starts the section's column-region spacing below the previous lines, whether a
        // changed column definition or a column-region break starts it.
        // 앞 줄은 1600~2600: 새 구역은 2600 + 1134 에서 시작한다 (줄 간격을 더한 3200 이 아니다).
        check(Math.abs(sectionGapRegionTop(0) - 3734) < 0.5, "a column definition changed without a break uses the section's region gap");
        check(Math.abs(sectionGapRegionTop(2) - 3734) < 0.5, "a column-region break uses the section's region gap");
    }

    private static void testRowWithSpanningCellMovesWhole() {
        // [한글] 쪽 끝에 걸친 행에 그 행에서 시작해 아래로 걸친 칸이 있어도, 한 줄짜리 칸들과 걸친 칸의 첫 줄이
        // (정렬한 자리에서) 모두 쪽에 들어가지 않으면 행을 통째로 다음 쪽으로 넘긴다 (한컴 2024).
        // A row whose one-line cells and spanning cell's first line all miss the page end moves whole.
        IntFunction<Paragraph> line = vp -> {
            Paragraph p = new Paragraph();
            p.text = "x";
            LineSeg seg = new LineSeg();
            seg.vertPos = vp;
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.segmentWidth = 2000;
            p.lineSegs.add(seg.copy());
            return p;
        };
        TableControl t = new TableControl();
        t.rows = 3;
        t.cols = 2;
        t.pageBreak = 2;
        t.placement.width = 6000;
        t.placement.height = 9000;
        for (int col = 0; col < 2; col++) {
            TableCell c = new TableCell();
            c.row = 0; c.col = col; c.width = 3000; c.height = 3000; c.listIndex = col; c.vertAlign = 1;
            t.cells.add(c);
            t.lists.add(new ArrayList<>(Arrays.asList(line.apply(0))));
        }
        TableCell span = new TableCell();  // 둘째 행에서 시작해 셋째 행까지, 세 줄 가운데 정렬 (첫 줄 4500~5500)
        span.row = 1; span.col = 0; span.rowSpan = 2; span.width = 3000; span.height = 6000; span.listIndex = 2; span.vertAlign = 1;
        t.cells.add(span);
        t.lists.add(new ArrayList<>(Arrays.asList(line.apply(0), line.apply(1000), line.apply(2000))));
        for (int row = 1; row < 3; row++) {
            TableCell c = new TableCell();
            c.row = row; c.col = 1; c.width = 3000; c.height = 3000; c.listIndex = 2 + row; c.vertAlign = 1;
            t.cells.add(c);
            t.lists.add(new ArrayList<>(Arrays.asList(line.apply(0))));
        }
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        double at = TableRenderer.cut(ctx, t, 0, 3800, 40000);
        check(Math.abs(at - 3000) < 0.5, "a row starting a spanning cell moves whole when no first line fits");
    }


    private static void testSameStoredLineInParagraph() {
        // A later line of one paragraph stored at the same position as the line before it (a cell
        // stored with height 0) follows that line instead of printing on top of it.
        // [한글] 한 문단 안 둘째 줄이 첫 줄과 같은 저장 위치이면 겹치지 않게 앞 줄 다음에 놓는다.
        Document doc = new Document();
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        ArrayList<Paragraph> list = Lists.filled(1, Paragraph::new);
        list.get(0).text = Str.repeat('x', 81);
        int[] vps = {0, 0, 1920};
        int[] starts = {0, 39, 78};
        for (int i = 0; i < 3; i++) {
            LineSeg seg = new LineSeg();
            seg.textStart = starts[i];
            seg.vertPos = vps[i];
            seg.lineHeight = 1200;
            seg.textHeight = 1200;
            seg.lineSpacing = 720;
            seg.segmentWidth = 40712;
            list.get(0).lineSegs.add(seg);
        }
        ArrayList<DoubleList> tops = ParagraphRenderer.lineTops(ctx, list, 40712, null);
        boolean ok = tops.size() == 1 && tops.get(0).size() == 3 && Math.abs(tops.get(0).get(1) - 1920) < 0.5
                && tops.get(0).get(2) >= tops.get(0).get(1) + 1920 - 0.5;
        check(ok, "lines stored at the same position in one paragraph do not overlap");
    }

    private static ByteList hexBytes(String hex) {
        ByteList out = new ByteList();
        for (int i = 0; i + 1 < hex.length(); i += 2) {
            out.add((int) Str.parseHex(Str.substr(hex, i, 2), 0) & 0xFF);
        }
        return out;
    }

    private static final String HAANSOFT_BATANG_NAME = "한컴바탕";
    private static final String HANYANG_NAME = "한양신명조";
    private static final String NANUM_NAME = "나눔고딕";

    // [한글] 글꼴 하나, 글자 모양 하나, 문단 모양 하나인 문서. A document with one face and one paragraph shape.
    private static Document oneFaceDocument(String face, long paraAttr, int leftMargin) {
        Document doc = new Document();
        FaceName f = new FaceName();
        f.name = face;
        for (int l = 0; l < Lang.LANG_COUNT; l++) doc.docInfo.faceNames[l].add(f);
        doc.docInfo.charShapes.add(new CharShape());
        ParaShape ps = new ParaShape();
        ps.attr1 = paraAttr;
        ps.leftMargin = leftMargin;
        doc.docInfo.paraShapes.add(ps);
        return doc;
    }

    private static Paragraph textLines(String text, int width, int... starts) {
        Paragraph p = new Paragraph();
        p.text = text;
        for (int i = 0; i < starts.length; i++) {
            LineSeg s = new LineSeg();
            s.textStart = starts[i];
            s.vertPos = i * 1600;
            s.lineHeight = 1000;
            s.textHeight = 1000;
            s.lineSpacing = 600;
            s.segmentWidth = width;
            p.lineSegs.add(s);
        }
        return p;
    }

    private static ArrayList<LineLayout.Item> firstLine(Document doc, Paragraph p) {
        RenderContext ctx = new RenderContext(doc, new FontManager());
        return LineLayout.layout(ctx, p, p.lineSegs, 0, p.lineSegs.get(0).segmentWidth);
    }

    private static void testMeasuredFaceWidths() {
        // [한글] 한컴 2024 PDF에서 잰 글자 폭과 글꼴 대신하기 (C++ 시험과 같음).
        final int batang = HancomMetrics.find(HAANSOFT_BATANG_NAME);
        final int hanyang = HancomMetrics.find(HANYANG_NAME);
        final int malgun = HancomMetrics.find("맑은 고딕");
        check(HancomMetrics.find(NANUM_NAME) == batang, "a Korean face Hancom lacks is set in Haansoft Batang");
        check(HancomMetrics.find(HANYANG_NAME, 1, "") == batang, "an old face recorded as TrueType falls back to Haansoft Batang");
        check(HancomMetrics.find(HANYANG_NAME, 1, HANYANG_NAME) == hanyang, "a substitute that is an old face keeps its widths");
        check(HancomMetrics.find(HANYANG_NAME, 2, "") == hanyang, "an HFT face keeps its own widths");
        check(HancomMetrics.oldHancomFont(HancomMetrics.find(NANUM_NAME, 2, "")), "an unknown HFT face uses the old faces' widths");
        check(HancomMetrics.boldExtra(hanyang, 0xAC00) == 50 && HancomMetrics.boldExtra(hanyang, ' ') == 0
                && HancomMetrics.boldExtra(malgun, 0xAC00) == 0, "only the old faces grow in bold, and not their spaces");
        check(HancomMetrics.ownWidths(HAANSOFT_BATANG_NAME, batang) && !HancomMetrics.ownWidths(NANUM_NAME, batang)
                && !HancomMetrics.ownWidths(HANYANG_NAME, hanyang), "a stand-in or an old face has no widths of its own");
        check(HancomMetrics.width(hanyang, 0x25CB) == 1000 && HancomMetrics.width(hanyang, 0x2027) == 500,
                "symbols of the old faces take a full cell, the hyphenation point half");
    }

    private static void testSymbolShapes() {
        // [한글] 글꼴에 없는 한컴 기호는 도형으로 그린다.
        FontSet set = new FontManager().resolve("바탕", false, false);
        check(set.drawsShape(0xF0806) && !set.drawsShape(0xAC00), "a private-use box line is drawn as a shape");
        check(Math.abs(TextPainter.advance(set, 0xF0806, 1000, 1.0) - 500) < 0.01, "a box line takes half an em");
        DoubleList b = new DoubleList();
        check(hwpimg.font.SymbolShapes.path(0x25FC, 0, 0, 1000, 1.0).bounds(b) && Math.abs(b.get(0) - 237) < 0.01
                && Math.abs(b.get(2) - 747) < 0.01 && Math.abs(b.get(3) + 30) < 0.01, "a medium black square has its measured size");
        check(FontSet.boxedSyllable(FontSet.CIRCLED_WOO) == 0xC6B0 && FontSet.inCircle(FontSet.CIRCLED_WOO),
                "the postcode mark is a syllable in a circle");
        int[] dot = {0}, point = {0}, box = {0}, lone = {0};
        set.find(0xB7, dot);
        set.find(0x2027, point);
        set.find(0x25A1, box);
        set.find(0xD834, lone);
        check(dot[0] != 0 && dot[0] == point[0], "a hyphenation point is drawn as a middle dot");
        check(box[0] != 0 && box[0] == lone[0], "a lone surrogate is drawn as a white square");
    }

    private static void testLineSpacesAndTabs() {
        // [한글] 넘치는 줄은 빈칸부터 좁히고, 줄 첫머리 빈칸은 늘리지 않으며, 나눔 정렬은 낱말 사이만 벌리고, 탭 자리는
        // 왼쪽 여백이 시작하는 곳에서 잰다.
        final String seven = "가나다라 마바사"; // 빈칸 하나, 7500
        Document doc = oneFaceDocument(HAANSOFT_BATANG_NAME, 20L << 9, 0);
        ArrayList<LineLayout.Item> it = firstLine(doc, textLines(seven, 7450, 0));
        check(Math.abs(it.get(4).width - 450) < 1 && Math.abs(it.get(0).squeeze - 1) < 1e-9, "an overfull line narrows its spaces first");
        it = firstLine(doc, textLines(seven, 7000, 0));
        check(Math.abs(it.get(4).width - 400) < 1 && Math.abs(it.get(0).squeeze - (1 - 400.0 / 7000)) < 1e-6,
                "past the minimum space the characters narrow too");
        it = firstLine(doc, textLines(" 가 나 다", 4000, 0, 5));
        check(Math.abs(it.get(0).width - 500) < 1 && Math.abs(it.get(2).width - 1500) < 1, "a space at the start of a justified line is not spread");
        CharStyle st = new RenderContext(doc, new FontManager()).style(0, Lang.LANG_LATIN);
        check(Math.abs(LineLayout.advance(st, 0xA0, 1000) - 500) < 0.5, "a non-breaking space is half an em");
        doc = oneFaceDocument(HAANSOFT_BATANG_NAME, 5L << 2, 0);
        it = firstLine(doc, textLines("가나", 4000, 0));
        check(Math.abs(it.get(1).x - 1000) < 1, "a divided line without spaces stays left");
        it = firstLine(doc, textLines("가나 다", 5000, 0));
        check(Math.abs(it.get(1).x - 1000) < 1 && Math.abs(it.get(3).x - 4000) < 1, "a divided line spreads its words");
        doc = oneFaceDocument(HAANSOFT_BATANG_NAME, 1L << 2, 1000);
        hwpimg.model.TabDef tabs = new hwpimg.model.TabDef();
        hwpimg.model.TabStop stop = new hwpimg.model.TabStop();
        stop.position = 4000;
        tabs.stops.add(stop);
        doc.docInfo.tabDefs.add(tabs);
        it = firstLine(doc, textLines("가\t나", 20000, 0));
        check(Math.abs(it.get(2).x - 3000) < 1, "a tab stop counts from where the left margin starts");
    }

    private static boolean linesBrokenAgain(String face, int width) {
        Document doc = oneFaceDocument(face, 0, 0);
        Paragraph p = textLines(Str.repeat('가', 24), width, 0, 12);
        RenderContext ctx = new RenderContext(doc, new FontManager());
        ctx.lineSegs(p, width);
        return ctx.synthesized(p);
    }

    private static void testStoredLinesFarTooWide() {
        // [한글] 자기 폭 표가 있는 글꼴의 줄이 너비의 1.125배를 넘으면 문단의 줄을 다시 나눈다.
        check(linesBrokenAgain(HAANSOFT_BATANG_NAME, 10000), "a line 1.2 times its width is broken again");
        check(!linesBrokenAgain(HAANSOFT_BATANG_NAME, 11000), "a line 1.09 times its width keeps its break");
        check(!linesBrokenAgain(NANUM_NAME, 10000), "a face set in a stand-in keeps its stored lines");
    }

    private static int columnBreakPages(int columnType) {
        Document doc = new Document();
        Section sec = new Section();
        doc.sections.add(sec);
        for (int i = 0; i < 3; i++) {
            Paragraph p = textLines("x", 10000, 0);
            if (i > 0) p.breakType = 8;
            if (i == 0) {
                GenericControl cold = new GenericControl(ControlKind.COLUMN_DEF, Document.ctrlId('c', 'o', 'l', 'd'));
                cold.columnCount = 2;
                cold.columnGap = 1000;
                cold.columnType = columnType;
                p.controls.add(cold);
            }
            sec.paragraphs.add(p);
        }
        return new Paginator(new RenderContext(doc, new FontManager())).paginate().size();
    }

    private static void testBalancedColumnBreaks() {
        // [한글] 배분 다단의 마지막 단에서 단을 나누면 새 쪽이 아니라 그 아래에서 단을 다시 시작한다.
        check(columnBreakPages(1) == 1, "balanced columns go on below after their last column");
        check(columnBreakPages(0) == 2, "ordinary columns go on on the next page");
    }

    private static void testNoteSeparatorLength() {
        // [한글] 각주 구분선 길이: 5 cm, 2 cm, 단의 1/3, 단 너비.
        NoteShape ns = new NoteShape();
        check(ns.separatorLength(40000) == 14173 && ns.separatorLength(9000) == 9000, "the default separator is 5 cm, within the column");
        ns.lineLength = -2;
        check(ns.separatorLength(40000) == 5669, "separator length -2 is 2 cm");
        ns.lineLength = -3;
        check(ns.separatorLength(39000) == 13000, "separator length -3 is a third of the column");
        ns.lineLength = -4;
        check(ns.separatorLength(39000) == 39000, "separator length -4 is the column");
    }

    private static void testLargeImageFillIsReduced() {
        // [한글] 원래 크기로 채우는 그림이 상자보다 크면 상자에 맞춰 줄인다.
        Bitmap img = new Bitmap(400, 10, Bitmap.argb(255, 255, 0, 0));
        for (int y = 0; y < 10; y++) {
            for (int x = 200; x < 400; x++) img.set(x, y, Bitmap.argb(255, 0, 0, 255));
        }
        Bitmap bmp = new Bitmap(100, 100, Bitmap.argb(255, 255, 255, 255));
        Device dev = new Device(bmp, new FontManager().glyphCache(), 72);
        BorderPainter.drawImageFill(dev, img, 9, 0, 0, 10000, 10000); // 왼쪽 가운데
        final int left = bmp.get(10, 50), right = bmp.get(90, 50);
        check(((left >> 16) & 0xFF) > 200 && (right & 0xFF) > 200 && ((right >> 16) & 0xFF) < 50, "a picture fill wider than the box is reduced to it");
    }

    private static void testLineMetrics() {
        int hcr = HancomMetrics.find("함초롬바탕"); // 함초롬바탕
        check(hcr >= 0, "Hancom metrics know HCR Batang");
        check(HancomMetrics.width(hcr, 0xAC00) == 970, "HCR Batang Hangul width");
        check(HancomMetrics.width(hcr, ' ') == 300, "HCR Batang's own space is 0.3 em");
        check(HancomMetrics.find("times new roman") == HancomMetrics.find("Times New Roman"),
                "face lookup ignores case");
        check(HancomMetrics.width(HancomMetrics.find("Times New Roman"), 0xAC00) == 1000,
                "Hangul in a Latin font takes Haansoft Batang's width");
        check(HancomMetrics.find("Unknown Latin Face") < 0, "unknown Latin face");
        String t = "가나 abc(다)"; // 가나 abc(다)
        check(LineBreaker.canBreakBefore(t, 3, 0, 0), "break after a space");
        check(!LineBreaker.canBreakBefore(t, 1, 0, 0), "word unit keeps Hangul words");
        check(LineBreaker.canBreakBefore(t, 1, 0, 1), "character unit splits Hangul");
        check(!LineBreaker.canBreakBefore(t, 4, 0, 1), "Latin words stay whole");
        check(!LineBreaker.canBreakBefore(t, 8, 0, 1), "no line starts with a closing bracket");
        check(!LineBreaker.canBreakBefore(t, 7, 0, 1), "no line ends with an opening bracket");
        // [한글] HWPX 숨은 하이픈: 폭 없이 안 보이고, 그 뒤에서 영문 단어를 나눌 수 있다. 글 속 U+00AD 는 보인다.
        String soft = "Word" + Document.SOFT_HYPHEN + "processor";
        check(LineBreaker.canBreakBefore(soft, 5, 0, 0), "break after a soft hyphen");
        check(!LineBreaker.canBreakBefore(soft, 4, 0, 0), "no break before a soft hyphen");
        // 저장된 줄에서 확인한 규칙 / rules read from stored lines
        check(LineBreaker.canBreakBefore("----", 2, 2, 1), "character unit splits a run of hyphens");
        check(!LineBreaker.canBreakBefore("----", 2, 0, 1), "word unit keeps a run of hyphens");
        check(LineBreaker.canBreakBefore("BAS(\uBE4C\uB529)", 3, 0, 1), "break before a bracket that holds Hangul");
        check(!LineBreaker.canBreakBefore("unit(SU)", 4, 0, 1), "no break before a bracket that holds Latin");
        check(LineBreaker.canBreakBefore("\uC81C\u318D\uAC1C", 1, 0, 1), "break before the letter used as a middle dot");
        check(!LineBreaker.canBreakBefore("\uC81C\u318D\uAC1C", 1, 0, 0), "word unit keeps the letter used as a middle dot");
        check(LineBreaker.canBreakBefore("5\uFF5E9", 2, 0, 1), "break after a full-width tilde");
        check(!LineBreaker.canBreakBefore("5\uFF5E9", 1, 0, 1), "no break before a full-width tilde");
        check(!LineBreaker.canBreakBefore("<\uC81C", 1, 0, 1), "no line ends with a less-than sign");
        check(TextPainter.isInvisible(Document.SOFT_HYPHEN), "a soft hyphen is not drawn inside a line");
        check(!TextPainter.isInvisible(0xAD), "a U+00AD in the text is drawn");
        // [한글] 한 자리 네모 숫자 (U+F02B6 = 네모 6), 두 자리 네모 10.
        int[] frame = {0};
        check(LineLayout.circledNumber(new String(Character.toChars(0xF02B6)), frame) == 6 && frame[0] == 3,
                "one-digit boxed number");
        check(LineLayout.circledNumber(new String(Character.toChars(0xF02BA)) + new String(Character.toChars(0xF02C3)),
                frame) == 10 && frame[0] == 3, "two-digit boxed number");
    }

    private static void testCrypto() {
        // FIPS-197 appendix C vectors.
        ByteList block = hexBytes("00112233445566778899aabbccddeeff");
        Aes a128 = new Aes(hexBytes("000102030405060708090a0b0c0d0e0f"));
        a128.encryptBlock(block.a, 0);
        check(block.equals(hexBytes("69c4e0d86a7b0430d8cdb78070b4c55a")), "aes-128 encrypt");
        a128.decryptBlock(block.a, 0);
        check(block.equals(hexBytes("00112233445566778899aabbccddeeff")), "aes-128 decrypt");
        Aes a256 = new Aes(hexBytes("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f"));
        a256.encryptBlock(block.a, 0);
        check(block.equals(hexBytes("8ea2b7ca516745bfeafc49904b496089")), "aes-256 encrypt");
        a256.decryptBlock(block.a, 0);
        check(block.equals(hexBytes("00112233445566778899aabbccddeeff")), "aes-256 decrypt");
        ByteList abc = ByteList.values('a', 'b', 'c');
        check(Sha.sha1(abc).equals(hexBytes("a9993e364706816aba3e25717850c26c9cd0d89d")), "sha-1");
        check(Sha.sha256(abc).equals(hexBytes("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad")),
                "sha-256");
        ByteList pw = ByteList.values('p', 'a', 's', 's', 'w', 'o', 'r', 'd');
        ByteList salt = ByteList.values('s', 'a', 'l', 't');
        check(Sha.pbkdf2(Sha.Algorithm.SHA1, pw, salt, 2,
                20).equals(hexBytes("ea6c014dc72d6f8ccd1ed92ace1d41f0d8de8957")), "pbkdf2-hmac-sha1 (RFC 6070)");
        check(Sha.pbkdf2(Sha.Algorithm.SHA256, pw, salt, 1,
                32).equals(hexBytes("120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b")),
                "pbkdf2-hmac-sha256");
        check(OdfCrypto.base64("SGVsbG8=").equals(ByteList.values('H', 'e', 'l', 'l', 'o')), "base64");
        // HWP 5.0 password stream (AES-128 CFB-1), vector shared with other HWP readers.
        ByteList cipher = new ByteList();
        for (int i = 0; i < 32; i++) {
            cipher.add(i & 0xFF);
        }
        check(HwpCrypto.decryptHwp5Stream(cipher,
                HwpCrypto.hwp5PasswordKey("helloworld")).equals(hexBytes("00013eec903dbc26faff9c6cfb354800bcaa147b0ed15c32211737fa971de379")), "hwp5 password stream");
    }

    private static void testHwp3() {
        // FIPS 46 worked example (key 133457799BBCDFF1).
        ByteList key = hexBytes("133457799bbcdff1");
        Des des = new Des(key.a);
        ByteList block = hexBytes("0123456789abcdef");
        des.encryptBlock(block.a, 0);
        check(block.equals(hexBytes("85e813540f0ab405")), "des encrypt");
        des.decryptBlock(block.a, 0);
        check(block.equals(hexBytes("0123456789abcdef")), "des decrypt");
        // Johab: 0x8861 is the syllable "가".
        StringBuilder out = new StringBuilder();
        check(Johab.decode(0x8861, out) && out.toString().equals("가"), "johab syllable");
        String sig = "HWP Document File V3.00 \u001A\u0001\u0002\u0003\u0004\u0005";
        ByteList head = ByteList.utf8Bytes(sig);
        head.resize(2048, 0);
        check(Hwp3Parser.isHwp3(head), "hwp3 signature detected");
        head.set(0, 'X');
        check(!Hwp3Parser.isHwp3(head), "non-hwp3 rejected");
    }

    private static boolean contains(ByteList data, String what) {
        return Lists.indexOf(data, what, 0) >= 0;
    }

    private static void testVectorPdf() {
        FontManager fonts = new FontManager();
        FontSet set = fonts.resolve("바탕", false, false); // 바탕
        int[] glyph = {0};
        int face = set.find(0xAC00, glyph); // 가
        FontFace ff = set.faces().get(face);
        check(glyph[0] != 0, "font has a glyph for the vector test");
        // Subset keeps the glyph's outline at the same index and is much smaller than the font.
        Set<Integer> used = new TreeSet<>();
        used.add(glyph[0]);
        ByteList sub = FontSubsetter.subset(ff.font(), used);
        ByteList data = sub.copy();
        TrueTypeFont back = TrueTypeFont.load(data, 0);
        Path a = new Path();
        Path b = new Path();
        ff.font().appendOutline(glyph[0], a);
        back.appendOutline(glyph[0], b);
        check(back.numGlyphs() == ff.font().numGlyphs() && a.coords().equals(b.coords()),
                "subset font keeps the glyph");
        check(sub.size() * 10 < ff.font().data().size(), "subset font is small");
        PdfVectorWriter w = new PdfVectorWriter();
        w.beginPage(59528, 84188);
        Path rect = new Path();
        rect.addRect(7200, 7200, 14400, 7200);
        w.fillPath(rect, Rasterizer.NONZERO, Bitmap.argb(128, 255, 0, 0));
        w.strokeLine(0, 0, 7200, 7200, 50, Bitmap.argb(255, 0, 0, 0), DoubleList.values(100, 100));
        w.pushClip(0, 0, 30000, 30000, null);
        Bitmap img = new Bitmap(2, 2, Bitmap.argb(255, 0, 128, 255));
        img.set(0, 0, 0);
        w.drawImage(img, 0, 0, 2, 2, 100, 100, 7200, 7200);
        w.drawImage(img, 0, 0, 2, 2, 9000, 100, 7200, 7200);
        w.popClip();
        w.drawGlyph(ff, glyph[0], 0xAC00, 7200, 14400, 1000, 1.0, 0, Bitmap.argb(255, 0, 0, 0), 0);
        w.endPage();
        ByteList out = w.finish();
        String head = out.utf8(0, 8);
        check(head.equals("%PDF-1.4"), "vector PDF header");
        check(contains(out, "/FontFile2") && contains(out, "/ToUnicode") && contains(out, "/Identity-H"),
                "vector PDF embeds the font with a ToUnicode map");
        check(contains(out, "/SMask") && contains(out, "/GS128"), "vector PDF keeps transparency");
        int images = 0;
        String tag = "/Subtype /Image /Width 2";
        for (int at = Lists.indexOf(out, tag, 0); at >= 0; at = Lists.indexOf(out, tag, at + 1)) {
            images++;
        }
        check(images == 2, "a picture drawn twice is stored once (plus its mask)");

        // [한글] 같은 글리프를 두 글자로 쓰면(글꼴에 없는 ▸ 를 ▶ 글리프로 글자 층에 넣을 때) 글꼴을 한 벌 더 넣어
        // ToUnicode 가 두 글자를 모두 제 글자로 적는다. 같은 글자를 다시 쓰면 벌을 늘리지 않는다.
        PdfVectorWriter w2 = new PdfVectorWriter();
        w2.beginPage(59528, 84188);
        w2.drawGlyph(ff, glyph[0], 0x25B6, 7200, 14400, 1000, 1.0, 0, Bitmap.argb(255, 0, 0, 0), 0);
        w2.drawTextOnly(ff, glyph[0], 0x25B8, 9000, 14400, 1000, 1.0, 0);
        w2.drawGlyph(ff, glyph[0], 0x25B6, 11000, 14400, 1000, 1.0, 0, Bitmap.argb(255, 0, 0, 0), 0);
        w2.endPage();
        ByteList two = w2.finish();
        int maps = 0;
        for (int at = Lists.indexOf(two, "/ToUnicode", 0); at >= 0; at = Lists.indexOf(two, "/ToUnicode", at + 1)) {
            maps++;
        }
        check(maps == 2, "one glyph used for two characters maps each to its own character");
    }

    private static void testVectorPdfSample(String dir) {
        try {
            Document doc = DocumentLoader.loadFile(dir + "/sample.hwp", "");
            DocumentRenderer r = new DocumentRenderer(doc, new FontManager());
            RenderOptions o = new RenderOptions();
            o.format = ImageFormat.PDF;
            o.vectorPdf = true;
            ByteList pdf = r.renderVectorPdf(0, r.pageCount() - 1, o);
            check(contains(pdf, "/Count 3") && contains(pdf, "/FontFile2"), "sample as vector PDF");
        } catch (RuntimeException error) {
            HwpException e = HwpException.of(error);
            check(false, e.getMessage());
        }
    }

    private static void testSpacingPushedEmptyParagraphStays() {
        // [한글] 앞 줄은 본문 안에서 끝났는데 그 줄 간격 때문에 저장 위치가 본문 아래로 밀린 빈 문단은,
        // 다음 문단이 저장된 배치에서 새 쪽에서 시작하면 이 쪽에 남는다 (빈 쪽을 만들지 않는다).
        // 줄을 이어 배치하는 경우(글자처럼 취급한 큰 개체 뒤)에도 저장된 위치로 판단한다.
        // An empty paragraph pushed below the body only by the previous line's spacing stays on the
        // page, also where lines are laid out one after another.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        Section sec = doc.sections.get(0);
        ParaFn2 para = (text, vp, lh, ls) -> {
            Paragraph p = new Paragraph();
            p.text = text;
            LineSeg seg = new LineSeg();
            seg.vertPos = vp;
            seg.lineHeight = lh;
            seg.textHeight = lh;
            seg.lineSpacing = ls;
            seg.segmentWidth = 10000;
            p.lineSegs.add(seg);
            return p;
        };
        // 저장된 줄보다 훨씬 큰 글자처럼 취급한 표: 여기부터 줄을 이어 배치한다.
        Paragraph lead = para.call(Str.repeat(Document.OBJECT_CHAR, 1), 0, 1000, 600);
        TableControl table = new TableControl();
        table.rows = 1;
        table.cols = 1;
        table.placement.attr = 1; // 글자처럼 취급
        table.placement.width = 10000;
        table.placement.height = 6000;
        TableCell cell = new TableCell();
        cell.width = 10000;
        cell.height = 6000;
        table.cells.add(cell);
        lead.controls.add(table);
        sec.paragraphs.add(lead);
        sec.paragraphs.add(para.call("x", 1600, 56000, 20000)); // 본문(65764) 안에서 끝나는 큰 줄
        splitLine(Lists.back(sec.paragraphs), 4);
        sec.paragraphs.add(para.call("", 77600, 1000, 600)); // 줄 간격만큼 밀려 본문 아래에 저장
        sec.paragraphs.add(para.call("y", 0, 1000, 600)); // 저장된 배치는 새 쪽에서 시작
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Paginator pager = new Paginator(ctx);
        ArrayList<PageLayout> pages = pager.paginate();
        check(pages.size() == 2 && !pages.get(1).lines.isEmpty()
                && pages.get(1).lines.get(0).para == sec.paragraphs.get(3),
                "an empty paragraph pushed below the body by line spacing stays on its page");
    }

    private static void testLastEmptyParagraphOpensPage() {
        // [한글] 문서 끝의 빈 문단을 저장된 배치가 새 쪽 맨 위에 두었으면(앞 쪽에 자리가 없어서)
        // 한컴 2024는 그 빈 쪽을 찍는다. The empty paragraph ending the document, stored at the top
        // of a new page, opens that page (Hancom 2024).
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        Section sec = doc.sections.get(0);
        ParaFn3 para = (text, vp, lh) -> {
            Paragraph p = new Paragraph();
            p.text = text;
            LineSeg seg = new LineSeg();
            seg.vertPos = vp;
            seg.lineHeight = lh;
            seg.textHeight = lh;
            seg.lineSpacing = 0;
            seg.segmentWidth = 10000;
            p.lineSegs.add(seg);
            return p;
        };
        sec.paragraphs.add(para.call("x", 0, 65000)); // 쪽을 거의 채운 줄
        splitLine(Lists.back(sec.paragraphs), 4);
        sec.paragraphs.add(para.call("", 0, 1000)); // 저장된 배치는 새 쪽 맨 위
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Paginator pager = new Paginator(ctx);
        ArrayList<PageLayout> pages = pager.paginate();
        check(pages.size() == 2, "the empty last paragraph stored on a new page opens that page");
    }

    private static void testLineStoredBackOverBlankLinesStays() {
        // [한글] 저장 위치가 앞 줄보다 위로 돌아갔어도 겹치는 앞 줄이 본문 아래로 넘친 빈 문단뿐이고 그 앞 글줄 아래에서
        // 시작해 쪽에 들어가면 같은 쪽에 둔다 (장 제목 한 줄만 있는 쪽을 만들지 않는다).
        // A line stored back over blank lines only stays on the page.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        Section sec = doc.sections.get(0);
        ParaFn3 para = (text, vp, lh) -> {
            Paragraph p = new Paragraph();
            p.text = text;
            LineSeg seg = new LineSeg();
            seg.vertPos = vp;
            seg.lineHeight = lh;
            seg.textHeight = lh;
            seg.segmentWidth = 10000;
            p.lineSegs.add(seg);
            return p;
        };
        sec.paragraphs.add(para.call("x", 0, 60000));
        splitLine(Lists.back(sec.paragraphs), 4);
        sec.paragraphs.add(para.call("", 65000, 1000)); // 본문(65764) 아래로 넘친 빈 문단
        sec.paragraphs.add(para.call("title", 61000, 1000)); // 빈 문단 위로 돌아간 장 제목
        sec.paragraphs.add(para.call("y", 0, 1000)); // 새 쪽
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Paginator pager = new Paginator(ctx);
        ArrayList<PageLayout> pages = pager.paginate();
        check(pages.size() == 2 && pages.get(0).lines.size() == 6,
                "a line stored back over blank lines only stays on its page");
    }

    private static void testTableWithOnlyTitleRowsFittingMoves() {
        // [한글] 표의 첫 조각에 반복되는 제목 행만 들어가면 다음 쪽에서 시작한다.
        // A table whose first part would hold only its repeated title rows starts on the next page.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        Section sec = doc.sections.get(0);
        LineSeg seg = new LineSeg();
        seg.lineHeight = 60000;
        seg.textHeight = 60000;
        seg.segmentWidth = 10000;
        Paragraph first = new Paragraph();
        first.text = "x";
        first.lineSegs.add(seg.copy());
        sec.paragraphs.add(first);
        splitLine(Lists.back(sec.paragraphs), 4);
        TableControl table = new TableControl();
        table.rows = 10;
        table.cols = 1;
        table.pageBreak = 1;
        table.repeatHeader = true;
        table.placement.attr = (2L << 3) | (1L << 13) | (1L << 21); // 문단 기준, 위아래 배치
        table.placement.width = 10000;
        table.placement.height = 30000;
        for (int r = 0; r < 10; r++) {
            TableCell c = new TableCell();
            c.row = r;
            c.width = 10000;
            c.height = 3000;
            c.header = r == 0;
            table.cells.add(c);
        }
        Paragraph host = new Paragraph();
        host.text = "y" + Str.repeat(Document.OBJECT_CHAR, 1);
        host.controls.add(table);
        seg.vertPos = 61500;
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        host.lineSegs.add(seg);
        sec.paragraphs.add(host);
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Paginator pager = new Paginator(ctx);
        ArrayList<PageLayout> pages = pager.paginate();
        check(pages.size() == 2 && pages.get(0).blocks.isEmpty() && pages.get(1).blocks.size() == 1
                && pages.get(1).blocks.get(0).sliceTop <= 0,
                "a table with only its title rows fitting starts on the next page");
    }

    private static void testShortFootnoteSplitsAtPageEnd() {
        // [한글] 각주가 쪽 아래에 다 들어가지 않으면 짧은 각주도 들어가는 줄까지 이 쪽에 두고 나머지 줄을
        // 다음 쪽에 잇는다 (한컴 2024). 통째로 다음 쪽으로 넘기면 그 쪽 본문과 겹친다.
        // A short footnote that does not fit whole keeps the lines that fit and continues on the next page.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        Section sec = doc.sections.get(0);
        GenericControl note = new GenericControl(ControlKind.FOOTNOTE, Document.ctrlId('f', 'n', ' ', ' '));
        ArrayList<Paragraph> noteList = new ArrayList<>();
        for (int i = 0; i < 5; i++) {
            Paragraph p = new Paragraph();
            p.text = "n";
            LineSeg seg = new LineSeg();
            seg.vertPos = i * 1000;
            seg.lineHeight = 900;
            seg.textHeight = 900;
            seg.lineSpacing = 100;
            seg.segmentWidth = 10000;
            p.lineSegs.add(seg);
            noteList.add(p);
        }
        note.lists.add(noteList);
        double bodyH = sec.pageDef.paperHeight() - sec.pageDef.marginTop - sec.pageDef.marginBottom
                - sec.pageDef.marginHeader - sec.pageDef.marginFooter;
        Paragraph body = new Paragraph();
        body.text = "x" + Str.repeat(Document.FIELD_CHAR, 1);
        body.controls.add(note);
        LineSeg seg = new LineSeg();
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 10000;
        // 본문 줄 아래에 각주 줄이 3~4개만 들어가는 자리
        seg.vertPos = (int) bodyH - 1000 - 4500;
        body.lineSegs.add(seg.copy());
        Paragraph filler = new Paragraph(); // 구역의 첫 줄은 쪽 맨 위에서 시작한다
        filler.text = "x";
        filler.lineSegs.add(seg.copy());
        filler.lineSegs.get(0).vertPos = 0;
        filler.lineSegs.get(0).lineHeight = seg.vertPos;
        splitLine(filler, 4);
        sec.paragraphs.add(filler);
        sec.paragraphs.add(body);
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        Paginator pager = new Paginator(ctx);
        ArrayList<PageLayout> pages = pager.paginate();
        boolean ok = pages.size() == 2 && pages.get(0).notes.size() == 1 && pages.get(1).notes.size() == 1
                && pages.get(0).notes.get(0).sliceBottom > 0 && pages.get(1).notes.get(0).sliceTop > 0;
        check(ok, "a short footnote splits at the page end instead of moving whole");
    }

    private static void testHwp3NotesAndProtection() {
        // [한글] 한글 3.x 규격 표 3 의 각주 설정과 표 11 의 문단 보호 플래그.
        Document doc = Hwp3Parser.parse(smallHwp3((0x40 | 0x08) & 0xFF), "");
        NoteShape fn = doc.sections.get(0).footnoteShape;
        check(fn.aboveLine == 400 && fn.belowLine == 200 && fn.betweenNotes == 100,
                "HWP 3.x footnote gaps come from their own fields");
        check(fn.suffix == 0, "an HWP 3.x footnote number without ')' has no suffix");
        Paragraph para = doc.sections.get(0).paragraphs.get(0);
        GenericControl nn = Lists.as(para.controls.get(0), GenericControl.class);
        check(nn != null && nn.kind() == ControlKind.NEW_NUMBER && nn.numberType == 1 && nn.newNumber == 5,
                "HWP 3.x footnotes begin at the stored number");
        long attr = doc.docInfo.paraShapes.get(para.paraShapeId).attr1;
        // [한글] 문단 보호(0x08)는 줄을 함께 두는 것까지만 뜻한다: '다음 문단과 함께'(비트 17)는 켜지 않는다.
        check(((attr >> 16) & 7) == 5, "HWP 3.x widow and block protection flags reach the paragraph shape");
    }

    private static void testNoteSymbolsAndRepeatedBoxes() {
        // [한글] 각주 기호 번호는 넷마다 하나씩 더 겹치고, 사용자 기호는 번호만큼 되풀이된다.
        NoteShape shape = new NoteShape();
        shape.prefix = 0;
        shape.suffix = 0;
        shape.numberFormat = 0x80;
        check(RenderContext.formatNote(5, shape).equals("**") && RenderContext.formatNote(2, shape).equals("\u2020"),
                "footnote symbols double on each round");
        shape.numberFormat = 0x81;
        shape.userChar = '#';
        check(RenderContext.formatNote(3, shape).equals("###"), "a custom footnote symbol repeats by the number");
        // 같은 수식 상자를 두 번 놓아도 서로 다른 자리에 남는다. A box placed twice keeps both places.
        EqBox one = new EqBox();
        one.line(0, 0, 1, 1, 1);
        EqBox all = new EqBox();
        all.place(one, 10, 0);
        all.place(one, 20, 0);
        check(all.items.size() == 2 && all.items.get(0).x == 10 && all.items.get(1).x == 20,
                "an equation box placed twice keeps both places");
    }

    private static void testSectionStartNumbersAndRelativeSizes() {
        // [한글] 구역의 시작 번호는 새 번호 컨트롤이 되고, 비율로 적힌 개체 크기는 길이가 된다.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        Section sec = doc.sections.get(0);
        sec.pageDef.width = 60000;
        sec.pageDef.height = 80000;
        sec.pageDef.marginLeft = 5000;
        sec.pageDef.marginRight = 5000;
        Paragraph p = linePara("x", 0, 1000, 50000);
        GenericControl shape = new GenericControl(ControlKind.SHAPE, 0);
        shape.hasPlacement = true;
        shape.placement.width = 5000; // 50 %
        shape.placement.widthRelTo = 1;
        shape.placement.height = 2500; // 25 %
        shape.placement.heightRelTo = 0;
        p.controls.add(shape);
        sec.paragraphs.add(p);
        SectionDefControl def = new SectionDefControl();
        def.startNumbers[0] = 11;
        sec.sectionDef = def;
        Document.finishSections(doc);
        GenericControl nn = Lists.as(sec.paragraphs.get(0).controls.get(0), GenericControl.class);
        check(nn != null && nn.kind() == ControlKind.NEW_NUMBER && nn.numberType == 0 && nn.newNumber == 11,
                "the page number a section starts with is applied");
        check(shape.placement.width == 25000 && shape.placement.height == 20000 && shape.placement.widthRelTo == 4,
                "object sizes in percent of the page and paper become lengths");
    }

    private static void testFacingPagesSwapMargins() {
        // [한글] 맞쪽 편집은 짝수 쪽에서 왼쪽과 오른쪽 여백을 바꾼다. Facing pages swap the side margins on even pages.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        Section sec = doc.sections.get(0);
        sec.pageDef.marginLeft = 9000;
        sec.pageDef.marginRight = 4000;
        sec.pageDef.attr = 1 << 1;
        sec.paragraphs.add(linePara("x", 0, 1000, 10000));
        sec.paragraphs.add(linePara("y", 0, 1000, 10000));
        sec.paragraphs.get(1).breakType = 4;
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        ArrayList<PageLayout> pages = new Paginator(ctx).paginate();
        check(pages.size() == 2 && Math.abs(pages.get(0).bodyX - 9000) < 1 && Math.abs(pages.get(1).bodyX - 4000) < 1,
                "facing pages swap their side margins on even pages");
    }

    private static void testStaleFirstLineStartsAtTop() {
        // [한글] 구역의 첫 줄이 밀어낸 개체 없이 한참 아래에 저장돼 있으면 낡은 배치이므로 쪽 맨 위에서 시작한다.
        // A section's first line stored far down with nothing pushing it starts at the top.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        Section sec = doc.sections.get(0);
        sec.paragraphs.add(linePara("x", 20000, 1000, 10000));
        sec.paragraphs.add(linePara("y", 21600, 1000, 10000));
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        ArrayList<PageLayout> pages = new Paginator(ctx).paginate();
        check(pages.size() == 1 && pages.get(0).lines.size() == 2
                && Math.abs(pages.get(0).lines.get(0).y - pages.get(0).bodyY) < 1,
                "a first line stored far below the top starts at the top");
    }

    private static void testForeignLayoutIsBrokenAgain() {
        // [한글] 쪽을 나눈 적이 없이 본문 아래로 이어지는 저장 배치는 쓰지 않고 다시 나눈다.
        // A layout running on past the body was never paginated: it is laid out again.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        Section sec = doc.sections.get(0);
        double bodyH = defaultBodyHeight(sec);
        int n = (int) (bodyH * 2.5 / 1600);
        for (int i = 0; i < n; i++) {
            sec.paragraphs.add(linePara("x", i * 1600, 1000, 10000));
        }
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        ArrayList<PageLayout> pages = new Paginator(ctx).paginate();
        int lines = 0;
        boolean inside = true;
        for (PageLayout p : pages) {
            lines += p.lines.size();
            for (PageLayout.Line l : p.lines) {
                inside = inside && l.y >= p.bodyY - 1 && l.y + 900 <= p.bodyY + p.bodyHeight;
            }
        }
        check(pages.size() == 3 && lines == n && inside, "a layout never paginated is laid out again");
    }

    private static CharShapeRun shapeRun(int start, int charShapeId) {
        CharShapeRun run = new CharShapeRun();
        run.start = start;
        run.charShapeId = charShapeId;
        return run;
    }

    private static void testEndMarkCountsInLastLineHeight() {
        // [한글] 문단 끝 표시의 글자 크기도 마지막 줄 높이에 든다. The end mark's size counts in the last line's height.
        Document doc = new Document();
        Lists.resize(doc.docInfo.charShapes, 2, CharShape::new);
        doc.docInfo.charShapes.get(0).baseSize = 1000;
        doc.docInfo.charShapes.get(1).baseSize = 2000;
        Paragraph p = new Paragraph();
        p.text = "ab";
        p.charShapeRuns.add(shapeRun(0, 0));
        p.charShapeRuns.add(shapeRun(2, 1));
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        ArrayList<LineSeg> segs = LineBreaker.breakLines(ctx, p, 30000);
        check(segs.size() == 1 && segs.get(0).lineHeight == 2000,
                "the paragraph end mark counts in the last line's height");
    }

    private static void testSplitTableLeavesCaptionRoom() {
        // [한글] 아래 캡션이 있는 표가 나뉘면 조각마다 캡션 자리를 비운다. 칸 단위로 나누는 표만 그렇다.
        // Every part of a split table leaves room for the caption below it.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        TableControl t = plainTable(3, 10000, 1000, 1L << 21);
        t.caption.side = 3;
        t.caption.gap = 850;
        t.caption.list = 0;
        t.lists.add(new ArrayList<>(Arrays.asList(linePara("c", 0, 1000, 10000))));
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        check(Math.abs(TableRenderer.captionRoom(ctx, t) - 1850) < 1,
                "a split table leaves room for its bottom caption");
        t.pageBreak = 1;
        check(TableRenderer.captionRoom(ctx, t) == 0, "a table split between rows leaves no caption room");
    }

    /** 그림 하나만 떠 있는 한 칸짜리 표. A one-cell table holding only a floating picture. */
    private static TableControl pictureTable(int rowHeight, int pictureHeight, int captionHeight) {
        TableControl t = plainTable(1, 20000, rowHeight, PARA_TOP_BOTTOM);
        PictureControl pic = new PictureControl();
        pic.placement.attr = PARA_TOP_BOTTOM;
        pic.placement.width = 10000;
        pic.placement.height = pictureHeight;
        if (captionHeight > 0) {
            pic.caption.side = 3;
            pic.caption.gap = 850;
            pic.caption.list = 0;
            pic.lists.add(new ArrayList<>(Arrays.asList(linePara("c", 0, captionHeight, 10000))));
        }
        Paragraph p = linePara(Str.repeat(Document.OBJECT_CHAR, 1), 0, 1000, 20000);
        p.controls.add(pic);
        t.lists.add(new ArrayList<>(Arrays.asList(p)));
        t.cells.get(0).listIndex = 0;
        return t;
    }

    private static void testCellPictureCaptionTakesRoom() {
        // [한글] 칸 속 그림의 캡션도 칸 높이에 든다. The caption of a picture in a cell counts for the row's height.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        FontManager fonts = new FontManager();
        TableControl plain = pictureTable(1000, 8000, 0);
        TableControl captioned = pictureTable(1000, 8000, 2000);
        RenderContext ctx = new RenderContext(doc, fonts);
        double a = TableRenderer.geometry(ctx, plain).rowY.back();
        double b = TableRenderer.geometry(ctx, captioned).rowY.back();
        check(Math.abs(a - 8000) < 1 && Math.abs(b - a - 2850) < 1,
                "a caption in a cell takes room below its picture");
    }

    private static void testCellPictureIsNotCutInHalf() {
        // [한글] 칸 맨 위의 그림은 쪽 끝에서 반으로 잘리지 않는다: 표가 다음 쪽에서 시작한다.
        // A picture at the top of a cell is not cut in half at the page's end: the table starts on the next page.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        Section sec = doc.sections.get(0);
        int bodyH = (int) defaultBodyHeight(sec);
        Paragraph filler = linePara("abcd", 0, bodyH - 10000, 20000);
        splitLine(filler, 4);
        sec.paragraphs.add(filler);
        Paragraph owner = linePara(Str.repeat(Document.OBJECT_CHAR, 1), bodyH - 10000, 1000, 20000);
        owner.controls.add(pictureTable(20000, 20000, 0));
        sec.paragraphs.add(owner);
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        ArrayList<PageLayout> pages = new Paginator(ctx).paginate();
        check(pages.size() == 2 && pages.get(0).blocks.isEmpty() && pages.get(1).blocks.size() == 1
                && pages.get(1).blocks.get(0).sliceTop <= 0, "a picture in a cell is not cut at the page's end");
    }

    private static void testSavedSplitPictureRowShrinks() {
        // [한글] 쪽 끝에서 나뉘어 저장된 그림 한 칸 표의 행은 그림 높이다 (저장된 칸 높이에는 앞 쪽의 빈 자리가 들어 있다).
        // The row of a one-picture table saved split takes the picture's height.
        Document doc = new Document();
        Lists.resize(doc.sections, 1, Section::new);
        FontManager fonts = new FontManager();
        TableControl split = pictureTable(30000, 20000, 0);
        split.placement.height = 12000;
        TableControl whole = pictureTable(30000, 20000, 0);
        RenderContext ctx = new RenderContext(doc, fonts);
        ctx.bodyHeight = 60000;
        check(Math.abs(TableRenderer.geometry(ctx, split).rowY.back() - 20000) < 1
                && Math.abs(TableRenderer.geometry(ctx, whole).rowY.back() - 30000) < 1,
                "a picture row saved split takes the picture's height");
    }

    private static void testLineBreaksBesideInlinePicture() {
        // [한글] 글자처럼 놓인 그림 앞뒤에서는 낱말 중간이라도 줄을 나눈다. A line may break beside an inline picture.
        Document doc = new Document();
        Lists.resize(doc.docInfo.charShapes, 1, CharShape::new);
        doc.docInfo.charShapes.get(0).baseSize = 1000;
        Paragraph p = new Paragraph();
        p.text = "word";
        p.text += Document.OBJECT_CHAR;
        p.charShapeRuns.add(shapeRun(0, 0));
        PictureControl pic = new PictureControl();
        pic.placement.attr = 1;
        pic.placement.width = 9500;
        pic.placement.height = 3000;
        p.controls.add(pic);
        FontManager fonts = new FontManager();
        RenderContext ctx = new RenderContext(doc, fonts);
        ArrayList<LineSeg> segs = LineBreaker.breakLines(ctx, p, 10000);
        check(segs.size() == 2 && segs.get(1).textStart == 4,
                "a line breaks before an inline picture that does not fit");
    }

    @Test
    public void runAll() {
        testInflate();
        testUnreadFileIsIoError();
        testXml();
        testUtf();
        testDeflateRoundTrip();
        testEncodersKeepPixels();
        testEmbeddedFontTable();
        testEncoders();
        testCellMargins();
        testVtChart();
        testDecoders();
        testRasterizer();
        testCanvas();
        testFonts();
        testTableGeometry();
        testShapeCurrentSize();
        testParallelColumns();
        testColumnSeparatorLine();
        testColumnRegionUsesSectionGap();
        testSpannedRowSplitsWhenFirstLineFits();
        testBallotBoxMark();
        testSmallTriangleShape();
        testSmallTriangleStaysInPdfText();
        testFullNumberFormat();
        testBorderCornerReach();
        testCellPictureGrowsRow();
        testShapes();
        testEquations();
        testMetafiles();
        testEndnotes();
        testKeepWithNextMovesWithNextLine();
        testTableStoredBoundaries();
        testInlineTableSpanHeight();
        testFloatingTablePlaces();
        testCellZoneBorder();
        testRowsWithoutHeightKeepStoredOnes();
        testCellFillsMeetWithoutSeam();
        testConnectorRoutes();
        testParagraphFollowsLastTablePart();
        testParagraphWithStackedTablesFollowsPart();
        testRowSplitTableLeavesOuterMargins();
        testParagraphFollowsPartAfterPageLoop();
        testGuideTextReflow();
        testSplitListPositions();
        testSameStoredLineInParagraph();
        testNestedTableCutAtRows();
        testNestedInlineTableGrowsCell();
        testCellFloatingTableGrowsRow();
        testEmptyRowLeavesPictureSlack();
        testSquareObjectAnchorsAtParagraphTop();
        testNarrowRowDoesNotShrinkLastColumn();
        testFixedWidthSpaceIsQuarterEm();
        testMeasuredFaceWidths();
        testSymbolShapes();
        testLineSpacesAndTabs();
        testStoredLinesFarTooWide();
        testBalancedColumnBreaks();
        testNoteSeparatorLength();
        testLargeImageFillIsReduced();
        testSpaceAndLetterSpacingWidths();
        testClosingMarkStaysOnForcedBreak();
        testEmphasisMarkStyle();
        testSvgPicture();
        testTrackChangeRanges();
        testVideoPlayMark();
        testStaleRowsShrinkToTableHeight();
        testOneRowTableWithoutStoredLines();
        testDiscardedLinesKeepBreaks();
        testDanglingStoredLineRelaid();
        testSplitCellAlignsInPart();
        testCenteredCellCountsLayeredObject();
        testRightAlignedObjectKeepsOuterMargin();
        testSplitCellCentresFromContentTop();
        testSplitCellWithNegativePaddingAligns();
        testPushedLineStartsNextPart();
        testRowWithNothingDrawnMovesWhole();
        testCharTableRowsFillTableHeight();
        testCarriedLinesFitTheirRow();
        testFilledPartDrawsEndingCellWhole();
        testNegativeHeightCellKeepsRow();
        testIndentWiderThanCellIsDropped();
        testSplitRowFillsToPageEnd();
        testSpanSplitFillsRowsAbove();
        testSavedSplitPartFillsToStoredHeight();
        testPartEndsWithoutGapWhenNotAdjusted();
        testOneCellTableSplitsByLines();
        testNestedCutFollowsHeaderAndStoredLines();
        testRowWithInlinePictureMovesWhole();
        testSpanningCellDrawsIntoFilledRoom();
        testRowGrownForSpanTextGivesBackFill();
        testTightLastLineFollowsStoredRestart();
        testCentredRestCarriesBesideOtherCells();
        testHeaderFitsPageWidth();
        testNestedTableCentredInFilledPart();
        testSideBySideCellsSplitOnTheirOwn();
        testSpanningCellKeepsStoredHeight();
        testRowGrowsForMovedLines();
        testColumnDefDoesNotHideRestart();
        testLastLineStaysBeforeStoredRestart();
        testFloatFollowsContinuedTable();
        testBreakBeforeParagraphShape();
        testLineGridCentersLines();
        testCutInTopPaddingMovesRowWhole();
        testEmptyRowRestIsSkipped();
        testNestedBoxSplitsBetweenLines();
        testCenteredOneLineRowMovesWhole();
        testNestedTableCutInsideSpannedCell();
        testSpannedCellLineCutAtRowEdge();
        testLayeredObjectExtent();
        testNestedSplittableTableCutBetweenLines();
        testNestedTableCutThroughCenteredCell();
        testNestedSliceStretchesInFilledCell();
        testTopNestedTableCutBetweenLines();
        testRowWithSpanningCellMovesWhole();
        testVerticalCellText();
        testSpreadComposeInFrame();
        testFollowingFloatKeepsBelow();
        testLineAlignmentBaseline();
        testImageAdjust();
        testObjectNumbers();
        testRelativeSizeKeepsBaseline();
        testMultiplicationSignAndHalfBrackets();
        testTightLineSpacingOverlapsLines();
        testTableOwnBackground();
        testTopPageNumberAtTopOfHeader();
        testProtectedTableKeepsRows();
        testTableSplitCellByCell();
        testHwp3LineEdgeAndInnerTextBox();
        testHwp3NotesAndProtection();
        testNoteSymbolsAndRepeatedBoxes();
        testSectionStartNumbersAndRelativeSizes();
        testNewNumberRestartsFootnotes();
        testPageNumberStartsAtZero();
        testPageHideInsideGroupedTextBox();
        testFullPageLinesAtSameSpotTakeTwoPages();
        testOwnTablesStoredStackedDoNotOverlap();
        testRestartedTableDoesNotStartOverEarlierObject();
        testInlineTablesAtTopOfCellFollowEachOther();
        testRowGrowsForLoneNestedTable();
        testWideTableSkipsCoveredColumn();
        testLongFootnoteWithoutRoomMovesWhole();
        testFacingPagesSwapMargins();
        testStaleFirstLineStartsAtTop();
        testForeignLayoutIsBrokenAgain();
        testEndMarkCountsInLastLineHeight();
        testSplitTableLeavesCaptionRoom();
        testCellPictureCaptionTakesRoom();
        testCellPictureIsNotCutInHalf();
        testSavedSplitPictureRowShrinks();
        testLineBreaksBesideInlinePicture();
        testParaHeads();
        testMasterPages();
        testVerticalSectionSwapsBody();
        testCellKeepsHeightForPictureBehindText();
        testNestedTableHeaderRepeats();
        testOldHciFaceUsesSubstitute();
        testCellObjectsStayBelowCellTop();
        testParaRelativeObjectUsesParaMargins();
        testLineMovedByNextLineRestartGoesToNextPage();
        testPageBackgroundFirstPageOnPaper();
        testFooterParagraphBorderLine();
        testBottomPageNumberOnFooterBottom();
        testSameLookBordersJoin();
        testRoundRectFollowsCurrentSize();
        testFloatAnchorBeforeSpacing();
        testHeaderInEmptyCellParagraphIgnored();
        testStoredFirstPartHeight();
        testCellSplitFirstPartLeavesMargin();
        testNestedTableKeepsStoredRows();
        testAreaFloatKeepsTopMargin();
        testOwnZeroCellMarginsKept();
        testContinuedCellDrawsTopBorder();
        testNextPartSkipsEmptyRestBesideSpan();
        testInconsistentCellHeightsFollowTableHeight();
        testInconsistentCellWidthsFollowTableWidth();
        testInlineObjectUnderline();
        testUnderlineStopsAtLineEnd();
        testDotLeaderDrawsMiddleDots();
        testUnstoredLines();
        testMovedTableKeepsTopMargin();
        testCellSplitTableKeepsTopMargin();
        testContinuedTitledPartLeavesTopMargin();
        testFilledPartTopUsesRowSlack();
        testOverflowingBlankMovesInColumns();
        testFilledPartCarriesSkippedLine();
        testCenteredRowKeepsEmptyRest();
        testPulledPartEndBesideSpanningCell();
        testPartStoredTableKeepsSpanHeight();
        testCellGrowsForNestedTableInSplitTable();
        testPartCutNearPageEndEndsAtFilledEnd();
        testContinuedRowKeepsFirstLineAtPageEnd();
        testNearEndRecutUsesFilledEnd();
        testSplitRowFillsEachCell();
        testMultiColumnParagraphEndKeepsSpacing();
        testContinuedPartKeepsLastLineSpacing();
        testOverflowingObjectOnLonePageStays();
        testInlineTableFittingPageKeepsStoredRows();
        testUnsplitSavedRowKeepsStoredHeight();
        testRowSplitTableKeepsMergedCellWhole();
        testStaleSpanKeepsOneRowHeights();
        testTextBelowGrownTable();
        testSpacingPushedEmptyParagraphStays();
        testLastEmptyParagraphOpensPage();
        testLineStoredBackOverBlankLinesStays();
        testTableWithOnlyTitleRowsFittingMoves();
        testShortFootnoteSplitsAtPageEnd();
        testHwp3NotesAndProtection();
        testSectionStartNumbersAndRelativeSizes();
        testFacingPagesSwapMargins();
        testStaleFirstLineStartsAtTop();
        testForeignLayoutIsBrokenAgain();
        testEndMarkCountsInLastLineHeight();
        testSplitTableLeavesCaptionRoom();
        testCellPictureCaptionTakesRoom();
        testCellPictureIsNotCutInHalf();
        testSavedSplitPictureRowShrinks();
        testLineBreaksBesideInlinePicture();
        testCrypto();
        testLineMetrics();
        testHwp3();
        testVectorPdf();
        assertTrue(g_passed > 0);
        assertEquals("failed checks", 0, g_failed);
    }

}
