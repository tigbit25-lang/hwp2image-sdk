// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Minimal self-contained test runner (no third-party test framework).
//   hwpimg_tests <samples-dir>
#include "hwpimg/metafile/SvgPlayer.h"
#include "hwpimg/HwpException.h"

#include <array>
#include <cstring>
#include <filesystem>
#include "hwpimg/api/DocumentExporter.h"
#include "hwpimg/api/DocumentLoader.h"
#include "hwpimg/api/DocumentRenderer.h"
#include "hwpimg/render/LineLayout.h"
#include "hwpimg/render/ParagraphRenderer.h"
#include "hwpimg/render/PageRenderer.h"
#include "hwpimg/layout/CellPager.h"
#include "hwpimg/layout/Paginator.h"
#include "hwpimg/render/ObjectRenderer.h"
#include "hwpimg/render/RenderContext.h"
#include "hwpimg/render/TableRenderer.h"
#include "hwpimg/render/VectorSink.h"
#include "hwpimg/render/BorderPainter.h"
#include "hwpimg/render/ShapeRenderer.h"
#include "hwpimg/equation/EqSymbols.h"
#include "hwpimg/equation/EqLayout.h"
#include "hwpimg/equation/EqParser.h"
#include "hwpimg/model/ShapeMath.h"
#include "hwpimg/metafile/EmfPlayer.h"
#include "hwpimg/metafile/WmfPlayer.h"
#include "hwpimg/metafile/OlePreview.h"
#include "hwpimg/io/Cp949.h"
#include "hwpimg/crypto/Aes.h"
#include "hwpimg/crypto/Des.h"
#include "hwpimg/hwp3/Hwp3Parser.h"
#include "hwpimg/hwp3/Johab.h"
#include "hwpimg/crypto/HwpCrypto.h"
#include "hwpimg/crypto/OdfCrypto.h"
#include "hwpimg/crypto/Sha.h"
#include "hwpimg/api/TextExtractor.h"
#include "hwpimg/font/HancomMetrics.h"
#include "hwpimg/font/SymbolShapes.h"
#include "hwpimg/render/LineBreaker.h"
#include "hwpimg/api/ImageExporter.h"
#include "hwpimg/api/TextSampleRenderer.h"
#include "hwpimg/codec/ImageDecoder.h"
#include "hwpimg/metafile/VtChart.h"
#include "hwpimg/metafile/WmfPlayer.h"
#include "hwpimg/codec/JpegDecoder.h"
#include "hwpimg/codec/JpegEncoder.h"
#include "hwpimg/codec/PngEncoder.h"
#include "hwpimg/codec/TiffWriter.h"
#include "hwpimg/io/Deflate.h"
#include "hwpimg/io/FileUtil.h"
#include "hwpimg/io/ZipReader.h"
#include "hwpimg/io/Checksum.h"
#include "hwpimg/io/Inflate.h"
#include "hwpimg/font/EmbeddedFonts.h"
#include "hwpimg/font/FontManager.h"
#include "hwpimg/font/TextPainter.h"
#include "hwpimg/raster/Canvas.h"
#include "hwpimg/raster/Rasterizer.h"
#include "hwpimg/xml/XmlElement.h"
#include "hwpimg/font/FontSubsetter.h"
#include "hwpimg/pdf/PdfVectorWriter.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <fstream>
#include <string>
#include <vector>

using namespace hwpimg;

namespace {
int g_failed = 0;
int g_passed = 0;

void check(bool cond, const char* what) {
    if (cond) {
        g_passed++;
    } else {
        g_failed++;
        std::fprintf(stderr, "FAIL: %s\n", what);
    }
}

std::vector<uint8_t> bytes(std::initializer_list<int> v) {
    std::vector<uint8_t> out;
    for (int b : v) out.push_back(static_cast<uint8_t>(b));
    return out;
}

void testInflate() {
    // zlib.compress(b"hello hello hello hello", 9)[2:-4] (fixed Huffman with a back-reference)
    std::vector<uint8_t> fixed = bytes({0xcb, 0x48, 0xcd, 0xc9, 0xc9, 0x57, 0xc8, 0x40, 0x27, 0x01});
    std::vector<uint8_t> out = io::Inflate::inflateRaw(fixed);
    check(std::string(out.begin(), out.end()) == "hello hello hello hello", "inflate fixed huffman");

    // Stored block: BFINAL=1, BTYPE=00, LEN=3, NLEN=~3, "abc"
    std::vector<uint8_t> stored = bytes({0x01, 0x03, 0x00, 0xfc, 0xff, 'a', 'b', 'c'});
    out = io::Inflate::inflateRaw(stored);
    check(std::string(out.begin(), out.end()) == "abc", "inflate stored block");

    bool threw = false;
    try {
        io::Inflate::inflateRaw(bytes({0x07}));
    } catch (const HwpException&) {
        threw = true;
    }
    check(threw, "inflate rejects invalid block type");
}

void testXml() {
    std::string s = "<?xml version=\"1.0\"?><a:root x=\"1&amp;2\"><a:t>A&lt;B<b/>&#xAC00;</a:t><![CDATA[<raw>]]></a:root>";
    std::shared_ptr<xml::XmlElement> root = xml::XmlParser::parse(std::vector<uint8_t>(s.begin(), s.end()));
    check(root->is("root"), "xml root local name");
    check(root->attr("x") == "1&2", "xml attribute entity");
    const xml::XmlElement* t = root->child("t");
    check(t != nullptr && t->allText() == "A<B\xEA\xB0\x80", "xml text, entities and numeric reference");
    check(root->allText().find("<raw>") != std::string::npos, "xml CDATA");
}

void testUtf() {
    std::string utf8 = "\xED\x95\x9C\xEA\xB8\x80 A \xF0\x9F\x98\x80";
    std::u16string u16 = io::FileUtil::utf8ToUtf16(utf8);
    check(u16.size() == 7, "utf8 -> utf16 length with surrogate pair");
    check(io::FileUtil::utf16ToUtf8(u16) == utf8, "utf16 -> utf8 round trip");
}

void testDeflateRoundTrip() {
    std::vector<std::vector<uint8_t>> inputs;
    inputs.push_back(std::vector<uint8_t>());
    inputs.push_back(bytes({'a'}));
    std::vector<uint8_t> text;
    for (int i = 0; i < 200000; i++) text.push_back(static_cast<uint8_t>("HWP document text "[i % 18]));
    inputs.push_back(text);
    std::vector<uint8_t> noise;
    uint32_t seed = 12345;
    for (int i = 0; i < 150000; i++) {
        seed = seed * 1103515245u + 12345u;
        noise.push_back(static_cast<uint8_t>(seed >> 16));
    }
    inputs.push_back(noise);
    std::vector<uint8_t> mixed(noise.begin(), noise.begin() + 70000);
    mixed.insert(mixed.end(), text.begin(), text.begin() + 90000);
    inputs.push_back(mixed);
    // Blank paper with a few marks: long runs of one value, longer than the window and a block.
    std::vector<uint8_t> blank(300000, 0);
    for (int i = 0; i < 40; i++) blank[static_cast<size_t>(i) * 7001 + 3] = static_cast<uint8_t>(i + 1);
    inputs.push_back(blank);
    for (size_t n = 2; n < 20; n++) inputs.push_back(std::vector<uint8_t>(n, 9));  // runs ending at the end
    for (int level : {1, 6, 9}) {
        for (const auto& in : inputs) {
            std::vector<uint8_t> z = io::Deflate::deflateRaw(in, level);
            check(io::Inflate::inflateRaw(z) == in, "deflate -> inflate round trip");
        }
    }
    std::vector<uint8_t> zl = io::Deflate::deflateZlib(text, 6);
    check(io::Inflate::inflateZlib(zl) == text, "zlib round trip");
    check(zl.size() < text.size() / 50, "deflate compresses repetitive text");

    // Every cut of a short stream fails cleanly and keeps a correct start.
    std::vector<uint8_t> shortIn(noise.begin(), noise.begin() + 300);
    shortIn.insert(shortIn.end(), text.begin(), text.begin() + 700);
    std::vector<uint8_t> whole = io::Deflate::deflateRaw(shortIn, 6);
    bool cutsOk = true;
    for (size_t n = 1; n < whole.size(); n++) {
        bool done = true;
        std::vector<uint8_t> got = io::Inflate::inflateRawSalvage(std::vector<uint8_t>(whole.begin(), whole.begin() + n), done);
        cutsOk = cutsOk && !done && got.size() <= shortIn.size() && std::equal(got.begin(), got.end(), shortIn.begin());
    }
    check(cutsOk, "a deflate stream cut anywhere keeps its decoded start");

    // Adler-32 over all-zero, mixed and odd-length data, against the definition.
    for (const std::vector<uint8_t>& in : {blank, noise, shortIn}) {
        int64_t a = 1;
        int64_t b = 0;
        for (size_t i = 5; i < in.size(); i++) {
            a = (a + in[i]) % 65521;
            b = (b + a) % 65521;
        }
        check(io::Checksum::adler32(in, 5, static_cast<int32_t>(in.size()) - 5) == ((b << 16) | a), "Adler-32");
    }

    // A damaged stream keeps the data decoded before the damage.
    std::vector<uint8_t> z = io::Deflate::deflateRaw(text, 6);
    z.resize(z.size() / 2);
    bool complete = true;
    std::vector<uint8_t> part = io::Inflate::inflateRawSalvage(z, complete);
    check(!complete && part.size() > 1000 && part.size() < text.size() && std::equal(part.begin(), part.end(), text.begin()),
          "a truncated deflate stream keeps its decoded start");

    // Damaged XML keeps the elements before the damage.
    std::string x = "<a><b k=\"1\"/><c>text</d><e x=";
    bool damaged = false;
    std::shared_ptr<xml::XmlElement> root = xml::XmlParser::parseSalvage(std::vector<uint8_t>(x.begin(), x.end()), damaged);
    check(damaged && root->name == "a" && root->child("b") != nullptr && root->child("c") != nullptr,
          "damaged XML keeps the elements read before the damage");
}

void testCellMargins() {
    // A cell without its own margins takes the table's inner margins on all four sides (Hancom 2024).
    model::TableControl t;
    t.padding[0] = 283; t.padding[1] = 283; t.padding[2] = 0; t.padding[3] = 566;
    model::TableCell c;
    c.padding[0] = 141; c.padding[1] = 141; c.padding[2] = 141; c.padding[3] = 141;
    model::applyTableMargins(c, t);
    check(c.padding[0] == 283 && c.padding[1] == 283 && c.padding[2] == 0 && c.padding[3] == 566,
          "cell without own margins takes the table's");
}

void testVtChart() {
    // 미리보기 없는 옛 차트: 읽은 값으로 WMF 차트를 만든다.
    metafile::VtChart::Data d;
    d.categories = {"2010", "2020"};
    d.series = {"A", "B"};
    d.values = {{328, 812}, {50, 70}};
    for (int32_t type : {metafile::VtChart::BAR, metafile::VtChart::HBAR, metafile::VtChart::LINE,
                         metafile::VtChart::PIE, metafile::VtChart::COMBINATION, metafile::VtChart::AREA}) {
        d.type = type;
        std::vector<uint8_t> wmf = metafile::VtChart::toWmf(d, 20000, 15000);
        check(metafile::WmfPlayer::isWmf(wmf), "chart becomes a WMF");
    }
    check(metafile::VtChart::toWmf(d, 0, 15000).empty(), "chart needs a box");
    metafile::VtChart::Data none;
    check(metafile::VtChart::toWmf(none, 20000, 15000).empty(), "chart without values draws nothing");
    metafile::VtChart::Data out;
    check(!metafile::VtChart::parse(std::vector<uint8_t>(64, 0), out), "not an OLE chart");
    // HWPX OOXML 차트
    std::string x = "<c:chartSpace xmlns:c=\"c\"><c:chart><c:plotArea><c:barChart><c:barDir val=\"col\"/>"
                    "<c:ser><c:tx><c:v>A_x005F_x0041_</c:v></c:tx><c:cat><c:strLit><c:ptCount val=\"2\"/>"
                    "<c:pt idx=\"0\"><c:v>x</c:v></c:pt><c:pt idx=\"1\"><c:v>y</c:v></c:pt></c:strLit></c:cat>"
                    "<c:val><c:numLit><c:ptCount val=\"2\"/><c:pt idx=\"0\"><c:v>1.5</c:v></c:pt>"
                    "<c:pt idx=\"1\"><c:v>2e1</c:v></c:pt></c:numLit></c:val></c:ser></c:barChart></c:plotArea>"
                    "</c:chart></c:chartSpace>";
    metafile::VtChart::Data ox;
    check(metafile::VtChart::parseOoxml(std::vector<uint8_t>(x.begin(), x.end()), ox), "OOXML chart parses");
    check(ox.series.size() == 1 && ox.series[0] == "A_x0041_" && ox.categories.size() == 2 && ox.values[0][1] == 20,
          "OOXML chart series, categories and values");
    check(io::Cp949::encode(u"\uAC00A") == std::string("\xB0\xA1" "A"), "CP949 encode");
}

// [한글] 빈 바탕을 건너뛰는 빠른 길이 있는 저장기가 화소를 그대로 보존하는지: 단색 구간의 경계(16화소)와 가장자리를 섞은 그림.
void testEncodersKeepPixels() {
    for (int32_t w : {1, 15, 16, 17, 33, 70}) {
        raster::Bitmap bmp(w, 40, -1);
        for (int32_t y = 0; y < 40; y++) {
            for (int32_t x = 0; x < w; x++) {
                if (y >= 10 && y < 14) bmp.set(x, y, static_cast<int32_t>(0xFF204060u));       // a plain band
                if (y >= 20 && x % 19 == y % 7) bmp.set(x, y, raster::Bitmap::argb(255, x * 3, y * 5, 90));
            }
        }
        for (int32_t pass = 0; pass < 2; pass++) {
            std::unique_ptr<raster::Bitmap> back = codec::ImageDecoder::decode(codec::PngEncoder::encode(bmp, 96));
            check(back->width() == w && back->pixels() == bmp.pixels(), "PNG keeps every pixel");
            bmp.set(0, 30, static_cast<int32_t>(0x40102030u));  // second pass: RGBA
        }
    }
    // One colour throughout: every block takes the flat path.
    for (int32_t quality : {75, 95}) {
        raster::Bitmap flat(40, 40, static_cast<int32_t>(0xFFC86432u));
        std::unique_ptr<raster::Bitmap> back = codec::ImageDecoder::decode(codec::JpegEncoder::encode(flat, quality, 96));
        bool close = true;
        for (int32_t p : back->pixels()) {
            close = close && std::abs(((p >> 16) & 0xFF) - 0xC8) <= 4 && std::abs(((p >> 8) & 0xFF) - 0x64) <= 4 &&
                    std::abs((p & 0xFF) - 0x32) <= 4;
        }
        check(close, "JPEG keeps a plain colour");
    }
}

// [한글] 글꼴을 읽지 않고 답하는 표가 실제 글꼴 파일과 같은지.
void testEmbeddedFontTable() {
    for (int32_t role = 0; role < font::EmbeddedFonts::ROLE_COUNT; role++) {
        std::shared_ptr<font::TrueTypeFont> f = font::EmbeddedFonts::get(role);
        check(font::EmbeddedFonts::available(role) == (f != nullptr), "embedded font availability");
        if (f) check(font::EmbeddedFonts::isBold(role) == f->isBold() && !f->isItalic(), "embedded font weight");
    }
}

// [한글] 스레드 수가 달라도 저장 결과가 같고, 도중의 오류는 부른 쪽으로 전해지는지.
void testExportThreads(const std::string& dir) {
    std::shared_ptr<const model::Document> doc(api::DocumentLoader::loadFile(dir + "/sample.hwpx").release());
    api::DocumentRenderer r(doc, std::make_shared<font::FontManager>());
    api::RenderOptions o;
    o.dpi = 60;
    for (api::ImageFormat format : {api::ImageFormat::Tiff, api::ImageFormat::Pdf}) {
        o.format = format;
        std::vector<uint8_t> one = api::DocumentExporter::exportAll(r, o, 1);
        check(!one.empty() && api::DocumentExporter::exportAll(r, o, 3) == one, "export is the same with more threads");
    }
    o.format = api::ImageFormat::Png;
    std::string prefix = (std::filesystem::temp_directory_path() / "hwpimg_threads_p").u8string();
    api::DocumentExporter::savePages(r, o, prefix, ".png", 3);
    for (int32_t i = 0; i < r.pageCount(); i++) {
        std::string path = prefix + std::to_string(i + 1) + ".png";
        check(io::FileUtil::readAll(path) == api::ImageExporter::encode(r.renderPage(i, o), o), "page file matches the page");
        std::filesystem::remove(std::filesystem::u8path(path));
    }
    bool threw = false;
    try {
        api::DocumentExporter::savePages(r, o, dir + "/no-such-folder/x", ".png", 3);
    } catch (const HwpException& e) {
        threw = e.code() == ErrorCode::IoError;
    }
    check(threw, "a page that cannot be written fails the whole export");
    check(api::DocumentExporter::threadsFor(8, 3, 1000) == 3 && api::DocumentExporter::threadsFor(1, 100, 1000) == 1 &&
              api::DocumentExporter::threadsFor(8, 100, 30000000) == 1,
          "threads limited by pages and memory");
}

void testEncoders() {
    raster::Bitmap bmp(37, 23, static_cast<int32_t>(0xFF336699u));
    bmp.set(5, 5, static_cast<int32_t>(0x80FF0000u));
    api::RenderOptions o;
    o.format = api::ImageFormat::Png;
    std::vector<uint8_t> png = api::ImageExporter::encode(bmp, o);
    check(png.size() > 8 && png[0] == 0x89 && png[1] == 'P' && png[25] == 6, "PNG signature, RGBA colour type");
    o.format = api::ImageFormat::Jpeg;
    std::vector<uint8_t> jpg = api::ImageExporter::encode(bmp, o);
    check(jpg.size() > 4 && jpg[0] == 0xFF && jpg[1] == 0xD8 && jpg[jpg.size() - 2] == 0xFF && jpg[jpg.size() - 1] == 0xD9,
          "JPEG SOI/EOI markers");
    o.format = api::ImageFormat::Tiff;
    std::vector<uint8_t> tif = api::ImageExporter::encode(bmp, o);
    check(tif.size() > 8 && tif[0] == 'I' && tif[1] == 'I' && tif[2] == 42, "TIFF header");
    o.format = api::ImageFormat::Pdf;
    std::vector<uint8_t> pdf = api::ImageExporter::encode(bmp, o);
    std::string pdfText(pdf.begin(), pdf.end());
    check(pdfText.compare(0, 8, "%PDF-1.4") == 0 && pdfText.find("%%EOF") != std::string::npos, "PDF header and trailer");

    // PackBits: a run and a literal stretch, decoded by hand.
    std::vector<uint8_t> row = bytes({7, 7, 7, 7, 1, 2, 3});
    std::vector<uint8_t> pb = codec::TiffWriter::packBits(row, 7);
    check(pb == bytes({0xFD, 7, 2, 1, 2, 3}), "PackBits encoding");

    bool threw = false;
    try {
        o.dpi = 0;
        api::ImageExporter::encode(bmp, o);
    } catch (const HwpException& e) {
        threw = e.code() == ErrorCode::InvalidArgument;
    }
    check(threw, "invalid dpi rejected");
}

void testSample(const std::string& dir, const char* file, const char* expect) {
    std::string path = dir + "/" + file;
    std::string what = std::string("parse ") + file;
    try {
        std::unique_ptr<model::Document> doc = api::DocumentLoader::loadFile(path);
        std::string text = io::FileUtil::utf16ToUtf8(api::TextExtractor::extract(*doc));
        check(!doc->sections.empty(), what.c_str());
        std::string what2 = what + " contains expected text";
        check(text.find(expect) != std::string::npos, what2.c_str());
    } catch (const HwpException& e) {
        std::fprintf(stderr, "  %s: %s\n", file, e.what());
        check(false, what.c_str());
    }
}

} // namespace

void testPageCount(const std::string& dir, const char* file, int32_t pages) {
    try {
        std::shared_ptr<const model::Document> doc(api::DocumentLoader::loadFile(dir + "/" + file, "").release());
        auto fonts = std::make_shared<font::FontManager>();
        api::DocumentRenderer renderer(doc, fonts);
        check(renderer.pageCount() == pages, (std::string(file) + " page count").c_str());
    } catch (const HwpException& e) {
        check(false, (std::string(file) + ": " + e.what()).c_str());
    }
}

void testRasterizer() {
    // Half-pixel offset square: interior fully covered, edges half, corners a quarter.
    raster::Path p;
    p.addRect(1.5, 1.5, 4, 4);
    raster::AlphaMask m = raster::Rasterizer::fill(p, raster::Rasterizer::NONZERO, 0, 0, 10, 10);
    check(m.x() == 1 && m.y() == 1 && m.width() == 5 && m.height() == 5, "rasterizer mask bounds");
    check(m.get(2, 2) == 255, "rasterizer interior coverage");
    check(std::abs(m.get(0, 2) - 128) <= 1, "rasterizer edge coverage");
    check(std::abs(m.get(0, 0) - 64) <= 1, "rasterizer corner coverage");
    int64_t total = 0;
    for (int32_t y = 0; y < m.height(); y++)
        for (int32_t x = 0; x < m.width(); x++) total += m.get(x, y);
    check(std::abs(total - 16 * 255) <= 8, "rasterizer total area");

    // Two overlapping squares, same direction: nonzero fills the overlap, even-odd leaves a hole.
    raster::Path two;
    two.addRect(0, 0, 4, 4);
    two.addRect(2, 0, 4, 4);
    raster::AlphaMask nz = raster::Rasterizer::fill(two, raster::Rasterizer::NONZERO, 0, 0, 10, 10);
    raster::AlphaMask eo = raster::Rasterizer::fill(two, raster::Rasterizer::EVEN_ODD, 0, 0, 10, 10);
    check(nz.get(3, 1) == 255 && eo.get(3, 1) == 0 && eo.get(1, 1) == 255, "nonzero and even-odd fill rules");

    // Clipping: a shape larger than the clip still fills the clip correctly.
    raster::Path big;
    big.addRect(-100, -100, 300, 300);
    raster::AlphaMask c = raster::Rasterizer::fill(big, raster::Rasterizer::NONZERO, 0, 0, 8, 8);
    check(c.width() == 8 && c.get(0, 0) == 255 && c.get(7, 7) == 255, "rasterizer clip");

    // Curves: a circle of radius 20 covers about pi*r^2.
    raster::Path circle;
    double k = 0.5522847498 * 20;
    circle.moveTo(50, 30);
    circle.cubicTo(50 + k, 30, 70, 50 - k, 70, 50);
    circle.cubicTo(70, 50 + k, 50 + k, 70, 50, 70);
    circle.cubicTo(50 - k, 70, 30, 50 + k, 30, 50);
    circle.cubicTo(30, 50 - k, 50 - k, 30, 50, 30);
    circle.close();
    raster::AlphaMask cm = raster::Rasterizer::fill(circle, raster::Rasterizer::NONZERO, 0, 0, 100, 100);
    double area = 0;
    for (int32_t y = 0; y < cm.height(); y++)
        for (int32_t x = 0; x < cm.width(); x++) area += cm.get(x, y) / 255.0;
    check(std::abs(area - 3.14159265 * 400) < 10, "rasterizer circle area (within flattening tolerance)");
}

void testCanvas() {
    raster::Bitmap b(4, 4, -1);
    raster::Canvas c(b);
    c.blendPixel(0, 0, raster::Bitmap::argb(255, 0, 0, 0), 128);
    int32_t g = b.get(0, 0) & 0xFF;
    check(g >= 126 && g <= 128 && ((b.get(0, 0) >> 24) & 0xFF) == 255, "canvas 50% black over white");
    c.fillRect(1, 1, 2, 2, raster::Bitmap::argb(255, 255, 0, 0));
    check(b.get(1, 1) == raster::Bitmap::argb(255, 255, 0, 0) && b.get(3, 3) == -1, "canvas fillRect");
    raster::Bitmap t(1, 1, 0);
    raster::Canvas ct(t);
    ct.blendPixel(0, 0, raster::Bitmap::argb(128, 0, 0, 255), 255);
    check(((t.get(0, 0) >> 24) & 0xFF) == 128 && (t.get(0, 0) & 0xFF) == 255, "canvas over transparent");
}

void testFonts() {
    check(font::FontManager::classify(u"함초롬돋움") == font::FontManager::CLASS_SANS, "classify 돋움 as sans");
    check(font::FontManager::classify(u"함초롬바탕") == font::FontManager::CLASS_SERIF, "classify 바탕 as serif");
    check(font::FontManager::classify(u"Malgun Gothic") == font::FontManager::CLASS_SANS, "classify Malgun Gothic");
    check(font::FontManager::classify(u"Times New Roman") == font::FontManager::CLASS_SERIF, "classify Times");
    // [한글] 배포할 수 없는 글꼴 이름은 비슷한 오픈소스 글꼴로, 나눔이 더 비슷한 이름은 -1 로.
    check(font::FontManager::lookAlike(u"돋움체", false) == font::EmbeddedFonts::GOTHIC_REGULAR, "look-alike 돋움체");
    check(font::FontManager::lookAlike(u"한양중고딕", true) == font::EmbeddedFonts::GOTHIC_BOLD, "look-alike bold 한양중고딕");
    check(font::FontManager::lookAlike(u"한양견고딕", false) == font::EmbeddedFonts::GOTHIC_BOLD, "look-alike 한양견고딕");
    check(font::FontManager::lookAlike(u"HY견고딕", false) == font::EmbeddedFonts::HEADLINE, "look-alike HY견고딕");
    check(font::FontManager::lookAlike(u"HY헤드라인M", false) == font::EmbeddedFonts::HEADLINE, "look-alike HY헤드라인M");
    check(font::FontManager::lookAlike(u"Times New Roman", true) == font::EmbeddedFonts::TIMES_BOLD, "look-alike bold Times");
    check(font::FontManager::lookAlike(u"맑은 고딕", false) == -1 && font::FontManager::lookAlike(u"함초롬돋움", false) == -1 &&
              font::FontManager::lookAlike(u"휴먼명조", false) == -1, "faces the Nanum fonts match best");
    if (font::EmbeddedFonts::get(font::EmbeddedFonts::GOTHIC_REGULAR)) {
        font::FontManager alike;
        std::shared_ptr<font::FontSet> dotum = alike.resolve(u"돋움", false, false);
        int32_t glyph = 0;
        check(dotum->find(0xAC00, glyph) == 0 && glyph != 0, "돋움 draws Hangul with the look-alike");
        check(dotum->find(u'.', glyph) != 0 && dotum->find(u' ', glyph) != 0 && glyph != 0,
              "punctuation and spaces stay with the Nanum fonts");
        std::shared_ptr<font::FontSet> arial = alike.resolve(u"Arial", false, false);
        check(arial->find(u'A', glyph) == 0 && glyph != 0 && arial->find(0xAC00, glyph) != 0, "Arial look-alike is Latin only");
        for (int32_t role = 0; role < font::EmbeddedFonts::ROLE_COUNT; role++) {
            check(font::EmbeddedFonts::get(role) != nullptr, font::EmbeddedFonts::fileName(role).c_str());
        }
    }
    check(font::TrueTypeFont::faceCount(bytes({1, 2, 3, 4, 5, 6, 7, 8, 9, 10, 11, 12})) == 0, "faceCount rejects non-font");

    font::FontManager fonts;
    std::shared_ptr<font::FontSet> serif;
    try {
        serif = fonts.resolve(u"함초롬바탕", false, false);
    } catch (const HwpException& e) {
        check(false, e.what());
        return;
    }
    check(serif->faces().size() == 4, "embedded serif set has primary and fallbacks");
    const font::TrueTypeFont& f = serif->primary().font();
    bool named = false;
    for (const std::u16string& n : f.familyNames()) {
        if (n == u"나눔명조" || n == u"NanumMyeongjo") named = true;
    }
    check(named, "serif face is Nanum Myeongjo");
    int32_t glyph = 0;
    check(serif->find(0xAC00, glyph) == 0 && glyph != 0, "Hangul from primary font");
    check(serif->find(0x6F22, glyph) == 3 && glyph != 0, "Hanja from fallback font");
    raster::Path outline;
    f.appendOutline(f.glyphIndex(0xAC00), outline);
    check(!outline.isEmpty(), "glyph outline read");
    raster::Path composite;  // Nanum builds many glyphs from components
    f.appendOutline(f.glyphIndex(0xD55C), composite);
    check(!composite.isEmpty(), "composite glyph outline read");

    std::shared_ptr<font::FontSet> bold = fonts.resolve(u"돋움", true, false);
    check(bold->primary().font().isBold() && !bold->primary().syntheticBold(), "real bold sans");
    int32_t hanjaFace = bold->find(0x6F22, glyph);
    check(bold->faces()[hanjaFace].syntheticBold(), "synthetic bold for regular-only fallback");

    double w = font::TextPainter::measure(*serif, u"가나", 20, 1.0, 0);
    double w2 = font::TextPainter::measure(*serif, u"가나", 20, 0.5, 0);
    check(w > 30 && w < 45 && std::abs(w2 - w / 2) < 0.01, "measure with horizontal scale");

    raster::Bitmap page(200, 60, -1);
    raster::Canvas canvas(page);
    font::TextPainter::drawText(canvas, fonts.glyphCache(), *serif, u"한글 漢字", 10, 40, 24, 1.0, 0,
                                raster::Bitmap::argb(255, 0, 0, 0));
    int32_t dark = 0;
    for (int32_t p : page.pixels()) {
        if ((p & 0xFF) < 128) dark++;
    }
    check(dark > 200 && dark < 4000, "text drawn on canvas");

    api::RenderOptions o;
    o.dpi = 144;
    raster::Bitmap sample = api::TextSampleRenderer::render(fonts, u"가나다\nabc", u"돋움", 10, true, false, o);
    check(sample.height() > 40 && sample.width() > 40, "text sample image sized for two lines at 144 dpi");
    bool threw = false;
    try {
        api::TextSampleRenderer::render(fonts, u"x", u"", 0, false, false, o);
    } catch (const HwpException&) {
        threw = true;
    }
    check(threw, "text sample rejects size 0");
}

raster::Bitmap gradient(int32_t w, int32_t h, bool alpha) {
    raster::Bitmap b(w, h, 0);
    for (int32_t y = 0; y < h; y++)
        for (int32_t x = 0; x < w; x++)
            b.set(x, y, raster::Bitmap::argb(alpha ? (x * 255 / (w - 1)) : 255, x * 255 / (w - 1), y * 255 / (h - 1), (x * y) & 0xFF));
    return b;
}

void testDecoders() {
    raster::Bitmap src = gradient(61, 47, true);
    std::unique_ptr<raster::Bitmap> png = codec::ImageDecoder::decode(codec::PngEncoder::encode(src, 96));
    check(png->width() == 61 && png->pixels() == src.pixels(), "PNG encode -> decode is lossless");

    raster::Bitmap opaque = gradient(61, 47, false);
    for (int32_t c = 0; c < 3; c++) {
        codec::TiffWriter w(c, 96);
        w.addPage(opaque);
        std::unique_ptr<raster::Bitmap> t = codec::ImageDecoder::decode(w.finish());
        check(t->pixels() == opaque.pixels(), c == 0 ? "TIFF none round trip" : c == 1 ? "TIFF LZW round trip" : "TIFF PackBits round trip");
    }

    std::unique_ptr<raster::Bitmap> jpg = codec::ImageDecoder::decode(codec::JpegEncoder::encode(opaque, 95, 96));
    double se = 0;
    for (size_t i = 0; i < opaque.pixels().size(); i++) {
        int32_t a = opaque.pixels()[i], b = jpg->pixels()[i];
        for (int32_t sh = 0; sh < 24; sh += 8) {
            double d = ((a >> sh) & 0xFF) - ((b >> sh) & 0xFF);
            se += d * d;
        }
    }
    double mse = se / (opaque.pixels().size() * 3.0);
    double psnr = 10 * std::log10(255.0 * 255.0 / (mse > 0 ? mse : 1e-9));
    check(jpg->width() == 61 && psnr > 35, "JPEG encode -> decode PSNR above 35 dB");
    {
        // A vector PDF embeds a YCbCr JPEG as it is; a changed bitmap drops its JPEG source.
        std::vector<uint8_t> file = codec::JpegEncoder::encode(opaque, 95, 96);
        check(codec::JpegDecoder::pdfColorSpace(file) == "/DeviceRGB", "JPEG embeds in PDF as DeviceRGB");
        check(codec::JpegDecoder::pdfColorSpace(bytes({1, 2, 3})).empty(), "non-JPEG is not embedded");
        raster::Bitmap copy = *jpg;
        copy.setJpegSource(std::make_shared<const std::vector<uint8_t>>(file));
        check(copy.jpegSource() != nullptr, "bitmap keeps its JPEG source");
        copy.set(0, 0, 0);
        check(copy.jpegSource() == nullptr, "editing pixels drops the JPEG source");
    }

    bool threw = false;
    try {
        codec::ImageDecoder::decode(bytes({1, 2, 3, 4, 5, 6, 7, 8, 9}));
    } catch (const HwpException& e) {
        threw = e.code() == ErrorCode::UnsupportedFormat;
    }
    check(threw, "unknown image format rejected");
}

/// 열리지 않았거나 아직 다 읽히지 않은(전부 0) 파일은 형식 오류가 아니라 입출력 오류로 보고한다.
void testUnreadFileIsIoError() {
    std::string path = (std::filesystem::temp_directory_path() / "hwpimg_unread_test.hwp").u8string();
    io::FileUtil::writeAll(path, std::vector<uint8_t>(4096, 0));
    ErrorCode code = ErrorCode::Internal;
    try {
        api::DocumentLoader::loadFile(path);
    } catch (const HwpException& e) {
        code = e.code();
    }
    check(code == ErrorCode::IoError, "all-zero file reported as an I/O error");
    std::error_code ec;
    std::filesystem::remove(std::filesystem::u8path(path), ec);
    code = ErrorCode::Internal;
    try {
        api::DocumentLoader::loadFile(path);
    } catch (const HwpException& e) {
        code = e.code();
    }
    check(code == ErrorCode::IoError, "missing file reported as an I/O error");
}

namespace {
/// Share of pixels that are not white.
double inkRatio(const raster::Bitmap& bmp) {
    int64_t ink = 0;
    for (int32_t p : bmp.pixels()) {
        if ((p & 0xFFFFFF) != 0xFFFFFF) ink++;
    }
    return static_cast<double>(ink) / static_cast<double>(bmp.pixels().size());
}
} // namespace

void testShapeCurrentSize() {
    // A text box that grew taller with its text keeps a stale object height; its current size
    // and matrix give the real one.
    model::GenericControl g(model::ControlKind::Shape, 0);
    g.hasPlacement = true;
    g.placement.width = 48403;
    g.placement.height = 1750;
    g.geometry.originalWidth = 31740;
    g.geometry.originalHeight = 2580;
    g.geometry.currentWidth = 48403;
    g.geometry.currentHeight = 3999;
    double m[6] = {1.525, 0, 0, 0, 1.550, 0};
    for (int k = 0; k < 6; k++) g.geometry.matrix[k] = m[k];
    g.lists.emplace_back();
    model::adoptCurrentSize(g);
    check(g.placement.height == 3999, "text box takes its current height");
    // A shape scaled as a whole keeps its object size.
    model::GenericControl s(model::ControlKind::Shape, 0);
    s.hasPlacement = true;
    s.placement.width = 7312;
    s.placement.height = 1300;
    s.geometry.originalWidth = 30880;
    s.geometry.originalHeight = 6832;
    s.geometry.currentWidth = 30880;
    s.geometry.currentHeight = 6832;
    s.lists.emplace_back();
    model::adoptCurrentSize(s);
    check(s.placement.height == 1300 && s.placement.width == 7312, "scaled shape keeps its size");
}

void testTableGeometry() {
    // 2 x 2 table where row 0 is one merged cell: column boundaries come from row 1.
    model::TableControl t;
    t.rows = 2;
    t.cols = 2;
    model::TableCell a;
    a.col = 0; a.row = 0; a.colSpan = 2; a.width = 3000; a.height = 500;
    model::TableCell b;
    b.col = 0; b.row = 1; b.width = 1000; b.height = 700;
    model::TableCell c;
    c.col = 1; c.row = 1; c.width = 2000; c.height = 700;
    t.cells = {a, b, c};
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    const render::TableGeometry& g = render::TableRenderer::geometry(ctx, t);
    check(g.colX.size() == 3 && g.colX[1] == 1000 && g.colX[2] == 3000, "table columns solved from cell widths");
    check(g.rowY.size() == 3 && g.rowY[1] == 500 && g.rowY[2] == 1200, "table rows solved from cell heights");
    // Top row and most others store no height: the row that stores one keeps it, and the empty
    // rows share what the table's height leaves.
    model::TableControl e;
    e.rows = 5;
    e.cols = 1;
    e.placement.height = 10000;
    for (int32_t r = 0; r < 5; r++) {
        model::TableCell cell;
        cell.row = r; cell.width = 3000; cell.height = r == 1 ? 1000 : 0;
        e.cells.push_back(cell);
    }
    const render::TableGeometry& ge = render::TableRenderer::geometry(ctx, e);
    check(ge.rowY.size() == 6 && std::fabs(ge.rowY[2] - ge.rowY[1] - 1000) < 1 && std::fabs(ge.rowY[5] - 10000) < 1,
          "stored row height kept below an empty top row");
    // 한 행의 한 행짜리 칸들이 서로 다른 높이를 저장하면 가장 큰 높이가 행 높이다
    // (첫 칸만 100 작게 저장된 경우). One row whose cells store different heights is as tall
    // as the tallest of them.
    model::TableControl m;
    m.rows = 2;
    m.cols = 2;
    for (int32_t r = 0; r < 2; r++) {
        for (int32_t col = 0; col < 2; col++) {
            model::TableCell cell;
            cell.row = r; cell.col = col; cell.width = 1000; cell.height = col == 0 ? 1282 : 1382;
            m.cells.push_back(cell);
        }
    }
    const render::TableGeometry& gm = render::TableRenderer::geometry(ctx, m);
    check(gm.rowY.size() == 3 && std::fabs(gm.rowY[1] - 1382) < 1 && std::fabs(gm.rowY[2] - 2764) < 1,
          "row takes the tallest stored cell height");
    check(render::RenderContext::formatNumber(14, 2) == u"XIV" && render::RenderContext::formatNumber(3, 5) == u"c",
          "page number formats");
}

void testShapes() {
    // Matrix composition: translate after scale.
    double m[6] = {1, 0, 100, 0, 1, 50};
    double sc[6] = {2, 0, 0, 0, 3, 0};
    model::ShapeMath::compose(m, sc);
    check(m[0] == 2 && m[4] == 3 && m[2] == 100 && m[5] == 50, "shape matrix compose");

    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    raster::Bitmap bmp(100, 100, raster::Bitmap::argb(255, 255, 255, 255));
    render::Device dev(bmp, fonts.glyphCache(), 72);  // 72 dpi: 100 HWPUNIT per pixel

    // Filled rectangle, 2000 x 1000 own units drawn into a 4000 x 4000 box at (1000, 1000).
    model::ShapeGeometry rect;
    rect.type = model::ShapeGeometry::RECT;
    rect.originalWidth = 2000;
    rect.originalHeight = 1000;
    rect.fill.fillType = 1;
    rect.fill.backgroundColor = 0x0000FF;  // COLORREF red
    rect.lineType = 1;
    rect.lineColor = 0;
    double bm[6];
    render::ShapeRenderer::boxMatrix(rect, 1000, 1000, 4000, 4000, bm);
    render::ShapeRenderer::draw(ctx, dev, rect, bm);
    int32_t inside = bmp.get(30, 30);
    check(((inside >> 16) & 0xFF) > 200 && (inside & 0xFF) < 50, "rectangle filled with its colour");
    check((bmp.get(10, 30) & 0xFF) < 60, "rectangle outline drawn on its left edge");
    check(bmp.get(60, 60) == raster::Bitmap::argb(255, 255, 255, 255), "nothing drawn outside the box");

    // [한글] 2번 선은 한컴처럼 긴 토막(굵기의 7.5배)과 그보다 짧은 간격(4.2배)으로 그린다.
    // Line type 2 uses long strokes with shorter gaps, as Hancom draws it.
    {
        raster::Bitmap db(100, 10, raster::Bitmap::argb(255, 255, 255, 255));
        render::Device ddev(db, fonts.glyphCache(), 72);
        ddev.drawLine(0, 500, 10000, 500, 200, raster::Bitmap::argb(255, 0, 0, 0), render::Device::LINE_DASH);
        int32_t runs = 0, inked = 0;
        bool prev = false;
        for (int32_t x = 0; x < 100; x++) {
            bool ink = (db.get(x, 5) & 0xFF) < 128;
            if (ink) inked++;
            if (ink && !prev) runs++;
            prev = ink;
        }
        check(runs >= 4 && runs <= 5 && inked > 55 && inked < 75, "dashed line drawn as long strokes with shorter gaps");
    }

    // [한글] 가는 점선은 토막을 1화소로 늘리지 않고, 한 주기가 몇 화소보다 짧으면 1화소 점과 1화소
    // 간격으로 촘촘하게 그린다 (한컴 PDF의 0.36pt 파선은 1.2pt 주기).
    // A thin dotted line becomes dense one-pixel dots instead of widely spaced strokes.
    {
        raster::Bitmap db(100, 10, raster::Bitmap::argb(255, 255, 255, 255));
        render::Device ddev(db, fonts.glyphCache(), 72);
        ddev.drawLine(0, 500, 10000, 500, 36, raster::Bitmap::argb(255, 0, 0, 0), render::Device::LINE_DOT);
        int32_t runs = 0, inked = 0;
        bool prev = false;
        for (int32_t x = 0; x < 100; x++) {
            bool ink = (db.get(x, 5) & 0xFF) < 128;
            if (ink) inked++;
            if (ink && !prev) runs++;
            prev = ink;
        }
        check(runs >= 45 && inked <= 55, "thin dotted line drawn as dense one-pixel dots");
    }

    // Line with an arrowhead at its end: the head is wider than the line.
    {
        raster::Bitmap ab(100, 100, raster::Bitmap::argb(255, 255, 255, 255));
        render::Device adev(ab, fonts.glyphCache(), 72);
        model::ShapeGeometry line;
        line.type = model::ShapeGeometry::LINE;
        line.originalWidth = 8000;
        line.originalHeight = 0;
        line.points = {0, 0, 8000, 0};
        line.lineType = 1;
        line.lineColor = 0;
        line.lineWidth = 28;
        line.tailStyle = 1;
        line.tailSize = 4;
        double lm[6] = {1, 0, 1000, 0, 1, 5000};
        render::ShapeRenderer::draw(ctx, adev, line, lm);
        check((ab.get(82, 47) & 0xFF) < 128, "arrowhead drawn beside the line near its end");
        check(ab.get(30, 47) == raster::Bitmap::argb(255, 255, 255, 255), "no head along the line");
    }

    // Parallel shadow to the lower right, 600 HWPUNIT (6 px here) beyond the body.
    {
        raster::Bitmap sb(100, 100, raster::Bitmap::argb(255, 255, 255, 255));
        render::Device sdev(sb, fonts.glyphCache(), 72);
        model::ShapeGeometry box = rect;
        box.shadowType = 4;
        box.shadowColor = 0x000000;
        double sm[6];
        render::ShapeRenderer::boxMatrix(box, 1000, 1000, 4000, 4000, sm);
        render::ShapeRenderer::draw(ctx, sdev, box, sm);
        check((sb.get(53, 53) & 0xFFFFFF) == 0, "shadow drawn beyond the body");
        check((sb.get(5, 53) & 0xFFFFFF) == 0xFFFFFF, "no shadow on the other side");
    }

    // Group member: its matrix places it relative to the group origin.
    model::ShapeGeometry ell;
    ell.type = model::ShapeGeometry::ELLIPSE;
    ell.inGroup = true;
    ell.originalWidth = 1000;
    ell.originalHeight = 1000;
    ell.matrix[2] = 1000;  // 10 px right of the group origin
    ell.fill.fillType = 1;
    ell.fill.backgroundColor = 0xFF0000;  // blue
    double gm[6];
    render::ShapeRenderer::groupMatrix(ell, 6000, 6000, gm);
    render::ShapeRenderer::draw(ctx, dev, ell, gm);
    int32_t c = bmp.get(75, 65);
    check((c & 0xFF) > 200 && ((c >> 16) & 0xFF) < 50, "group member drawn at its matrix position");
    check(bmp.get(70, 60) == raster::Bitmap::argb(255, 255, 255, 255), "ellipse corner left empty");
}

void testEquations() {
    using equation::EqNode;
    using equation::EqParser;
    auto f = EqParser::parse(u"{1} over {2}");
    check(f->type == EqNode::FRACTION && f->children.size() == 2, "equation: over makes a fraction");
    auto r = EqParser::parse(u"sqrt {3} of {5}");
    check(r->type == EqNode::ROOT && r->children.size() == 2, "equation: sqrt n of x has an index");
    auto sc = EqParser::parse(u"a_{n}^{2}");
    check(sc->type == EqNode::SCRIPT && sc->children[1] && sc->children[2], "equation: sub and sup on one base");
    auto fe = EqParser::parse(u"LEFT ( x RIGHT )");
    check(fe->type == EqNode::FENCE && fe->left == u"(" && fe->right == u")", "equation: left/right fence");
    auto ca = EqParser::parse(u"cases{a && b # c && d}");
    check(ca->type == EqNode::MATRIX && ca->children.size() == 2 && ca->children[0]->children.size() == 2,
          "equation: cases rows and columns");
    auto gr = EqParser::parse(u"alpha + SIGMA + Sigma");
    check(gr->type == EqNode::ROW && gr->children.size() == 5 && gr->children[2]->text == u"\u03A3" &&
              gr->children[4]->text == u"\u03A3",
          "equation: Greek letters by case");
    // [한글] 한글 수식 규격(1.3)의 명령과 예제.
    auto term = EqParser::parse(u"10a^3 over 2^k x");
    check(term->type == EqNode::ROW && term->children.size() == 2 && term->children[0]->type == EqNode::FRACTION &&
              term->children[0]->children[0]->children.size() == 2 && term->children[0]->children[1]->type == EqNode::SCRIPT,
          "equation: letters and digits without a space are one term of a fraction");
    auto limits = EqParser::parse(u"lim_N->inf 1");
    check(limits->children.size() == 2 && limits->children[0]->type == EqNode::SCRIPT &&
              limits->children[0]->children[1]->children.size() == 3,
          "equation: a limit runs to the next space");
    auto lg = EqParser::parse(u"logx");
    check(lg->children.size() == 2 && lg->children[0]->type == EqNode::FUNCTION && lg->children[1]->text == u"x",
          "equation: logx is log x");
    auto col = EqParser::parse(u"COLOR {255,0,128} {3}");
    check(col->type == EqNode::COLOR && col->color == 0xFF0080, "equation: colour command");
    auto rel = EqParser::parse(u"A REL <-> {+2} {-5} B");
    check(rel->children.size() == 3 && rel->children[1]->type == EqNode::RELATION && rel->children[1]->text == u"\u2194" &&
              rel->children[1]->children[1],
          "equation: relation arrow with text above and below");
    auto cols = EqParser::parse(u"matrix{col{a#b} rcol{1#2}}");
    check(cols->type == EqNode::MATRIX && cols->children.size() == 2 && cols->children[0]->children.size() == 2 &&
              cols->aligns.size() == 2 && cols->aligns[1] == 2,
          "equation: matrix written by columns");
    check(EqParser::parse(u"image")->text == u"\u2252" && EqParser::parse(u"ATT")->text == u"\u203B" &&
              EqParser::parse(u"deg")->type == EqNode::FUNCTION && EqParser::parse(u"DEG")->text == u"\u00B0",
          "equation: symbols of the published table");
    // Malformed scripts must not crash or loop.
    for (const char16_t* bad : {u"LONGDIV", u"LADDER {", u"SLADDER{&&#&}", u"matrix{col", u"matrix{col{col{col}}}", u"COLOR {1", u"scale",
                                u"scale 0 scale 9999999999 x", u"REL", u"bigg", u"x LSUB", u"LSUP", u"over", u"_", u"a over"}) {
        font::FontManager some;
        auto set = some.resolve(u"\uBC14\uD0D5", false, false);
        equation::EqLayout(*set, *set, *set).layout(*EqParser::parse(bad), 1000, 0);
    }
    std::u16string deep;
    for (int32_t k = 0; k < 3000; k++) deep += u"scale 90 matrix{col{";
    EqParser::parse(deep);
    EqParser::parse(u"}}}{{ LEFT RIGHT over over ^ _ sqrt root of matrix{ # & } RIGHT (");
    EqParser::parse(u"");

    font::FontManager fonts;
    auto roman = fonts.resolve(u"\uBC14\uD0D5", false, false);
    auto italic = fonts.resolve(u"\uBC14\uD0D5", false, true);
    auto bold = fonts.resolve(u"\uBC14\uD0D5", true, false);
    equation::EqLayout layout(*roman, *italic, *bold);
    equation::EqBox one = layout.layout(*EqParser::parse(u"x"), 1000, 0);
    equation::EqBox frac = layout.layout(*f, 1000, 0);
    check(std::abs(one.height() - 1020) < 1, "equation: text box height");
    check(frac.height() > 2200 && frac.height() < 2500 && frac.ascent > 1400, "equation: fraction box like Hancom's");
}

void testRenderSample(const std::string& dir, const char* file, int32_t minPages) {
    std::string what = std::string("render ") + file;
    try {
        std::shared_ptr<const model::Document> doc(api::DocumentLoader::loadFile(dir + "/" + file).release());
        api::DocumentRenderer r(doc, std::make_shared<font::FontManager>());
        int32_t pages = r.pageCount();
        std::string w1 = what + ": page count";
        check(pages >= minPages, w1.c_str());
        api::RenderOptions o;
        o.dpi = 48;
        double ink = 0;
        for (int32_t i = 0; i < pages; i++) {
            raster::Bitmap bmp = r.renderPage(i, o);
            ink = std::max(ink, inkRatio(bmp));
            std::string w2 = what + ": A4 page size";
            check(bmp.width() == 397 && bmp.height() == 561, w2.c_str());
        }
        std::string w3 = what + ": pages have content";
        check(ink > 0.02, w3.c_str());
        bool threw = false;
        try {
            r.renderPage(pages, o);
        } catch (const HwpException& e) {
            threw = e.code() == ErrorCode::PageOutOfRange;
        }
        std::string w4 = what + ": page index checked";
        check(threw, w4.c_str());
    } catch (const HwpException& e) {
        std::fprintf(stderr, "  %s: %s\n", file, e.what());
        check(false, what.c_str());
    }
}

void put16(std::vector<uint8_t>& v, int x) {
    v.push_back(static_cast<uint8_t>(x & 0xFF));
    v.push_back(static_cast<uint8_t>((x >> 8) & 0xFF));
}

void put32(std::vector<uint8_t>& v, int64_t x) {
    put16(v, static_cast<int>(x & 0xFFFF));
    put16(v, static_cast<int>((x >> 16) & 0xFFFF));
}

void wmfRecord(std::vector<uint8_t>& v, int fn, std::initializer_list<int> params) {
    put32(v, 3 + static_cast<int64_t>(params.size()));
    put16(v, fn);
    for (int p : params) put16(v, p);
}

void emfRecord(std::vector<uint8_t>& v, int64_t type, std::initializer_list<int64_t> params) {
    put32(v, type);
    put32(v, 8 + 4 * static_cast<int64_t>(params.size()));
    for (int64_t p : params) put32(v, p);
}

void testMetafiles() {
    check(io::Cp949::decode(reinterpret_cast<const uint8_t*>("\xB0\xA1" "A"), 3) == u"\uAC00A", "cp949 decode");

    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    const int32_t white = raster::Bitmap::argb(255, 255, 255, 255);

    // WMF: window 0..100, a red brush, a rectangle covering the left half.
    std::vector<uint8_t> wmf;
    put16(wmf, 1); put16(wmf, 9); put16(wmf, 0x300); put32(wmf, 0); put16(wmf, 2); put32(wmf, 0); put16(wmf, 0);
    wmfRecord(wmf, 0x020B, {0, 0});
    wmfRecord(wmf, 0x020C, {100, 100});
    wmfRecord(wmf, 0x02FC, {0, 0x00FF, 0x0000, 0});  // solid brush, COLORREF red
    wmfRecord(wmf, 0x012D, {0});
    wmfRecord(wmf, 0x02FA, {5, 0, 0, 0, 0});        // null pen
    wmfRecord(wmf, 0x012D, {1});
    wmfRecord(wmf, 0x041B, {100, 50, 0, 0});        // bottom, right, top, left
    wmfRecord(wmf, 0x0000, {});
    check(metafile::WmfPlayer::isWmf(wmf), "wmf detected");
    {
        raster::Bitmap bmp(100, 100, white);
        render::Device dev(bmp, fonts.glyphCache(), 72);
        metafile::WmfPlayer::play(ctx, dev, wmf, 0, 0, 10000, 10000);
        int32_t left = bmp.get(20, 50);
        check(((left >> 16) & 0xFF) > 200 && (left & 0xFF) < 50, "wmf rectangle filled red");
        check(bmp.get(80, 50) == white, "wmf right half untouched");
    }

    // EMF: frame 0..1000 (0.01 mm) on a 100 px / 10 mm device, a blue ellipse filling it.
    std::vector<uint8_t> emf;
    emfRecord(emf, 1, {0, 0, 99, 99, 0, 0, 1000, 1000, 0x464D4520, 0x10000, 0, 0, 0, 0, 0, 0, 100, 100, 10, 10});
    emfRecord(emf, 39, {1, 0, 0xFF0000, 0});   // brush #1: COLORREF blue
    emfRecord(emf, 37, {1});
    emfRecord(emf, 37, {0x80000008LL});        // NULL_PEN
    emfRecord(emf, 42, {0, 0, 100, 100});
    emfRecord(emf, 14, {0, 16, 20});
    check(metafile::EmfPlayer::isEmf(emf), "emf detected");
    {
        raster::Bitmap bmp(100, 100, white);
        render::Device dev(bmp, fonts.glyphCache(), 72);
        metafile::EmfPlayer::play(ctx, dev, emf, 0, 0, 10000, 10000);
        int32_t centre = bmp.get(50, 50);
        check((centre & 0xFF) > 200 && ((centre >> 16) & 0xFF) < 50, "emf ellipse filled blue");
        check(bmp.get(2, 2) == white, "emf ellipse leaves the corner");
    }
}

// [한글] 한 줄짜리 문단을 높이가 같은 여러 줄로 나눈다. 본문의 반보다 높은 글줄은 한컴이 쓴 배치로 보지 않기 때문이다.
// Splits a one-line paragraph into lines of equal height: a text line over half a body high is not a layout of Hancom's.
void splitLine(model::Paragraph& p, int32_t parts) {
    const model::LineSeg whole = p.lineSegs.at(0);
    p.lineSegs.clear();
    p.text += std::u16string(static_cast<size_t>(parts - 1), u'x');
    for (int32_t i = 0; i < parts; i++) {
        model::LineSeg seg = whole;
        seg.textStart = i;
        seg.lineHeight = whole.lineHeight / parts;
        seg.textHeight = seg.lineHeight;
        seg.vertPos = whole.vertPos + i * seg.lineHeight;
        if (i + 1 < parts) seg.lineSpacing = 0;
        p.lineSegs.push_back(seg);
    }
}

void testKeepWithNextMovesWithNextLine() {
    // [한글] '다음 문단과 함께' 문단(B)과 다음 문단(C) 첫 줄이 이 쪽에 함께 들어가지 않으면 B 도 다음 쪽으로
    // 넘어가 C 와 같은 쪽에 놓인다 (한컴 2024). A keep-with-next paragraph goes on with the next line.
    model::Document doc;
    doc.sections.resize(1);
    model::Section& sec = doc.sections[0];
    sec.pageDef.height = 20000;
    sec.pageDef.marginTop = 0;
    sec.pageDef.marginBottom = 0;
    sec.pageDef.marginHeader = 0;
    sec.pageDef.marginFooter = 0;
    model::ParaShape plain;
    model::ParaShape keep;
    keep.attr1 = 1LL << 17;
    doc.docInfo.paraShapes.push_back(plain);
    doc.docInfo.paraShapes.push_back(keep);
    auto para = [&](const char16_t* text, int32_t shape, int32_t v, int32_t h) {
        model::Paragraph p;
        p.text = text;
        p.paraShapeId = shape;
        model::LineSeg seg;
        seg.vertPos = v;
        seg.lineHeight = h;
        seg.textHeight = h;
        seg.segmentWidth = 10000;
        p.lineSegs.push_back(seg);
        sec.paragraphs.push_back(p);
    };
    para(u"A", 0, 0, 16000);
    para(u"B", 1, 16000, 1000);
    para(u"C", 0, 17000, 3500);
    splitLine(sec.paragraphs[0], 4);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    check(pages.size() == 2 && pages[0].lines.size() == 4 && pages[1].lines.size() == 2,
          "a keep-with-next paragraph goes to the next page with the next paragraph's first line");
    // [한글] 저장된 배치가 C 를 이미 새 쪽 위(1000)에 두었으면 B 는 그 바로 위(0)에, C 는 저장 위치에 놓인다.
    // When the stored layout already starts C on the new page, B goes right above it.
    sec.paragraphs[2].lineSegs[0].vertPos = 1000;
    layout::Paginator pager2(ctx);
    pages = pager2.paginate();
    bool stacked = pages.size() == 2 && pages[1].lines.size() == 2;
    if (stacked) {
        stacked = std::fabs(pages[1].lines[0].y - pages[1].bodyY) < 1 &&
                  std::fabs(pages[1].lines[1].y - pages[1].bodyY - 1000) < 1;
    }
    check(stacked, "a moved keep-with-next paragraph sits right above the next paragraph's stored line");
}

void testEndnotes() {
    // One body line with an endnote mark; the note flows after the body below a separator.
    model::Document doc;
    doc.sections.resize(1);
    model::Section& sec = doc.sections[0];
    sec.endnoteShape.aboveLine = 1000;
    sec.endnoteShape.belowLine = 500;
    model::Paragraph body;
    body.text = std::u16string(u"A") + model::FIELD_CHAR;
    model::LineSeg seg;
    seg.textStart = 0;
    seg.vertPos = 0;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.lineSpacing = 600;
    seg.segmentWidth = 10000;
    body.lineSegs.push_back(seg);
    auto note = std::make_shared<model::GenericControl>(model::ControlKind::Endnote, model::ctrlId('e', 'n', ' ', ' '));
    model::Paragraph noteText;
    noteText.text = u"note";
    noteText.lineSegs.push_back(seg);
    note->lists.push_back({noteText});
    body.controls.push_back(note);
    sec.paragraphs.push_back(body);

    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    check(pages.size() == 1 && pages[0].lines.size() == 2, "endnote line placed after the body");
    if (pages.size() == 1 && pages[0].lines.size() == 2) {
        const layout::PageLayout::Line& l = pages[0].lines[1];
        check(l.noteNumber == 1, "endnote line carries its number");
        check(std::fabs(l.y - pages[0].bodyY - (1000 + 1000 + 500)) < 1, "endnote below body, gap and separator");
        check(pages[0].rules.size() == 1, "endnote separator rule");
    }
}

// [한글] 칸 자리와 크기로 표를 만든다. / A table from cell places and sizes: {row, col, rowSpan, colSpan, width, height}.
model::TableControl tableOf(int32_t rows, int32_t cols, int32_t width, int32_t height, const std::vector<std::array<int32_t, 6>>& cells) {
    model::TableControl t;
    t.rows = rows;
    t.cols = cols;
    t.placement.width = width;
    t.placement.height = height;
    for (const std::array<int32_t, 6>& v : cells) {
        model::TableCell c;
        c.row = v[0]; c.col = v[1]; c.rowSpan = v[2]; c.colSpan = v[3]; c.width = v[4]; c.height = v[5];
        t.cells.push_back(c);
    }
    return t;
}

void testTableStoredBoundaries() {
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    // 행마다 열 폭이 어긋나면 모든 칸이 저장 폭을 갖는 경계를 쓴다.
    // Rows that disagree about the columns: every cell gets at least its stored width.
    model::TableControl odd = tableOf(3, 3, 2500, 3000, {{0, 0, 1, 1, 1000, 1000}, {0, 1, 1, 2, 1500, 1000}, {1, 0, 1, 2, 1000, 1000},
                                                        {1, 2, 1, 1, 500, 1000}, {2, 0, 1, 2, 2000, 1000}, {2, 2, 1, 1, 500, 1000}});
    const render::TableGeometry& go = render::TableRenderer::geometry(ctx, odd);
    check(go.colX.size() == 4 && std::fabs(go.colX[1] - 1000) < 1 && std::fabs(go.colX[2] - 2000) < 1 && std::fabs(go.colX[3] - 2500) < 1,
          "conflicting columns: every cell keeps its stored width");
    // 표 폭에 1% 이내로 모자라면 마지막 열이 채운다. 더 모자라면 그대로 둔다.
    model::TableControl shortBy = tableOf(1, 2, 10050, 1000, {{0, 0, 1, 1, 4000, 1000}, {0, 1, 1, 1, 6000, 1000}});
    check(std::fabs(render::TableRenderer::geometry(ctx, shortBy).colX.back() - 10050) < 1, "last column reaches the table's width");
    model::TableControl farShort = tableOf(1, 2, 12000, 1000, {{0, 0, 1, 1, 4000, 1000}, {0, 1, 1, 1, 6000, 1000}});
    check(std::fabs(render::TableRenderer::geometry(ctx, farShort).colX.back() - 10000) < 1, "a much narrower table keeps its columns");
}

void testInlineTableSpanHeight() {
    // 글자처럼 취급한 표의 높이가 행 합보다 크고, 두 행에 걸친 칸이 그만큼 더 크게 저장돼 있으면 걸친 마지막 행만 먼저 커진다.
    // The spanning cell's last row takes the height its rows lack first; the rest is shared in proportion.
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    model::TableControl t = tableOf(2, 2, 2000, 4000, {{0, 0, 2, 1, 1000, 3000}, {0, 1, 1, 1, 1000, 500}, {1, 1, 1, 1, 1000, 1500}});
    t.placement.attr = 1;
    model::Paragraph p;
    model::LineSeg seg;
    seg.lineHeight = 500;
    seg.textHeight = 500;
    seg.segmentWidth = 1000;
    p.lineSegs.push_back(seg);
    t.lists.push_back({p});
    t.cells[0].listIndex = 0;
    const render::TableGeometry& g = render::TableRenderer::geometry(ctx, t);
    // 행 500 + 2500 이 된 뒤, 남은 높이는 같은 비율로 늘어난다 (3000 -> 4000).
    check(g.rowY.size() == 3 && std::fabs(g.rowY[1] - 2000.0 / 3) < 1 && std::fabs(g.rowY[2] - 4000) < 1,
          "a spanning cell's last row takes the missing height first");
}

// [한글] 글 문단, 표를 품은 문단, 글 문단을 배치한 첫 쪽. / First page of a text, a table and a text paragraph.
layout::PageLayout pageWithTables(const std::vector<model::TableControl>& tables, bool stored, int32_t nextStored) {
    model::Document doc;
    doc.sections.resize(1);
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.segmentWidth = 10000;
    model::Paragraph first;
    first.text = u"a";
    model::Paragraph owner;
    for (const model::TableControl& t : tables) {
        owner.text += model::OBJECT_CHAR;
        owner.controls.push_back(std::make_shared<model::TableControl>(t));
    }
    model::Paragraph next;
    next.text = u"b";
    if (stored) {
        first.lineSegs.push_back(seg);
        seg.vertPos = 1000;
        seg.segmentWidth = 0;
        owner.lineSegs.push_back(seg);
        seg.vertPos = nextStored;
        seg.segmentWidth = 10000;
        next.lineSegs.push_back(seg);
    }
    doc.sections[0].paragraphs = {first, owner, next};
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    layout::PageLayout page = pager.paginate().front();
    for (layout::PageLayout::Block& b : page.blocks) b.control = nullptr;  // 문서는 여기서 사라진다
    return page;
}

void testFloatingTablePlaces() {
    model::TableControl t = tableOf(1, 1, 10000, 5000, {{0, 0, 1, 1, 10000, 5000}});
    const int64_t belowText = (2LL << 3) | (1LL << 21);  // 문단 기준, 위아래 배치
    // 다음 문단이 표 높이만큼만 아래에 저장돼 있으면 세로 위치를 쓰지 않은 배치다.
    t.placement.attr = belowText;
    t.placement.vertOffset = 700;
    layout::PageLayout unused = pageWithTables({t}, true, 6000);
    check(unused.blocks.size() == 1 && std::fabs(unused.blocks[0].y - unused.bodyY - 1000) < 1, "table offset the stored layout did not use");
    layout::PageLayout used = pageWithTables({t}, true, 6700);
    check(used.blocks.size() == 1 && std::fabs(used.blocks[0].y - used.bodyY - 1700) < 1, "table offset the stored layout used");
    // 쪽 안으로 제한한 표는 문단 위로 올라가지 않는다.
    t.placement.attr = belowText | (1LL << 13);
    t.placement.vertOffset = -600;
    layout::PageLayout clamped = pageWithTables({t}, true, 6000);
    check(clamped.blocks.size() == 1 && std::fabs(clamped.blocks[0].y - clamped.bodyY - 1000) < 1, "a table kept in the page stays below its paragraph's top");
    // 본문 위 기준 표는 위 바깥 여백만큼 내려간다.
    t.placement.attr = (1LL << 3) | (1LL << 21);
    t.placement.vertOffset = 2000;
    t.placement.outerMargin[2] = 300;
    layout::PageLayout body = pageWithTables({t}, true, 7000);
    check(body.blocks.size() == 1 && std::fabs(body.blocks[0].y - body.bodyY - 2300) < 1, "a table placed from the body keeps its top margin");
}

void testCellZoneBorder() {
    // 셀 영역의 테두리는 영역 둘레에만 긋고 안쪽 칸 경계에는 긋지 않는다.
    // A cell zone's borders run around the zone, not along the cell edges inside it.
    model::Document doc;
    model::BorderFill none;
    model::BorderFill frame;
    for (model::BorderLine* l : {&frame.left, &frame.right, &frame.top, &frame.bottom}) {
        l->type = 1;
        l->width = 10;
        l->color = 0;
    }
    doc.docInfo.borderFills = {none, frame};
    model::TableControl t = tableOf(1, 2, 8000, 4000, {{0, 0, 1, 1, 4000, 4000}, {0, 1, 1, 1, 4000, 4000}});
    for (model::TableCell& c : t.cells) c.borderFillId = 1;
    model::TableControl::Zone z;
    z.row0 = 0; z.col0 = 0; z.row1 = 0; z.col1 = 1; z.borderFillId = 2;
    t.zones.push_back(z);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    raster::Bitmap bmp(100, 60, raster::Bitmap::argb(255, 255, 255, 255));
    render::Device dev(bmp, fonts.glyphCache(), 72);
    render::TableRenderer::draw(ctx, dev, t, 1000, 1000);
    auto darkAt = [&bmp](int32_t x) {
        bool dark = false;
        for (int32_t d = -1; d <= 1; d++) dark = dark || (bmp.get(x + d, 30) & 0xFF) < 200;
        return dark;
    };
    check(darkAt(10) && darkAt(90) && !darkAt(50), "a cell zone's border runs around the zone only");
}

void testRowsWithoutHeightKeepStoredOnes() {
    // 높이를 저장하지 않은 행 아래의 저장 높이도, 저장·내용 높이의 합이 표 높이와 같으면 지킨다.
    // A stored row height below rows that store none is kept when stored and content heights add up to the table.
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    model::TableControl t = tableOf(5, 1, 2000, 7000, {{0, 0, 1, 1, 2000, 1000}, {1, 0, 1, 1, 2000, 0}, {2, 0, 1, 1, 2000, 0},
                                                      {3, 0, 1, 1, 2000, 3000}, {4, 0, 1, 1, 2000, 0}});
    model::Paragraph p;
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.segmentWidth = 2000;
    p.lineSegs.push_back(seg);
    for (int32_t i = 0; i < 5; i++) {
        t.lists.push_back({p});
        t.cells[static_cast<size_t>(i)].listIndex = i;
    }
    const render::TableGeometry& g = render::TableRenderer::geometry(ctx, t);
    check(g.rowY.size() == 6 && std::fabs(g.rowY[1] - 1000) < 1 && std::fabs(g.rowY[3] - 3000) < 1 && std::fabs(g.rowY[4] - 6000) < 1 &&
              std::fabs(g.rowY[5] - 7000) < 1,
          "a stored row height below rows that store none is kept");
    // 개체가 닿는 끝에는 위아래 바깥 여백이 모두 들어간다.
    auto pic = std::make_shared<model::PictureControl>();
    pic->placement.attr = (2 << 3) | (1LL << 21);
    pic->placement.width = 1000;
    pic->placement.height = 4000;
    pic->placement.outerMargin[2] = 300;
    pic->placement.outerMargin[3] = 200;
    model::Paragraph q = p;
    q.text = std::u16string(1, model::OBJECT_CHAR);
    q.controls.push_back(pic);
    check(std::fabs(render::ParagraphRenderer::floatExtent(ctx, {q}, 2000, true) - 4500) < 1, "an object's reach includes its top outer margin");
}

void testCellFillsMeetWithoutSeam() {
    // 화소 중간에서 맞닿은 같은 색 칸 사이에 옅은 금이 생기지 않는다.
    // No pale line between two cells of one colour that meet inside a pixel.
    model::Document doc;
    model::BorderFill gray;
    gray.fillType = 1;
    gray.backgroundColor = 0x808080;
    doc.docInfo.borderFills = {gray};
    model::TableControl t = tableOf(1, 2, 8000, 4000, {{0, 0, 1, 1, 4050, 4000}, {0, 1, 1, 1, 3950, 4000}});
    for (model::TableCell& c : t.cells) c.borderFillId = 1;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    raster::Bitmap bmp(100, 60, raster::Bitmap::argb(255, 255, 255, 255));
    render::Device dev(bmp, fonts.glyphCache(), 72);
    render::TableRenderer::draw(ctx, dev, t, 1000, 1000);
    bool even = true;
    for (int32_t x = 45; x < 56; x++) even = even && (bmp.get(x, 30) & 0xFF) == 0x80;
    check(even, "cells of one colour meet without a pale line");
}

void testConnectorRoutes() {
    // 연결선은 점 목록을 따른다 (시작점과 끝점이 목록과 달라도). 꺾인 연결선은 안쪽 점을 지나고, 곡선 연결선은 그 점을 모서리로 둥글게 돈다. 직선은 두 점뿐이다.
    // A connector follows its list of points, even where its plain ends differ. A bent one passes its
    // inner points; a curved one rounds them; a straight one has none.
    model::ShapeGeometry g;
    g.type = model::ShapeGeometry::LINE;
    g.points = {0, 0, 1000, 600};
    model::ShapeGeometry bent = g;
    bent.setConnector(1, {0, 90, 500, 90, 500, 690, 1000, 690});
    check(bent.points == std::vector<int32_t>({0, 90, 500, 90, 500, 690, 1000, 690}) && bent.segmentTypes.empty(), "bent connector points");
    model::ShapeGeometry straight = g;
    straight.setConnector(0, {0, 90, 500, 90, 1000, 90});
    check(straight.points == std::vector<int32_t>({0, 90, 1000, 90}), "straight connector keeps two points");
    model::ShapeGeometry curved = g;
    curved.setConnector(2, {0, 0, 500, 0, 500, 600, 1000, 600});
    const raster::Path path = render::ShapeRenderer::outline(curved);
    const std::vector<double>& c = path.coords();
    check(path.verbs().size() == 3 && c.size() == 14 && c[6] == 500 && c[7] == 300 && c[12] == 1000 && c[13] == 600,
          "curved connector joins two quarter ellipses at the middle");
}

void testParagraphFollowsLastTablePart() {
    // 다음 쪽으로 이어진 표의 마지막 조각 뒤 문단이 옛 저장 위치에서는 자기 표가 이 쪽에 들어가지 않지만
    // 조각 바로 아래로 올리면 들어가면, 한컴 2024처럼 조각 바로 아래에 놓는다.
    // The paragraph after the last part of a continued table, stored so far down that its own
    // table would not fit on the page, follows the part directly.
    model::Document doc;
    doc.sections.resize(1);
    model::Section& sec = doc.sections[0];
    auto makeTable = [](int32_t rows, int32_t rowHeight) {
        auto t = std::make_shared<model::TableControl>();
        t->rows = rows;
        t->cols = 1;
        t->pageBreak = 1;  // 행 경계에서 나눔
        t->placement.attr = (2LL << 3) | (1LL << 21);  // 문단 기준, 위아래 배치
        t->placement.width = 10000;
        t->placement.height = rows * rowHeight;
        for (int32_t r = 0; r < rows; r++) {
            model::TableCell cell;
            cell.row = r; cell.width = 10000; cell.height = rowHeight;
            t->cells.push_back(cell);
        }
        return t;
    };
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.lineSpacing = 600;
    seg.segmentWidth = 10000;
    model::Paragraph owner;
    owner.text = std::u16string(1, model::OBJECT_CHAR);
    owner.controls.push_back(makeTable(2, 40000));  // 한 쪽에 한 행씩 들어간다
    owner.lineSegs.push_back(seg);
    model::Paragraph next;
    next.text = std::u16string(1, model::OBJECT_CHAR) + u"x";
    next.controls.push_back(makeTable(1, 20000));
    seg.vertPos = 50000;  // 옛 행 높이로 놓였던 자리 (표가 이 쪽에 들어가지 않는다)
    next.lineSegs.push_back(seg);
    sec.paragraphs = {owner, next};
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    bool ok = pages.size() == 2 && pages[1].lines.size() == 1;
    if (ok) ok = pages[1].lines[0].y - pages[1].bodyY < 45000;
    check(ok, "paragraph after the last part of a continued table follows it");
}

void testParagraphWithStackedTablesFollowsPart() {
    // 칸 안에서 나뉜 표의 마지막 조각 뒤 문단에 위아래 배치 표가 둘 쌓여 있으면 두 표를 합쳐서는 한 쪽에
    // 들어가지 않아도, 첫 표가 조각 바로 아래에서 들어가면 한컴 2024처럼 조각 바로 아래에 놓는다.
    // The paragraph after the last part of a table split inside its row, holding two stacked
    // tables that together never fit on a page, follows the part when its first table fits there.
    model::Document doc;
    doc.sections.resize(1);
    model::Section& sec = doc.sections[0];
    auto makeTable = [](int32_t rows, int32_t rowHeight, int32_t pageBreak) {
        auto t = std::make_shared<model::TableControl>();
        t->rows = rows;
        t->cols = 1;
        t->pageBreak = pageBreak;
        t->placement.attr = (2LL << 3) | (1LL << 21);  // 문단 기준, 위아래 배치
        t->placement.width = 10000;
        t->placement.height = rows * rowHeight;
        for (int32_t r = 0; r < rows; r++) {
            model::TableCell cell;
            cell.row = r; cell.width = 10000; cell.height = rowHeight;
            t->cells.push_back(cell);
        }
        return t;
    };
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.lineSpacing = 600;
    seg.segmentWidth = 10000;
    model::Paragraph owner;
    owner.text = std::u16string(1, model::OBJECT_CHAR);
    // 한 행(줄 90개)이 칸 안에서 두 쪽으로 나뉜다
    auto split = makeTable(1, 90000, 2);
    model::Paragraph cellPara;
    for (int32_t i = 0; i < 90; i++) {
        model::LineSeg ls = seg;
        ls.textStart = i;
        ls.vertPos = i * 1000;
        ls.lineSpacing = 0;
        cellPara.text += u"a";
        cellPara.lineSegs.push_back(ls);
    }
    split->lists.push_back({cellPara});
    split->cells[0].listIndex = 0;
    owner.controls.push_back(split);
    owner.lineSegs.push_back(seg);
    model::Paragraph next;
    next.text = std::u16string(2, model::OBJECT_CHAR) + u"x";
    next.controls.push_back(makeTable(1, 20000, 1));
    next.controls.push_back(makeTable(1, 50000, 1));  // 둘째 표: 첫 표와 합치면 한 쪽보다 크다
    seg.vertPos = 50000;  // 옛 자리 (첫 표가 이 쪽에 들어가지 않는다)
    next.lineSegs.push_back(seg);
    sec.paragraphs = {owner, next};
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    bool ok = pages.size() >= 2 && pages[1].lines.size() == 1;
    if (ok) ok = pages[1].lines[0].y - pages[1].bodyY < 40000;
    check(ok, "paragraph with stacked tables follows the last part of a table split inside a row");
}

void testRowSplitTableLeavesOuterMargins() {
    // 행 경계에서만 나누는 표는 이어지는 쪽에서 표 위·아래 바깥 여백과 1pt(100)를 남기고 자른다.
    // A table split at row boundaries leaves both outer margins and 1 pt free on a continuation page.
    model::Document doc;
    doc.sections.resize(1);
    auto t = std::make_shared<model::TableControl>();
    t->rows = 300;
    t->cols = 1;
    t->pageBreak = 1;
    t->placement.attr = (2LL << 3) | (1LL << 21);  // 문단 기준, 위아래 배치
    t->placement.width = 10000;
    t->placement.height = 300 * 500;
    for (int i = 0; i < 4; i++) t->placement.outerMargin[i] = 141;
    for (int32_t r = 0; r < 300; r++) {
        model::TableCell cell;
        cell.row = r; cell.width = 10000; cell.height = 500;
        t->cells.push_back(cell);
    }
    model::Paragraph host;
    host.text = std::u16string(1, model::OBJECT_CHAR);
    host.controls.push_back(t);
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.segmentWidth = 10000;
    host.lineSegs.push_back(seg);
    doc.sections[0].paragraphs = {host};
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    bool ok = pages.size() >= 3 && !pages[1].blocks.empty();
    if (ok) {
        const layout::PageLayout::Block& b = pages[1].blocks.front();
        double h = b.sliceBottom - b.sliceTop;
        // 본문 65764 - 141 - 141 - 100 = 65382 → 500 행 130개 (65000). 아래 여백만 남기면 131개.
        ok = b.sliceTop > 0 && std::fabs(h - 65000) < 1;
    }
    check(ok, "row-split table leaves both outer margins and 1 pt on a continuation page");
}

void testParagraphFollowsPartAfterPageLoop() {
    // 앞 문단의 표가 칸 안에서 나뉘어 둘째·셋째 쪽에 걸치고, 다음 문단의 저장 위치가 그 표를 품은 문단보다
    // 위(옛 배치에서 새 쪽)라 쪽을 넘기는 반복으로 셋째 쪽에 오는 경우에도, 첫 표가 조각 바로 아래에
    // 들어가면 조각 바로 아래로 끌어올린다.
    // The paragraph after a table split inside its row over three pages, reaching the last page
    // through the page loop (stored above its owner), still follows the last part directly.
    model::Document doc;
    doc.sections.resize(1);
    model::Section& sec = doc.sections[0];
    auto makeTable = [](int32_t rows, int32_t rowHeight, int32_t pageBreak) {
        auto t = std::make_shared<model::TableControl>();
        t->rows = rows;
        t->cols = 1;
        t->pageBreak = pageBreak;
        t->placement.attr = (2LL << 3) | (1LL << 21);  // 문단 기준, 위아래 배치
        t->placement.width = 10000;
        t->placement.height = rows * rowHeight;
        for (int32_t r = 0; r < rows; r++) {
            model::TableCell cell;
            cell.row = r; cell.width = 10000; cell.height = rowHeight;
            t->cells.push_back(cell);
        }
        return t;
    };
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.lineSpacing = 600;
    seg.segmentWidth = 10000;
    model::Paragraph lead;  // 첫 쪽을 거의 채우는 글 (줄 63개)
    for (int32_t i = 0; i < 63; i++) {
        model::LineSeg ls = seg;
        ls.textStart = i;
        ls.vertPos = i * 1000;
        ls.lineSpacing = 0;
        lead.text += u"x";
        lead.lineSegs.push_back(ls);
    }
    // 줄 67개짜리 한 행: 첫 쪽 끝 줄 아래라 둘째 쪽에서 시작해 셋째 쪽까지 이어진다
    auto split = makeTable(1, 67000, 2);
    model::Paragraph cellPara;
    for (int32_t i = 0; i < 67; i++) {
        model::LineSeg ls = seg;
        ls.textStart = i;
        ls.vertPos = i * 1000;
        ls.lineSpacing = 0;
        cellPara.text += u"a";
        cellPara.lineSegs.push_back(ls);
    }
    split->lists.push_back({cellPara});
    split->cells[0].listIndex = 0;
    split->placement.vertOffset = 1307;  // 표는 자기 줄 아래에서 시작
    for (int k = 0; k < 4; k++) split->placement.outerMargin[k] = 283;
    model::Paragraph owner;
    owner.text = std::u16string(1, model::OBJECT_CHAR);
    owner.controls.push_back(split);
    seg.vertPos = 63525;
    owner.lineSegs.push_back(seg);
    model::Paragraph next;
    next.text = std::u16string(2, model::OBJECT_CHAR) + u"x";
    for (int32_t h : {57527, 63502}) {  // 위아래로 쌓이는 표 둘 (합치면 한 쪽보다 크다)
        auto nt = makeTable(1, h, 2);
        nt->placement.vertOffset = 1307;
        for (int k = 0; k < 4; k++) nt->placement.outerMargin[k] = 283;
        next.controls.push_back(nt);
    }
    seg.vertPos = 33694;  // 표를 품은 문단보다 위 (옛 배치에서는 다음 쪽)
    next.lineSegs.push_back(seg);
    sec.paragraphs = {lead, owner, next};
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    bool ok = pages.size() >= 3 && pages[2].lines.size() == 1 && !pages[2].blocks.empty() &&
              pages[2].blocks.front().sliceTop > 0;
    // 조각(2000) + 바깥 여백(283) 바로 아래. 끌어올리지 않으면 저장 위치 33694에 남는다.
    if (ok) ok = pages[2].lines[0].y - pages[2].bodyY < 5000;
    check(ok, "paragraph reached through the page loop follows the last part of a table");
}

void testGuideTextReflow() {
    // 누름틀 안내문을 뺀 문단은 저장된 줄 나눔 대신 줄을 새로 나눈다.
    model::Document doc;
    doc.sections.resize(1);
    model::Paragraph para;
    para.text = u"AB";
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.segmentWidth = 10000;
    para.lineSegs.push_back(seg);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    check(!ctx.synthesized(para), "stored lines used");
    para.reflow = true;
    render::RenderContext ctx2(doc, fonts);
    check(ctx2.synthesized(para), "guide text removed: lines broken again");
}

void testCellPictureGrowsRow() {
    // A picture placed above and below text in a cell, taller than the stored cell height, grows
    // the row, whatever height the table stores.
    model::Document doc;
    doc.sections.resize(1);
    auto table = std::make_shared<model::TableControl>();
    table->placement.width = 10000;
    table->placement.height = 5000;
    table->rows = 1;
    table->cols = 1;
    model::TableCell cell;
    cell.width = 10000;
    cell.height = 1000;
    cell.listIndex = 0;
    table->cells.push_back(cell);
    auto pic = std::make_shared<model::PictureControl>();
    pic->placement.attr = (2 << 3) | (1LL << 21) | (1LL << 13);  // relative to the paragraph, top and bottom
    pic->placement.width = 8000;
    pic->placement.height = 4000;
    model::Paragraph p;
    p.text = std::u16string(1, model::OBJECT_CHAR);
    p.controls.push_back(pic);
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.segmentWidth = 10000;
    p.lineSegs.push_back(seg);
    table->lists.push_back({p});
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    double h = render::TableRenderer::geometry(ctx, *table).rowY.back();
    check(h >= 4000 - 1 && h <= 5000 + 1, "a cell picture grows its row within the table height");
    table->placement.height = 1000;  // the stored table height does not hold the row back (Hancom 2024)
    render::RenderContext ctx2(doc, fonts);
    double h2 = render::TableRenderer::geometry(ctx2, *table).rowY.back();
    check(h2 >= 4000 - 1, "a cell picture grows its row past the table's stored height");
}

void testNestedInlineTableGrowsCell() {
    // [한글] 칸 안 문단의 마지막 줄에 글자처럼 취급한 표가 있고 그 표가 저장된 줄 높이보다 크면
    // (저장 뒤 커진 경우) 칸의 내용 높이에 그만큼 더해 바깥 행을 키운다. 그러지 않으면 안쪽 표가
    // 한 행 높이로 잘려 나머지 행이 보이지 않는다.
    // A table placed like a character in the last line of a cell, taller than its stored line,
    // makes the cell content (and so the outer row) as tall as it is.
    model::Document doc;
    doc.sections.resize(1);
    auto inner = std::make_shared<model::TableControl>();
    inner->rows = 8;
    inner->cols = 1;
    inner->placement.attr = 1;  // 글자처럼 취급
    inner->placement.width = 8000;
    inner->placement.height = 1000;
    for (int32_t r = 0; r < 8; r++) {
        model::TableCell cell;
        cell.row = r; cell.width = 8000; cell.height = 1000;
        inner->cells.push_back(cell);
    }
    model::Paragraph p;
    p.text = std::u16string(1, model::OBJECT_CHAR);
    p.controls.push_back(inner);
    model::LineSeg seg;
    seg.lineHeight = 1000;  // 한 행 높이로 저장된 줄
    seg.textHeight = 1000;
    seg.segmentWidth = 9000;
    p.lineSegs.push_back(seg);
    auto outer = std::make_shared<model::TableControl>();
    outer->rows = 1;
    outer->cols = 1;
    outer->placement.width = 10000;
    outer->placement.height = 1000;
    model::TableCell oc;
    oc.width = 10000;
    oc.height = 1000;
    oc.listIndex = 0;
    outer->cells.push_back(oc);
    outer->lists.push_back({p});
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    double h = render::TableRenderer::geometry(ctx, *outer).rowY.back();
    check(h >= 8000 - 1, "a nested table placed like a character grows its cell past the stored line");
}

void testCellFloatingTableGrowsRow() {
    // [한글] 칸 안 문단에 위아래 배치(문단 기준)로 놓인 표가 저장된 칸 높이보다 아래까지 닿고, 바깥 표의
    // 저장 높이가 행들의 합보다 크면(표를 놓은 뒤 저장된 높이) 그 범위 안에서 행을 키운다. 그림과 같은 규칙.
    // 그러지 않으면 안쪽 표가 칸 밖으로 잘려 첫 행만 보인다.
    // A table placed above and below text in a cell, reaching below the stored cell height, grows
    // the row within the outer table's stored height, as a picture does.
    model::Document doc;
    doc.sections.resize(1);
    auto inner = std::make_shared<model::TableControl>();
    inner->rows = 4;
    inner->cols = 1;
    inner->placement.attr = (2LL << 3) | (1LL << 21) | (1LL << 13);  // 문단 기준, 위아래 배치
    inner->placement.width = 8000;
    inner->placement.height = 4000;
    for (int32_t r = 0; r < 4; r++) {
        model::TableCell cell;
        cell.row = r; cell.width = 8000; cell.height = 1000;
        inner->cells.push_back(cell);
    }
    model::Paragraph p;
    p.text = std::u16string(1, model::OBJECT_CHAR);
    p.controls.push_back(inner);
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.segmentWidth = 0;
    p.lineSegs.push_back(seg);
    auto outer = std::make_shared<model::TableControl>();
    outer->rows = 1;
    outer->cols = 1;
    outer->placement.width = 10000;
    outer->placement.height = 6000;  // 행 합(1000)보다 큰 저장 높이
    model::TableCell oc;
    oc.width = 10000;
    oc.height = 1000;
    oc.listIndex = 0;
    outer->cells.push_back(oc);
    outer->lists.push_back({p});
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    double h = render::TableRenderer::geometry(ctx, *outer).rowY.back();
    check(h >= 4000 - 1 && h <= 6000 + 1, "a floating table in a cell grows its row within the table height");
}

void testEmptyRowLeavesPictureSlack() {
    // [한글] 높이를 저장하지 않은 행(칸 높이 0)이 있는 표에서도, 칸 안의 위아래 배치 표가 먼저 표의 남는
    // 높이를 쓰고 빈 행은 그 나머지만 받는다. 그렇지 않으면 빈 행이 남는 높이를 다 가져가 안쪽 표가
    // 잘리고 표 전체가 아래로 밀린다.
    // A row that stores no height takes only what a floating table in another row leaves.
    model::Document doc;
    doc.sections.resize(1);
    auto inner = std::make_shared<model::TableControl>();
    inner->rows = 4;
    inner->cols = 1;
    inner->placement.attr = (2LL << 3) | (1LL << 21) | (1LL << 13);  // 문단 기준, 위아래 배치
    inner->placement.width = 8000;
    inner->placement.height = 4000;
    for (int32_t r = 0; r < 4; r++) {
        model::TableCell cell;
        cell.row = r; cell.width = 8000; cell.height = 1000;
        inner->cells.push_back(cell);
    }
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    model::Paragraph p;
    p.text = std::u16string(1, model::OBJECT_CHAR);
    p.controls.push_back(inner);
    p.lineSegs.push_back(seg);
    model::Paragraph empty;
    empty.lineSegs.push_back(seg);
    auto outer = std::make_shared<model::TableControl>();
    outer->rows = 2;
    outer->cols = 1;
    outer->placement.width = 10000;
    outer->placement.height = 6000;
    model::TableCell top;  // 높이 0 (저장 안 함)
    top.row = 0; top.width = 10000; top.height = 0; top.listIndex = 0;
    model::TableCell body;
    body.row = 1; body.width = 10000; body.height = 1000; body.listIndex = 1;
    outer->cells.push_back(top);
    outer->cells.push_back(body);
    outer->lists.push_back({empty});
    outer->lists.push_back({p});
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    const render::TableGeometry& g = render::TableRenderer::geometry(ctx, *outer);
    check(g.rowY.size() == 3 && g.rowY[1] <= 2000 + 1 && g.rowY[2] - g.rowY[1] >= 4000 - 1,
          "an empty row leaves the table height to a floating table in the next row");
}

void testSquareObjectAnchorsAtParagraphTop() {
    // [한글] 폭이 넓어 옆에 글이 못 오는 어울림 개체는 저장된 배치가 문단의 첫 줄을 그 아래로 내린다.
    // 개체는 첫 줄이 아니라 문단이 시작한 곳(앞 문단 끝)에 놓인다. 그렇지 않으면 개체가 아래 문단 위에 겹친다.
    // A square-wrapped object too wide for text beside it sits where its paragraph starts, above
    // the first line the stored layout moved below it.
    model::Document doc;
    doc.sections.resize(1);
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.segmentWidth = 10000;
    model::Paragraph first;
    first.text = u"x";
    first.lineSegs.push_back(seg);
    auto table = std::make_shared<model::TableControl>();
    table->rows = 1;
    table->cols = 1;
    table->placement.attr = (2LL << 3);  // 문단 기준, 어울림(0)
    table->placement.width = 10000;
    table->placement.height = 3000;
    model::TableCell cell;
    cell.width = 10000; cell.height = 3000;
    table->cells.push_back(cell);
    model::Paragraph second;
    second.text = std::u16string(1, model::OBJECT_CHAR) + u"y";
    second.controls.push_back(table);
    seg.vertPos = 1000 + 3000;  // 첫 줄은 개체 아래
    second.lineSegs.push_back(seg);
    std::vector<model::Paragraph> paras{first, second};
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    std::vector<std::vector<double>> tops = render::ParagraphRenderer::lineTops(ctx, paras, 10000);
    std::vector<double> anchors = render::ParagraphRenderer::floatTops(ctx, paras, 10000, tops);
    check(anchors.size() == 2 && std::abs(anchors[1] - 1000) < 1, "a wide square-wrapped object sits at its paragraph's top");
}

void testColumnTableFillsBothColumns() {
    // [한글] 2단 구역에서 여러 쪽에 걸친 표는 쪽마다 왼쪽 단, 오른쪽 단 차례로 채운다. 다음 문단이 쪽을
    // 나누며 1단으로 바꿔도, 표의 나머지는 앞 단 정의로 다 놓은 뒤에 바뀐다. 구역이 쪽 중간에서 시작했으면
    // 오른쪽 단도 그 높이에서 시작한다.
    // A table split over a two-column region fills both columns on every page, before the next
    // paragraph's page break and one-column definition apply; the second column of the first page
    // starts at the region's top.
    model::Document doc;
    doc.sections.resize(1);
    model::Section& sec = doc.sections[0];
    auto line = [](int32_t vp) {
        model::LineSeg seg;
        seg.vertPos = vp;
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.lineSpacing = 600;
        seg.segmentWidth = 20000;
        return seg;
    };
    auto columns = [](int32_t n) {
        auto cold = std::make_shared<model::GenericControl>(model::ControlKind::ColumnDef, model::ctrlId('c', 'o', 'l', 'd'));
        cold->columnCount = n;
        cold->columnGap = 1000;
        return cold;
    };
    model::Paragraph head;
    head.text = u"x";
    head.lineSegs.push_back(line(0));
    head.controls.push_back(columns(1));
    sec.paragraphs.push_back(head);
    auto table = std::make_shared<model::TableControl>();
    table->rows = 200;
    table->cols = 1;
    table->pageBreak = 2;
    table->placement.attr = (2LL << 3) | (3LL << 8) | (1LL << 13) | (1LL << 21);  // 문단 기준, 위아래 배치
    table->placement.width = 20000;
    table->placement.height = 30000;  // 한 쪽 높이만 저장 (행 합은 더 크다)
    for (int32_t r = 0; r < 200; r++) {
        model::TableCell cell;
        cell.row = r; cell.width = 20000; cell.height = 1000;
        table->cells.push_back(cell);
    }
    model::Paragraph tp;
    tp.text = std::u16string(1, model::OBJECT_CHAR);
    tp.controls.push_back(columns(2));
    tp.controls.push_back(table);
    tp.lineSegs.push_back(line(0));  // 새 단 구역: 저장 위치가 0에서 다시 시작
    sec.paragraphs.push_back(tp);
    model::Paragraph next;
    next.text = u"y";
    next.breakType = 4;
    next.lineSegs.push_back(line(0));
    next.controls.push_back(columns(1));
    sec.paragraphs.push_back(next);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    // 200000 높이의 표: 쪽마다 두 단(약 64000 x 2)이므로 표는 둘째 쪽의 오른쪽 단에서 끝나고, 다음 문단은 셋째 쪽.
    check(pages.size() == 3, "a table over two columns takes two pages, the next paragraph a third");
    if (pages.size() == 3) {
        check(pages[0].blocks.size() == 2 && pages[1].blocks.size() == 2, "both columns of the first two pages hold rows");
        if (pages[0].blocks.size() == 2) {
            check(pages[0].blocks[1].x > pages[0].blocks[0].x + 10000, "the rows go on in the right column");
            check(std::abs(pages[0].blocks[1].y - pages[0].blocks[0].y) < 1, "the right column starts at the region top");
        }
        check(!pages[2].lines.empty() && pages[2].lines[0].para == &sec.paragraphs[2], "the next paragraph starts after the table");
    }
}

void testSpacingPushedEmptyParagraphStays() {
    // [한글] 앞 줄은 본문 안에서 끝났는데 그 줄 간격 때문에 저장 위치가 본문 아래로 밀린 빈 문단은,
    // 다음 문단이 저장된 배치에서 새 쪽에서 시작하면 이 쪽에 남는다 (빈 쪽을 만들지 않는다).
    // 줄을 이어 배치하는 경우(글자처럼 취급한 큰 개체 뒤)에도 저장된 위치로 판단한다.
    // An empty paragraph pushed below the body only by the previous line's spacing stays on the
    // page, also where lines are laid out one after another.
    model::Document doc;
    doc.sections.resize(1);
    model::Section& sec = doc.sections[0];
    auto para = [](const std::u16string& text, int32_t vp, int32_t lh, int32_t ls) {
        model::Paragraph p;
        p.text = text;
        model::LineSeg seg;
        seg.vertPos = vp;
        seg.lineHeight = lh;
        seg.textHeight = lh;
        seg.lineSpacing = ls;
        seg.segmentWidth = 10000;
        p.lineSegs.push_back(seg);
        return p;
    };
    // 저장된 줄보다 훨씬 큰 글자처럼 취급한 표: 여기부터 줄을 이어 배치한다.
    model::Paragraph lead = para(std::u16string(1, model::OBJECT_CHAR), 0, 1000, 600);
    auto table = std::make_shared<model::TableControl>();
    table->rows = 1;
    table->cols = 1;
    table->placement.attr = 1;  // 글자처럼 취급
    table->placement.width = 10000;
    table->placement.height = 6000;
    model::TableCell cell;
    cell.width = 10000; cell.height = 6000;
    table->cells.push_back(cell);
    lead.controls.push_back(table);
    sec.paragraphs.push_back(lead);
    sec.paragraphs.push_back(para(u"x", 1600, 56000, 20000));  // 본문(65764) 안에서 끝나는 큰 줄
    splitLine(sec.paragraphs.back(), 4);
    sec.paragraphs.push_back(para(u"", 77600, 1000, 600));     // 줄 간격만큼 밀려 본문 아래에 저장
    sec.paragraphs.push_back(para(u"y", 0, 1000, 600));        // 저장된 배치는 새 쪽에서 시작
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    check(pages.size() == 2 && !pages[1].lines.empty() && pages[1].lines[0].para == &sec.paragraphs[3],
          "an empty paragraph pushed below the body by line spacing stays on its page");
}

void testOverflowingBlankMovesInColumns() {
    // [한글] 여러 단 구역에서 저장 위치가 0 인(한컴이 새 쪽 맨 위에 둔) 빈 문단이 본문 아래로 넘치면 다음 쪽으로
    // 넘긴다. 뒤 문단은 그 아래에서 시작한다. 줄을 이어 배치하는 구역에서 2단 표(행 1000 x 250)가 둘째 쪽 오른쪽
    // 단 65000 에서 끝나고, 빈 줄(1000)이 본문(65764) 아래로 넘친다.
    // In a multi-column region an empty paragraph stored at vertPos 0 that runs past the bottom
    // moves on; the paragraph after it follows below it.
    model::Document doc;
    doc.sections.resize(1);
    model::Section& sec = doc.sections[0];
    auto line = [](int32_t vp) {
        model::LineSeg seg;
        seg.vertPos = vp;
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.lineSpacing = 600;
        seg.segmentWidth = 20000;
        return seg;
    };
    auto columns = [](int32_t n) {
        auto cold = std::make_shared<model::GenericControl>(model::ControlKind::ColumnDef, model::ctrlId('c', 'o', 'l', 'd'));
        cold->columnCount = n;
        cold->columnGap = 1000;
        return cold;
    };
    auto table = std::make_shared<model::TableControl>();
    table->rows = 250;
    table->cols = 1;
    table->pageBreak = 2;
    table->placement.attr = (2LL << 3) | (3LL << 8) | (1LL << 13) | (1LL << 21);  // 문단 기준, 위아래 배치
    table->placement.width = 20000;
    table->placement.height = 30000;
    for (int32_t r = 0; r < 250; r++) {
        model::TableCell cell;
        cell.row = r; cell.width = 20000; cell.height = 1000;
        table->cells.push_back(cell);
    }
    // 저장 위치가 모두 0 에서 다시 시작하는 짧은 문단들: 이 구역은 줄을 이어 배치한다.
    for (int32_t i = 0; i < 3; i++) {
        model::Paragraph lead;
        lead.text = u"a";
        lead.lineSegs.push_back(line(0));
        sec.paragraphs.push_back(lead);
    }
    model::Paragraph tp;
    tp.text = std::u16string(1, model::OBJECT_CHAR);
    tp.controls.push_back(columns(2));
    tp.controls.push_back(table);
    tp.lineSegs.push_back(line(0));
    sec.paragraphs.push_back(tp);
    model::Paragraph blankPara;
    blankPara.text = u" ";
    blankPara.lineSegs.push_back(line(0));  // 저장된 배치: 새 쪽 맨 위
    sec.paragraphs.push_back(blankPara);
    model::Paragraph next;
    next.text = u"y";
    next.controls.push_back(columns(1));
    next.lineSegs.push_back(line(0));
    sec.paragraphs.push_back(next);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    int32_t blankPage = -1, nextPage = -2;
    double blankY = 0, nextY = 0;
    for (size_t i = 0; i < pages.size(); i++) {
        for (const layout::PageLayout::Line& l : pages[i].lines) {
            if (l.para == &sec.paragraphs[4]) { blankPage = static_cast<int32_t>(i); blankY = l.y; }
            if (l.para == &sec.paragraphs[5]) { nextPage = static_cast<int32_t>(i); nextY = l.y; }
        }
    }
    check(blankPage >= 1 && blankPage == nextPage && nextY > blankY + 500,
          "an overflowing empty line stored at a new page top moves to the next page");
}

void testLastEmptyParagraphOpensPage() {
    // [한글] 문서 끝의 빈 문단을 저장된 배치가 새 쪽 맨 위에 두었으면(앞 쪽에 자리가 없어서)
    // 한컴 2024는 그 빈 쪽을 찍는다. The empty paragraph ending the document, stored at the top
    // of a new page, opens that page (Hancom 2024).
    model::Document doc;
    doc.sections.resize(1);
    model::Section& sec = doc.sections[0];
    auto para = [](const std::u16string& text, int32_t vp, int32_t lh) {
        model::Paragraph p;
        p.text = text;
        model::LineSeg seg;
        seg.vertPos = vp;
        seg.lineHeight = lh;
        seg.textHeight = lh;
        seg.lineSpacing = 0;
        seg.segmentWidth = 10000;
        p.lineSegs.push_back(seg);
        return p;
    };
    sec.paragraphs.push_back(para(u"x", 0, 65000));  // 쪽을 거의 채운 줄
    splitLine(sec.paragraphs.back(), 4);
    sec.paragraphs.push_back(para(u"", 0, 1000));    // 저장된 배치는 새 쪽 맨 위
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    check(pages.size() == 2, "the empty last paragraph stored on a new page opens that page");
}

void testStoredFirstPartHeight() {
    // [한글] 나뉘는 표의 저장된 개체 높이가 표 전체보다 작고 행 경계와 맞으면, 첫 쪽 조각은 그 높이에서 끝난다.
    // A split table's stored object height on a row boundary ends the part on the first page.
    model::Document doc;
    doc.sections.resize(1);
    auto table = std::make_shared<model::TableControl>();
    table->rows = 80;
    table->cols = 1;
    table->pageBreak = 1;
    table->placement.attr = (2LL << 3) | (1LL << 21);  // 문단 기준, 위아래 배치
    table->placement.width = 40000;
    table->placement.height = 62000;                   // 62번째 행 경계 (쪽에는 65행쯤 들어감)
    for (int r = 0; r < 80; r++) {
        model::TableCell cell;
        cell.row = r;
        cell.width = 40000;
        cell.height = 1000;
        table->cells.push_back(cell);
    }
    model::Paragraph host;
    host.text = std::u16string(1, model::OBJECT_CHAR);
    host.controls.push_back(table);
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.segmentWidth = 42520;
    host.lineSegs.push_back(seg);
    doc.sections[0].paragraphs = {host};
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    bool ok = pages.size() >= 2 && !pages[0].blocks.empty() && std::fabs(pages[0].blocks[0].sliceBottom - 62000) < 1;
    check(ok, "a split table's first part ends at its stored height on a row boundary");
}

// [한글] 칸 안에서 나누는 표의 첫 조각은 쪽 끝에서 아래 바깥 여백만큼 덜 쓰고, 그 자리가 행 안이면
// 1pt(100) 더 위에서 끝난다 (한컴 2024 가 저장한 첫 조각 높이로 확인한 규칙).
// The first part of a cell-splitting table leaves the bottom outer margin and, cut inside a row, 1 pt more.
void testCellSplitFirstPartLeavesMargin() {
    auto build = [](model::Document& doc, int32_t om3) {
        doc.sections.clear();
        doc.sections.resize(1);
        auto table = std::make_shared<model::TableControl>();
        table->rows = 60;
        table->cols = 1;
        table->pageBreak = 2;
        table->placement.attr = (2LL << 3) | (1LL << 21);  // 문단 기준, 위아래 배치
        table->placement.width = 40000;
        table->placement.height = 60 * 2000;
        table->placement.outerMargin[3] = om3;
        for (int r = 0; r < 60; r++) {
            model::TableCell cell;
            cell.row = r;
            cell.width = 40000;
            cell.height = 2000;
            cell.vertAlign = 1;
            cell.padding[2] = cell.padding[3] = 138;
            cell.listIndex = r;
            model::Paragraph p;
            p.text = u"x";
            model::LineSeg seg;
            seg.lineHeight = 1100;
            seg.textHeight = 1100;
            seg.segmentWidth = 38000;
            p.lineSegs.push_back(seg);
            table->lists.push_back({p});
            table->cells.push_back(cell);
        }
        model::Paragraph host;
        host.text = std::u16string(1, model::OBJECT_CHAR);
        host.controls.push_back(table);
        model::LineSeg seg;
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 42520;
        host.lineSegs.push_back(seg);
        doc.sections[0].paragraphs = {host};
    };
    font::FontManager fonts;
    model::Document probe;
    build(probe, 0);
    double space = 0;
    {
        render::RenderContext ctx(probe, fonts);
        layout::Paginator pager(ctx);
        std::vector<layout::PageLayout> pages = pager.paginate();
        if (pages.empty() || pages[0].blocks.empty()) {
            check(false, "cell-split probe table placed");
            return;
        }
        space = pages[0].bodyY + pages[0].bodyHeight - pages[0].blocks[0].y;
    }
    // 아래 바깥 여백을 뺀 자리가 어느 행의 1900 지점(줄은 그 행의 약 1550 에서 끝남)에 오게 한다.
    int32_t om3 = static_cast<int32_t>(std::fmod(space - 1900, 2000.0));
    if (om3 < 50) om3 += 2000;
    model::Document doc;
    build(doc, om3);
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    bool ok = pages.size() >= 2 && !pages[0].blocks.empty() &&
              std::fabs(pages[0].blocks[0].sliceBottom - (space - om3 - 100)) < 1;
    check(ok, "a cell-split table's first part ends 1 pt above the bottom outer margin inside a row");
    // [한글] 첫 조각이 끝난 행의 나머지(줄 아래 빈 자리)가 아래 여백보다 크면 다음 쪽은 그 행 아래 경계에서 시작한다.
    bool skip = ok && !pages[1].blocks.empty() &&
                std::fabs(std::fmod(pages[1].blocks[0].sliceTop, 2000.0)) < 1 &&
                pages[1].blocks[0].sliceTop > pages[0].blocks[0].sliceBottom;
    check(skip, "the next page starts below the empty rest of the first part's row");
}

// [한글] 표 칸 안의 칸 나눔 표는 내용보다 큰 저장 행 높이를 그대로 쓴다 (한컴 2024).
// A cell-splitting table inside a cell keeps a stored row height taller than its content.
// [한글] 칸들의 저장 높이가 서로 맞지 않을 때, 모든 칸이 저장 높이를 갖도록 내려 잡은 행 경계가 표의 저장
// 높이와 같으면 그 경계를 쓴다. 표 높이와 다르면 먼저 정한 경계를 둔다.
// Inconsistent stored cell heights: the pushed-down boundaries are used when they give the table's height.
void testInconsistentCellHeightsFollowTableHeight() {
    auto make = [](int32_t tableHeight) {
        model::TableControl t;
        t.rows = 2;
        t.cols = 2;
        t.placement.width = 2000;
        t.placement.height = tableHeight;
        auto add = [&](int32_t r, int32_t c, int32_t rs, int32_t h) {
            model::TableCell cell;
            cell.row = r;
            cell.col = c;
            cell.rowSpan = rs;
            cell.width = 1000;
            cell.height = h;
            t.cells.push_back(cell);
        };
        add(0, 0, 1, 1000);  // 왼쪽 열: 한 행짜리 두 칸 (합 2000)
        add(1, 0, 1, 1000);
        add(0, 1, 2, 2500);  // 오른쪽 열: 두 행에 걸친 칸 (2500)
        return t;
    };
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    model::TableControl agree = make(2500);
    const render::TableGeometry& g = render::TableRenderer::geometry(ctx, agree);
    check(std::fabs(g.rowY.back() - 2500) < 1, "pushed rows are used when they give the table's height");
    check(std::fabs(g.rowY[1] - 1000) < 1, "the first row keeps its stored height");
    model::TableControl differ = make(3000);
    const render::TableGeometry& g2 = render::TableRenderer::geometry(ctx, differ);
    check(std::fabs(g2.rowY.back() - 2000) < 1, "rows stay when pushing does not give the table's height");
}

// [한글] 칸 폭의 합이 행마다 다를 때, 모든 칸이 자기 폭을 갖도록 민 끝 경계가 표 폭과 같으면 그 경계를 쓴다.
// Inconsistent stored cell widths: the pushed boundaries are used when they give the table's width.
void testInconsistentCellWidthsFollowTableWidth() {
    auto make = [](int32_t tableWidth) {
        model::TableControl t;
        t.rows = 2;
        t.cols = 2;
        t.placement.width = tableWidth;
        t.placement.height = 2000;
        auto add = [&](int32_t r, int32_t c, int32_t cs, int32_t w) {
            model::TableCell cell;
            cell.row = r;
            cell.col = c;
            cell.colSpan = cs;
            cell.width = w;
            cell.height = 1000;
            t.cells.push_back(cell);
        };
        add(0, 0, 1, 1000);  // 위 행: 한 열짜리 두 칸 (합 2000)
        add(0, 1, 1, 1000);
        add(1, 0, 2, 2500);  // 아래 행: 두 열에 걸친 칸 (2500)
        return t;
    };
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    model::TableControl agree = make(2500);
    const render::TableGeometry& g = render::TableRenderer::geometry(ctx, agree);
    check(std::fabs(g.colX.back() - 2500) < 1, "pushed columns are used when they give the table's width");
    check(std::fabs(g.colX[1] - 1000) < 1, "the first column keeps its stored width");
    model::TableControl differ = make(3000);
    const render::TableGeometry& g2 = render::TableRenderer::geometry(ctx, differ);
    check(std::fabs(g2.colX.back() - 2000) < 1, "columns stay when pushing does not give the table's width");
}

// [한글] 칸 자체 여백을 쓴다고 표시한 칸은 여백이 모두 0이어도 표 안쪽 여백을 쓰지 않는다.
// A cell with its own margins keeps them even when they are all zero.
// [한글] 행 안에서 앞 조각에 이어지는 칸은 조각 맨 위에 칸의 위 테두리를 긋는다 (한컴 2024).
// A cell continued from the previous part is drawn with its top border at the part's top.
void testContinuedCellDrawsTopBorder() {
    model::Document doc;
    model::BorderFill bf;
    bf.top.type = 1;
    bf.top.width = 8;
    bf.bottom = bf.left = bf.right = bf.top;
    doc.docInfo.borderFills.push_back(bf);
    model::TableControl t;
    t.rows = 1;
    t.cols = 1;
    t.pageBreak = 2;
    t.placement.width = 10000;
    t.placement.height = 10000;
    model::TableCell c;
    c.width = 10000; c.height = 10000; c.borderFillId = 1;
    t.cells.push_back(c);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    raster::Bitmap bmp(200, 200, raster::Bitmap::argb(255, 255, 255, 255));
    render::Device dev(bmp, fonts.glyphCache(), 72);
    // 조각은 행 안 5000~8000 (조각 위 = 그림 y 20px, 아래 = 50px).
    render::TableRenderer::drawSlice(ctx, dev, t, 0, 2000, 5000, 8000);
    check((bmp.get(50, 20) & 0xFFFFFF) != 0xFFFFFF, "a continued cell draws its top border at the part's top");
}

// [한글] 여러 행에 걸친 칸이 있어도, 조각이 끝난 행의 나머지가 비어 있으면 다음 조각은 그 행 아래 경계에서 시작한다.
// An empty rest of a row is skipped even when a cell spanning rows crosses it.
void testNextPartSkipsEmptyRestBesideSpan() {
    model::TableControl t;
    t.rows = 2;
    t.cols = 2;
    t.pageBreak = 2;
    t.placement.width = 20000;
    t.placement.height = 8000;
    auto list = [] {
        model::Paragraph p;
        p.text = u"x";
        model::LineSeg seg;
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 9000;
        p.lineSegs.push_back(seg);
        return std::vector<model::Paragraph>{p};
    };
    model::TableCell span;
    span.rowSpan = 2; span.width = 10000; span.height = 8000; span.listIndex = 0;
    t.cells.push_back(span);
    t.lists.push_back(list());
    for (int32_t r = 0; r < 2; r++) {
        model::TableCell c;
        c.row = r; c.col = 1; c.width = 10000; c.height = 4000; c.listIndex = r + 1;
        t.cells.push_back(c);
        t.lists.push_back(list());
    }
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    check(std::fabs(render::TableRenderer::nextPartTop(ctx, t, 2500) - 4000) < 0.5,
          "the empty rest of a row beside a spanning cell is skipped");
    // [한글] 걸친 칸이 그 행에서 끝나는데 줄이 남았으면 건너뛰지 않는다. 건너뛰면 그 줄이 어느 쪽에도 없다.
    // A line left in a spanning cell that ends with the row keeps the rest, or no page would show it.
    model::LineSeg low = t.lists[0][0].lineSegs[0];
    low.textStart = 1;
    low.vertPos = 6000;
    t.lists[0][0].text = u"xy";
    t.lists[0][0].lineSegs.push_back(low);
    render::RenderContext ctx2(doc, fonts);
    check(std::fabs(render::TableRenderer::nextPartTop(ctx2, t, 2500) - 4000) < 0.5,
          "a line further down in the spanning cell does not keep an empty rest");
    check(std::fabs(render::TableRenderer::nextPartTop(ctx2, t, 5500) - 5500) < 0.5,
          "a line left in a spanning cell ending with the row keeps the rest");
}

void testOwnZeroCellMarginsKept() {
    model::TableControl t;
    t.padding[0] = t.padding[1] = t.padding[2] = t.padding[3] = 141;
    model::TableCell cell;
    check(render::TableRenderer::padding(t, cell)[2] == 141, "a cell without margins uses the table's");
    cell.ownMargins = true;
    check(render::TableRenderer::padding(t, cell)[2] == 0, "a cell with its own zero margins keeps them");
}

// [한글] 머리말·꼬리말 영역 위로 올라가는 떠 있는 표는 영역 위 끝에서 위 바깥 여백만큼 내려 놓는다.
// A floating table kept inside the header/footer area keeps its top outer margin from the area top.
void testAreaFloatKeepsTopMargin() {
    auto table = std::make_shared<model::TableControl>();
    table->rows = 1;
    table->cols = 1;
    table->placement.attr = (2LL << 3) | (1LL << 21);  // 문단 기준, 위아래 배치
    table->placement.width = 10000;
    table->placement.height = 2000;
    table->placement.vertOffset = -5000;  // 영역 위로 올라감
    table->placement.outerMargin[2] = 1000;
    model::TableCell cell;
    cell.width = 10000;
    cell.height = 2000;
    table->cells.push_back(cell);
    model::Paragraph para;
    para.text = std::u16string(1, model::OBJECT_CHAR);
    para.controls.push_back(table);
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    ctx.floatMinY = 10000;  // 꼬리말 영역 위 끝
    std::vector<render::ParagraphRenderer::FloatSpot> spots =
        render::ParagraphRenderer::floatSpots(ctx, para, 10000, 0, 40000);
    check(spots.size() == 1 && std::fabs(spots[0].y - 11000) < 1,
          "a floating table in the footer area keeps its top outer margin from the area top");
}

void testNestedTableKeepsStoredRows() {
    auto inner = std::make_shared<model::TableControl>();
    inner->rows = 1;
    inner->cols = 1;
    inner->pageBreak = 2;
    inner->placement.attr = (2LL << 3) | (1LL << 21);
    inner->placement.width = 40000;
    inner->placement.height = 20000;
    model::TableCell cell;
    cell.width = 40000;
    cell.height = 20000;
    cell.listIndex = 0;
    cell.padding[2] = cell.padding[3] = 141;
    model::Paragraph p;
    p.text = u"x";
    model::LineSeg seg;
    seg.lineHeight = 12000;
    seg.textHeight = 12000;
    seg.segmentWidth = 38000;
    p.lineSegs.push_back(seg);
    inner->lists.push_back({p});
    inner->cells.push_back(cell);

    auto outer = std::make_shared<model::TableControl>();
    outer->rows = 1;
    outer->cols = 1;
    outer->placement.width = 42000;
    outer->placement.height = 22000;
    model::TableCell oc;
    oc.width = 42000;
    oc.height = 22000;
    oc.listIndex = 0;
    model::Paragraph holder;
    holder.text = std::u16string(1, model::OBJECT_CHAR);
    holder.controls.push_back(inner);
    outer->lists.push_back({holder});
    outer->cells.push_back(oc);

    model::Document doc;
    doc.sections.resize(1);
    model::Paragraph host;
    host.text = std::u16string(1, model::OBJECT_CHAR);
    host.controls.push_back(outer);
    doc.sections[0].paragraphs = {host};
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    check(ctx.nestedInCell(*inner) && !ctx.nestedInCell(*outer), "a table inside a cell is known as nested");
    const render::TableGeometry& g = render::TableRenderer::geometry(ctx, *inner);
    check(std::fabs(g.rowY.back() - 20000) < 1, "a cell-split table inside a cell keeps its stored row height");
}

// [한글] 밑줄 글자 모양을 가진 글자처럼 놓인 표는 개체 상자(바깥 여백 포함) 아래 끝에 밑줄이 그어진다.
// An inline table with an underlined character shape is underlined at the bottom of its box.
void testInlineObjectUnderline() {
    model::Document doc;
    model::CharShape cs;
    cs.attr = 1LL << 2;  // 밑줄 (아래)
    cs.underlineColor = 0x0000FF;  // COLORREF 빨강
    doc.docInfo.charShapes.push_back(cs);
    auto table = std::make_shared<model::TableControl>();
    table->rows = 1;
    table->cols = 1;
    table->placement.attr = 0x1;  // 글자처럼 취급
    table->placement.width = 5000;
    table->placement.height = 3000;
    table->placement.outerMargin[3] = 500;
    model::TableCell cell;
    cell.width = 5000;
    cell.height = 3000;
    table->cells.push_back(cell);
    model::Paragraph para;
    para.text = std::u16string(1, model::OBJECT_CHAR);
    para.controls.push_back(table);
    model::LineSeg seg;
    seg.lineHeight = 3500;
    seg.textHeight = 3500;
    seg.baselineGap = 3000;
    seg.segmentWidth = 20000;
    para.lineSegs.push_back(seg);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    raster::Bitmap bmp(100, 60, raster::Bitmap::argb(255, 255, 255, 255));
    render::Device dev(bmp, fonts.glyphCache(), 72);  // 100 HWPUNIT per pixel
    render::ParagraphRenderer::drawLine(ctx, dev, para, para.lineSegs, 0, 0, 0, 20000);
    auto red = [&](int x, int y) {
        int32_t c = bmp.get(x, y);
        return ((c >> 16) & 0xFF) > 150 && (c & 0xFF) < 100;
    };
    check(red(25, 35) || red(25, 34), "an underlined inline table is underlined at its box bottom");
    check(!red(25, 20) && !red(25, 45), "the underline is only at the box bottom");
}

// [한글] 밑줄은 줄의 글 영역(줄 정보 폭) 오른쪽 끝을 넘지 않는다 (한컴 2024: 칸 끝을 넘는 빈칸 밑줄을 끊음).
// An underline stops at the right end of the line's text area.
// [한글] 점선 탭 채움은 밑줄 높이의 선이 아니라 글자 가운데 높이의 가운뎃점으로 그린다 (한컴 2024).
// Dotted tab leaders are drawn as middle dots at mid height, not as a line near the baseline.
void testDotLeaderDrawsMiddleDots() {
    model::Document doc;
    model::CharShape cs;
    cs.baseSize = 2000;
    doc.docInfo.charShapes.push_back(cs);
    model::ParaShape ps;
    ps.tabDefId = 0;
    doc.docInfo.paraShapes.push_back(ps);
    model::TabDef td;
    model::TabStop stop;
    stop.position = 18000;
    stop.leader = 3;  // 점선
    td.stops.push_back(stop);
    doc.docInfo.tabDefs.push_back(td);
    model::Paragraph para;
    para.text = u"\tB";
    model::LineSeg seg;
    seg.lineHeight = 2000;
    seg.textHeight = 2000;
    seg.baselineGap = 1700;
    seg.segmentWidth = 20000;
    para.lineSegs.push_back(seg);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    raster::Bitmap bmp(220, 25, raster::Bitmap::argb(255, 255, 255, 255));
    render::Device dev(bmp, fonts.glyphCache(), 72);  // 100 HWPUNIT per pixel
    render::ParagraphRenderer::drawLine(ctx, dev, para, para.lineSegs, 0, 0, 0, 20000);
    auto inkRows = [&](int y0, int y1) {
        int n = 0;
        for (int y = y0; y < y1; y++) {
            for (int x = 20; x < 160; x++) {
                if ((bmp.get(x, y) & 0xFF) < 128) n++;
            }
        }
        return n;
    };
    check(inkRows(15, 18) == 0, "no leader line near the baseline");
    check(inkRows(6, 15) > 10, "middle dots drawn at mid height");
}

// [한글] 줄 배치가 저장되지 않은 문단: 상대 크기는 줄 높이를 바꾸지 않고, 탭은 탭 자리까지의 너비로 세고, 엉뚱하게 적힌 수식 상자는
// 조판한 크기로 바뀐다.
// Paragraphs without stored lines: the relative size leaves the line height alone, tabs count with their real width,
// and a wrong equation box is replaced by the laid-out size.
void testUnstoredLines() {
    model::Document doc;
    model::CharShape cs;
    cs.baseSize = 1000;
    for (int32_t& v : cs.relSizes) v = 140;
    doc.docInfo.charShapes.push_back(cs);
    for (int32_t& v : cs.relSizes) v = 100;
    doc.docInfo.charShapes.push_back(cs);
    model::ParaShape ps;
    ps.tabDefId = 0;
    doc.docInfo.paraShapes.push_back(ps);
    model::TabDef td;
    for (int32_t k = 1; k <= 4; k++) {
        model::TabStop stop;
        stop.position = 6000 * k;
        td.stops.push_back(stop);
    }
    doc.docInfo.tabDefs.push_back(td);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);

    model::Paragraph para;
    para.text = u"\uAC00\uB098";
    std::vector<model::LineSeg> lines = render::LineBreaker::breakLines(ctx, para, 20000);
    check(lines.size() == 1 && lines[0].lineHeight == 1000, "relative size does not change the line height");

    model::Paragraph tabbed;
    tabbed.charShapeRuns.push_back(model::CharShapeRun{0, 1});
    tabbed.text = u"a\tb\tc\td";  // d ends near 18500
    check(render::LineBreaker::breakLines(ctx, tabbed, 19500).size() == 1, "tabs up to their stops fit in the line");
    check(render::LineBreaker::breakLines(ctx, tabbed, 18050).size() == 2, "tabs count with their real width");

    model::Paragraph math;
    math.charShapeRuns.push_back(model::CharShapeRun{0, 1});
    math.text = std::u16string(1, model::OBJECT_CHAR);
    auto eq = std::unique_ptr<model::EquationControl>(new model::EquationControl());
    eq->script = u"x";
    eq->fontSize = 1000;
    eq->baseline = 85;
    eq->placement.attr = 1;
    eq->placement.width = 9000;
    eq->placement.height = 5000;
    const model::EquationControl* raw = eq.get();
    math.controls.push_back(std::move(eq));
    lines = render::LineBreaker::breakLines(ctx, math, 20000);
    const model::ObjectPlacement* box = ctx.refitted(*raw);
    check(box != nullptr && box->width < 2000 && box->height < 2000, "a wrong equation box is measured again");
    check(lines.size() == 1 && lines[0].lineHeight < 2000, "the line takes the equation's own height");

    // [한글] 글자 폭은 4 HWPUNIT 단위다: 10pt 함초롬바탕 한글 970 은 972, 10.5pt 의 1050 은 1048, 자간 -5% 는 -12.5 단위에서 -13 단위.
    // Characters are measured in units of 4 HWPUNIT.
    render::CharStyle st;
    st.metrics = font::HancomMetrics::find(u"\uD568\uCD08\uB86C\uBC14\uD0D5");
    check(std::fabs(render::LineLayout::advance(st, 0xAC00, 1000) - 972) < 0.01, "an advance is rounded to 4 HWPUNIT");
    check(std::fabs(render::LineLayout::advance(st, 0xAC00, 1400) - 1360) < 0.01, "half a unit rounds up");
    check(std::fabs(render::LineLayout::advance(st, ' ', 1100) - 548) < 0.01, "a space of half the font size is cut down");
    st.scaleX = 0.95;
    check(std::fabs(render::LineLayout::advance(st, 0xAC00, 900) - 828) < 0.01, "the scaled font width is cut down first");

    // [한글] 줄 끝 글자의 자간은 세지 않는다 (좁은 자간이면 줄에 덜 들어간다). 빈칸을 줄이는 문단도 줄에 걸친 낱말까지만 넣는다.
    // The last character's letter spacing does not count; shrinking spaces only admits the word crossing the end.
    model::CharShape tight = doc.docInfo.charShapes[1];
    for (int32_t& v : tight.spacings) v = -10;
    doc.docInfo.charShapes.push_back(tight);
    render::RenderContext ctx2(doc, fonts);
    model::Paragraph word;
    word.charShapeRuns.push_back(model::CharShapeRun{0, 2});
    word.text = u"\uAC00\uB098 \uB2E4\uB77C";
    const double em = render::LineLayout::advance(ctx2.style(2, model::LANG_HANGUL), 0xAC00, 1000);
    double total = em;
    for (size_t k = 0; k + 1 < word.text.size(); k++) {
        total += render::LineLayout::charWidth(ctx2.styleFor(2, word.text[k]), word.text[k]);
    }
    check(render::LineBreaker::breakLines(ctx2, word, total).size() == 1, "the line holds the word up to its last character");
    check(render::LineBreaker::breakLines(ctx2, word, total - 4).size() == 2, "the last character counts without its spacing");

    doc.docInfo.paraShapes[0].attr1 |= 50LL << 9;  // spaces may shrink to half
    render::RenderContext ctx3(doc, fonts);
    model::Paragraph three;
    three.charShapeRuns.push_back(model::CharShapeRun{0, 1});
    three.text = u"\uAC00\uB098 \uB2E4\uB77C \uB9C8";
    const double cell = render::LineLayout::advance(ctx3.style(1, model::LANG_HANGUL), 0xAC00, 1000);
    lines = render::LineBreaker::breakLines(ctx3, three, cell * 4 + 300);
    check(lines.size() == 2 && lines[1].textStart == 6, "shrunken spaces make room for the word that crosses the end");
    three.text = u"\uAC00 \uB098 \uB2E4 \uB77C \uB9C8 \uBC14 \uC0AC";  // the last word fits with every space halved
    check(render::LineBreaker::breakLines(ctx3, three, cell * 6 + 2504).size() == 1, "a word starts in a line not yet full");
    check(render::LineBreaker::breakLines(ctx3, three, cell * 6 + 2500).size() == 2, "no new word starts after the text fills the line");

    check(equation::EqSymbols::upper(u"Over") == u"OVER" && equation::EqSymbols::upper(u"oVer") == u"oVer",
          "equation commands in mixed case are plain letters");
}

void testUnderlineStopsAtLineEnd() {
    model::Document doc;
    model::CharShape cs;
    cs.attr = 1LL << 2;            // 밑줄 (아래)
    cs.underlineColor = 0x0000FF;  // COLORREF 빨강
    cs.baseSize = 1000;
    doc.docInfo.charShapes.push_back(cs);
    model::Paragraph para;
    para.text = u"          ";      // 빈칸 10개 (약 5000 폭)
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.baselineGap = 850;
    seg.segmentWidth = 2000;          // 글 영역은 2000 까지
    para.lineSegs.push_back(seg);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    raster::Bitmap bmp(100, 20, raster::Bitmap::argb(255, 255, 255, 255));
    render::Device dev(bmp, fonts.glyphCache(), 72);  // 100 HWPUNIT per pixel
    render::ParagraphRenderer::drawLine(ctx, dev, para, para.lineSegs, 0, 0, 0, 2000);
    auto redRow = [&](int x) {
        for (int y = 5; y < 15; y++) {
            int32_t c = bmp.get(x, y);
            if (((c >> 16) & 0xFF) > 150 && (c & 0xFF) < 100) return true;
        }
        return false;
    };
    check(redRow(10), "underline drawn inside the line's text area");
    check(!redRow(30), "underline does not run past the line's text area");
}

void testInlineTableFittingPageKeepsStoredRows() {
    // [한글] 글자처럼 놓인 칸 나눔 표가 한 쪽에 들어가면, 위쪽 정렬 칸의 저장 행 높이(20000)가 내용(약 12300)보다
    // 커도 줄이지 않는다 (한컴 2024). 쪽에 나뉘어 저장된 행만 내용 높이로 줄인다.
    // An inline cell-split table that fits a page keeps a top-aligned row's stored height.
    model::Document doc;
    doc.sections.resize(1);
    auto table = std::make_shared<model::TableControl>();
    table->rows = 2;
    table->cols = 1;
    table->pageBreak = 2;
    table->placement.attr = 0x1;  // 글자처럼 취급
    table->placement.width = 40000;
    table->placement.height = 22000;
    for (int r = 0; r < 2; r++) {
        model::TableCell cell;
        cell.row = r;
        cell.width = 40000;
        cell.height = r == 0 ? 2000 : 20000;
        cell.listIndex = r;
        cell.padding[2] = cell.padding[3] = 141;
        model::Paragraph p;
        p.text = u"x";
        model::LineSeg seg;
        seg.lineHeight = r == 0 ? 1000 : 12000;
        seg.textHeight = seg.lineHeight;
        seg.segmentWidth = 38000;
        p.lineSegs.push_back(seg);
        table->lists.push_back({p});
        table->cells.push_back(cell);
    }
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    const render::TableGeometry& g = render::TableRenderer::geometry(ctx, *table);
    check(std::fabs((g.rowY[2] - g.rowY[1]) - 20000) < 1, "an inline cell-split table that fits a page keeps its stored row height");
}

void testUnsplitSavedRowKeepsStoredHeight() {
    // [한글] 칸 나눔 표(글자처럼 아님)의 위쪽 정렬 행이 내용(약 12000)보다 큰 높이(14000)를 저장했어도, 칸에 저장된
    // 줄 배치에 쪽 나눔 흔적(세로 위치가 되돌아감)이 없으면 쪽 끝 빈 자리가 더해진 것이 아니므로 저장 높이를
    // 지킨다 (한컴 2024). 흔적이 있으면 전처럼 내용 높이로 줄인다. 다만 표의 마지막 행은 저장 높이를 지킨다: 마지막 조각이
    // 앞 쪽들에서 쓴 만큼을 뺀 나머지를 쓴다 (TableRenderer::tailBottom 의 used).
    // A row saved without a page split keeps its stored height; one saved split shrinks to its content,
    // except the last row, whose last part takes what the earlier parts left of the stored height.
    auto make = [](bool savedSplit, bool below) {
        auto table = std::make_shared<model::TableControl>();
        table->rows = below ? 2 : 1;
        table->cols = 1;
        table->pageBreak = 2;
        table->placement.attr = (2LL << 3) | (1LL << 21);  // 문단 기준, 위아래 배치
        table->placement.width = 40000;
        table->placement.height = 14000;
        model::TableCell cell;
        cell.width = 40000;
        cell.height = 14000;
        cell.listIndex = 0;
        for (int32_t& v : cell.padding) v = 0;
        std::vector<model::Paragraph> lines;
        for (int32_t k = 0; k < 10; k++) {
            model::Paragraph p;
            p.text = u"x";
            model::LineSeg seg;
            // 쪽에 나뉘어 저장된 행은 여섯째 줄부터 세로 위치가 다시 0에서 시작한다.
            seg.vertPos = (savedSplit && k >= 5 ? k - 5 : k) * 1200;
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.lineSpacing = 200;
            seg.segmentWidth = 39000;
            p.lineSegs.push_back(seg);
            lines.push_back(p);
        }
        table->lists.push_back(lines);
        table->cells.push_back(cell);
        if (below) {
            cell.row = 1;
            cell.height = 1000;
            cell.listIndex = -1;
            table->cells.push_back(cell);
        }
        return table;
    };
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    auto kept = make(false, true);
    auto shrunk = make(true, true);
    auto last = make(true, false);
    const double keptH = render::TableRenderer::geometry(ctx, *kept).rowY[1];
    const double shrunkH = render::TableRenderer::geometry(ctx, *shrunk).rowY[1];
    check(std::fabs(keptH - 14000) < 1, "a row saved without a page split keeps its stored height");
    check(shrunkH < 13000, "a row saved split across pages shrinks to its content");
    check(std::fabs(render::TableRenderer::geometry(ctx, *last).rowY.back() - 14000) < 1, "a split last row keeps its stored height");
    // 첫 조각이 6000 까지 그리고 1500 을 더 썼으면 마지막 조각은 14000 - 1500 까지다. 남은 줄보다 짧아지지는 않는다.
    check(std::fabs(render::TableRenderer::tailBottom(ctx, *last, 6000, nullptr, 1500) - 12500) < 1, "the last part takes the rest of the stored height");
    check(render::TableRenderer::tailBottom(ctx, *last, 6000, nullptr, 9000) > 11700, "the last part still holds its remaining lines");
    check(std::fabs(render::TableRenderer::usedRest(ctx, *last, 0, 6000, 1500, 6000) - 1500) < 1, "a filled part counts the filled room as used");
}

void testRowSplitTableKeepsMergedCellWhole() {
    // [한글] 행 단위로 나누는 표(pageBreak 1)는 여러 행을 합친 칸 안에서 자르지 않는다 (한컴 2024).
    // 행 4개(각 10000) 중 1~2행을 첫 열의 칸이 합쳤다. 25000 자리에는 2행 경계(20000)까지 들어가지만
    // 그 경계를 합친 칸이 가로지르므로 1행 경계(10000)에서 자른다.
    // A table split at row boundaries does not cut through a cell spanning rows.
    model::Document doc;
    doc.sections.resize(1);
    auto table = std::make_shared<model::TableControl>();
    table->rows = 4;
    table->cols = 2;
    table->pageBreak = 1;
    table->placement.attr = (2LL << 3) | (1LL << 21);  // 문단 기준, 위아래 배치
    table->placement.width = 40000;
    table->placement.height = 40000;
    auto addCell = [&](int row, int col, int span) {
        model::TableCell cell;
        cell.row = row;
        cell.col = col;
        cell.rowSpan = span;
        cell.width = 20000;
        cell.height = 10000 * span;
        cell.listIndex = static_cast<int32_t>(table->lists.size());
        model::Paragraph p;
        p.text = u"x";
        model::LineSeg seg;
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 18000;
        p.lineSegs.push_back(seg);
        table->lists.push_back({p});
        table->cells.push_back(cell);
    };
    addCell(0, 0, 1);
    addCell(1, 0, 2);
    addCell(3, 0, 1);
    for (int r = 0; r < 4; r++) addCell(r, 1, 1);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    double at = render::TableRenderer::cut(ctx, *table, 0, 25000, 60000);
    check(std::fabs(at - 10000) < 1, "a row-split table is not cut through a merged cell");
    // 합친 칸 아래 경계(30000)는 가로지르는 칸이 없으므로 그대로 자른다.
    double at2 = render::TableRenderer::cut(ctx, *table, 0, 35000, 60000);
    check(std::fabs(at2 - 30000) < 1, "a row-split table is cut below a merged cell");
}

void testStaleSpanKeepsOneRowHeights() {
    // [한글] 여러 행에 걸친 칸의 저장 높이(1500)가 그 안의 한 행짜리 칸 높이 합(2000)보다 작고 사이에 높이 없는
    // 행이 있으면, 한컴 2024는 걸친 칸 높이로 아래 행을 끌어올리지 않는다. 아래 행(1765)은 제 높이를 지킨다.
    // A spanning cell whose stale height is less than its one-row cells add up to does not shrink the row below.
    model::Document doc;
    doc.sections.resize(1);
    auto table = std::make_shared<model::TableControl>();
    table->rows = 4;
    table->cols = 2;
    table->placement.width = 20000;
    table->placement.height = 5265;
    auto addCell = [&](int row, int col, int span, int height) {
        model::TableCell cell;
        cell.row = row;
        cell.col = col;
        cell.rowSpan = span;
        cell.width = 10000;
        cell.height = height;
        cell.listIndex = -1;
        table->cells.push_back(cell);
    };
    addCell(0, 0, 1, 1000);
    addCell(1, 0, 1, 1000);
    addCell(2, 0, 1, 0);       // 높이 없는 행
    addCell(0, 1, 3, 1500);    // 옛 높이가 남은 걸친 칸
    addCell(3, 0, 1, 1765);
    addCell(3, 1, 1, 1765);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    const render::TableGeometry& g = render::TableRenderer::geometry(ctx, *table);
    check(g.rowY.size() == 5 && std::fabs((g.rowY[4] - g.rowY[3]) - 1765) < 1, "a stale spanning cell does not shrink the row below it");
}

void testMovedTableKeepsTopMargin() {
    // [한글] 앞 쪽에 들어가지 않아 다음 쪽 맨 위로 통째로 넘어간 표는 본문 위에서 위 바깥 여백(141)만큼
    // 내려 그린다 (한컴 2024). 쪽 나눔은 그대로다.
    // A table moved whole to the top of the next page is drawn the top outer margin lower.
    model::Document doc;
    doc.sections.resize(1);
    auto makeTable = [](int32_t rows) {
        auto table = std::make_shared<model::TableControl>();
        table->rows = rows;
        table->cols = 1;
        table->pageBreak = 2;
        table->placement.attr = (2LL << 3) | (1LL << 21);  // 문단 기준, 위아래 배치
        table->placement.width = 40000;
        table->placement.height = rows * 1500;
        table->placement.outerMargin[2] = 141;
        table->placement.outerMargin[3] = 141;
        for (int32_t r = 0; r < rows; r++) {
            model::TableCell cell;
            cell.row = r;
            cell.width = 40000;
            cell.height = 1500;
            table->cells.push_back(cell);
        }
        return table;
    };
    auto first = makeTable(43);  // 64500: 첫 쪽에 1500 보다 적게 남는다
    auto second = makeTable(2);  // 3000: 거의 들어가지 않으므로 통째로 다음 쪽으로 간다
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.segmentWidth = 42520;
    model::Paragraph a;
    a.text = std::u16string(1, model::OBJECT_CHAR);
    a.controls.push_back(first);
    a.lineSegs.push_back(seg);
    model::Paragraph b = a;
    b.controls = {second};
    b.lineSegs[0].vertPos = 64800;  // 둘째 문단의 줄은 첫 쪽 끝에 저장되어 있다 (표만 다음 쪽으로 간다)
    doc.sections[0].paragraphs = {a, b};
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    double offset = -1;
    if (pages.size() >= 2) {
        for (const auto& blk : pages[1].blocks) {
            if (blk.control == second.get()) offset = blk.y - pages[1].bodyY;
        }
    }
    check(std::fabs(offset - 141) < 1, "a table moved to the next page is drawn its top outer margin below the body top");
}

void testCellSplitTableKeepsTopMargin() {
    // [한글] 칸 단위로 나누는 표(pageBreak 2)도 이어지는 쪽에서 행 경계로 자를 때는 위·아래 바깥 여백을
    // 모두 남긴다 (한컴 2024). 본문 65764에 1490짜리 행 44개(65560)가 들어가지만, 남는 204가 여백 합 282보다
    // 작으므로 43행만 담는다.
    // A table that may split inside cells keeps both outer margins free on a continuation page.
    model::Document doc;
    doc.sections.resize(1);
    auto table = std::make_shared<model::TableControl>();
    table->rows = 200;
    table->cols = 1;
    table->pageBreak = 2;
    table->placement.attr = (2LL << 3) | (1LL << 21);  // 문단 기준, 위아래 배치
    table->placement.width = 40000;
    table->placement.height = 200 * 1490;
    table->placement.outerMargin[2] = 141;
    table->placement.outerMargin[3] = 141;
    for (int r = 0; r < 200; r++) {
        model::TableCell cell;
        cell.row = r;
        cell.width = 40000;
        cell.height = 1490;
        table->cells.push_back(cell);
    }
    model::Paragraph host;
    host.text = std::u16string(1, model::OBJECT_CHAR);
    host.controls.push_back(table);
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.segmentWidth = 42520;
    host.lineSegs.push_back(seg);
    doc.sections[0].paragraphs = {host};
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    double rows = -1;
    if (pages.size() >= 3 && !pages[1].blocks.empty()) {
        rows = (pages[1].blocks[0].sliceBottom - pages[1].blocks[0].sliceTop) / 1490.0;
    }
    check(std::fabs(rows - 43) < 0.01, "a cell-split table keeps both outer margins free on a continuation page");
}

void testWideSquareTableAnchorsAboveSpacing() {
    // [한글] 단 폭을 거의 다 차지하는 어울림 표만 있는 문단은 위아래 배치 표처럼 문단 위 여백 앞에 놓인다.
    // 저장된 줄 위치(여백 포함)에 놓으면 쪽 끝을 조금 넘어 표가 다음 쪽으로 나뉜다.
    // A paragraph holding only a square-wrapped table as wide as the column places it above its
    // spacing before, as for a table placed above and below text.
    model::Document doc;
    doc.sections.resize(1);
    model::ParaShape plain;
    doc.docInfo.paraShapes.push_back(plain);
    model::ParaShape spaced;
    spaced.spacingBefore = 1500;
    doc.docInfo.paraShapes.push_back(spaced);
    model::Section& sec = doc.sections[0];
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.lineSpacing = 600;
    seg.segmentWidth = 42520;
    model::Paragraph first;
    first.text = u"x";
    first.lineSegs.push_back(seg);
    sec.paragraphs.push_back(first);
    auto table = std::make_shared<model::TableControl>();
    table->rows = 1;
    table->cols = 1;
    table->pageBreak = 2;
    table->placement.attr = (2LL << 3) | (3LL << 8) | (1LL << 13);  // 문단 기준, 어울림(0)
    table->placement.width = 42520;
    table->placement.height = 63000;  // 저장 위치 3100 + 63000 > 본문 65764, 여백 앞(1600)부터면 들어간다
    model::TableCell cell;
    cell.width = 42520; cell.height = 63000;
    table->cells.push_back(cell);
    model::Paragraph host;
    host.paraShapeId = 1;
    host.text = std::u16string(1, model::OBJECT_CHAR);
    host.controls.push_back(table);
    seg.vertPos = 1600 + 1500;
    seg.segmentWidth = 0;
    host.lineSegs.push_back(seg);
    sec.paragraphs.push_back(host);
    model::Paragraph next;
    next.text = u"y";
    next.breakType = 4;
    seg.vertPos = 0;
    seg.segmentWidth = 42520;
    next.lineSegs.push_back(seg);
    sec.paragraphs.push_back(next);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    check(pages.size() == 2, "a wide square-wrapped table placed above its spacing stays whole on its page");
}

void testTextParagraphTableAnchorsAboveSpacing() {
    // [한글] 글이 있는 문단의 문단 기준 위아래 배치 표도 문단 위 여백 앞을 기준으로 놓인다.
    // A table anchored to a paragraph with text is placed from above the paragraph's spacing.
    model::Document doc;
    doc.sections.resize(1);
    model::ParaShape plain;
    doc.docInfo.paraShapes.push_back(plain);
    model::ParaShape spaced;
    spaced.spacingBefore = 1500;
    doc.docInfo.paraShapes.push_back(spaced);
    model::Section& sec = doc.sections[0];
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.lineSpacing = 600;
    seg.segmentWidth = 42520;
    model::Paragraph first;
    first.text = u"x";
    first.lineSegs.push_back(seg);
    sec.paragraphs.push_back(first);
    auto table = std::make_shared<model::TableControl>();
    table->rows = 1;
    table->cols = 1;
    table->placement.attr = (2LL << 3) | (3LL << 8) | (1LL << 13) | (1LL << 21);  // 문단 기준, 위아래 배치
    table->placement.vertOffset = 2000;
    table->placement.width = 20000;
    table->placement.height = 3000;
    model::TableCell cell;
    cell.width = 20000; cell.height = 3000;
    table->cells.push_back(cell);
    model::Paragraph host;
    host.paraShapeId = 1;
    host.text = u"y" + std::u16string(1, model::OBJECT_CHAR);
    host.controls.push_back(table);
    seg.vertPos = 1600 + 1500;
    host.lineSegs.push_back(seg);
    sec.paragraphs.push_back(host);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    bool ok = pages.size() == 1 && pages[0].blocks.size() == 1 &&
              std::fabs(pages[0].blocks[0].y - pages[0].bodyY - (1600 + 2000)) < 1;
    check(ok, "a table anchored to a paragraph with text is placed above the paragraph's spacing");
}

void testLineMovedByNextLineRestartGoesToNextPage() {
    // [한글] 쪽 아래 끝을 넘는 줄 다음 줄이 새 쪽 맨 위에서 한 줄 몫 아래에 저장돼 있으면, 그 줄은
    // 다음 쪽 맨 위로 간다 (저장한 쪽 나눔이 이미 옮긴 줄).
    // A line running past the bottom whose next line is stored one pitch below the top of the
    // next page goes to the top of that page.
    model::Document doc;
    doc.sections.resize(1);
    model::Section& sec = doc.sections[0];
    model::LineSeg seg;
    seg.lineHeight = 60000;
    seg.textHeight = 60000;
    seg.segmentWidth = 10000;
    model::Paragraph first;
    first.text = u"x";
    first.lineSegs.push_back(seg);
    sec.paragraphs.push_back(first);
    splitLine(sec.paragraphs.back(), 4);
    model::Paragraph two;
    two.text = u"ab";
    seg.lineHeight = 1400;
    seg.textHeight = 1400;
    seg.lineSpacing = 1820;
    seg.vertPos = 64800;  // 본문(65764) 아래로 넘침
    two.lineSegs.push_back(seg);
    seg.vertPos = 3220;  // 새 쪽 맨 위에서 한 줄 몫 아래
    seg.textStart = 1;
    two.lineSegs.push_back(seg);
    sec.paragraphs.push_back(two);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    bool ok = pages.size() == 2 && pages[0].lines.size() == 4 && pages[1].lines.size() == 2 &&
              std::fabs(pages[1].lines[0].y - pages[1].bodyY) < 1 &&
              std::fabs(pages[1].lines[1].y - pages[1].bodyY - 3220) < 1;
    check(ok, "a line whose next line restarts one pitch below the top goes to the next page");
}

void testLineStoredBackOverBlankLinesStays() {
    // [한글] 저장 위치가 앞 줄보다 위로 돌아갔어도 겹치는 앞 줄이 본문 아래로 넘친 빈 문단뿐이고 그 앞 글줄 아래에서
    // 시작해 쪽에 들어가면 같은 쪽에 둔다 (장 제목 한 줄만 있는 쪽을 만들지 않는다).
    // A line stored back over blank lines only stays on the page.
    model::Document doc;
    doc.sections.resize(1);
    model::Section& sec = doc.sections[0];
    auto para = [](const std::u16string& text, int32_t vp, int32_t lh) {
        model::Paragraph p;
        p.text = text;
        model::LineSeg seg;
        seg.vertPos = vp;
        seg.lineHeight = lh;
        seg.textHeight = lh;
        seg.segmentWidth = 10000;
        p.lineSegs.push_back(seg);
        return p;
    };
    sec.paragraphs.push_back(para(u"x", 0, 60000));
    splitLine(sec.paragraphs.back(), 4);
    sec.paragraphs.push_back(para(u"", 65000, 1000));     // 본문(65764) 아래로 넘친 빈 문단
    sec.paragraphs.push_back(para(u"title", 61000, 1000)); // 빈 문단 위로 돌아간 장 제목
    sec.paragraphs.push_back(para(u"y", 0, 1000));         // 새 쪽
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    check(pages.size() == 2 && pages[0].lines.size() == 6,
          "a line stored back over blank lines only stays on its page");
}

void testTableWithOnlyTitleRowsFittingMoves() {
    // [한글] 표의 첫 조각에 반복되는 제목 행만 들어가면 다음 쪽에서 시작한다.
    // A table whose first part would hold only its repeated title rows starts on the next page.
    model::Document doc;
    doc.sections.resize(1);
    model::Section& sec = doc.sections[0];
    model::LineSeg seg;
    seg.lineHeight = 60000;
    seg.textHeight = 60000;
    seg.segmentWidth = 10000;
    model::Paragraph first;
    first.text = u"x";
    first.lineSegs.push_back(seg);
    sec.paragraphs.push_back(first);
    splitLine(sec.paragraphs.back(), 4);
    auto table = std::make_shared<model::TableControl>();
    table->rows = 10;
    table->cols = 1;
    table->pageBreak = 1;
    table->repeatHeader = true;
    table->placement.attr = (2LL << 3) | (1LL << 13) | (1LL << 21);  // 문단 기준, 위아래 배치
    table->placement.width = 10000;
    table->placement.height = 30000;
    for (int32_t r = 0; r < 10; r++) {
        model::TableCell c;
        c.row = r; c.width = 10000; c.height = 3000; c.header = r == 0;
        table->cells.push_back(c);
    }
    model::Paragraph host;
    host.text = u"y" + std::u16string(1, model::OBJECT_CHAR);
    host.controls.push_back(table);
    seg.vertPos = 61500;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    host.lineSegs.push_back(seg);
    sec.paragraphs.push_back(host);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    check(pages.size() == 2 && pages[0].blocks.empty() && pages[1].blocks.size() == 1 &&
              pages[1].blocks[0].sliceTop <= 0,
          "a table with only its title rows fitting starts on the next page");
}

void testTableAvoidsEarlierParagraphTableBelow() {
    // [한글] 앞 문단의 위아래 배치 표가 뒤 문단 자리보다 아래에 놓여 있으면, 뒤 문단의 표는 그 표와
    // 겹치지 않게 그 아래로 내려간다 (한컴 2024). 쪽에 안 들어가면 전처럼 둔다.
    // A table of a later paragraph overlapping an earlier paragraph's table placed below the later
    // paragraph's top goes below that table.
    model::Document doc;
    doc.sections.resize(1);
    model::Section& sec = doc.sections[0];
    auto makeTable = [](int32_t offset, int32_t height) {
        auto t = std::make_shared<model::TableControl>();
        t->rows = 1;
        t->cols = 1;
        t->placement.attr = (2LL << 3) | (1LL << 13) | (1LL << 21);  // 문단 기준, 위아래 배치
        t->placement.vertOffset = offset;
        t->placement.width = 10000;
        t->placement.height = height;
        model::TableCell c;
        c.width = 10000; c.height = height;
        t->cells.push_back(c);
        return t;
    };
    auto makePara = [](const std::shared_ptr<model::TableControl>& t, int32_t vp) {
        model::Paragraph p;
        p.text = std::u16string(1, model::OBJECT_CHAR) + u"x";
        p.controls.push_back(t);
        model::LineSeg seg;
        seg.vertPos = vp;
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.lineSpacing = 600;
        seg.segmentWidth = 10000;
        p.lineSegs.push_back(seg);
        return p;
    };
    sec.paragraphs.push_back(makePara(makeTable(10000, 10000), 0));   // 앞 문단: 표는 문단 아래 10000
    sec.paragraphs.push_back(makePara(makeTable(9000, 3000), 1600));  // 뒤 문단: 표가 앞 표와 겹치는 자리
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    bool ok = pages.size() == 1 && pages[0].blocks.size() == 2;
    if (ok) {
        const layout::PageLayout::Block& a = pages[0].blocks[0];
        const layout::PageLayout::Block& b = pages[0].blocks[1];
        ok = b.y >= a.y + 10000 - 1;
    }
    check(ok, "a table goes below an earlier paragraph's table placed below its paragraph");
}

void testLineAfterOwnSplitTableFollowsIt() {
    // [한글] 줄 첫 글자에 묶인 위아래 배치 표가 다음 쪽으로 이어지고 그 뒤 글이 표 위치보다 아래에
    // 저장돼 있으면, 그 글 줄은 표의 마지막 조각 아래에 온다 (첫 조각과 겹치지 않음).
    // A text line after the paragraph's own table, which continues on the next page, follows
    // the table's last part.
    model::Document doc;
    doc.sections.resize(1);
    model::Section& sec = doc.sections[0];
    auto table = std::make_shared<model::TableControl>();
    table->rows = 30;
    table->cols = 1;
    table->pageBreak = 1;
    table->placement.attr = (2LL << 3) | (1LL << 13) | (1LL << 21);  // 문단 기준, 위아래 배치
    table->placement.width = 10000;
    table->placement.height = 90000;
    for (int32_t r = 0; r < 30; r++) {
        model::TableCell c;
        c.row = r; c.width = 10000; c.height = 3000;
        table->cells.push_back(c);
    }
    model::Paragraph host;
    host.text = std::u16string(1, model::OBJECT_CHAR) + u"* note";
    host.controls.push_back(table);
    model::LineSeg seg;
    seg.vertPos = 60000;  // 한컴이 첫 조각 아래에 저장한 자리
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.segmentWidth = 10000;
    host.lineSegs.push_back(seg);
    sec.paragraphs.push_back(host);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    bool ok = pages.size() >= 2 && pages[0].lines.empty() && !pages.back().lines.empty() &&
              !pages.back().blocks.empty();
    if (ok) {
        const layout::PageLayout::Block& last = pages.back().blocks.back();
        ok = pages.back().lines.back().y >= last.y + (last.sliceBottom - last.sliceTop) - 1;
    }
    check(ok, "a line after the paragraph's own split table follows its last part");
}

void testShortFootnoteSplitsAtPageEnd() {
    // [한글] 각주가 쪽 아래에 다 들어가지 않으면 짧은 각주도 들어가는 줄까지 이 쪽에 두고 나머지 줄을
    // 다음 쪽에 잇는다 (한컴 2024). 통째로 다음 쪽으로 넘기면 그 쪽 본문과 겹친다.
    // A short footnote that does not fit whole keeps the lines that fit and continues on the next page.
    model::Document doc;
    doc.sections.resize(1);
    model::Section& sec = doc.sections[0];
    auto note = std::make_shared<model::GenericControl>(model::ControlKind::Footnote, model::ctrlId('f', 'n', ' ', ' '));
    std::vector<model::Paragraph> noteList;
    for (int32_t i = 0; i < 5; i++) {
        model::Paragraph p;
        p.text = u"n";
        model::LineSeg seg;
        seg.vertPos = i * 1000;
        seg.lineHeight = 900;
        seg.textHeight = 900;
        seg.lineSpacing = 100;
        seg.segmentWidth = 10000;
        p.lineSegs.push_back(seg);
        noteList.push_back(p);
    }
    note->lists.push_back(noteList);
    const double bodyH = sec.pageDef.paperHeight() - sec.pageDef.marginTop - sec.pageDef.marginBottom -
                         sec.pageDef.marginHeader - sec.pageDef.marginFooter;
    model::Paragraph body;
    body.text = u"x" + std::u16string(1, model::FIELD_CHAR);
    body.controls.push_back(note);
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.segmentWidth = 10000;
    // 본문 줄 아래에 각주 줄이 3~4개만 들어가는 자리
    seg.vertPos = static_cast<int32_t>(bodyH) - 1000 - 4500;
    body.lineSegs.push_back(seg);
    model::Paragraph filler;  // 구역의 첫 줄은 쪽 맨 위에서 시작한다
    filler.text = u"x";
    filler.lineSegs.push_back(seg);
    filler.lineSegs[0].vertPos = 0;
    filler.lineSegs[0].lineHeight = seg.vertPos;
    splitLine(filler, 4);
    sec.paragraphs.push_back(filler);
    sec.paragraphs.push_back(body);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    bool ok = pages.size() == 2 && pages[0].notes.size() == 1 && pages[1].notes.size() == 1 &&
              pages[0].notes[0].sliceBottom > 0 && pages[1].notes[0].sliceTop > 0;
    check(ok, "a short footnote splits at the page end instead of moving whole");
}

void testObjectParagraphStoredAtSameSpotStartsNextPage() {
    // [한글] 개체만 품은 두 문단이 같은 자리에 저장돼 있고 앞 문단의 표가 쪽을 거의 채우면, 뒤 문단의
    // 표는 겹치지 않고 다음 쪽에 놓인다 (한컴 2024: 양식 앞쪽·뒤쪽).
    // Two paragraphs holding only objects stored at the same spot: when the first table fills the
    // page, the second goes on the next page instead of on top of it.
    model::Document doc;
    doc.sections.resize(1);
    model::Section& sec = doc.sections[0];
    const double bodyH = sec.pageDef.paperHeight() - sec.pageDef.marginTop - sec.pageDef.marginBottom -
                         sec.pageDef.marginHeader - sec.pageDef.marginFooter;
    auto makePara = [&](int32_t height) {
        auto t = std::make_shared<model::TableControl>();
        t->rows = 1;
        t->cols = 1;
        t->pageBreak = 2;
        t->placement.attr = (2LL << 3) | (1LL << 13) | (1LL << 21);  // 문단 기준, 위아래 배치
        t->placement.width = 10000;
        t->placement.height = height;
        model::TableCell c;
        c.width = 10000; c.height = height;
        t->cells.push_back(c);
        model::Paragraph p;
        p.text = std::u16string(1, model::OBJECT_CHAR);
        p.controls.push_back(t);
        model::LineSeg seg;
        seg.vertPos = 1500;
        seg.lineHeight = 1300;
        seg.textHeight = 1300;
        // 쪽 본문 폭 (저장된 줄을 그대로 쓰는 문서로 보이게)
        seg.segmentWidth = sec.pageDef.paperWidth() - sec.pageDef.marginLeft - sec.pageDef.marginRight - sec.pageDef.marginGutter;
        seg.lineSpacing = 1040;
        p.lineSegs.push_back(seg);
        return p;
    };
    int32_t h = static_cast<int32_t>(bodyH) - 2000;
    sec.paragraphs.push_back(makePara(h));
    sec.paragraphs.push_back(makePara(h));
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    bool ok = pages.size() == 2 && pages[0].blocks.size() == 1 && pages[1].blocks.size() == 1 &&
              pages[1].blocks[0].sliceTop <= 0;
    check(ok, "an object paragraph stored at the previous one's spot starts the next page");
}

void testNarrowRowDoesNotShrinkLastColumn() {
    // [한글] 표보다 좁게 저장된 행이 있어도 표 전체 폭에 걸친 칸이 끝 열 경계를 정한다 (마지막 열이
    // 좁아져 글이 잘리지 않게).
    // A row stored narrower than the table does not set the last column boundary.
    model::TableControl t;
    t.rows = 3;
    t.cols = 3;
    t.placement.width = 30000;
    t.placement.height = 3000;
    auto add = [&](int32_t row, int32_t col, int32_t span, int32_t w) {
        model::TableCell c;
        c.row = row; c.col = col; c.colSpan = span; c.width = w; c.height = 1000;
        t.cells.push_back(c);
    };
    add(1, 0, 1, 10000);
    add(1, 1, 2, 15000);  // 좁게 저장된 행 (합 25000)
    add(2, 0, 2, 20000);
    add(2, 2, 1, 10000);
    add(0, 0, 3, 30000);  // 표 전체 폭
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    const render::TableGeometry& g = render::TableRenderer::geometry(ctx, t);
    check(g.colX.size() == 4 && std::fabs(g.colX.back() - 30000) < 0.5 && std::fabs(g.colX[2] - 20000) < 0.5,
          "a narrower row does not shrink the table's last column");
}

void testEmphasisMarkStyle() {
    // [한글] 글자 모양의 강조점 비트(21-24)는 글자 스타일의 강조점 종류가 된다.
    // The emphasis mark bits of a character shape reach the character style.
    model::Document doc;
    model::CharShape cs;
    cs.attr = 2LL << 21;  // 위 고리
    doc.docInfo.charShapes.push_back(cs);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    check(ctx.style(0, model::LANG_HANGUL).emphasis == 2, "emphasis mark bits reach the character style");
}

void testSvgPicture() {
    // [한글] SVG 그림: viewBox 를 상자에 맞추고 rect, path(원호 포함), 그룹 변환·불투명도를 그린다.
    // An SVG picture: viewBox fitted to the box, rect, path with arcs, group transform and opacity.
    std::string text =
        "<svg xmlns='http://www.w3.org/2000/svg' viewBox='0 0 100 100'>"
        "<rect x='0' y='0' width='50' height='100' fill='#FF0000'/>"
        "<g transform='translate(50,0)' style='fill:#0000ff'>"
        "<path d='M25 25a25 25 0 1 0 0.01 0z'/></g></svg>";
    std::vector<uint8_t> data(text.begin(), text.end());
    check(metafile::SvgPlayer::isSvg(data), "SVG data recognised");
    std::vector<uint8_t> png = {0x89, 'P', 'N', 'G'};
    check(!metafile::SvgPlayer::isSvg(png), "PNG data is not SVG");
    font::FontManager fonts;
    raster::Bitmap bmp(100, 100, raster::Bitmap::argb(255, 255, 255, 255));
    render::Device dev(bmp, fonts.glyphCache(), 72);  // 100 HWPUNIT per pixel
    metafile::SvgPlayer::play(dev, data, 0, 0, 10000, 10000);
    int32_t left = bmp.get(20, 50);
    int32_t circle = bmp.get(75, 50);
    int32_t corner = bmp.get(98, 2);
    check(((left >> 16) & 0xFF) > 200 && (left & 0xFF) < 50, "SVG rect filled");
    check((circle & 0xFF) > 200 && ((circle >> 16) & 0xFF) < 50, "SVG arc path filled with the group's colour");
    check(corner == raster::Bitmap::argb(255, 255, 255, 255), "nothing drawn outside the SVG shapes");
}

void testVideoPlayMark() {
    // [한글] 동영상 미리보기 위 재생 표시: 가운데 흰 삼각형, 고리 안쪽은 비어 있다.
    // The play mark over a video's preview: a white triangle in the middle inside a ring.
    font::FontManager fonts;
    raster::Bitmap bmp(100, 100, raster::Bitmap::argb(255, 0, 0, 0));
    render::Device dev(bmp, fonts.glyphCache(), 72);  // 100 HWPUNIT per pixel
    render::ObjectRenderer::drawPlayMark(dev, 0, 0, 10000, 10000);
    int32_t middle = bmp.get(50, 50);
    int32_t inside = bmp.get(50, 32);  // 고리와 삼각형 사이
    check((middle & 0xFF) > 200 && (inside & 0xFF) < 60, "a video gets a play mark over its preview");
}

void testFixedWidthSpaceIsQuarterEm() {
    // [한글] 고정폭 빈칸(U+2007)은 글꼴과 관계없이 글자 크기의 1/4 폭이다 (한컴 2024).
    // A fixed-width space is a quarter of the font size wide.
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    const render::CharStyle& st = ctx.style(0, model::LANG_LATIN);
    double w = render::LineLayout::advance(st, 0x2007, 1000);
    check(std::fabs(w - 248) < 0.5, "a fixed-width space is a quarter of the font size wide, cut down to 4 HWPUNIT");
}

void testSpaceAndLetterSpacingWidths() {
    // [한글] '글꼴에 어울리는 빈칸'을 끈 글자의 빈칸은 글꼴 빈칸 폭(맑은 고딕 0.351 em)이 아니라 글자 크기의
    // 절반이고, 켜면 글꼴의 빈칸 폭이다. 자간은 글자 크기가 아니라 그 글자 폭에 대한 비율이다 (한컴 2024).
    // Spaces are half an em unless "use font space" is on; letter spacing scales with each glyph.
    model::Document doc;
    model::FaceName face;
    face.name = u"\ub9d1\uc740 \uace0\ub515";  // 맑은 고딕 (빈칸 0.351 em)
    for (int32_t l = 0; l < model::LANG_COUNT; l++) doc.docInfo.faceNames[l].push_back(face);
    model::CharShape plain;
    model::CharShape fontSpace;
    fontSpace.attr = 1LL << 25;
    model::CharShape tight;
    for (int32_t l = 0; l < model::LANG_COUNT; l++) tight.spacings[l] = -10;
    doc.docInfo.charShapes = {plain, fontSpace, tight};
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    int32_t malgun = font::HancomMetrics::find(face.name);
    check(font::HancomMetrics::width(malgun, ' ') == 351, "Malgun Gothic's own space is 0.351 em");
    check(std::fabs(render::LineLayout::charWidth(ctx.styleFor(0, ' '), ' ') - 500) < 0.5,
          "a space is half an em without use-font-space");
    check(std::fabs(render::LineLayout::charWidth(ctx.styleFor(1, ' '), ' ') - 352) < 0.5,
          "use-font-space keeps the font's space");
    double digit = font::HancomMetrics::width(malgun, '0');
    check(std::fabs(render::LineLayout::charWidth(ctx.styleFor(2, '0'), '0') - digit * 0.9) <= 4,
          "letter spacing is a share of the glyph's width");
    check(std::fabs(render::LineLayout::charWidth(ctx.styleFor(2, 0xAC00), 0xAC00) - 900) < 0.5,
          "letter spacing on a full-width glyph");
}

void testClosingMarkStaysOnForcedBreak() {
    // [한글] 나눌 자리가 없는 낱말이 줄보다 조금 넓어 글자 단위로 자를 때, 닫는 괄호는 다음 줄 맨 앞으로
    // 넘기지 않고 이 줄에 남긴다 (한컴 2024: 한 줄에 좁혀 넣는다).
    // A forced in-word break never starts a line with a closing mark.
    model::Document doc;
    doc.docInfo.charShapes.push_back(model::CharShape());
    doc.docInfo.paraShapes.push_back(model::ParaShape());
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    model::Paragraph para;
    para.text = u"(10:00~13:00)";
    double total = 0;
    for (char16_t c : para.text) total += render::LineLayout::charWidth(ctx.styleFor(0, c), c);
    double close = render::LineLayout::charWidth(ctx.styleFor(0, ')'), ')');
    std::vector<model::LineSeg> segs = render::LineBreaker::breakLines(ctx, para, total - close / 2);
    check(segs.size() == 1, "a closing mark stays on the line it would overflow");
    segs = render::LineBreaker::breakLines(ctx, para, total / 2);
    check(segs.size() >= 2 && para.text[static_cast<size_t>(segs[1].textStart)] != u')',
          "a narrow line still breaks inside the word");
}

// [한글] 시험용 HWPX 꾸러미를 만든다: 자체 샘플의 항목을 그대로 두고 section0.xml 만 바꿔 압축 없이 담는다.
// Builds a test HWPX package: the entries of our own sample, with section0.xml replaced, stored uncompressed.
std::vector<uint8_t> hwpxWithPart(const std::string& dir, const std::string& part, const std::string& content);
std::vector<uint8_t> hwpxWithPart(const std::vector<uint8_t>& file, const std::string& part, const std::string& content);

std::vector<uint8_t> hwpxWithSection(const std::string& dir, const std::string& section) {
    return hwpxWithPart(dir, "Contents/section0.xml", section);
}

std::vector<uint8_t> hwpxWithPart(const std::string& dir, const std::string& part, const std::string& content) {
    return hwpxWithPart(hwpimg::io::FileUtil::readAll(dir + "/sample.hwpx"), part, content);
}

std::vector<uint8_t> hwpxWithPart(const std::vector<uint8_t>& file, const std::string& part, const std::string& content) {
    hwpimg::io::ZipReader zip(file);
    std::vector<uint8_t> out;
    std::vector<uint8_t> central;
    auto u16 = [](std::vector<uint8_t>& v, uint32_t x) { v.push_back(x & 0xFF); v.push_back((x >> 8) & 0xFF); };
    auto u32 = [&](std::vector<uint8_t>& v, uint32_t x) { u16(v, x & 0xFFFF); u16(v, x >> 16); };
    uint32_t count = 0;
    for (const std::string& name : zip.names()) {
        std::vector<uint8_t> data = name == part ? std::vector<uint8_t>(content.begin(), content.end()) : zip.read(name);
        uint32_t crc = static_cast<uint32_t>(hwpimg::io::Checksum::crc32(data, 0, static_cast<int32_t>(data.size()), 0));
        uint32_t offset = static_cast<uint32_t>(out.size());
        u32(out, 0x04034b50); u16(out, 20); u16(out, 0); u16(out, 0); u16(out, 0); u16(out, 0);
        u32(out, crc); u32(out, static_cast<uint32_t>(data.size())); u32(out, static_cast<uint32_t>(data.size()));
        u16(out, static_cast<uint32_t>(name.size())); u16(out, 0);
        out.insert(out.end(), name.begin(), name.end());
        out.insert(out.end(), data.begin(), data.end());
        u32(central, 0x02014b50); u16(central, 20); u16(central, 20); u16(central, 0); u16(central, 0); u16(central, 0); u16(central, 0);
        u32(central, crc); u32(central, static_cast<uint32_t>(data.size())); u32(central, static_cast<uint32_t>(data.size()));
        u16(central, static_cast<uint32_t>(name.size())); u16(central, 0); u16(central, 0); u16(central, 0); u16(central, 0);
        u32(central, 0); u32(central, offset);
        central.insert(central.end(), name.begin(), name.end());
        count++;
    }
    uint32_t cdOffset = static_cast<uint32_t>(out.size());
    out.insert(out.end(), central.begin(), central.end());
    u32(out, 0x06054b50); u16(out, 0); u16(out, 0); u16(out, count); u16(out, count);
    u32(out, static_cast<uint32_t>(central.size())); u32(out, cdOffset); u16(out, 0);
    return out;
}

// [한글] 암호가 걸린 문서는 암호를 주어도 풀지 않고 암호 오류(Encrypted)를 낸다. 손상된 문서(구역 XML 이 중간에
// 끊긴 문서)는 읽을 수 있는 데까지 변환하지 않고 손상 오류(CorruptFile)를 낸다.
// Password-protected documents report Encrypted even with a password; damaged documents report CorruptFile.
void testEncryptedAndDamagedDocumentsAreRejected(const std::string& dir) {
    const std::string zero16 = "AAAAAAAAAAAAAAAAAAAAAA==";
    const std::string zero32 = "AAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAAA=";
    const std::string manifest =
        "<?xml version=\"1.0\" encoding=\"UTF-8\"?><odf:manifest xmlns:odf=\"urn:oasis:names:tc:opendocument:xmlns:manifest:1.0\">"
        "<odf:file-entry odf:full-path=\"Contents/section0.xml\" odf:media-type=\"application/xml\">"
        "<odf:encryption-data odf:checksum-type=\"urn:oasis:names:tc:opendocument:xmlns:manifest:1.0#sha256-1k\" odf:checksum=\"" + zero32 + "\">"
        "<odf:algorithm odf:algorithm-name=\"http://www.w3.org/2001/04/xmlenc#aes256-cbc\" odf:initialisation-vector=\"" + zero16 + "\"/>"
        "<odf:start-key-generation odf:start-key-generation-name=\"http://www.w3.org/2000/09/xmldsig#sha256\" odf:key-size=\"32\"/>"
        "<odf:key-derivation odf:key-derivation-name=\"PBKDF2\" odf:key-size=\"32\" odf:iteration-count=\"1024\" odf:salt=\"" + zero16 + "\"/>"
        "</odf:encryption-data></odf:file-entry></odf:manifest>";
    auto codeOf = [](const std::vector<uint8_t>& data, const std::string& password) {
        try {
            api::DocumentLoader::load(data, password);
        } catch (const HwpException& e) {
            return static_cast<int32_t>(e.code());
        }
        return 0;
    };
    std::vector<uint8_t> locked = hwpxWithPart(dir, "META-INF/manifest.xml", manifest);
    check(codeOf(locked, "") == static_cast<int32_t>(ErrorCode::Encrypted), "an encrypted document reports Encrypted");
    check(codeOf(locked, "secret") == static_cast<int32_t>(ErrorCode::Encrypted),
          "an encrypted document is not decrypted with a password");
    hwpimg::io::ZipReader zip(hwpimg::io::FileUtil::readAll(dir + "/sample.hwpx"));
    std::vector<uint8_t> raw = zip.read("Contents/section0.xml");
    std::string cut(raw.begin(), raw.begin() + static_cast<std::ptrdiff_t>(raw.size() / 2));
    check(codeOf(hwpxWithSection(dir, cut), "") == static_cast<int32_t>(ErrorCode::CorruptFile),
          "a damaged document reports CorruptFile instead of a partial conversion");
    check(codeOf(hwpimg::io::FileUtil::readAll(dir + "/sample.hwpx"), "") == 0, "an intact document still opens");
    // [한글] HWP(CFB): 끝에 몇 바이트(줄바꿈)가 덧붙은 정상 문서는 열리고, 끝이 잘린 문서와 FileHeader 서명이
    // 덮어써진 문서는 손상 오류를 낸다.
    // HWP: trailing bytes after the last sector are harmless; a cut file or a broken header is damaged.
    std::vector<uint8_t> hwp = hwpimg::io::FileUtil::readAll(dir + "/sample.hwp");
    std::vector<uint8_t> trailing = hwp;
    trailing.push_back('\r');
    trailing.push_back('\n');
    check(codeOf(trailing, "") == 0, "an HWP file with trailing bytes after its last sector still opens");
    std::vector<uint8_t> cutHwp(hwp.begin(), hwp.end() - 700);
    check(codeOf(cutHwp, "") == static_cast<int32_t>(ErrorCode::CorruptFile), "a cut HWP file reports CorruptFile");
    const std::string sig = "HWP Document File";
    auto at = std::search(hwp.begin(), hwp.end(), sig.begin(), sig.end());
    check(at != hwp.end(), "the sample HWP holds its file header signature");
    std::vector<uint8_t> brokenHeader = hwp;
    std::fill_n(brokenHeader.begin() + (at - hwp.begin()), sig.size(), static_cast<uint8_t>(0xFF));
    check(codeOf(brokenHeader, "") == static_cast<int32_t>(ErrorCode::CorruptFile),
          "an HWP file whose header was overwritten reports CorruptFile, not UnsupportedFormat");
}

void testHwpxTrackChanges(const std::string& dir) {
    // [한글] HWPX 변경 추적 표시(insertBegin/End, deleteBegin/End)를 글자 범위로 읽는다.
    // Tracked change marks of HWPX become character ranges.
    hwpimg::io::ZipReader zip(hwpimg::io::FileUtil::readAll(dir + "/sample.hwpx"));
    std::vector<uint8_t> raw = zip.read("Contents/section0.xml");
    std::string xml(raw.begin(), raw.end());
    size_t at = xml.find("<hp:t>");
    bool ok = at != std::string::npos;
    if (ok) {
        xml.insert(at + 6, "<hp:deleteBegin Id=\"2\" TcId=\"2\"/>AB<hp:deleteEnd Id=\"2\" TcId=\"2\" paraend=\"0\"/>"
                           "<hp:insertBegin Id=\"1\" TcId=\"1\"/>C<hp:insertEnd Id=\"1\" TcId=\"1\" paraend=\"0\"/>");
        std::unique_ptr<model::Document> doc = api::DocumentLoader::load(hwpxWithSection(dir, xml));
        bool found = false;
        for (const model::Section& sec : doc->sections) {
            for (const model::Paragraph& p : sec.paragraphs) {
                size_t i = p.text.find(u"ABC");
                if (i == std::u16string::npos) continue;
                int32_t k = static_cast<int32_t>(i);
                found = p.trackChangeAt(k) == 2 && p.trackChangeAt(k + 1) == 2 && p.trackChangeAt(k + 2) == 1 &&
                        p.trackChangeAt(k + 3) == 0;
            }
        }
        ok = found;
    }
    check(ok, "HWPX tracked deletions and insertions become character ranges");
}

void testHwpxPageNumberFormatAndHyphen(const std::string& dir) {
    // [한글] HWPX 쪽 번호 위치의 번호 모양(formatType)을 읽고, 하이픈(hp:hypen)은 숨은 하이픈 글자 하나로 읽는다.
    // The page number shape and the soft hyphen element of HWPX are read.
    hwpimg::io::ZipReader zip(hwpimg::io::FileUtil::readAll(dir + "/sample.hwpx"));
    std::vector<uint8_t> raw = zip.read("Contents/section0.xml");
    std::string xml(raw.begin(), raw.end());
    size_t at = xml.find("<hp:t>");
    bool ok = at != std::string::npos;
    if (ok) {
        xml.insert(at + 6, "<hp:hypen/>");
        xml.insert(at, "<hp:ctrl><hp:pageNum pos=\"BOTTOM_CENTER\" formatType=\"ROMAN_SMALL\" sideChar=\"-\"/></hp:ctrl>");
        std::unique_ptr<model::Document> doc = api::DocumentLoader::load(hwpxWithSection(dir, xml));
        bool format = false, hyphen = false;
        for (const model::Section& sec : doc->sections) {
            for (const model::Paragraph& p : sec.paragraphs) {
                if (p.text.find(model::SOFT_HYPHEN) != std::u16string::npos) hyphen = true;
                for (const auto& c : p.controls) {
                    const auto* g = dynamic_cast<const model::GenericControl*>(c.get());
                    if (g != nullptr && g->kind() == model::ControlKind::PageNumberPos && g->numberFormat == 3 &&
                        g->pageNumberPosition == 5) {
                        format = true;
                    }
                }
            }
        }
        ok = format && hyphen;
    }
    check(ok, "an HWPX page number keeps its roman shape and a soft hyphen is one hidden character");
}

void testHwpxFormCheckBox(const std::string& dir) {
    // [한글] HWPX 양식 개체(선택 상자)는 버리지 않고 제 크기의 글자처럼 취급한 상자로 읽는다 (줄에서 폭을 차지).
    // A form check box in HWPX is read as a boxed object set in the line with its own size.
    hwpimg::io::ZipReader zip(hwpimg::io::FileUtil::readAll(dir + "/sample.hwpx"));
    std::vector<uint8_t> raw = zip.read("Contents/section0.xml");
    std::string xml(raw.begin(), raw.end());
    const std::string box =
        "<hp:checkBtn caption=\"R&amp;&amp;D\" value=\"UNCHECKED\" triState=\"0\" backStyle=\"OPAQUE\" foreColor=\"#000000\" "
        "backColor=\"#FFFFFF\" drawFrame=\"1\"><hp:sz width=\"1250\" widthRelTo=\"ABSOLUTE\" height=\"1250\" "
        "heightRelTo=\"ABSOLUTE\" protect=\"0\"/><hp:pos treatAsChar=\"1\" affectLSpacing=\"0\" flowWithText=\"1\" "
        "allowOverlap=\"0\" holdAnchorAndSO=\"0\" vertRelTo=\"PARA\" horzRelTo=\"COLUMN\" vertAlign=\"TOP\" "
        "horzAlign=\"LEFT\" vertOffset=\"0\" horzOffset=\"0\"/><hp:outMargin left=\"0\" right=\"0\" top=\"0\" "
        "bottom=\"0\"/></hp:checkBtn>";
    size_t at = xml.find("<hp:t>");
    bool ok = at != std::string::npos;
    if (ok) {
        xml.insert(at, box);
        std::unique_ptr<model::Document> doc = api::DocumentLoader::load(hwpxWithSection(dir, xml));
        bool found = false;
        for (const model::Section& sec : doc->sections) {
            for (const model::Paragraph& p : sec.paragraphs) {
                for (const auto& c : p.controls) {
                    const auto* g = dynamic_cast<const model::GenericControl*>(c.get());
                    if (g != nullptr && g->kind() == model::ControlKind::Shape && g->placement.width == 1250 &&
                        g->placement.treatAsChar() && g->geometry.type == model::ShapeGeometry::RECT &&
                        g->lists.size() == 1 && g->lists[0].size() == 1 && g->lists[0][0].text == u"\u2610 R&D") {
                        found = p.text.find(model::OBJECT_CHAR) != std::u16string::npos;
                    }
                }
            }
        }
        ok = found;
    }
    check(ok, "an HWPX form check box is read as a box symbol and its caption set in the line");
}

void testObjectAnchoredOnLaterLineStandsAboveIt() {
    // [한글] 뒤 줄의 첫 글자에 묶인 위아래 배치 표인데 저장된 그 줄이 표 아래에 있으면, 표는 앞 줄
    // 바로 아래에 놓인다 (그 줄 위치에 두면 쪽 끝을 넘어 다음 쪽으로 밀린다).
    // An object anchored at the start of a later line stored below it stands below the previous line.
    model::Document doc;
    doc.sections.resize(1);
    model::Section& sec = doc.sections[0];
    auto title = std::make_shared<model::TableControl>();
    title->rows = 1;
    title->cols = 1;
    title->placement.attr = 1;  // 글자처럼 취급
    title->placement.width = 40000;
    title->placement.height = 3400;
    model::TableCell tc;
    tc.width = 40000; tc.height = 3400;
    title->cells.push_back(tc);
    auto table = std::make_shared<model::TableControl>();
    table->rows = 1;
    table->cols = 1;
    table->placement.attr = (2LL << 3) | (2LL << 8) | (1LL << 13) | (1LL << 21);  // 문단 기준, 위아래 배치
    table->placement.vertOffset = 329;
    table->placement.width = 40000;
    table->placement.height = 55000;
    for (int32_t& m : table->placement.outerMargin) m = 141;
    model::TableCell cell;
    cell.width = 40000; cell.height = 55000;
    table->cells.push_back(cell);
    model::Paragraph host;
    host.text = std::u16string(1, model::OBJECT_CHAR) + u" " + std::u16string(1, model::OBJECT_CHAR);
    host.controls.push_back(title);
    host.controls.push_back(table);
    model::LineSeg seg;
    seg.vertPos = 0;
    seg.lineHeight = 3679;
    seg.textHeight = 3679;
    seg.lineSpacing = 212;
    seg.segmentWidth = 42520;
    host.lineSegs.push_back(seg);
    seg.textStart = 2;
    seg.vertPos = 3891 + 329 + 141 + 55000 + 141;  // 저장된 둘째 줄: 표 아래
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    host.lineSegs.push_back(seg);
    model::Paragraph lead;
    lead.text = u"x";
    model::LineSeg ls;
    ls.vertPos = 0;
    ls.lineHeight = 1000;
    ls.textHeight = 1000;
    ls.segmentWidth = 42520;
    lead.lineSegs.push_back(ls);
    for (auto& sg : host.lineSegs) sg.vertPos += 2000;
    sec.paragraphs.push_back(lead);
    sec.paragraphs.push_back(host);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    bool ok = pages.size() == 1 && pages[0].blocks.size() == 1;
    check(ok, "an object anchored at a later line stored below it stands below the previous line");
}

void testOneRowTableWithoutStoredLines() {
    // [한글] 글자처럼 놓인 한 행 표의 저장 높이가 행보다 크면 행이 표 높이를 따른다. 다만 칸에 저장된 줄
    // 배치가 하나도 없으면(다른 프로그램이 고쳐 쓴 문서) 표 높이는 낡은 값이라 칸 내용 높이를 쓴다.
    // A one-row inline table takes its stored height only when its cells keep stored lines.
    model::Document doc;
    doc.sections.resize(1);
    doc.docInfo.charShapes.push_back(model::CharShape());
    doc.docInfo.paraShapes.push_back(model::ParaShape());
    auto make = [](bool stored) {
        auto table = std::make_shared<model::TableControl>();
        table->rows = 1;
        table->cols = 1;
        table->placement.attr = 1;  // 글자처럼 취급
        table->placement.width = 10000;
        table->placement.height = 10000;
        model::Paragraph p;
        p.text = u"x";
        if (stored) {
            model::LineSeg seg;
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.segmentWidth = 9000;
            p.lineSegs.push_back(seg);
        }
        model::TableCell cell;
        cell.width = 10000;
        cell.height = 282;
        cell.listIndex = 0;
        table->cells.push_back(cell);
        table->lists.push_back({p});
        return table;
    };
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    auto withLines = make(true);
    auto without = make(false);
    check(std::abs(render::TableRenderer::geometry(ctx, *withLines).rowY.back() - 10000) < 1,
          "a one-row inline table with stored lines takes the table's height");
    check(render::TableRenderer::geometry(ctx, *without).rowY.back() < 5000,
          "without stored lines the row follows its content");
}

void testDiscardedLinesKeepBreaks() {
    // [한글] 세로 위치가 낡아 버린 저장 줄 정보라도 줄 너비가 같으면 줄을 나눈 자리는 그대로 쓰고, 세로
    // 위치만 새로 잰다 (한컴 2024와 같은 줄 수).
    // Stored lines dropped for stale positions keep their breaks when the width is the same.
    model::Document doc;
    doc.docInfo.charShapes.push_back(model::CharShape());
    doc.docInfo.paraShapes.push_back(model::ParaShape());
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    model::Paragraph para;
    para.text = u"abcde fghij";
    for (int32_t start : {0, 6}) {
        model::LineSeg seg;
        seg.textStart = start;
        seg.vertPos = start == 0 ? 50000 : 51600;  // 낡은 세로 위치
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.lineSpacing = 600;
        seg.segmentWidth = 40000;
        para.lineSegs.push_back(seg);
    }
    ctx.discardStoredLines(para);
    const std::vector<model::LineSeg>& segs = ctx.lineSegs(para, 40000);
    check(segs.size() == 2 && segs[1].textStart == 6, "discarded stored lines keep their breaks");
    check(!segs.empty() && segs[0].vertPos < 1000, "discarded stored lines get new positions");
}

void testDanglingStoredLineRelaid() {
    // [한글] 저장된 줄 가운데 글이 끝난 자리에서 시작하는 빈 줄이 있으면(글을 고친 뒤 줄 정보를 다시 만들지 않음)
    // 한컴 2024처럼 줄을 다시 나눈다: 넘치는 앞 줄의 마지막 글자가 다음 줄로 내려간다.
    // A stored line left past the end of the text makes the paragraph break again.
    model::Document doc;
    doc.docInfo.charShapes.push_back(model::CharShape());
    doc.docInfo.paraShapes.push_back(model::ParaShape());
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    model::Paragraph para;
    para.text = u"\uAC00\uB098\uB2E4\uB77C\uB9C8\uBC14\uC0AC";  // 한글 7자: 줄 너비 5500 에 다 들지 않는다
    for (int32_t start : {0, 7}) {
        model::LineSeg seg;
        seg.textStart = start;
        seg.vertPos = start == 0 ? 0 : 1600;
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.lineSpacing = 600;
        seg.segmentWidth = 5500;
        para.lineSegs.push_back(seg);
    }
    const std::vector<model::LineSeg>& segs = ctx.lineSegs(para, 5500);
    check(segs.size() == 2 && segs[1].textStart > 0 && segs[1].textStart < 7, "a dangling stored line makes the paragraph break again");
}

void testSplitCellAlignsInPart() {
    // [한글] 가운데 정렬 칸이 쪽에서 나뉘면 이 조각에 든 줄들을 조각 안에서 가운데로 놓는다 (한컴 2024).
    // A centred cell split across parts centres its lines inside each part.
    model::TableControl t;
    t.rows = 1;
    t.cols = 1;
    t.pageBreak = 2;
    t.placement.width = 10000;
    t.placement.height = 10000;
    model::TableCell c;
    c.width = 10000; c.height = 10000; c.listIndex = 0; c.vertAlign = 1;
    for (int32_t& v : c.padding) v = 0;
    t.cells.push_back(c);
    std::vector<model::Paragraph> list;
    for (int32_t i = 0; i < 2; i++) {
        model::Paragraph p;
        p.text = u"x";
        model::LineSeg seg;
        seg.vertPos = i * 1600;
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 9000;
        p.lineSegs.push_back(seg);
        list.push_back(p);
    }
    t.lists.push_back(list);
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    render::Device::GlyphAudit& a = render::Device::audit();
    a.enabled = true;
    a.boxes.clear();
    raster::Bitmap bmp(200, 200, raster::Bitmap::argb(255, 255, 255, 255));
    render::Device dev(bmp, fonts.glyphCache(), 72);
    // 앞 조각 0~5000 에 두 줄(0~2600)이 든다: 가운데로 1200 내려간다 (1px = 100).
    render::TableRenderer::drawSlice(ctx, dev, t, 0, 0, 0, 5000);
    a.enabled = false;
    double top = 1e9;
    int32_t drawn = 0;
    for (const auto& b : a.boxes) {
        if (b.clipped) continue;
        drawn++;
        top = std::min(top, static_cast<double>(b.y0));
    }
    a.boxes.clear();
    check(drawn == 2 && top > 10, "a centred split cell centres its lines inside the part");
}

void testRightAlignedObjectKeepsOuterMargin() {
    // [한글] 단 기준으로 오른쪽에 맞춘 개체는 오른쪽 바깥 여백(140)만큼 안쪽에 놓인다 (한컴 2024, 왼쪽 맞춤이
    // 왼쪽 바깥 여백만큼 들어가는 것과 같다). 단 1000~41000, 너비 5000, 가로 오프셋 283: 41000-5000-283-140.
    // A right-aligned object relative to the column stays its right outer margin inside.
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    model::ObjectPlacement pl;
    pl.attr = (2LL << 3) | (2LL << 8) | (2LL << 10);  // 문단 기준 세로, 단 기준 가로, 오른쪽 맞춤
    pl.width = 5000;
    pl.height = 3000;
    pl.horzOffset = 283;
    for (int32_t& m : pl.outerMargin) m = 140;
    double x = 0, y = 0;
    render::ObjectRenderer::floatPosition(ctx, pl, 0, 1000, 40000, x, y);
    check(std::fabs(x - 35577) < 0.5, "a right-aligned object keeps its right outer margin inside the column");
    // 용지 기준(흐름 밖)은 전처럼 바깥 여백을 빼지 않는다.
    pl.attr = (2LL << 3) | (0LL << 8) | (2LL << 10);
    render::ObjectRenderer::floatPosition(ctx, pl, 0, 1000, 40000, x, y);
    check(std::fabs(x - (ctx.paperWidth - 5000 - 283)) < 0.5, "a right-aligned object relative to the paper ignores its outer margin");
}

void testCenteredCellCountsLayeredObject() {
    // [한글] 가운데 정렬 칸은 글 앞에 놓인 문단 기준 개체가 닿는 깊이(세로 오프셋 450 + 높이 10328)까지를 내용으로 보고
    // 가운데에 둔다 (한컴 2024 자체 제작 시험 문서). 칸 안 높이 15020: 내용 위가 (15020 - 10778) / 2 = 2121 내려가
    // 글 줄 위는 140 + 2121 = 2261 (약 23px). 줄 높이만 내용으로 보면 4382 (약 44px, 칸 아래 끝에 붙음).
    // A centred cell centres its content down to the bottom of an object in front of the text.
    model::TableControl t;
    t.rows = 1;
    t.cols = 1;
    t.pageBreak = 2;
    t.placement.width = 11190;
    t.placement.height = 15300;
    model::TableCell c;
    c.width = 11190; c.height = 15300; c.listIndex = 0; c.vertAlign = 1;
    for (int32_t& v : c.padding) v = 140;
    t.cells.push_back(c);
    auto pic = std::make_shared<model::PictureControl>();
    pic->placement.attr = (2LL << 3) | (3LL << 21);  // 문단 기준, 글 앞
    pic->placement.vertOffset = 450;
    pic->placement.horzOffset = 1593;
    pic->placement.width = 7748;
    pic->placement.height = 10328;
    model::Paragraph p;
    p.text = std::u16string(1, model::OBJECT_CHAR) + u"x";
    p.controls.push_back(pic);
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.segmentWidth = 10900;
    p.lineSegs.push_back(seg);
    t.lists.push_back({p});
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    render::Device::GlyphAudit& a = render::Device::audit();
    a.enabled = true;
    a.boxes.clear();
    raster::Bitmap bmp(200, 200, raster::Bitmap::argb(255, 255, 255, 255));
    render::Device dev(bmp, fonts.glyphCache(), 72);
    render::TableRenderer::drawSlice(ctx, dev, t, 0, 0, 0, 15300);
    a.enabled = false;
    double top = 1e9;
    for (const auto& b : a.boxes) {
        if (!b.clipped) top = std::min(top, static_cast<double>(b.y0));
    }
    a.boxes.clear();
    check(top > 15 && top < 33, "a centred cell centres its content down to an object in front of the text");
}

void testSplitCellWithNegativePaddingAligns() {
    // [한글] 칸 안 여백이 음수(−1)로 저장된 가운데 정렬 칸이 쪽에서 나뉘어도, 한 줄짜리 내용은 조각 안 가운데에 놓인다.
    // 첫 줄 위가 칸 위보다 1 위에 있어 조각에 든 줄에서 빠지던 일을 막는다. 조각 0~5000 에 줄 1000: 약 2000 (20px).
    // A split centred cell stored with negative padding still centres its one line in the part.
    model::TableControl t;
    t.rows = 1;
    t.cols = 1;
    t.pageBreak = 2;
    t.placement.width = 10000;
    t.placement.height = 10000;
    model::TableCell c;
    c.width = 10000; c.height = 10000; c.listIndex = 0; c.vertAlign = 1;
    for (int32_t& v : c.padding) v = -1;
    t.cells.push_back(c);
    model::Paragraph p;
    p.text = u"x";
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.segmentWidth = 9000;
    p.lineSegs.push_back(seg);
    t.lists.push_back({p});
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    render::Device::GlyphAudit& a = render::Device::audit();
    a.enabled = true;
    a.boxes.clear();
    raster::Bitmap bmp(200, 200, raster::Bitmap::argb(255, 255, 255, 255));
    render::Device dev(bmp, fonts.glyphCache(), 72);
    render::TableRenderer::drawSlice(ctx, dev, t, 0, 0, 0, 5000);
    a.enabled = false;
    double top = 1e9;
    int32_t drawn = 0;
    for (const auto& b : a.boxes) {
        if (b.clipped) continue;
        drawn++;
        top = std::min(top, static_cast<double>(b.y0));
    }
    a.boxes.clear();
    check(drawn == 1 && top > 15, "a split centred cell with negative padding centres its line in the part");
}

void testPushedLineStartsNextPart() {
    // [한글] 이어지는 조각에서 앞 조각에 걸친 줄을 맨 위로 내려 그리면 칸의 아래 줄들도 함께 밀린다. 밀려서 조각 끝
    // 아래로 나가 그려지지 않는 줄은 원래 자리로는 조각 안이라도 다음 조각 맨 위에 그린다 (한컴 2024). 빠뜨리면
    // 그 줄 글자가 어느 쪽에도 없다. 줄 1000, 간격 300 (0, 1300, 2600, ...): 조각 1500~5000 은 1300 줄을 200
    // 내려 그려 3900 줄이 5100 까지 밀린다. 다음 조각(5000~)은 3900 줄부터 그린다.
    // A line pushed below the part end by the line moved down to the part top starts the next part.
    model::TableControl t;
    t.rows = 1;
    t.cols = 1;
    t.pageBreak = 2;
    t.placement.width = 10000;
    t.placement.height = 20000;
    model::TableCell c;
    c.width = 10000; c.height = 20000; c.listIndex = 0;
    for (int32_t& v : c.padding) v = 0;
    t.cells.push_back(c);
    std::vector<model::Paragraph> list;
    for (int32_t i = 0; i < 6; i++) {
        model::Paragraph p;
        p.text = u"x";
        model::LineSeg seg;
        seg.vertPos = i * 1300;
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.lineSpacing = 300;
        seg.segmentWidth = 9000;
        p.lineSegs.push_back(seg);
        list.push_back(p);
    }
    t.lists.push_back(list);
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    std::vector<double> carry = render::TableRenderer::carriedLines(ctx, t, 1500, 5000, {});
    check(carry.size() == 1 && std::fabs(carry[0] - 3900) < 0.5, "the line pushed below the part end is carried");
    auto drawn = [&](const std::vector<double>* with) {
        render::Device::GlyphAudit& a = render::Device::audit();
        a.enabled = true;
        a.boxes.clear();
        raster::Bitmap bmp(200, 200, raster::Bitmap::argb(255, 255, 255, 255));
        render::Device dev(bmp, fonts.glyphCache(), 72);
        render::TableRenderer::drawSlice(ctx, dev, t, 0, 0, 5000, 9000, 0, with);
        a.enabled = false;
        int32_t n = 0;
        for (const auto& b : a.boxes) n += b.clipped ? 0 : 1;
        a.boxes.clear();
        return n;
    };
    check(drawn(&carry) == 3 && drawn(nullptr) == 2, "the next part draws the carried line at its top");
}

void testFilledPartDrawsEndingCellWhole() {
    // [한글] 쪽 끝까지 늘려 그리는 조각(fill)에서, 조각 아래 경계에서 끝나는(나뉘지 않은) 가운데 정렬 칸은 늘린 높이
    // 안에서 정렬한 글을 늘린 아래 끝까지 온전히 그린다 (한컴 2024). 조각 아래에서 자르면 마지막 줄이 잘리고 다음
    // 조각에도 없다. 칸 4000 에 줄 셋(높이 1000), 늘린 높이 7000: 줄은 2000~5000 에 놓이고 조각 아래(4000)를 넘는다.
    // A cell ending at the bottom of a filled part draws its aligned text whole, down to the filled end.
    model::TableControl t;
    t.rows = 2;
    t.cols = 1;
    t.pageBreak = 2;
    t.placement.width = 10000;
    t.placement.height = 8000;
    for (int32_t r = 0; r < 2; r++) {
        model::TableCell c;
        c.row = r; c.width = 10000; c.height = 4000; c.listIndex = r; c.vertAlign = 1;
        for (int32_t& v : c.padding) v = 0;
        t.cells.push_back(c);
    }
    std::vector<model::Paragraph> list;
    for (int32_t i = 0; i < 3; i++) {
        model::Paragraph p;
        p.text = u"x";
        model::LineSeg seg;
        seg.vertPos = i * 1000;
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 9000;
        p.lineSegs.push_back(seg);
        list.push_back(p);
    }
    t.lists.push_back(list);
    t.lists.push_back({});
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    render::Device::GlyphAudit& a = render::Device::audit();
    a.enabled = true;
    a.boxes.clear();
    raster::Bitmap bmp(200, 200, raster::Bitmap::argb(255, 255, 255, 255));
    render::Device dev(bmp, fonts.glyphCache(), 72);
    render::TableRenderer::drawSlice(ctx, dev, t, 0, 0, 0, 4000, 3000);
    a.enabled = false;
    int32_t n = 0;
    for (const auto& b : a.boxes) n += b.clipped ? 0 : 1;
    a.boxes.clear();
    check(n == 3, "a cell ending at a filled part's bottom keeps all its lines");
}

void testNegativeHeightCellKeepsRow() {
    // [한글] 높이를 저장한 칸이 있는 행이면, 높이가 음수로 저장된 같은 행의 칸도 내용 높이만큼 행 높이로 친다. 그렇지
    // 않으면 여러 행에 걸친 칸의 저장 높이에 맞추려 행을 다시 줄여 그 칸의 마지막 줄이 잘린다. 행 셋(1500), 첫 열은
    // 세 행에 걸친 칸(4500), 셋째 행 둘째 열 칸은 높이 -1500 에 줄 둘(내용 2300).
    // A one-row cell stored with a negative height still keeps its row tall enough for its text.
    model::TableControl t;
    t.rows = 3;
    t.cols = 3;
    t.placement.width = 9000;
    t.placement.height = 4500;
    auto addCell = [&](int32_t r, int32_t col, int32_t span, int32_t h, int32_t lines) {
        model::TableCell c;
        c.row = r; c.col = col; c.rowSpan = span; c.width = 3000; c.height = h;
        c.listIndex = static_cast<int32_t>(t.lists.size());
        for (int32_t& v : c.padding) v = 0;
        t.cells.push_back(c);
        model::Paragraph p;
        p.text = lines == 2 ? u"xy" : u"x";
        for (int32_t i = 0; i < lines; i++) {
            model::LineSeg seg;
            seg.textStart = i;
            seg.vertPos = i * 1300;
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.lineSpacing = 300;
            seg.segmentWidth = 3000;
            p.lineSegs.push_back(seg);
        }
        t.lists.push_back({p});
    };
    addCell(0, 0, 3, 4500, 1);
    for (int32_t r = 0; r < 3; r++) {
        addCell(r, 1, 1, r == 2 ? -1500 : 1500, r == 2 ? 2 : 1);
        addCell(r, 2, 1, 1500, 1);
    }
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    const render::TableGeometry& g = render::TableRenderer::geometry(ctx, t);
    check(g.rowY.size() == 4 && g.rowY[3] - g.rowY[2] >= 2300 - 0.5, "a negative-height cell keeps its row tall enough");
}

void testIndentWiderThanCellIsDropped() {
    // [한글] 내어쓰기가 줄 너비 이상이면(좁은 칸의 "9 / 월") 둘째 줄을 들이지 않는다. 들이면 줄이 칸 밖으로 나가
    // 잘려 보이지 않는다. 칸 2000, 내어쓰기 3000, 저장된 줄 둘.
    // An indent as wide as the line is not applied, or the line sits outside the cell.
    model::TableControl t;
    t.rows = 1;
    t.cols = 1;
    t.placement.width = 2000;
    t.placement.height = 3000;
    model::TableCell c;
    c.width = 2000; c.height = 3000; c.listIndex = 0;
    for (int32_t& v : c.padding) v = 0;
    t.cells.push_back(c);
    model::Paragraph p;
    p.text = u"xy";
    p.paraShapeId = 0;
    for (int32_t i = 0; i < 2; i++) {
        model::LineSeg seg;
        seg.textStart = i;
        seg.vertPos = i * 1300;
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.lineSpacing = 300;
        seg.segmentWidth = 2000;
        p.lineSegs.push_back(seg);
    }
    t.lists.push_back({p});
    model::Document doc;
    model::ParaShape ps;
    ps.indent = -3000;
    doc.docInfo.paraShapes.push_back(ps);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    render::Device::GlyphAudit& a = render::Device::audit();
    a.enabled = true;
    a.boxes.clear();
    raster::Bitmap bmp(200, 200, raster::Bitmap::argb(255, 255, 255, 255));
    render::Device dev(bmp, fonts.glyphCache(), 72);
    render::TableRenderer::draw(ctx, dev, t, 0, 0);
    a.enabled = false;
    int32_t n = 0;
    for (const auto& b : a.boxes) n += b.clipped ? 0 : 1;
    a.boxes.clear();
    check(n == 2, "a line indented past the cell width is drawn inside the cell");
}

void testCharTableRowsFillTableHeight() {
    // [한글] 글자처럼 취급한 여러 행 표의 저장 높이(6000)가 칸 높이로 정한 행 합보다 크면 행들을 같은 비율로
    // 늘려 표 높이에 맞춘다. 칸 높이 282, 줄 1000, 여백 141: 행마다 1282 -> 2000.
    // A multi-row character table taller than its rows: the rows grow in proportion.
    model::TableControl t;
    t.rows = 3;
    t.cols = 1;
    t.placement.attr = 1;  // 글자처럼 취급
    t.placement.width = 10000;
    t.placement.height = 6000;
    for (int32_t r = 0; r < 3; r++) {
        model::TableCell c;
        c.row = r; c.width = 10000; c.height = 282; c.listIndex = r;
        for (int32_t& v : c.padding) v = 141;
        t.cells.push_back(c);
        model::Paragraph p;
        p.text = u"x";
        model::LineSeg seg;
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.lineSpacing = 600;
        seg.segmentWidth = 9000;
        p.lineSegs.push_back(seg);
        t.lists.push_back({p});
    }
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    const render::TableGeometry& g = render::TableRenderer::geometry(ctx, t);
    check(g.rowY.size() == 4 && std::fabs(g.rowY[1] - 2000) < 1 && std::fabs(g.rowY[3] - 6000) < 1,
          "rows of a character table grow to its stored height");
}

void testRowWithNothingDrawnMovesWhole() {
    // [한글] 행 안에서 자를 때 그 행에서 시작하는 칸의 첫 줄이 하나도 자르는 위치 위에 들어가지 않으면 행 위
    // 경계에서 자른다 (줄 윗부분만 앞 조각 끝에 찍히지 않게). 행 0: 0~2000, 행 1: 2000~12000 (칸 둘, 줄 1000이
    // 2200, 3800 ... 에서 시작). 2900 까지 들어가면 첫 줄(2200~3200)이 안 들어가므로 2000 에서 자른다.
    // A row none of whose cells has its first line above the cut moves whole to the next part.
    model::TableControl t;
    t.rows = 2;
    t.cols = 2;
    t.pageBreak = 2;
    t.placement.width = 10000;
    t.placement.height = 12000;
    for (int32_t r = 0; r < 2; r++) {
        for (int32_t col = 0; col < 2; col++) {
            model::TableCell c;
            c.row = r; c.col = col; c.width = 5000; c.height = r == 0 ? 2000 : 10000;
            c.listIndex = static_cast<int32_t>(t.lists.size());
            for (int32_t& v : c.padding) v = 0;
            t.cells.push_back(c);
            std::vector<model::Paragraph> list;
            int32_t lines = r == 0 ? 1 : 3 - col;
            for (int32_t i = 0; i < lines; i++) {
                model::Paragraph p;
                p.text = u"x";
                model::LineSeg seg;
                seg.vertPos = r == 0 ? 0 : 200 + i * 1600;
                seg.lineHeight = 1000;
                seg.textHeight = 1000;
                seg.lineSpacing = 600;
                seg.segmentWidth = 4000;
                p.lineSegs.push_back(seg);
                list.push_back(p);
            }
            t.lists.push_back(list);
        }
    }
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    check(std::fabs(render::TableRenderer::cut(ctx, t, 0, 2900, 0) - 2000) < 0.5,
          "a row with no first line above the cut moves whole");
    check(render::TableRenderer::cut(ctx, t, 0, 3500, 0) > 2000.5, "a row whose first line fits is still split");
}

void testCarriedLinesFitTheirRow() {
    // [한글] 다음 조각 맨 위로 내려 그릴 줄부터 칸 내용 끝까지가 남은 행에 들어가지 않으면, 다음 조각을 그만큼 위에서
    // 시작한다 (한컴 2024는 그 줄들을 모두 그린다). 행 5000, 줄 1000·간격 300 (0, 1300, 2600, 3900): 앞 조각이
    // 2250 에서 끝나면 1300 줄을 950 내려 그려 마지막 줄이 5850 까지 내려가 잘린다. 1400 에서 시작하면 들어간다.
    // The next part starts higher when the lines moved down to its top would not fit in their row.
    model::TableControl t;
    t.rows = 2;
    t.cols = 1;
    t.pageBreak = 2;
    t.placement.width = 10000;
    t.placement.height = 7000;
    for (int32_t r = 0; r < 2; r++) {
        model::TableCell c;
        c.row = r; c.width = 10000; c.height = r == 0 ? 5000 : 2000; c.listIndex = r;
        for (int32_t& v : c.padding) v = 0;
        t.cells.push_back(c);
    }
    std::vector<model::Paragraph> list;
    for (int32_t i = 0; i < 4; i++) {
        model::Paragraph p;
        p.text = u"x";
        model::LineSeg seg;
        seg.vertPos = i * 1300;
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.lineSpacing = 300;
        seg.segmentWidth = 9000;
        p.lineSegs.push_back(seg);
        list.push_back(p);
    }
    t.lists.push_back(list);
    t.lists.push_back({});
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    double top = render::TableRenderer::carryFitTop(ctx, t, 2250, 2250, {});
    check(std::fabs(top - 1400) < 0.5, "the next part starts where the moved-down lines fit their row");
    auto drawn = [&](double from) {
        render::Device::GlyphAudit& a = render::Device::audit();
        a.enabled = true;
        a.boxes.clear();
        raster::Bitmap bmp(200, 200, raster::Bitmap::argb(255, 255, 255, 255));
        render::Device dev(bmp, fonts.glyphCache(), 72);
        render::TableRenderer::drawSlice(ctx, dev, t, 0, 0, from, 7000);
        a.enabled = false;
        int32_t n = 0;
        for (const auto& b : a.boxes) n += (b.clipped || b.cut) ? 0 : 1;
        a.boxes.clear();
        return n;
    };
    check(drawn(top) == 3 && drawn(2250) == 2, "all lines left for the next part are drawn");
}

void testSplitCellCentresFromContentTop() {
    // [한글] 나뉜 가운데 정렬 칸의 첫 줄이 이 조각에 있으면, 가운데로 놓을 내용은 첫 줄 앞 간격(vertPos)부터
    // 잡는다 (나뉘지 않은 칸과 같이). 줄 1000~3600 이면 내용 0~3600 을 0~5000 가운데에 두어 700 내려간다.
    // A split centred cell holding its first line centres its content from the content top.
    model::TableControl t;
    t.rows = 1;
    t.cols = 1;
    t.pageBreak = 2;
    t.placement.width = 10000;
    t.placement.height = 10000;
    model::TableCell c;
    c.width = 10000; c.height = 10000; c.listIndex = 0; c.vertAlign = 1;
    for (int32_t& v : c.padding) v = 0;
    t.cells.push_back(c);
    std::vector<model::Paragraph> list;
    for (int32_t i = 0; i < 2; i++) {
        model::Paragraph p;
        p.text = u"x";
        model::LineSeg seg;
        seg.vertPos = 1000 + i * 1600;
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 9000;
        p.lineSegs.push_back(seg);
        list.push_back(p);
    }
    t.lists.push_back(list);
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    render::Device::GlyphAudit& a = render::Device::audit();
    a.enabled = true;
    a.boxes.clear();
    raster::Bitmap bmp(200, 200, raster::Bitmap::argb(255, 255, 255, 255));
    render::Device dev(bmp, fonts.glyphCache(), 72);
    // 첫 줄 위는 1000 + 700 = 1700 (17px). 첫 줄 위로 잡으면 1000 + 200 = 1200 (12px).
    render::TableRenderer::drawSlice(ctx, dev, t, 0, 0, 0, 5000);
    a.enabled = false;
    double top = 1e9;
    int32_t drawn = 0;
    for (const auto& b : a.boxes) {
        if (b.clipped) continue;
        drawn++;
        top = std::min(top, static_cast<double>(b.y0));
    }
    a.boxes.clear();
    check(drawn == 2 && top >= 16.5, "a split centred cell centres its content from the content top, leading space included");
}

void testContinuedTitledPartLeavesTopMargin() {
    // [한글] 칸 단위로 나뉘는 표(pageBreak 2)가 제목 행을 반복하며 새 쪽에서 이어지면, 그 조각은 본문 위에서
    // 위 바깥 여백(141)만큼 내려 놓인다 (한컴 2024). 행 경계에서 자를 때는 아래 바깥 여백만 남긴다.
    // A continued part repeating title rows starts the top outer margin below the body top.
    model::Document doc;
    doc.sections.resize(1);
    auto t = std::make_shared<model::TableControl>();
    t->rows = 301;
    t->cols = 1;
    t->pageBreak = 2;
    t->repeatHeader = true;
    t->placement.attr = (2LL << 3) | (1LL << 21);  // 문단 기준, 위아래 배치
    t->placement.width = 10000;
    t->placement.height = 1000 + 300 * 500;
    for (int i = 0; i < 4; i++) t->placement.outerMargin[i] = 141;
    for (int32_t r = 0; r < 301; r++) {
        model::TableCell cell;
        cell.row = r; cell.width = 10000; cell.height = r == 0 ? 1000 : 500;
        cell.header = r == 0;
        t->cells.push_back(cell);
    }
    model::Paragraph host;
    host.text = std::u16string(1, model::OBJECT_CHAR);
    host.controls.push_back(t);
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.segmentWidth = 10000;
    host.lineSegs.push_back(seg);
    doc.sections[0].paragraphs = {host};
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    bool ok = pages.size() >= 3 && !pages[1].blocks.empty();
    if (ok) {
        const layout::PageLayout::Block& b = pages[1].blocks.front();
        ok = b.sliceTop > 0 && std::fabs(b.y - pages[1].bodyY - 141) < 1;
    }
    check(ok, "a continued part with title rows starts the top outer margin below the body top");
}

void testPartStoredTableKeepsSpanHeight() {
    // [한글] 쪽을 넘어가는 표는 첫 쪽 조각 높이만 표 높이로 저장한다. 그 아래에서 여러 행에 걸친 칸의 저장
    // 높이가 걸친 행 높이 합보다 크면, 첫 조각 경계가 그대로인 한 한컴 2024처럼 아래 행을 늘려 그 높이를
    // 지킨다. 전에는 표 저장 높이가 행 높이 합보다 작으면 걸친 칸 높이를 무시했다.
    // A table storing only its first part's height still gives spanning cells below it their stored height.
    model::Document doc;
    model::TableControl t;
    t.rows = 3;
    t.cols = 2;
    t.pageBreak = 2;
    t.placement.width = 10000;
    t.placement.height = 1000;  // 첫 조각(0행)의 높이만 저장
    auto add = [&t](int32_t col, int32_t row, int32_t rowSpan, int32_t height) {
        model::TableCell c;
        c.col = col; c.row = row; c.rowSpan = rowSpan; c.width = 5000; c.height = height; c.listIndex = -1;
        t.cells.push_back(c);
    };
    add(0, 0, 1, 1000);
    add(1, 0, 1, 1000);
    add(0, 1, 2, 2500);  // 1~2행에 걸친 칸: 한 행짜리 칸 합(2000)보다 큼
    add(1, 1, 1, 1000);
    add(1, 2, 1, 1000);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    const render::TableGeometry& g = render::TableRenderer::geometry(ctx, t);
    bool ok = g.rowY.size() == 4 && std::fabs(g.rowY[1] - 1000) < 1 && std::fabs(g.rowY[3] - 3500) < 1;
    check(ok, "a table storing only its first part keeps the stored height of a spanning cell below it");
}

void testCellGrowsForNestedTableInSplitTable() {
    // [한글] 쪽을 넘는 셀 나눔 표는 첫 조각의 높이만 저장한다. 한 줄 높이로 저장된 칸 속에 위아래 배치 표가 있으면 한컴
    // 2024처럼 행을 그 표에 맞춰 키운다. 전에는 표가 한 줄 높이로 눌려 다음 행의 글과 겹쳤다.
    // A row stored one line tall grows to hold the table in its cell when the outer table crosses pages.
    model::Document doc;
    model::TableControl t;
    t.rows = 2;
    t.cols = 1;
    t.pageBreak = 2;
    t.placement.width = 20000;
    t.placement.height = 30000;  // 첫 조각의 높이
    auto inner = std::make_shared<model::TableControl>();
    inner->rows = 1;
    inner->cols = 1;
    inner->placement.width = 15000;
    inner->placement.height = 17000;
    inner->placement.attr = (2LL << 3) | (1LL << 21) | (1LL << 13);  // 문단 기준, 위아래 배치
    model::TableCell held;
    held.width = 15000;
    held.height = 17000;
    held.listIndex = -1;
    inner->cells.push_back(held);
    model::Paragraph para;
    para.text = std::u16string(1, model::OBJECT_CHAR);
    model::LineSeg seg;  // 칸 속 표 문단은 한 줄 높이로 저장돼 있다
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.baselineGap = 850;
    seg.segmentWidth = 19000;
    para.lineSegs.push_back(seg);
    para.controls.push_back(inner);
    t.lists.push_back({para});
    for (int32_t r = 0; r < 2; r++) {
        model::TableCell c;
        c.row = r;
        c.width = 20000;
        c.height = r == 0 ? 1383 : 60000;
        c.listIndex = r == 0 ? 0 : -1;
        t.cells.push_back(c);
    }
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    ctx.bodyHeight = 45000;
    const render::TableGeometry& g = render::TableRenderer::geometry(ctx, t);
    const bool ok = g.rowY.size() == 3 && g.rowY[1] >= 17000 && std::fabs(g.rowY[2] - g.rowY[1] - 60000) < 1;
    check(ok, "a row of a table crossing pages grows to hold the table in its cell");
}

void testPulledPartEndBesideSpanningCell() {
    // [한글] 왼쪽 칸이 여러 행에 걸쳐 있어도, 그 칸의 줄이 늘리는 끝 아래까지 내려오지 않으면 빈 자리에서 끊긴 조각은
    // 늘리는 끝에서 끝난다 (한컴 2024). 전에는 여러 행에 걸친 칸이 걸리면 늘 그대로 두었다.
    // A spanning cell beside the cut does not keep the part end when its lines stay above the filled end.
    model::Document doc;
    model::TableControl t;
    t.rows = 2;
    t.cols = 2;
    t.pageBreak = 2;
    t.placement.width = 10000;
    t.placement.height = 10000;
    auto line = [](int32_t v) {
        model::Paragraph p;
        p.text = u"x";
        model::LineSeg seg;
        seg.vertPos = v;
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.lineSpacing = 300;
        seg.segmentWidth = 4000;
        p.lineSegs.push_back(seg);
        return p;
    };
    model::TableCell span;
    span.col = 0; span.row = 0; span.rowSpan = 2; span.width = 5000; span.height = 10000; span.listIndex = 0;
    for (int32_t& v : span.padding) v = 0;
    t.cells.push_back(span);
    t.lists.push_back({line(0)});  // 왼쪽 칸: 맨 위 한 줄 (0~1000)
    for (int32_t r = 0; r < 2; r++) {
        model::TableCell c;
        c.col = 1; c.row = r; c.width = 5000; c.height = 5000; c.listIndex = r + 1;
        for (int32_t& v : c.padding) v = 0;
        t.cells.push_back(c);
        t.lists.push_back({line(0)});  // 오른쪽 칸: 행 맨 위 한 줄
    }
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    // 둘째 행(5000~10000) 안 빈 자리 8000 에서 끊김, 늘리는 끝 7800: 그리는 줄은 6000 에서 끝나므로 7800 으로 올린다.
    check(std::fabs(render::TableRenderer::pulledPartEnd(ctx, t, 0, 8000, 7800) - 7800) < 1,
          "a part cut in empty space beside a spanning cell ends at the filled end");
}

void testPartCutNearPageEndEndsAtFilledEnd() {
    // [한글] 행 안에서 쪽 끝 바로 위(늘려 그리는 끝 아래)에서 끊긴 조각은, 이 조각에 그리는 줄이 모두 늘리는 끝
    // 위에서 끝나면 늘리는 끝에서 끝나고 다음 조각도 거기서 시작한다 (한컴 2024).
    // A part cut inside a row below the filled end ends at the filled end when no drawn line
    // reaches below it.
    model::Document doc;
    model::TableControl t;
    t.rows = 1;
    t.cols = 1;
    t.pageBreak = 2;
    t.placement.width = 10000;
    t.placement.height = 20000;
    model::TableCell c;
    c.width = 10000; c.height = 20000; c.listIndex = 0;
    for (int32_t& v : c.padding) v = 0;
    t.cells.push_back(c);
    std::vector<model::Paragraph> list;
    for (int32_t i = 0; i < 10; i++) {
        model::Paragraph p;
        p.text = u"x";
        model::LineSeg seg;
        seg.vertPos = i * 1300;  // 줄 0~1000, 1300~2300, 2600~3600, 3900~4900, ...
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.lineSpacing = 300;
        seg.segmentWidth = 9000;
        p.lineSegs.push_back(seg);
        list.push_back(p);
    }
    t.lists.push_back(list);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    // 3900 에서 끊김(넷째 줄이 넘어감), 늘리는 끝 3800: 그리는 줄은 3600 에서 끝나므로 3800 으로 올린다.
    check(std::fabs(render::TableRenderer::pulledPartEnd(ctx, t, 0, 3900, 3800) - 3800) < 1,
          "a part cut below the filled end ends at the filled end");
    // 늘리는 끝 3500: 셋째 줄(2600~3600)이 그 아래까지 내려오므로 그대로.
    check(std::fabs(render::TableRenderer::pulledPartEnd(ctx, t, 0, 3900, 3500) - 3900) < 1,
          "a part whose drawn line reaches below the filled end keeps its end");
    // 늘리는 끝이 자르는 위치 아래면 그대로.
    check(std::fabs(render::TableRenderer::pulledPartEnd(ctx, t, 0, 3900, 4000) - 3900) < 1,
          "a part cut above the filled end keeps its end");

    // [한글] 쪽 나누기에서: 둘째 쪽(이어지는 조각) 본문 끝 17 위에서 시작하는 줄이 넘어가면, 그 조각은 본문
    // 아래에서 100 위에서 끝나고 셋째 쪽 조각이 거기서 시작한다.
    model::Document doc2;
    doc2.sections.resize(1);
    font::FontManager fonts2;
    auto table = std::make_shared<model::TableControl>();
    table->rows = 1;
    table->cols = 2;  // 칸이 하나뿐인 표는 규칙이 달라 빈 칸을 하나 더 둔다
    table->pageBreak = 2;
    table->placement.attr = (2LL << 3) | (1LL << 21);  // 문단 기준, 위아래 배치
    table->placement.width = 40000;
    table->placement.height = 180000;
    model::TableCell cell;
    cell.width = 20000;
    cell.height = table->placement.height;
    cell.listIndex = 0;
    for (int32_t& v : cell.padding) v = 0;
    table->cells.push_back(cell);
    model::TableCell blank = cell;
    blank.col = 1;
    blank.listIndex = 1;
    table->cells.push_back(blank);
    // 줄 위치: 줄 0 은 높이 1000 + first, 줄 50 은 높이 1000 + extra, 나머지는 1000, 줄 간격은 모두 300.
    auto fillLines = [&](int32_t first, int32_t extra) {
        std::vector<model::Paragraph> lines;
        int32_t v = 0;
        for (int32_t k = 0; v < table->placement.height - 4000; k++) {
            model::Paragraph p;
            p.text = u"x";
            model::LineSeg seg;
            seg.vertPos = v;
            seg.lineHeight = 1000 + (k == 0 ? first : 0) + (k == 50 ? extra : 0);
            seg.textHeight = 1000;
            seg.lineSpacing = 300;
            seg.segmentWidth = 39000;
            p.lineSegs.push_back(seg);
            lines.push_back(p);
            v += seg.lineHeight + seg.lineSpacing;
        }
        table->lists = {lines, {model::Paragraph()}};
    };
    model::LineSeg hostSeg;
    hostSeg.lineHeight = 1000;
    hostSeg.textHeight = 1000;
    hostSeg.segmentWidth = 42520;
    model::Paragraph host;
    host.text = std::u16string(1, model::OBJECT_CHAR);
    host.controls.push_back(table);
    host.lineSegs.push_back(hostSeg);
    doc2.sections[0].paragraphs = {host};
    struct Parts { double top2 = -1, end2 = -1, top3 = -1, body = 0; };
    auto run = [&]() {
        render::RenderContext ctx2(doc2, fonts2);
        layout::Paginator pager(ctx2);
        std::vector<layout::PageLayout> pages = pager.paginate();
        Parts r;
        if (pages.size() < 3) return r;
        r.body = pages[1].bodyHeight;
        for (const auto& blk : pages[1].blocks) {
            if (blk.control == table.get()) { r.top2 = blk.sliceTop; r.end2 = blk.sliceBottom; }
        }
        for (const auto& blk : pages[2].blocks) {
            if (blk.control == table.get()) r.top3 = blk.sliceTop;
        }
        return r;
    };
    // 첫 쪽 한계는 줄 사이 간격에 오게 하고(첫 쪽 조각은 늘린 끝에서 끝남), 줄 50 의 높이로 뒤 줄들을 옮겨
    // 둘째 쪽 한계(top2 + 본문 높이)보다 17 위에서 시작하는 줄을 둔다.
    fillLines(747, 0);
    Parts probe = run();
    double limit2 = probe.top2 + probe.body;
    double top51 = 747 + 51 * 1300.0;  // extra 가 0 일 때 줄 51 의 위
    fillLines(747, static_cast<int32_t>(limit2 - 17 - top51) % 1300);
    Parts r = run();
    check(std::fabs(r.top2 - probe.top2) < 1 && std::fabs(r.end2 - (limit2 - 100)) < 1,
          "a continued part cut just above the page end ends 1 pt above the body bottom");
    check(std::fabs(r.top3 - r.end2) < 1, "the next part starts where the pulled part ends");
    // [한글] 둘째 쪽 한계보다 20 위에서 끝나는 줄(늘리는 끝 아래까지 내려옴)은 다음 쪽으로 넘어간다: 조각은 그 줄
    // 위(한계 - 1020)에서 끝난다.
    fillLines(747, static_cast<int32_t>(limit2 - 1020 - top51) % 1300);
    Parts moved = run();
    check(std::fabs(moved.top2 - probe.top2) < 1 && std::fabs(moved.end2 - (limit2 - 1020)) < 1,
          "a line ending within 1 pt of the page end moves on to the next page");
}

void testNearEndRecutUsesFilledEnd() {
    // [한글] 넘어가는 줄 때문에 자르는 위치(end)가 쪽 한계보다 위에 있을 때도, 다른 칸에서 늘리는 끝 아래까지
    // 내려오는 줄은 늘리는 끝(본문 아래 100 위)을 한계로 다시 잘라 다음 쪽으로 넘긴다 (자르는 위치 기준으로 다시
    // 자르면 그 줄이 그대로 남는다).
    // The recut uses the filled end as its limit, not a limit measured from the moved cut.
    model::Document doc;
    doc.sections.resize(1);
    font::FontManager fonts;
    auto table = std::make_shared<model::TableControl>();
    table->rows = 1;
    table->cols = 2;
    table->pageBreak = 2;
    table->placement.attr = (2LL << 3) | (1LL << 21);  // 문단 기준, 위아래 배치
    table->placement.width = 40000;
    table->placement.height = 180000;
    for (int32_t col = 0; col < 2; col++) {
        model::TableCell cell;
        cell.col = col;
        cell.width = 20000;
        cell.height = table->placement.height;
        cell.listIndex = col;
        for (int32_t& v : cell.padding) v = 0;
        table->cells.push_back(cell);
    }
    // 줄 0 은 높이 1000 + 747, 줄 50 은 높이 1000 + extra[col], 나머지 1000, 줄 간격 300.
    auto fill = [&](int32_t extra0, int32_t extra1) {
        table->lists.clear();
        for (int32_t col = 0; col < 2; col++) {
            std::vector<model::Paragraph> lines;
            int32_t v = 0;
            for (int32_t k = 0; v < table->placement.height - 4000; k++) {
                model::Paragraph p;
                p.text = u"x";
                model::LineSeg seg;
                seg.vertPos = v;
                seg.lineHeight = 1000 + (k == 0 ? 747 : 0) + (k == 50 ? (col == 0 ? extra0 : extra1) : 0);
                seg.textHeight = 1000;
                seg.lineSpacing = 300;
                seg.segmentWidth = 19000;
                p.lineSegs.push_back(seg);
                lines.push_back(p);
                v += seg.lineHeight + seg.lineSpacing;
            }
            table->lists.push_back(lines);
            // [한글] 칸 높이는 내용 높이로 둔다 (쪽에 나뉘어 저장된 흔적이 없는 행은 저장 높이를 지키므로,
            // 내용으로 정해진 행을 만들려면 저장 높이가 내용보다 크지 않아야 한다).
            table->cells[static_cast<size_t>(col)].height = v - 300;
        }
    };
    model::LineSeg hostSeg;
    hostSeg.lineHeight = 1000;
    hostSeg.textHeight = 1000;
    hostSeg.segmentWidth = 42520;
    model::Paragraph host;
    host.text = std::u16string(1, model::OBJECT_CHAR);
    host.controls.push_back(table);
    host.lineSegs.push_back(hostSeg);
    doc.sections[0].paragraphs = {host};
    auto run = [&](double& top2, double& end2, double& body) {
        render::RenderContext ctx(doc, fonts);
        layout::Paginator pager(ctx);
        std::vector<layout::PageLayout> pages = pager.paginate();
        top2 = end2 = -1;
        body = 0;
        if (pages.size() < 3) return;
        body = pages[1].bodyHeight;
        for (const auto& blk : pages[1].blocks) {
            if (blk.control == table.get()) { top2 = blk.sliceTop; end2 = blk.sliceBottom; }
        }
    };
    fill(0, 0);
    double top2 = 0, end2 = 0, body = 0;
    run(top2, end2, body);
    const double limit2 = top2 + body;
    const double top51 = 747 + 51 * 1300.0;
    // 0번 칸: 한계 50 위에서 시작하는 줄이 넘어간다 (자르는 위치 = 한계 - 50).
    // 1번 칸: 한계 60 위에서 끝나는 줄 (늘리는 끝 아래까지 내려옴) → 다음 쪽으로 넘어가 조각은 그 줄 위에서 끝난다.
    fill(static_cast<int32_t>(limit2 - 50 - top51) % 1300, static_cast<int32_t>(limit2 - 1060 - top51) % 1300);
    double t2 = 0, e2 = 0, b2 = 0;
    run(t2, e2, b2);
    check(std::fabs(t2 - top2) < 1 && e2 < limit2 - 1000, "a recut near the page end uses the filled end as its limit");
}

void testContinuedRowKeepsFirstLineAtPageEnd() {
    // [한글] 이어지는 조각에서 쪽 끝에 새로 시작하는 행의 칸 첫 줄은 줄 간격이 한계를 넘어도 이 쪽에 둔다
    // (줄 아래 끝만 본다). 둘째 줄부터의 마지막 줄은 전처럼 줄 간격까지 들어가야 한다.
    // A row starting at the end of a continuation part keeps its first line when only its
    // spacing overflows.
    model::Document doc;
    model::TableControl t;
    t.rows = 2;
    t.cols = 1;
    t.pageBreak = 2;
    t.placement.width = 10000;
    t.placement.height = 10000;
    std::vector<model::Paragraph> lists[2];
    for (int32_t r = 0; r < 2; r++) {
        model::TableCell c;
        c.row = r;
        c.width = 10000; c.height = 5000; c.listIndex = r;
        for (int32_t& v : c.padding) v = 0;
        t.cells.push_back(c);
        model::Paragraph p;
        p.text = u"x";
        model::LineSeg seg;
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.lineSpacing = 300;
        seg.segmentWidth = 9000;
        p.lineSegs.push_back(seg);
        t.lists.push_back({p});
    }
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    // 둘째 행(5000~)의 한 줄 5000~6000, 한계 6100: 줄 간격(300)은 넘치지만 첫 줄이므로 남는다.
    check(render::TableRenderer::cut(ctx, t, 100, 6100, 70000) > 6000, "a row starting at the page end keeps its first line");
    // 둘째 행에 줄을 하나 더 두면(마지막 줄 6300~7300), 이 조각에서 시작한 행이면 줄 간격(300)이 한계 7400 을 넘쳐도 남고
    // (n029 220쪽), 앞 쪽에서 이어진 행(5100 에서 시작한 조각)이면 다음 쪽으로 넘어간다.
    model::Paragraph second = t.lists[1][0];
    second.lineSegs[0].vertPos = 1300;
    t.lists[1].push_back(second);
    render::RenderContext ctx2(doc, fonts);
    check(render::TableRenderer::cut(ctx2, t, 100, 7300, 70000) >= 7300, "the last line of a row starting in this part stays without its spacing");
    check(render::TableRenderer::cut(ctx2, t, 5100, 2300, 70000) < 6400, "a later last line still needs its spacing in a continuation part");
}

void testCenteredRowKeepsEmptyRest() {
    // [한글] 조각이 끝난 행에 남은 줄이 없을 때, 가운데 정렬 칸만 걸친 행은 남은 빈 높이가 줄 하나와 줄 간격(1300)
    // 보다 크면 다음 조각이 자르는 위치에서 시작한다 (빈 자리를 다음 쪽에 그린다). 작으면 행 아래 경계에서 시작하고,
    // 위쪽 정렬 칸은 전처럼 건너뛴다.
    // The empty rest of a row of centred cells taller than a line stays for the next part.
    model::Document doc;
    auto makeTable = [](int32_t vertAlign, bool rowBelow) {
        model::TableControl t;
        t.rows = 1;
        t.cols = 1;
        t.pageBreak = 2;
        t.placement.width = 10000;
        t.placement.height = 20000;
        model::TableCell c;
        c.width = 10000; c.height = 20000; c.listIndex = 0;
        c.vertAlign = vertAlign;
        for (int32_t& v : c.padding) v = 0;
        t.cells.push_back(c);
        std::vector<model::Paragraph> list;
        for (int32_t i = 0; i < 3; i++) {
            model::Paragraph p;
            p.text = u"x";
            model::LineSeg seg;
            seg.vertPos = i * 1300;
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.lineSpacing = 300;
            seg.segmentWidth = 9000;
            p.lineSegs.push_back(seg);
            list.push_back(p);
        }
        t.lists.push_back(list);
        if (rowBelow) {
            t.rows = 2;
            t.placement.height = 25000;
            c.row = 1;
            c.height = 5000;
            c.listIndex = 1;
            t.cells.push_back(c);
            t.lists.push_back(std::vector<model::Paragraph>(1, list[0]));
        }
        return t;
    };
    font::FontManager fonts;
    model::TableControl centred = makeTable(1, true);
    render::RenderContext ctx(doc, fonts);
    check(std::fabs(render::TableRenderer::nextPartTop(ctx, centred, 18000) - 18000) < 1,
          "the empty rest of a centred row taller than a line stays for the next part");
    check(std::fabs(render::TableRenderer::nextPartTop(ctx, centred, 19000) - 20000) < 1,
          "the empty rest of a centred row shorter than a line is skipped");
    model::TableControl top = makeTable(0, true);
    render::RenderContext ctx2(doc, fonts);
    check(std::fabs(render::TableRenderer::nextPartTop(ctx2, top, 18000) - 20000) < 1,
          "the empty rest of a top-aligned row is skipped");
    model::TableControl last = makeTable(1, false);
    render::RenderContext ctx3(doc, fonts);
    check(std::fabs(render::TableRenderer::nextPartTop(ctx3, last, 18000) - 20000) < 1,
          "the empty rest of the last row does not start a part of its own");
}

void testFilledPartTopUsesRowSlack() {
    // [한글] 쪽 끝까지 늘려 그린 조각 다음 조각은 늘린 끝에서 시작하되, 넘어가는 줄 아래 끝보다 위,
    // 그리고 행의 저장 높이 가운데 내용 아래 남는 자리만큼만 내려간다.
    // The part after a filled part starts at the filled end, above the line still to draw and
    // within the row's spare height.
    model::Document doc;
    model::TableControl t;
    t.rows = 1;
    t.cols = 1;
    t.pageBreak = 2;
    t.placement.width = 10000;
    t.placement.height = 20000;
    model::TableCell c;
    c.width = 10000; c.height = 20000; c.listIndex = 0;
    for (int32_t& v : c.padding) v = 0;
    t.cells.push_back(c);
    std::vector<model::Paragraph> list;
    for (int32_t i = 0; i < 5; i++) {
        model::Paragraph p;
        p.text = u"x";
        model::LineSeg seg;
        seg.vertPos = i * 1600;  // 줄 0~1000, 1600~2600, 3200~4200, ... 6400~7400
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.lineSpacing = 600;
        seg.segmentWidth = 9000;
        p.lineSegs.push_back(seg);
        list.push_back(p);
    }
    t.lists.push_back(list);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    // 3000 에서 끊고 5000 늘림: 셋째 줄(3200~4200)이 넘어가므로 4199 에서 시작.
    double a = render::TableRenderer::filledPartTop(ctx, t, 3000, 5000);
    check(std::fabs(a - 4199) < 1, "the part after a filled part starts above the line still to draw");
    // 늘린 양이 없으면 그대로.
    check(std::fabs(render::TableRenderer::filledPartTop(ctx, t, 3000, 0) - 3000) < 1, "an unfilled part leaves the next start");
    // 저장 높이 8000: 내용 아래(7400) 남는 자리 600 만큼만 → 3600.
    t.placement.height = 8000;
    t.cells[0].height = 8000;
    render::RenderContext ctx2(doc, fonts);
    double b = render::TableRenderer::filledPartTop(ctx2, t, 3000, 5000);
    check(std::fabs(b - 3600) < 1, "the part after a filled part moves down by no more than the row's spare height");
    // [한글] 3500 에서 끊긴 셋째 줄(3200~4200)은 다음 조각 맨 위로 내려 그려진다. 남은 행(시작 ~ 8000)에 그 줄부터
    // 내용 끝(7400)까지 4200 이 들어가야 하므로 시작은 3800 까지만 (남는 자리 기준 4100 이면 맨 아래 줄이 잘림).
    double c3 = render::TableRenderer::filledPartTop(ctx2, t, 3500, 5000);
    check(std::fabs(c3 - 3800) < 1, "the part after a filled part leaves room for the carried lines down to the content end");
}

void testFilledPartCarriesSkippedLine() {
    // [한글] 이어지는 조각을 쪽 끝까지 늘려 그렸으면 다음 조각은 늘린 끝에서 시작하고, 다 그리지 못한 줄은 다음 조각
    // 맨 위에 내려 그린다 (한컴 2024). 행 20000, 줄 1000·간격 600 (0, 1600, 3200, 4800, 6400): 3000 에서 끊고
    // 5000 늘리면 다음 조각은 8000 에서 시작하고 3200 줄부터 셋 줄이 그 맨 위에 그려진다. 첫 조각처럼 carry 를 넘기지
    // 않으면 전처럼 넘어가는 줄 아래 끝(4199) 위에서 시작한다.
    // A filled continuation part is followed by a part starting at the filled end; the line it did
    // not draw is carried to the top of the next part.
    model::Document doc;
    model::TableControl t;
    t.rows = 1;
    t.cols = 1;
    t.pageBreak = 2;
    t.placement.width = 10000;
    t.placement.height = 20000;
    model::TableCell c;
    c.width = 10000; c.height = 20000; c.listIndex = 0;
    for (int32_t& v : c.padding) v = 0;
    t.cells.push_back(c);
    std::vector<model::Paragraph> list;
    for (int32_t i = 0; i < 5; i++) {
        model::Paragraph p;
        p.text = u"x";
        model::LineSeg seg;
        seg.vertPos = i * 1600;
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.lineSpacing = 600;
        seg.segmentWidth = 9000;
        p.lineSegs.push_back(seg);
        list.push_back(p);
    }
    t.lists.push_back(list);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    std::vector<double> carry(1, -1.0);
    double top = render::TableRenderer::filledPartTop(ctx, t, 3000, 5000, &carry);
    check(std::fabs(top - 8000) < 1, "the part after a filled continuation part starts at the filled end");
    render::TableRenderer::carryCrossing(ctx, t, 3000, top, carry);
    check(std::fabs(carry[0] - 3200) < 0.5, "the line skipped by the filled start is carried");
    check(std::fabs(render::TableRenderer::filledPartTop(ctx, t, 3000, 5000) - 4199) < 1,
          "a first part without a carry list still starts above the line");
    render::Device::GlyphAudit& a = render::Device::audit();
    a.enabled = true;
    a.boxes.clear();
    raster::Bitmap bmp(200, 400, raster::Bitmap::argb(255, 255, 255, 255));
    render::Device dev(bmp, fonts.glyphCache(), 72);
    render::TableRenderer::drawSlice(ctx, dev, t, 0, 0, top, 20000, 0, &carry);
    a.enabled = false;
    int32_t n = 0;
    for (const auto& b : a.boxes) n += (b.clipped || b.cut) ? 0 : 1;
    a.boxes.clear();
    check(n == 3, "the carried line and the lines after it are drawn in the next part");
}

void testSplitRowFillsEachCell() {
    // [한글] 한 행 안에서 자를 때 칸마다 쪽 한계까지 줄을 채운다. 0번 칸(줄 간격 1300)의 걸친 줄 3900~4900
    // 때문에 자르는 위치가 위로 옮겨져도, 1번 칸(줄 간격 1600)의 3200~4200 줄은 한계(4500) 안이므로
    // 이 조각에 남고 조각은 4200 에서 끝난다 (전에는 걸친 줄만 보아 3600 에서 끝났다).
    // Cutting inside a row fills each cell up to the limit, not only the lines crossing the cut.
    model::Document doc;
    model::TableControl t;
    t.rows = 1;
    t.cols = 2;
    t.pageBreak = 2;
    t.placement.width = 10000;
    t.placement.height = 20000;
    for (int32_t col = 0; col < 2; col++) {
        model::TableCell c;
        c.col = col; c.width = 5000; c.height = 20000; c.listIndex = col;
        for (int32_t& v : c.padding) v = 0;
        t.cells.push_back(c);
        std::vector<model::Paragraph> list;
        for (int32_t i = 0; i < 8; i++) {
            model::Paragraph p;
            p.text = u"x";
            model::LineSeg seg;
            seg.vertPos = i * (col == 0 ? 1300 : 1600);
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.lineSpacing = col == 0 ? 300 : 600;
            seg.segmentWidth = 4000;
            p.lineSegs.push_back(seg);
            list.push_back(p);
        }
        t.lists.push_back(list);
    }
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    double at = render::TableRenderer::cut(ctx, t, 0, 4500, 70000);
    check(std::fabs(at - 4200) < 1, "a split row keeps each cell's lines that fit above the limit");
}

void testMultiColumnParagraphEndKeepsSpacing() {
    // [한글] 열이 둘 이상인 표의 이어지는 조각에서는 두 줄 이상인 문단의 끝 줄도 줄 간격까지 들어가야 이 쪽에 둔다.
    // 셋째 줄(3200~4200)은 둘째 문단(두 줄)의 끝 줄: 한계 4500 안이지만 줄 간격(600)까지 4800 이라 넘어가고
    // 3200 에서 자른다. 한 줄짜리 문단(목록처럼 한 줄씩 쓴 칸)의 줄과 한 칸짜리 표는 그 줄을 둔다.
    // In a continuation part of a table with several columns the last line of a paragraph of two or
    // more lines needs its spacing; one-line paragraphs and one-column tables keep it.
    model::Document doc;
    font::FontManager fonts;
    for (int32_t mode = 0; mode < 3; mode++) {
        const int32_t cols = mode == 0 ? 1 : 2;
        const bool twoLines = mode != 2;
        model::TableControl t;
        t.rows = 1;
        t.cols = cols;
        t.pageBreak = 2;
        t.placement.width = 10000;
        t.placement.height = 20000;
        for (int32_t col = 0; col < cols; col++) {
            model::TableCell c;
            c.col = col; c.width = 10000 / cols; c.height = 20000; c.listIndex = col;
            for (int32_t& v : c.padding) v = 0;
            t.cells.push_back(c);
            std::vector<model::Paragraph> list;
            int32_t line = 0;
            while (line < 9) {
                model::Paragraph p;
                p.text = u"x";
                // 첫 문단은 한 줄, 그 뒤는 두 줄씩 (twoLines) 또는 한 줄씩
                const int32_t n = (line == 0 || !twoLines) ? 1 : 2;
                for (int32_t j = 0; j < n; j++, line++) {
                    model::LineSeg seg;
                    seg.vertPos = line * 1600;
                    seg.textStart = j;
                    seg.lineHeight = 1000;
                    seg.textHeight = 1000;
                    seg.lineSpacing = 600;
                    seg.segmentWidth = 4000;
                    p.lineSegs.push_back(seg);
                }
                if (n == 2) p.text = u"xy";
                list.push_back(p);
            }
            t.lists.push_back(list);
        }
        render::RenderContext ctx(doc, fonts);
        double at = render::TableRenderer::cut(ctx, t, 100, 4400, 70000);
        if (mode == 1) check(at <= 3200 + 1, "a continued multi-column part moves the end of a paragraph of two lines whose spacing does not fit");
        else if (mode == 2) check(at >= 4200 - 1, "a continued multi-column part keeps a one-line paragraph inside the limit");
        else check(at >= 4200 - 1, "a continued one-column part keeps a paragraph end inside the cell");
    }
}

void testContinuedPartKeepsLastLineSpacing() {
    // [한글] 이어지는 조각에서는 칸의 마지막 줄 아래에 줄 간격까지 들어가야 그 줄을 이 쪽에 둔다.
    // 첫 조각은 전처럼 줄 아래 끝만 본다.
    // In a continuation part a cell's last line needs room for its line spacing too.
    model::Document doc;
    model::TableControl t;
    t.rows = 1;
    t.cols = 1;
    t.pageBreak = 2;
    t.placement.width = 10000;
    t.placement.height = 20000;
    model::TableCell c;
    c.width = 10000; c.height = 20000; c.listIndex = 0;
    for (int32_t& v : c.padding) v = 0;
    t.cells.push_back(c);
    std::vector<model::Paragraph> list;
    for (int32_t i = 0; i < 4; i++) {
        model::Paragraph p;
        p.text = u"x";
        model::LineSeg seg;
        seg.vertPos = i * 1600;  // 마지막 줄 4800~5800
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.lineSpacing = 600;
        seg.segmentWidth = 9000;
        p.lineSegs.push_back(seg);
        list.push_back(p);
    }
    t.lists.push_back(list);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    // 한계 6000: 마지막 줄 아래(5800)는 들어가지만 줄 간격(6400)은 넘친다.
    double cont = render::TableRenderer::cut(ctx, t, 100, 5900, 70000);
    check(cont <= 4800 + 1, "a continuation part moves a cell's last line whose spacing does not fit");
    double first = render::TableRenderer::cut(ctx, t, 0, 6000, 70000);
    check(first >= 5800 - 1, "a first part keeps a last line whose spacing does not fit");
}

void testOverflowingObjectOnLonePageStays() {
    // [한글] 쪽에 그 문단밖에 없을 때 쪽 아래로 넘치는 개체는, 세로 오프셋을 빼면 들어가면 다음 쪽으로 옮기지
    // 않고 문단 위에 붙여 둔다. 앞에 다른 글이 있으면 전처럼 다음 쪽으로 옮긴다.
    // On a page holding only its paragraph, an object that fits without its vertical offset stays.
    auto build = [](bool leadText) {
        model::Document doc;
        doc.sections.resize(1);
        auto pic = std::make_shared<model::PictureControl>();
        pic->placement.attr = (2LL << 3) | (1LL << 13) | (1LL << 21);  // 문단 기준, 쪽 안으로, 위아래 배치
        pic->placement.width = 8000;
        pic->placement.height = 50000;
        pic->placement.vertOffset = 20000;
        model::Paragraph host;
        host.text = std::u16string(1, model::OBJECT_CHAR);
        host.controls.push_back(pic);
        if (leadText) {
            model::Paragraph lead;
            lead.text = u"lead";
            doc.sections[0].paragraphs = {lead, host};
        } else {
            doc.sections[0].paragraphs = {host};
        }
        return doc;
    };
    font::FontManager fonts;
    model::Document alone = build(false);
    render::RenderContext ctx(alone, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    bool ok = !pages.empty() && pages[0].blocks.size() == 1 && pages[0].blocks[0].y - pages[0].bodyY < 5000;
    check(ok, "an overflowing object on a page holding only its paragraph stays, without its offset");
    model::Document led = build(true);
    render::RenderContext ctx2(led, fonts);
    layout::Paginator pager2(ctx2);
    std::vector<layout::PageLayout> pages2 = pager2.paginate();
    check(pages2.size() >= 2 && pages2[0].blocks.empty(), "an overflowing object after other text still moves to the next page");
}

void testSplitRowFillsToPageEnd() {
    // [한글] 행 안에서 나뉜 조각은 한컴 2024처럼 나뉜 칸을 쪽 끝(fill 만큼 아래)까지 늘려 그린다 (배경·테두리).
    // A part split inside a row draws the split cells down to the end of the page.
    model::Document doc;
    model::BorderFill bf;
    bf.fillType = 1;
    bf.backgroundColor = 0x0000FF;  // COLORREF red
    doc.docInfo.borderFills.push_back(bf);
    model::TableControl t;
    t.rows = 1;
    t.cols = 1;
    t.pageBreak = 2;
    t.placement.width = 10000;
    t.placement.height = 10000;
    model::TableCell c;
    c.width = 10000; c.height = 10000; c.borderFillId = 1;
    t.cells.push_back(c);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    raster::Bitmap bmp(200, 200, raster::Bitmap::argb(255, 255, 255, 255));
    render::Device dev(bmp, fonts.glyphCache(), 72);
    // 조각은 0~5000 (50px), 쪽 끝은 그보다 2000 (20px) 아래.
    render::TableRenderer::drawSlice(ctx, dev, t, 0, 0, 0, 5000, 2000);
    check((bmp.get(50, 65) & 0xFFFFFF) == 0xFF0000 && (bmp.get(50, 75) & 0xFFFFFF) == 0xFFFFFF,
          "a part split inside a row fills down to the end of the page");
}

// [한글] 줄 격자 구역에서 "줄 격자 사용" 문단의 줄은 격자 칸의 가운데에 놓인다 (한컴 2024 실측).
// 격자 1600, 줄 높이 1100 + 간격 880 = 1980 -> 칸 3200, (3200 - 1980) / 2 = 610 만큼 아래.
// 격자를 쓰지 않는 문단은 저장된 위치 그대로다.
void testLineGridCentersLines() {
    check(std::fabs(layout::Paginator::gridLineOffset([] {
              model::LineSeg s; s.lineHeight = 1100; s.lineSpacing = 880; return s; }(), 1600) - 610) < 0.01,
          "grid offset of a 1980 pitch in a 1600 grid");
    check(layout::Paginator::gridLineOffset(model::LineSeg(), 0) == 0, "no grid, no offset");

    model::Document doc;
    doc.sections.resize(1);
    auto def = std::make_shared<model::SectionDefControl>();
    def->lineGrid = 1600;
    doc.sections[0].sectionDef = def;
    model::ParaShape plain;
    model::ParaShape snap;
    snap.attr1 = 1LL << 8;
    doc.docInfo.paraShapes = {plain, snap};
    auto para = [](int32_t shape, int32_t vp) {
        model::Paragraph p;
        p.paraShapeId = shape;
        p.text = u"A";
        model::LineSeg seg;
        seg.vertPos = vp;
        seg.lineHeight = 1100;
        seg.textHeight = 1100;
        seg.lineSpacing = 880;
        seg.segmentWidth = 10000;
        p.lineSegs.push_back(seg);
        return p;
    };
    doc.sections[0].paragraphs.push_back(para(1, 0));
    doc.sections[0].paragraphs.push_back(para(0, 3200));
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    check(pages.size() == 1 && pages[0].lines.size() == 2, "grid doc: two lines on one page");
    if (pages.size() == 1 && pages[0].lines.size() == 2) {
        check(std::fabs(pages[0].lines[0].y - pages[0].bodyY - 610) < 1, "grid line centred in its cell");
        check(std::fabs(pages[0].lines[1].y - pages[0].bodyY - 3200) < 1, "non-grid line keeps its position");
    }
}

void testSpanSplitFillsRowsAbove() {
    // [한글] 행 경계에서 끊겼어도 여러 행을 합친 칸(왼쪽)이 그 경계를 가로지르면, 경계 위 행의 칸(오른쪽 위)도
    // 쪽 끝까지 늘려 그린다 (한컴 2024).
    // A part cut on a row edge that a spanning cell crosses fills the cells above the edge too.
    model::Document doc;
    model::BorderFill bf;
    bf.fillType = 1;
    bf.backgroundColor = 0x0000FF;  // COLORREF red
    doc.docInfo.borderFills.push_back(bf);
    model::TableControl t;
    t.rows = 2;
    t.cols = 2;
    t.pageBreak = 2;
    t.placement.width = 10000;
    t.placement.height = 10000;
    model::TableCell span;
    span.col = 0; span.row = 0; span.rowSpan = 2; span.width = 5000; span.height = 10000;
    t.cells.push_back(span);
    for (int32_t r = 0; r < 2; r++) {
        model::TableCell c;
        c.col = 1; c.row = r; c.width = 5000; c.height = 5000; c.borderFillId = 1;
        t.cells.push_back(c);
    }
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    // 늘릴 양: 끝은 본문 아래(20000)보다 1pt + 아래 바깥 여백(283) 위.
    t.placement.outerMargin[3] = 283;
    double fill = render::TableRenderer::partFill(ctx, t, 5000, 15000, 20000);
    check(std::abs(fill - (20000 - 100 - 283 - 15000)) < 0.5, "a part cut on a row edge crossed by a spanning cell is filled");
    raster::Bitmap bmp(200, 200, raster::Bitmap::argb(255, 255, 255, 255));
    render::Device dev(bmp, fonts.glyphCache(), 72);
    // 조각은 0~5000 (첫 행까지), 2000 (20px) 늘린다: 오른쪽 위 칸이 70px 까지 칠해진다.
    render::TableRenderer::drawSlice(ctx, dev, t, 0, 0, 0, 5000, 2000);
    check((bmp.get(75, 65) & 0xFFFFFF) == 0xFF0000 && (bmp.get(75, 75) & 0xFFFFFF) == 0xFFFFFF,
          "the cell ending at the cut is drawn down to the end of the page");
}

/// [한글] 시험용 문단 한 줄. / A one-line paragraph for the part tests.
model::Paragraph partTestLine(int32_t vertPos, int32_t height, int32_t spacing) {
    model::Paragraph p;
    p.text = u"x";
    model::LineSeg seg;
    seg.vertPos = vertPos;
    seg.lineHeight = height;
    seg.textHeight = height;
    seg.lineSpacing = spacing;
    seg.segmentWidth = 9000;
    p.lineSegs.push_back(seg);
    return p;
}

/// [한글] 행 높이가 `heights` 인 한 열짜리 셀 나눔 표. / A cell-split table of one column with these row heights.
model::TableControl partTestTable(const std::vector<int32_t>& heights) {
    model::TableControl t;
    t.rows = static_cast<int32_t>(heights.size());
    t.cols = 1;
    t.pageBreak = 2;
    t.placement.width = 10000;
    for (int32_t r = 0; r < t.rows; r++) {
        model::TableCell c;
        c.row = r;
        c.width = 10000;
        c.height = heights[static_cast<size_t>(r)];
        c.listIndex = r;
        for (int32_t& v : c.padding) v = 0;
        t.cells.push_back(c);
        t.placement.height += c.height;
        t.lists.push_back({partTestLine(0, 1000, 300)});
    }
    return t;
}

void testPartEndsWithoutGapWhenNotAdjusted() {
    // [한글] 크기를 고정한 표(noAdjust)의 조각은 쪽 끝에서 1pt 를 남기지 않는다. 행 경계에서 끊긴 조각이 그 끝보다 아래로
    // 내려오면 마지막 행을 줄인다 (글이 들어갈 높이보다는 줄이지 않는다).
    // A noAdjust table leaves no 1 pt gap; a part ending on a row edge below the filled end is shortened.
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    model::TableControl t = partTestTable({10000, 30000});
    t.placement.outerMargin[3] = 141;
    check(std::fabs(render::TableRenderer::partFill(ctx, t, 20000, 15000, 20000) - (5000 - 100 - 141)) < 0.5, "a filled part leaves 1 pt");
    t.noAdjust = true;
    check(std::fabs(render::TableRenderer::partFill(ctx, t, 20000, 15000, 20000) - (5000 - 141)) < 0.5, "a noAdjust part leaves no gap");
    check(std::fabs(render::TableRenderer::partFill(ctx, t, 10000, 19950, 20000) + 91) < 0.5, "a row below the filled end is shortened");
    t.lists[0] = {partTestLine(0, 9980, 0)};
    model::Document doc2;
    render::RenderContext ctx2(doc2, fonts);
    check(std::fabs(render::TableRenderer::partFill(ctx2, t, 10000, 19950, 20000) + 20) < 0.5, "a row is not shortened below its text");
}

void testOneCellTableSplitsByLines() {
    // [한글] 칸이 하나뿐인 표의 조각은 마지막 줄 아래(칸 아래 여백까지)에서 끝나고, 다음 조각은 첫 줄 위(칸 위 여백)에서 시작한다.
    // 저장된 줄의 세로 위치가 되돌아간 줄이 자르는 위치 바로 위에 있으면 그 줄부터 넘긴다.
    // A one-cell table ends its padding below the last line and goes on its padding above the next one.
    font::FontManager fonts;
    auto table = [&](int32_t spacing, int32_t restartAt) {
        model::TableControl t = partTestTable({60000});
        t.cells[0].padding[2] = t.cells[0].padding[3] = 500;
        t.lists[0].clear();
        int32_t v = 0;
        for (int32_t k = 0; k < 20; k++) {
            if (k == restartAt) v = 0;
            t.lists[0].push_back(partTestLine(v, 1000, spacing));
            v += 1000 + spacing;
        }
        return t;
    };
    {
        // 줄 k 는 500 + 2000k ~ 1500 + 2000k. 줄 5(10500)가 안 들어가면 끝은 줄 4 아래 + 500, 다음은 줄 5 위 - 500.
        model::Document doc;
        render::RenderContext ctx(doc, fonts);
        model::TableControl t = table(1000, -1);
        double end = 11000, next = 0;
        std::vector<double> carry;
        check(render::TableRenderer::oneCellPart(ctx, t, 0, end, next, carry) && std::fabs(end - 10000) < 1 &&
                  std::fabs(next - 10000) < 1 && carry.empty(),
              "a one-cell part ends below its last line");
    }
    {
        // 줄 사이(200)가 위 여백보다 좁으면 앞 줄이 다음 조각에 걸치므로 다음 조각의 첫 줄을 적어 둔다.
        model::Document doc;
        render::RenderContext ctx(doc, fonts);
        model::TableControl t = table(200, -1);
        double end = 7000, next = 0;
        std::vector<double> carry;
        const bool split = render::TableRenderer::oneCellPart(ctx, t, 0, end, next, carry);
        check(split && std::fabs(end - 6800) < 1 && std::fabs(next - 6000) < 1 && carry.size() == 1 && std::fabs(carry[0] - 6500) < 1,
              "the next part notes its first line when the last one reaches into it");
        // 걸친 앞 줄은 이 조각에서 다시 그리지 않으므로 남은 줄이 밀리지 않고, 마지막 줄까지 표 안에 든다.
        check(std::fabs(render::TableRenderer::tailBottom(ctx, t, next, &carry) - (500 + 19 * 1200 + 1000 + 500)) < 1,
              "the last part ends below its last line");
    }
    {
        model::Document doc;
        render::RenderContext ctx(doc, fonts);
        model::TableControl t = table(1000, 4);
        double end = 11000, next = 0;
        std::vector<double> carry;
        check(render::TableRenderer::oneCellPart(ctx, t, 0, end, next, carry) && std::fabs(end - 8000) < 1 && std::fabs(next - 8000) < 1,
              "a one-cell part ends where the stored positions start over");
    }
    {
        model::Document doc;
        render::RenderContext ctx(doc, fonts);
        model::TableControl t = partTestTable({20000, 20000});
        double end = 11000, next = 0;
        std::vector<double> carry;
        check(!render::TableRenderer::oneCellPart(ctx, t, 0, end, next, carry) && end == 11000, "tables of several cells keep their cut");
    }
}

void testNestedCutFollowsHeaderAndStoredLines() {
    // [한글] 칸 속 표는 반복하는 제목 행이 다 들어가지 않으면 통째로 넘어가고, 저장된 줄 위치가 되돌아간 줄 위에서 나뉜다.
    // A nested table moves whole when its repeated title does not fit, and splits where its stored lines start over.
    font::FontManager fonts;
    {
        model::Document doc;
        render::RenderContext ctx(doc, fonts);
        model::TableControl t = partTestTable({3000, 3000, 3000});
        t.repeatHeader = true;
        t.cells[0].header = true;
        t.lists[0] = {partTestLine(0, 1000, 300), partTestLine(1300, 1000, 300)};
        check(render::TableRenderer::nestedCut(ctx, t, 2000, 50000) <= 1, "a nested table whose title does not fit moves whole");
        check(render::TableRenderer::nestedCut(ctx, t, 6500, 50000) >= 6000 - 1, "a nested table with room for rows splits");
    }
    model::Document doc;
    render::RenderContext ctx(doc, fonts);
    model::TableControl t = partTestTable({3000, 20000});
    t.lists[1].clear();
    for (int32_t k = 0; k < 10; k++) t.lists[1].push_back(partTestLine(k < 4 ? k * 1500 : (k - 4) * 1500, 1000, 500));
    check(std::fabs(render::TableRenderer::nestedCut(ctx, t, 11000, 50000) - 9000) < 1, "a nested table splits where the stored lines start over");
}

void testSpanningCellKeepsStoredHeight() {
    // [한글] 두 행에 걸친 칸의 저장 높이가 두 행보다 크면 마지막 행이 나머지를 갖고, 앞 쪽에서 더 쓴 만큼 다시 줄어든다.
    // A spanning cell stored taller than its rows gives the rest to the last one, less what earlier pages used.
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    model::TableControl t = partTestTable({10000, 5000, 5000});
    t.cols = 2;
    model::TableCell side = t.cells[0];
    side.col = 1;
    side.rowSpan = 2;
    side.height = 18000;
    side.listIndex = 3;
    t.cells.push_back(side);
    t.lists.push_back({partTestLine(0, 1000, 300)});
    model::TableCell last = t.cells[2];
    last.col = 1;
    t.cells.push_back(last);
    const std::vector<double> before = render::TableRenderer::geometry(ctx, t).rowY;
    check(before.size() == 4 && std::fabs(before[1] - 10000) < 1 && std::fabs(before[2] - 18000) < 1 && std::fabs(before[3] - 23000) < 1,
          "the last spanned row takes the rest of a spanning cell's stored height");
    render::TableRenderer::settleSpans(ctx, t, 8000, 8000, 1200);
    const std::vector<double> after = render::TableRenderer::geometry(ctx, t).rowY;
    check(std::fabs(after[1] - 10000) < 1 && std::fabs(after[2] - 16800) < 1 && std::fabs(after[3] - 21800) < 1,
          "a filled part's extra height comes off the last spanned row");
    render::TableRenderer::settleSpans(ctx, t, 8000, 8000, 9000);
    check(std::fabs(render::TableRenderer::geometry(ctx, t).rowY[2] - 15000) < 1, "the last spanned row never shrinks below its own height");
}

void testSpanningCellDrawsIntoFilledRoom() {
    // [한글] 행 경계에서 끊겨 쪽 끝까지 늘어난 조각에서, 그 경계를 가로지르는 칸은 늘린 자리에 온전히 들어가는 줄까지 이 쪽에
    // 두고 다음 조각은 그다음 줄에서 시작한다.
    // A cell spanning the row edge a filled part ends on keeps the lines that fit whole in the filled room.
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    model::TableControl t = partTestTable({5000, 15000});
    t.cols = 2;
    model::TableCell side = t.cells[0];
    side.col = 1;
    side.rowSpan = 2;
    side.height = 20000;
    side.listIndex = 2;
    t.cells.push_back(side);
    std::vector<model::Paragraph> lines;
    for (int32_t k = 0; k < 10; k++) lines.push_back(partTestLine(k * 1600, 1000, 600));
    t.lists.push_back(lines);
    // 줄 k 는 1600k ~ 1600k + 1000. 5000 에서 끊겨 3000 늘어나면 줄 4(6400 ~ 7400)까지 들어간다.
    double next = -1;
    check(std::fabs(render::TableRenderer::filledCellEnd(ctx, t, 2, 0, 5000, 3000, &next) - 7400) < 1 && std::fabs(next - 8000) < 1,
          "a spanning cell draws the lines that fit in the filled room");
    std::vector<double> carry;
    render::TableRenderer::carryFilled(ctx, t, 0, 5000, 3000, 5000, carry);
    check(carry.size() == 3 && carry[0] < 0 && carry[1] < 0 && std::fabs(carry[2] - 8000) < 1, "the next part goes on at the line after them");
    check(std::fabs(render::TableRenderer::filledCellEnd(ctx, t, 2, 0, 4000, 3000, nullptr) - 4000) < 1, "a cut inside a row keeps its lines");
}

void testRowGrownForSpanTextGivesBackFill() {
    // [한글] 걸친 칸의 글 때문에 커진 마지막 행도, 행들의 합이 그 칸의 저장 높이와 같으면 앞 쪽에서 더 쓴 만큼 줄어든다.
    // A last spanned row grown for the spanning cell's text also gives back what the earlier part used.
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    model::TableControl t = partTestTable({10000, 5000, 5000});
    t.cols = 2;
    model::TableCell side = t.cells[0];
    side.col = 1;
    side.rowSpan = 2;
    side.height = 18000;
    side.listIndex = 3;
    t.cells.push_back(side);
    t.lists.push_back({partTestLine(0, 18000, 0)});
    check(std::fabs(render::TableRenderer::geometry(ctx, t).rowY[2] - 18000) < 1, "the last spanned row grows for the text");
    render::TableRenderer::settleSpans(ctx, t, 8000, 8000, 1200);
    check(std::fabs(render::TableRenderer::geometry(ctx, t).rowY[2] - 16800) < 1, "it gives back the height the earlier part used");
}

void testTightLastLineFollowsStoredRestart() {
    // [한글] 조각의 마지막 줄 아래에 칸 아래 여백도 들어가지 않을 때, 저장된 줄 위치가 그 줄에서 되돌아갔으면 그 줄부터 넘긴다.
    // A last line without room for the bottom padding moves on when its stored position starts over.
    font::FontManager fonts;
    auto endAt = [&](bool restart, double target, double from) {
        model::Document doc;
        render::RenderContext ctx(doc, fonts);
        model::TableControl t = partTestTable({3000, 20000});
        t.cells[1].padding[3] = 141;
        t.lists[1].clear();
        for (int32_t k = 0; k < 8; k++) t.lists[1].push_back(partTestLine(restart && k >= 2 ? (k - 2) * 1600 : k * 1600, 1000, 600));
        return render::TableRenderer::tightCut(ctx, t, from, 7200, target);  // 셋째 줄은 6200 ~ 7200
    };
    check(std::fabs(endAt(true, 7250, 0) - 6200) < 1, "a tight last line where the stored positions start over moves on");
    check(std::fabs(endAt(false, 7250, 0) - 7200) < 1, "without a restart the tight line stays");
    check(std::fabs(endAt(true, 7600, 0) - 7200) < 1, "a line with room for the padding stays");
    check(std::fabs(endAt(true, 7250, 4000) - 7200) < 1, "a cell continued from the page before is left alone");
}

void testCentredRestCarriesBesideOtherCells() {
    // [한글] 가운데 정렬 칸이 있는 행의 빈 나머지는 위쪽 정렬 칸이 섞여 있어도 다음 조각에 둔다.
    // The empty rest of a row with a centred cell stays for the next part beside top-aligned cells too.
    font::FontManager fonts;
    for (int32_t align : {1, 0}) {
        model::Document doc;
        render::RenderContext ctx(doc, fonts);
        model::TableControl t = partTestTable({10000, 5000});
        t.cols = 2;
        model::TableCell side = t.cells[0];
        side.col = 1;
        side.vertAlign = align;
        side.listIndex = 2;
        t.cells.push_back(side);
        t.lists.push_back({partTestLine(0, 1000, 300)});
        const double next = render::TableRenderer::nextPartTop(ctx, t, 6000);
        check(std::fabs(next - (align == 1 ? 6000 : 10000)) < 1, "the empty rest is kept only beside a centred cell");
    }
}

void testHeaderFitsPageWidth() {
    // [한글] 본문 폭이 다른 쪽에 이어 쓰인 한 줄짜리 머리말은 그 쪽의 본문 폭으로 놓는다. 저장된 문단은 바꾸지 않는다.
    // A one-line header used on a page of another body width takes that width; the stored paragraph is unchanged.
    model::Document doc;
    doc.docInfo.paraShapes.emplace_back();
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    model::GenericControl header(model::ControlKind::Header, model::ctrlId('h', 'e', 'a', 'd'));
    header.lists.push_back({partTestLine(0, 1000, 300)});
    layout::PageLayout page;
    page.header = &header;
    page.bodyX = 5000;
    for (double width : {9000.0, 40000.0}) {
        page.bodyWidth = width;
        render::PageRenderer::render(ctx, page, 20, raster::Bitmap::argb(255, 255, 255, 255));
        const bool fitted = ctx.marginLists.size() == 1 && ctx.marginLists.begin()->second[0].lineSegs[0].segmentWidth == 40000;
        check(width < 10000 ? ctx.marginLists.empty() : fitted, "a header line takes the width of its page");
    }
    check(header.lists[0][0].lineSegs[0].segmentWidth == 9000, "the stored header line is unchanged");
}

void testNestedTableCentredInFilledPart() {
    // [한글] 가운데 정렬 칸이 칸 속 표의 행 경계에서 끊기고 쪽 끝까지 늘어나면, 그 표의 조각도 늘린 높이 가운데에 놓인다.
    // A nested table cut at its row edge is centred in the height the outer part is filled to.
    font::FontManager fonts;
    for (int32_t align : {1, 0}) {
        model::Document doc;
        model::BorderFill bf;
        bf.fillType = 1;
        bf.backgroundColor = 0x0000FF;  // 빨강
        doc.docInfo.borderFills.push_back(bf);
        auto inner = std::make_shared<model::TableControl>(partTestTable({5000, 5000}));
        for (model::TableCell& c : inner->cells) c.borderFillId = 1;
        inner->placement.attr = (2LL << 3) | (1LL << 21);  // 문단 기준, 위아래 배치
        model::TableControl t = partTestTable({10000});
        t.cells[0].vertAlign = align;
        model::Paragraph holder = partTestLine(0, 1000, 0);
        holder.lineSegs[0].vertPos = 10000;
        holder.text = std::u16string(1, model::OBJECT_CHAR);
        holder.controls.push_back(inner);
        t.lists[0] = {holder};
        render::RenderContext ctx(doc, fonts);
        raster::Bitmap bmp(120, 120, raster::Bitmap::argb(255, 255, 255, 255));
        render::Device dev(bmp, fonts.glyphCache(), 72);
        render::TableRenderer::drawSlice(ctx, dev, t, 0, 0, 0, 5000, 2000);  // 늘린 2000 의 절반(10px)만큼 내려온다
        check(((bmp.get(50, 5) & 0xFFFFFF) == 0xFFFFFF) == (align == 1), "a nested table's part is centred in the filled part");
        check((bmp.get(50, 30) & 0xFFFFFF) == 0xFF0000, "the nested part is drawn");
    }
}

void testSideBySideCellsSplitOnTheirOwn() {
    // [한글] 나란한 두 칸이 저마다 여러 쪽짜리 표를 품으면 칸마다 따로 쪽을 나눈다: 칸 속 표는 행 경계에서 나뉘어 다음 쪽 맨 위에서
    // 이어지고, 저장된 줄 위치가 되돌아간 글은 다음 쪽 맨 위에 온다.
    // Side-by-side cells holding tables several pages long are split each on its own.
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    model::TableControl t = partTestTable({100000});
    t.cols = 2;
    model::TableCell side = t.cells[0];
    side.col = 1;
    side.listIndex = 1;
    t.cells.push_back(side);
    t.lists.resize(2);
    auto fill = [&](size_t cell, const std::vector<int32_t>& rows) {
        auto inner = std::make_shared<model::TableControl>(partTestTable(rows));
        inner->placement.attr = (2LL << 3) | (1LL << 21);  // 문단 기준, 위아래 배치
        for (size_t k = 0; k < rows.size(); k++) inner->lists[k] = {partTestLine(0, rows[k], 0)};
        model::Paragraph holder = partTestLine(0, 1000, 0);
        holder.text = std::u16string(1, model::OBJECT_CHAR);
        holder.controls.push_back(inner);
        t.lists[cell] = {holder, partTestLine(0, 1000, 600)};  // 표 다음 글은 새 쪽에서 시작
        return inner;
    };
    const auto left = fill(0, {12000, 12000, 12000, 12000, 12000});
    const auto right = fill(1, {9000, 9000, 9000, 9000, 9000, 9000});
    const std::vector<double> before = render::TableRenderer::geometry(ctx, t).rowY;
    check(layout::CellPager::partEnd(ctx, t, 0) < 0, "a table is not split cell by cell before it is planned");
    check(layout::CellPager::plan(ctx, t, 30000, 30000), "side-by-side cells with long tables are split on their own");
    // 왼쪽은 두 행씩(24000), 오른쪽은 세 행씩(27000) 들어가고, 둘 다 다음 쪽 조각의 맨 위에서 이어진다.
    const auto& l = ctx.nestedParts[left.get()];
    const auto& r = ctx.nestedParts[right.get()];
    check(l.size() == 3 && std::fabs(l[0].to - 24000) < 1 && std::fabs(l[1].from - 24000) < 1 && std::fabs(l[1].y - 30000) < 1 &&
              std::fabs(l[2].from - 48000) < 1 && std::fabs(l[2].y - 60000) < 1,
          "the left table goes on by whole rows at the top of each part");
    check(r.size() == 2 && std::fabs(r[0].to - 27000) < 1 && std::fabs(r[1].y - 30000) < 1, "the right table is split at its own rows");
    const double after0 = render::ParagraphRenderer::lineTops(ctx, t.lists[0], 5000)[1][0];
    const double after1 = render::ParagraphRenderer::lineTops(ctx, t.lists[1], 5000)[1][0];
    check(std::fabs(after0 - 90000) < 1 && std::fabs(after1 - 60000) < 1, "text stored at the top goes to the next part of its cell");
    check(std::fabs(layout::CellPager::partEnd(ctx, t, 30000) - 60000) < 1, "every part uses the whole room");

    // 한 칸에만 긴 표가 있으면 전처럼 표 전체를 한 높이에서 자른다.
    // With a long table in one cell only the table is cut at one height as before.
    render::RenderContext ctx2(doc, fonts);
    t.lists[1] = {partTestLine(0, 1000, 600)};
    check(!layout::CellPager::plan(ctx2, t, 30000, 30000) && ctx2.cellPages.empty() && render::TableRenderer::geometry(ctx2, t).rowY == before,
          "a long table in one cell only is left to the usual split");
}

void testRowGrowsForMovedLines() {
    // [한글] 내려 그릴 줄이 남은 행에 들어가지 않는데 시작을 올리면 이미 그린 줄이 다시 나오는 경우에는 행을 키운다.
    // When the start cannot move up without drawing a line twice, the row grows for the moved lines.
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    ctx.bodyHeight = 50000;
    model::TableControl t = partTestTable({5000, 2000});
    t.lists[0].clear();
    for (int32_t k = 0; k < 4; k++) t.lists[0].push_back(partTestLine(k * 1300, 1000, 300));
    // 둘째 칸의 줄(1500 ~ 2300)은 이 조각에 그렸으므로 시작을 2300 위로 올릴 수 없다.
    model::TableCell side = t.cells[0];
    side.col = 1;
    side.listIndex = 2;
    t.cols = 2;
    t.cells.push_back(side);
    t.lists.push_back({partTestLine(1500, 800, 0)});
    const double top = render::TableRenderer::carryFitTop(ctx, t, 2400, 2400, {1300, -1, -1});
    check(std::fabs(top - 2400) < 1 && render::TableRenderer::geometry(ctx, t).rowY[1] >= 2400 + (4900 - 1300) - 1,
          "the row grows when lines moved to the next part do not fit");
}

void testColumnDefDoesNotHideRestart() {
    // [한글] 칸 첫 문단에 단 정의가 붙어 있어도, 같은 저장 위치의 다음 문단은 겹치지 않고 그 아래로 간다 (issue1891 28쪽).
    // A column definition in the first paragraph does not leave the next one, stored at the same place, on top of it.
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    std::vector<model::Paragraph> list = {partTestLine(0, 1000, 300), partTestLine(0, 1000, 300)};
    list[0].controls.push_back(std::make_shared<model::GenericControl>(model::ControlKind::ColumnDef, model::ctrlId('c', 'o', 'l', 'd')));
    const std::vector<std::vector<double>> tops = render::ParagraphRenderer::lineTops(ctx, list, 9000);
    check(std::fabs(tops[1][0] - 1300) < 1, "a paragraph stored at the same place as the one before follows it");
}

void testLastLineStaysBeforeStoredRestart() {
    // [한글] 다음 문단의 저장 위치가 처음으로 돌아가면, 줄 간격이 쪽 끝을 넘어도 문단의 끝 줄은 이 쪽에 남는다.
    // A paragraph's last line stays on the page when the next paragraph's stored position starts over.
    font::FontManager fonts;
    auto cutAt = [&](bool restart) {
        model::Document doc;
        render::RenderContext ctx(doc, fonts);
        model::TableControl t = partTestTable({20000});
        t.cols = 2;
        model::TableCell side = t.cells[0];
        side.col = 1;
        side.listIndex = 1;
        t.cells.push_back(side);
        t.lists.push_back({partTestLine(0, 1000, 300)});
        model::Paragraph two = partTestLine(1600, 1000, 600);
        two.text = u"xy";
        two.lineSegs.push_back(two.lineSegs[0]);
        two.lineSegs[1].textStart = 1;
        two.lineSegs[1].vertPos = 3200;
        t.lists[0] = {partTestLine(0, 1000, 600), two, partTestLine(restart ? 0 : 4800, 1000, 600), partTestLine(restart ? 1600 : 6400, 1000, 600)};
        return render::TableRenderer::cut(ctx, t, 1300, 3200, 50000);  // 이어지는 조각, 끝 줄은 3200 ~ 4200
    };
    check(cutAt(true) >= 4200 - 1, "the last line before a stored restart stays on the page");
    check(cutAt(false) < 4200 - 1, "without a restart the last line needs its spacing");
}

void testFloatFollowsContinuedTable() {
    // [한글] 앞 문단의 표가 다음 쪽으로 이어지면 뒤 문단의 표는 그 위에 겹쳐 그려지지 않는다: 앞 표가 끝난 자리 아래에 통째로
    // 들어가면 거기에, 아니면 그다음 쪽에 놓는다.
    // A table under an earlier paragraph's table that continues on the next page is never drawn over it.
    font::FontManager fonts;
    for (int32_t h : {10000, 45000}) {
        model::Document doc;
        doc.sections.resize(1);
        auto holder = [](const std::vector<int32_t>& rows, int32_t vertPos) {
            auto t = std::make_shared<model::TableControl>(partTestTable(rows));
            t->pageBreak = 1;
            t->placement.attr = (2LL << 3) | (1LL << 13) | (1LL << 21);  // 문단 기준, 쪽 안으로 제한, 위아래 배치
            model::Paragraph p = partTestLine(vertPos, 1000, 600);
            p.text = std::u16string(1, model::OBJECT_CHAR);
            p.controls.push_back(t);
            return p;
        };
        doc.sections[0].paragraphs = {holder({30000, 30000, 30000}, 0), holder({h}, 1600)};
        render::RenderContext ctx(doc, fonts);
        layout::Paginator pager(ctx);
        bool apart = true;
        int32_t blocks = 0;
        for (const layout::PageLayout& page : pager.paginate()) {
            double bottom = 0;
            for (const layout::PageLayout::Block& b : page.blocks) {
                apart = apart && b.y >= bottom - 1;
                bottom = b.y + (b.sliceBottom < 0 ? static_cast<double>(h) : b.sliceBottom - std::max(0.0, b.sliceTop));
                blocks++;
            }
        }
        check(apart && blocks >= 3, "a table does not cover the rest of the table before it");
    }
}

void testBreakBeforeParagraphShape(const std::string& dir) {
    // [한글] 문단 모양의 "문단 앞에서 항상 쪽 나눔"이 켜진 본문 문단은 새 쪽에서 시작한다.
    // A body paragraph whose shape asks for a page break before it starts a page.
    hwpimg::io::ZipReader zip(hwpimg::io::FileUtil::readAll(dir + "/sample.hwpx"));
    std::vector<uint8_t> raw = zip.read("Contents/header.xml");
    std::string xml(raw.begin(), raw.end());
    const std::string off = "pageBreakBefore=\"0\"";
    for (size_t at = xml.find(off); at != std::string::npos; at = xml.find(off, at + 1)) xml[at + off.size() - 2] = '1';
    std::unique_ptr<model::Document> doc = api::DocumentLoader::load(hwpxWithPart(dir, "Contents/header.xml", xml));
    bool all = !doc->sections.empty();
    for (const model::Section& sec : doc->sections) {
        for (const model::Paragraph& p : sec.paragraphs) all = all && (p.breakType & 4) != 0;
    }
    check(all, "a paragraph shape with a page break before starts a page");
}

void testRowWithInlinePictureMovesWhole() {
    // [한글] 첫 줄도 들어가지 않는 행은 글자처럼 놓인 그림을 품었어도 통째로 다음 쪽으로 넘어간다 (doc02 71쪽).
    // A row whose first line does not fit moves whole even when it holds an inline picture.
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    model::TableControl t = partTestTable({10000, 20000});
    auto pic = std::make_shared<model::PictureControl>();
    pic->placement.attr = 1;  // 글자처럼
    pic->placement.width = 5000;
    pic->placement.height = 8000;
    model::Paragraph holder = partTestLine(1300, 8000, 300);
    holder.text = std::u16string(1, model::OBJECT_CHAR);
    holder.controls.push_back(pic);
    t.lists[1] = {partTestLine(0, 1000, 300), holder};
    check(std::fabs(render::TableRenderer::cut(ctx, t, 0, 10500, 50000) - 10000) < 1, "a row with an inline picture moves whole");
    check(std::fabs(render::TableRenderer::cut(ctx, t, 0, 12000, 50000) - 11300) < 1, "its text line stays when it fits");
}

void testSavedSplitPartFillsToStoredHeight() {
    // [한글] 쪽에 나뉜 채 저장된 표(표 높이 < 행 높이 합)의 첫 쪽 조각은 쪽 끝이 아니라 표의 저장 높이까지만 늘린다
    // (한컴 2024). 이어지는 조각(저장 높이보다 아래에서 끊김)은 전처럼 쪽 끝까지 늘린다. 칸이 하나뿐인 표는 이어지는
    // 조각도 늘리지 않는다 (시험 문서 F1·F2).
    // The first part of a table saved split is filled down to the stored table height only.
    model::Document doc;
    auto make = [](int32_t cols) {
        model::TableControl t;
        t.rows = 1;
        t.cols = cols;
        t.pageBreak = 2;
        t.placement.width = 10000;
        t.placement.height = 18000;  // 첫 쪽 조각 높이 (칸 높이 40000 보다 작음)
        for (int32_t k = 0; k < cols; k++) {
            model::TableCell c;
            c.col = k; c.width = 10000 / cols; c.height = 40000;
            t.cells.push_back(c);
        }
        return t;
    };
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    model::TableControl two = make(2);
    double first = render::TableRenderer::partFill(ctx, two, 15000, 15000, 20000);
    check(std::abs(first - 3000) < 0.5, "the first part of a table saved split is filled to its stored height");
    double later = render::TableRenderer::partFill(ctx, two, 30000, 15000, 20000);
    check(std::abs(later - (20000 - 100 - 15000)) < 0.5, "a later part is filled down to the page end");
    model::TableControl one = make(1);
    check(std::abs(render::TableRenderer::partFill(ctx, one, 15000, 15000, 20000) - 3000) < 0.5,
          "a single-cell table saved split is filled to its stored height");
    check(render::TableRenderer::partFill(ctx, one, 30000, 15000, 20000) == 0, "a later part of a single-cell table is not filled");
}

void testStaleRowsShrinkToTableHeight() {
    // [한글] 저장된 칸 높이로 정한 행 높이의 합이 표의 저장 높이를 조금 넘으면, 내용보다 큰 마지막 행을
    // 줄여 표 높이에 맞춘다 (한컴 2024). 글만 담은 행만 줄인다.
    // Stored rows adding up to a little more than the table's stored height shrink to it.
    model::Document doc;
    doc.sections.resize(1);
    auto table = std::make_shared<model::TableControl>();
    table->rows = 2;
    table->cols = 1;
    table->placement.attr = (2LL << 3) | (1LL << 21);
    table->placement.width = 10000;
    table->placement.height = 10000;
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.segmentWidth = 9000;
    model::Paragraph p;
    p.text = u"x";
    p.lineSegs.push_back(seg);
    for (int32_t r = 0; r < 2; r++) {
        model::TableCell cell;
        cell.row = r; cell.width = 10000; cell.height = r == 0 ? 2000 : 8400;  // 합 10400 > 10000
        cell.listIndex = r;
        table->cells.push_back(cell);
        table->lists.push_back({p});
    }
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    const render::TableGeometry& g = render::TableRenderer::geometry(ctx, *table);
    check(std::abs(g.rowY.back() - 10000) < 1 && std::abs(g.rowY[1] - 2000) < 1, "stale rows shrink to the table's stored height");
}

void testBorderCornerReach() {
    // [한글] 위·아래 가로선은 왼쪽·오른쪽 세로선 굵기의 절반만큼 모서리 밖으로 늘린다 (한컴 2024).
    // Top and bottom lines reach half the side lines' width past the corners.
    model::BorderFill bf;
    bf.top.type = 1;
    bf.top.width = 0;   // 0.1mm
    bf.left.type = 1;
    bf.left.width = 9;  // 0.7mm = 198 HWPUNIT
    bf.right = bf.left;
    raster::Bitmap bmp(600, 300, raster::Bitmap::argb(255, 255, 255, 255));
    font::FontManager fonts;
    render::Device dev(bmp, fonts.glyphCache(), 720);  // 1px = 10 HWPUNIT
    render::BorderPainter::borders(dev, bf, 1000, 1000, 4000, 1000);
    // 왼쪽 세로선 가운데 x=100px, 굵기 19.8px: 가로선은 x=90px 까지 온다 (늘리지 않으면 100px 에서 끝남)
    // (세로선은 y=100px 에서 시작하므로 그 바로 위 y=99px 는 가로선만 덮는다)
    check((bmp.get(92, 99) & 0xFFFFFF) != 0xFFFFFF && (bmp.get(85, 99) & 0xFFFFFF) == 0xFFFFFF,
          "a top line reaches half the left line's width past the corner");
}

void testFullNumberFormat() {
    // [한글] 번호 형식 ^N 은 윗단계 번호를 모두 이어 쓴 번호다 (한컴 2024: "7.", "7.1.").
    // The ^N placeholder is the full number with every upper level, each followed by a period.
    model::ParaHead levels[3];
    for (model::ParaHead& h : levels) h.format = u"^N";
    int32_t counters[3] = {7, 1, 0};
    check(render::RenderContext::formatParaHead(levels, 3, 0, counters) == u"7.", "a first-level ^N number is 7.");
    check(render::RenderContext::formatParaHead(levels, 3, 1, counters) == u"7.1.", "a second-level ^N number is 7.1.");
}

void testSmallTriangleShape() {
    // [한글] 글꼴에 없는 작은 검은 삼각형(▸ ▴)은 큰 삼각형(▶ ▲)으로 바꾸지 않고, 한컴 2024처럼 작게 그린다.
    // 큰 삼각형의 폭은 그대로 쓴다 (줄 나눔이 바뀌지 않게).
    // Small black triangles the fonts lack are drawn small, keeping the big triangle's advance.
    font::FontManager fonts;
    std::shared_ptr<font::FontSet> set = fonts.resolve(u"Batang", false, false);
    auto box = [&](int32_t cp, int32_t& w, int32_t& h) {
        raster::Bitmap b(80, 80, -1);
        raster::Canvas c(b);
        font::TextPainter::drawCodePoint(c, fonts.glyphCache(), *set, cp, 5, 60, 60, 1.0,
                                         raster::Bitmap::argb(255, 0, 0, 0));
        int32_t x0 = 80, x1 = -1, y0 = 80, y1 = -1;
        for (int32_t y = 0; y < 80; y++) {
            for (int32_t x = 0; x < 80; x++) {
                if ((b.get(x, y) & 0xFF) < 128) {
                    x0 = std::min(x0, x); x1 = std::max(x1, x); y0 = std::min(y0, y); y1 = std::max(y1, y);
                }
            }
        }
        w = x1 - x0 + 1;
        h = y1 - y0 + 1;
    };
    int32_t w = 0, h = 0;
    box(0x25B8, w, h);
    // 60px 글자: 긴 변 0.39em = 23px, 짧은 변 0.285em = 17px
    check(std::abs(h - 23) <= 2 && std::abs(w - 17) <= 2, "a small right-pointing triangle is drawn small");
    box(0x25B4, w, h);
    check(std::abs(w - 23) <= 2 && std::abs(h - 17) <= 2, "a small up-pointing triangle is drawn small");
    check(std::abs(font::TextPainter::advance(*set, 0x25B8, 60, 1.0) - font::TextPainter::advance(*set, 0x25B6, 60, 1.0)) < 0.01,
          "a small triangle keeps the big triangle's advance");
}

void testBallotBoxMark() {
    // A checked ballot box the fonts lack is drawn as a square with a check mark, not an empty square.
    font::FontManager fonts;
    std::shared_ptr<font::FontSet> set = fonts.resolve(u"Batang", false, false);
    auto ink = [&](int32_t cp) {
        raster::Bitmap b(60, 60, -1);
        raster::Canvas c(b);
        font::TextPainter::drawCodePoint(c, fonts.glyphCache(), *set, cp, 5, 48, 48, 1.0,
                                         raster::Bitmap::argb(255, 0, 0, 0));
        int32_t n = 0;
        for (int32_t y = 0; y < 60; y++) {
            for (int32_t x = 0; x < 60; x++) n += b.get(x, y) != -1 ? 1 : 0;
        }
        return n;
    };
    int32_t empty = ink(0x2610);
    check(empty > 0, "an empty ballot box is drawn");
    check(ink(0x2611) > empty + 40, "a checked ballot box shows its check mark");
    check(ink(0x2612) > empty + 40, "a crossed ballot box shows its cross");

    // Hancom's boxed part-of-speech marks (private use) are drawn as a square with the syllable inside.
    int32_t syllable = ink(0xBA85);
    int32_t boxed = ink(0xF00C3);
    check(syllable > 0 && boxed > syllable, "a boxed syllable mark shows a square and its syllable");
    check(std::abs(font::TextPainter::advance(*set, 0xF00C3, 48, 1.0) - 48) < 0.01, "a boxed mark is one em wide");
    // [한글] 한 자리 네모 숫자(U+F02B4)도 네모 안에 숫자로 그린다. 가운뎃점으로 쓰는 U+2024 는 빈칸이 아니다.
    check(ink(0xF02B4) > ink('4'), "a boxed digit shows a square and its digit");
    // [한글] 한컴의 도장 표시(U+F012B)는 원 안에 "인"을 그린다.
    check(font::FontSet::boxedSyllable(0xF012B) == 0xC778 && ink(0xF012B) > ink(0xC778), "the seal mark shows a circle around its syllable");
    int32_t dotGlyph = 0;
    set->find(0x2024, dotGlyph);
    check(dotGlyph != 0, "one dot leader falls back to a middle dot");
}

void testColumnSeparatorLine() {
    // [한글] 단 구분선: 두 단 사이 간격 가운데에, 구역 위에서 가장 아래 줄 아래 끝까지 세로선.
    model::Document doc;
    doc.sections.resize(1);
    model::Section& sec = doc.sections[0];
    auto para = [](int32_t breakType) {
        model::Paragraph p;
        p.text = u"x";
        p.breakType = breakType;
        model::LineSeg seg;
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.lineSpacing = 600;
        seg.segmentWidth = 10000;
        p.lineSegs.push_back(seg);
        return p;
    };
    model::Paragraph first = para(0);
    auto cold = std::make_shared<model::GenericControl>(model::ControlKind::ColumnDef, model::ctrlId('c', 'o', 'l', 'd'));
    cold->columnCount = 2;
    cold->columnGap = 1000;
    cold->columnLineType = 1;
    cold->columnLineWidth = 2;
    first.controls.push_back(cold);
    sec.paragraphs.push_back(first);
    sec.paragraphs.push_back(para(8)); // column break: right column
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    check(pages.size() == 1, "two columns stay on one page");
    if (pages.size() == 1) {
        const layout::PageLayout& pg = pages[0];
        int vertical = 0;
        for (const layout::PageLayout::Rule& r : pg.rules) {
            if (!r.vertical) continue;
            vertical++;
            check(std::abs(r.x - (pg.bodyX + pg.bodyWidth / 2)) < 1, "separator sits in the middle of the gap");
            check(std::abs(r.y - pg.bodyY) < 1 && std::abs(r.length - 1000) < 1,
                  "separator runs from the region top to the bottom of the lowest line");
            check(r.lineType == 1 && r.lineWidth == 2, "separator keeps its line type and width");
        }
        check(vertical == 1, "one separator between two columns");
    }
    // Without a line type no separator is drawn.
    cold->columnLineType = 0;
    layout::Paginator plain(ctx);
    std::vector<layout::PageLayout> none = plain.paginate();
    check(!none.empty() && none[0].rules.empty(), "no separator without a line type");
}

void testColumnRegionUsesSectionGap() {
    // [한글] 나누기 표시 없이 문단 안에서 단 정의가 바뀌고 저장된 첫 줄 위치가 0으로 다시 시작하면, 새 단 구역은
    // 앞 줄의 아래 끝(줄 간격은 빼고)에서 구역 정의의 '단 사이 간격'만큼 아래에서 시작한다 (한컴 2024).
    // 다단 나누기로 시작한 구역도 같다.
    // A column region starts the section's column-region spacing below the previous lines, whether a
    // changed column definition or a column-region break starts it.
    auto regionTop = [](int32_t breakType) {
        model::Document doc;
        doc.sections.resize(1);
        model::Section& sec = doc.sections[0];
        auto def = std::make_shared<model::SectionDefControl>();
        def->columnGap = 1134;
        sec.sectionDef = def;
        auto para = [](int32_t vp) {
            model::Paragraph p;
            p.text = u"x";
            model::LineSeg seg;
            seg.vertPos = vp;
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.lineSpacing = 600;
            seg.segmentWidth = 10000;
            p.lineSegs.push_back(seg);
            return p;
        };
        sec.paragraphs.push_back(para(0));
        sec.paragraphs.push_back(para(1600));
        model::Paragraph next = para(0);
        next.breakType = breakType;
        auto cold = std::make_shared<model::GenericControl>(model::ControlKind::ColumnDef, model::ctrlId('c', 'o', 'l', 'd'));
        cold->columnCount = 2;
        cold->columnGap = 1000;
        next.controls.push_back(cold);
        sec.paragraphs.push_back(next);
        font::FontManager fonts;
        render::RenderContext ctx(doc, fonts);
        layout::Paginator pager(ctx);
        std::vector<layout::PageLayout> pages = pager.paginate();
        if (pages.size() != 1 || pages[0].lines.size() != 3) return -1.0;
        return pages[0].lines[2].y - pages[0].bodyY;
    };
    // 앞 줄은 1600~2600: 새 구역은 2600 + 1134 에서 시작한다 (줄 간격을 더한 3200 이 아니다).
    check(std::fabs(regionTop(0) - 3734) < 0.5, "a column definition changed without a break uses the section's region gap");
    check(std::fabs(regionTop(2) - 3734) < 0.5, "a column-region break uses the section's region gap");
}

void testParallelColumns() {
    // Parallel columns: the left column runs over two pages; after a column break the right
    // column starts back on the first page, and its page break goes to the second page.
    model::Document doc;
    doc.sections.resize(1);
    model::Section& sec = doc.sections[0];
    auto line = [](int32_t vp) {
        model::LineSeg seg;
        seg.vertPos = vp;
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.lineSpacing = 600;
        seg.segmentWidth = 10000;
        return seg;
    };
    auto para = [&](int32_t breakType, int32_t vp) {
        model::Paragraph p;
        p.text = u"x";
        p.breakType = breakType;
        p.lineSegs.push_back(line(vp));
        return p;
    };
    model::Paragraph first = para(0, 0);
    auto cold = std::make_shared<model::GenericControl>(model::ControlKind::ColumnDef, model::ctrlId('c', 'o', 'l', 'd'));
    cold->columnCount = 2;
    cold->columnGap = 1000;
    cold->columnType = 2;
    first.controls.push_back(cold);
    sec.paragraphs.push_back(first);          // left, page 1
    model::Paragraph second = para(4, 0);
    auto foot = std::make_shared<model::GenericControl>(model::ControlKind::Footer, model::ctrlId('f', 'o', 'o', 't'));
    second.controls.push_back(foot);
    sec.paragraphs.push_back(second);         // left, page 2, defines a footer
    sec.paragraphs.push_back(para(8, 0));     // right, page 1
    sec.paragraphs.push_back(para(4, 0));     // right, page 2
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    check(pages.size() == 2, "parallel columns keep two pages");
    if (pages.size() == 2) {
        check(pages[0].lines.size() == 2 && pages[1].lines.size() == 2, "each page has a left and a right line");
        if (pages[0].lines.size() == 2) {
            check(pages[0].lines[1].para == &sec.paragraphs[2] && pages[0].lines[1].x > pages[0].lines[0].x,
                  "right column starts back on the first page");
        }
        if (pages[1].lines.size() == 2) check(pages[1].lines[1].para == &sec.paragraphs[3], "right column page 2");
        check(pages[0].footer == nullptr && pages[1].footer == foot.get(),
              "a footer defined on page 2 does not reach page 1 when the right column returns to it");
    }
}

void testImageAdjust() {
    // Watermark-like settings wash a dark blue out to a light one; grey keeps one channel value.
    raster::Bitmap img(1, 1, raster::Bitmap::argb(255, 40, 70, 150));
    raster::Bitmap w = render::BorderPainter::adjust(img, 80, -55, 0);
    int32_t p = w.get(0, 0);
    check(((p >> 16) & 0xFF) > 180 && (p & 0xFF) > 230 && (p & 0xFF) > ((p >> 16) & 0xFF), "watermark lightens");
    raster::Bitmap g = render::BorderPainter::adjust(img, 0, 0, 1);
    int32_t q = g.get(0, 0);
    check(((q >> 16) & 0xFF) == (q & 0xFF), "grey effect");
}

void testObjectNumbers() {
    // Table captions number their tables in document order; a new number restarts the count.
    model::Document doc;
    doc.sections.resize(1);
    std::vector<std::shared_ptr<model::GenericControl>> nums;
    for (int i = 0; i < 3; i++) {
        model::Paragraph para;
        if (i == 2) {
            auto nn = std::make_shared<model::GenericControl>(model::ControlKind::NewNumber, 0);
            nn->numberType = 4;
            nn->newNumber = 10;
            para.controls.push_back(nn);
        }
        auto table = std::make_shared<model::TableControl>();
        auto an = std::make_shared<model::GenericControl>(model::ControlKind::AutoNumber, 0);
        an->numberType = 4;
        model::Paragraph cap;
        cap.controls.push_back(an);
        table->lists.push_back({cap});
        table->caption.list = 0;
        para.controls.push_back(table);
        doc.sections[0].paragraphs.push_back(para);
        nums.push_back(an);
    }
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    check(render::LineLayout::fieldText(ctx, *nums[0]) == u"1" && render::LineLayout::fieldText(ctx, *nums[1]) == u"2" &&
              render::LineLayout::fieldText(ctx, *nums[2]) == u"10",
          "caption numbers count tables");
}

// --- 새 공개 문서 시험(new100)에서 찾은 겹침·번호 오류 / overlaps and numbers found with new documents ---

double defaultBodyHeight(const model::Section& sec) {
    return sec.pageDef.paperHeight() - sec.pageDef.marginTop - sec.pageDef.marginBottom - sec.pageDef.marginHeader -
           sec.pageDef.marginFooter;
}

/// rows x 1 table; attr bits as in ObjectPlacement.
std::shared_ptr<model::TableControl> plainTable(int32_t rows, int32_t width, int32_t rowHeight, int64_t attr) {
    auto t = std::make_shared<model::TableControl>();
    t->rows = rows;
    t->cols = 1;
    t->pageBreak = 2;
    t->placement.attr = attr;
    t->placement.width = width;
    t->placement.height = rows * rowHeight;
    for (int32_t r = 0; r < rows; r++) {
        model::TableCell c;
        c.row = r;
        c.width = width;
        c.height = rowHeight;
        t->cells.push_back(c);
    }
    return t;
}

model::Paragraph linePara(const std::u16string& text, int32_t vertPos, int32_t lineHeight, int32_t width) {
    model::Paragraph p;
    p.text = text;
    model::LineSeg seg;
    seg.vertPos = vertPos;
    seg.lineHeight = lineHeight;
    seg.textHeight = lineHeight;
    seg.segmentWidth = width;
    p.lineSegs.push_back(seg);
    return p;
}

const int64_t PARA_TOP_BOTTOM = (2LL << 3) | (1LL << 13) | (1LL << 21);  // 문단 기준, 위아래 배치

// --- new100 의 나머지 오류 (수식 문제집, HWP 3.x, 반각 겹낫표, 표 배경, 다단, 칸마다 나눈 표) / the rest of those faults ---

/// 쪽을 72dpi 로 그려 y0 ~ y1 (pt) 에서 어두운 화소가 있는 첫 줄과 마지막 줄. / First and last dark rows of a page.
std::pair<int, int> inkRows(const model::Document& doc, int y0, int y1) {
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    raster::Bitmap bmp = render::PageRenderer::render(ctx, pages[0], 72, raster::Bitmap::argb(255, 255, 255, 255));
    std::pair<int, int> rows(-1, -1);
    for (int y = std::max(0, y0); y < std::min(bmp.height(), y1); y++) {
        for (int x = 0; x < bmp.width(); x++) {
            if ((bmp.get(x, y) & 0xFF) >= 128) continue;
            if (rows.first < 0) rows.first = y;
            rows.second = y;
        }
    }
    return rows;
}

void testRelativeSizeKeepsBaseline() {
    // [한글] 상대 크기 200% 인 문제 번호가 저장된 기준선을 아래로 밀지 않는다.
    model::Document doc;
    doc.sections.resize(1);
    model::CharShape cs;
    cs.baseSize = 900;
    for (int32_t& v : cs.relSizes) v = 200;
    doc.docInfo.charShapes.push_back(cs);
    model::Paragraph p = linePara(u"12", 0, 900, 20000);
    p.lineSegs[0].baselineGap = 765;
    doc.sections[0].paragraphs.push_back(p);
    // 본문 위 끝 99.2pt + 7.65pt = 106.9pt 가 기준선이다.
    const std::pair<int, int> rows = inkRows(doc, 60, 200);
    check(rows.second >= 104 && rows.second <= 108, "a larger relative size keeps the stored baseline");
}

void testMultiplicationSignAndHalfBrackets() {
    check(font::HancomMetrics::width(17, 0xD7) == 1000 && font::HancomMetrics::width(17, 0xF7) == 1000,
          "the multiplication sign is a full em wide in HumanMyeongjo");
    check(font::HancomMetrics::width(-1, 0xF0854) == 500 && font::HancomMetrics::width(17, 0xF0855) == 500,
          "Hancom's half-width white corner brackets take half an em");
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    const render::CharStyle& st = ctx.style(0, model::LANG_HANGUL);
    check(st.fonts->hasGlyph(0x300E) && st.fonts->hasGlyph(0x300F), "the fonts have the corner brackets");
    int32_t half[2] = {0, 0};
    int32_t full[2] = {0, 0};
    st.fonts->find(0xF0854, half[0]);
    st.fonts->find(0xF0855, half[1]);
    st.fonts->find(0x300E, full[0]);
    st.fonts->find(0x300F, full[1]);
    check(half[0] == full[0] && half[1] == full[1], "the half-width brackets use the corner bracket glyphs");
    check(st.fonts->hasGlyph(0x2023) || st.fonts->smallTriangle(0x2023) == 0, "the triangular bullet is drawn as a small triangle");
}

void testTightLineSpacingOverlapsLines() {
    // [한글] 줄 정보가 없는 문단의 100% 미만 줄 간격은 다음 문단을 그만큼 위로 당긴다.
    model::Document doc;
    model::ParaShape shape;
    shape.lineSpacingType = model::LineSpacingType::Percent;
    shape.lineSpacing = 80;
    doc.docInfo.paraShapes.push_back(shape);
    doc.docInfo.charShapes.push_back(model::CharShape());
    std::vector<model::Paragraph> list(2);
    list[0].text = u"a";
    list[1].text = u"b";
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    std::vector<std::vector<double>> tops = render::ParagraphRenderer::lineTops(ctx, list, 10000);
    const double step = tops[1][0] - tops[0][0];
    check(std::fabs(step - 800) <= 10, "line spacing below 100% pulls the next paragraph up");
}

void testTableOwnBackground() {
    // [한글] 칸에 배경이 없으면 표 자체의 배경이 보인다.
    model::Document doc;
    doc.sections.resize(1);
    model::BorderFill bf;
    bf.fillType = 1;
    bf.backgroundColor = 0x000000;
    doc.docInfo.borderFills.push_back(bf);
    model::Paragraph p = linePara(std::u16string(1, model::OBJECT_CHAR), 0, 5000, 10000);
    auto t = plainTable(1, 10000, 5000, 1);
    t->borderFillId = 1;
    p.controls.push_back(t);
    doc.sections[0].paragraphs.push_back(p);
    const std::pair<int, int> rows = inkRows(doc, 60, 200);
    check(rows.first >= 98 && rows.first <= 100 && rows.second >= 147 && rows.second <= 150, "a table's own background is painted");
}

void testTopPageNumberAtTopOfHeader() {
    // [한글] 위쪽 쪽 번호는 머리말 영역 맨 위에 놓인 한 줄이다 (기준선 = 위 여백 56.7pt + 8.5pt).
    model::Document doc;
    doc.sections.resize(1);
    auto pn = std::make_shared<model::GenericControl>(model::ControlKind::PageNumberPos, 0);
    pn->pageNumberPosition = 7;
    model::Paragraph p = linePara(std::u16string(1, model::OBJECT_CHAR), 0, 1000, 10000);
    p.controls.push_back(pn);
    doc.sections[0].paragraphs.push_back(p);
    const std::pair<int, int> rows = inkRows(doc, 40, 98);
    check(rows.first >= 56 && rows.second >= 63 && rows.second <= 66, "a top page number is a line at the top of the header area");
}

void testProtectedTableKeepsRows() {
    // [한글] '크기 고정'한 표는 글이 넘쳐도 저장된 행 높이를 지킨다.
    for (int32_t fixed = 0; fixed < 2; fixed++) {
        model::Document doc;
        doc.sections.resize(1);
        auto t = plainTable(2, 10000, 2000, PARA_TOP_BOTTOM | (fixed != 0 ? 1LL << 20 : 0));
        t->cells[0].listIndex = 0;
        t->lists.push_back({linePara(u"a", 0, 1000, 9000), linePara(u"b", 1600, 1000, 9000), linePara(u"c", 3200, 1000, 9000)});
        font::FontManager fonts;
        render::RenderContext ctx(doc, fonts);
        const double height = render::TableRenderer::geometry(ctx, *t).rowY.back();
        check(fixed != 0 ? std::fabs(height - 4000) <= 1 : height > 5000,
              fixed != 0 ? "a table of protected size keeps its rows" : "other rows grow with their text");
    }
    // [한글] 칸(높이 20pt, 119pt 에서 끝남) 아래로 넘친 셋째 줄(131pt ~)도 잘리지 않고 그려진다.
    model::Document doc;
    doc.sections.resize(1);
    model::Paragraph p = linePara(std::u16string(1, model::OBJECT_CHAR), 0, 2000, 10000);
    auto t = plainTable(1, 10000, 2000, PARA_TOP_BOTTOM | (1LL << 20));
    t->cells[0].listIndex = 0;
    t->lists.push_back({linePara(u"a", 0, 1000, 9000), linePara(u"b", 1600, 1000, 9000), linePara(u"c", 3200, 1000, 9000)});
    p.controls.push_back(std::move(t));
    doc.sections[0].paragraphs.push_back(std::move(p));
    check(inkRows(doc, 125, 160).first >= 0, "text running over a protected table's cell is not clipped");
}

void testTableSplitCellByCell() {
    // [한글] 저장된 줄 위치가 칸마다 다른 곳에서 되돌아간 표는 칸마다 그 줄부터 다음 쪽에 놓는다. 다음 행이 들어가지 않으면
    // 앞 행이 쪽 끝까지 늘어나고, 가운데 정렬한 칸은 조각마다 그 안에서 가운데에 놓인다.
    model::Document doc;
    doc.sections.resize(1);
    auto t = plainTable(2, 20000, 0, PARA_TOP_BOTTOM);
    t->cols = 2;
    t->cells.clear();
    auto lines = [](int32_t from, int32_t count, std::vector<model::Paragraph>& out) {
        for (int32_t i = 0; i < count; i++) out.push_back(linePara(u"x", from + i * 1600, 1000, 9000));
    };
    std::vector<model::Paragraph> a, b, c, d;
    lines(0, 40, a);
    lines(300, 5, a);
    lines(0, 39, b);
    lines(0, 10, b);
    lines(0, 35, c);
    lines(0, 1, d);
    t->lists = {a, b, c, d};
    for (int32_t k = 0; k < 4; k++) {
        model::TableCell cell;
        cell.row = k / 2;
        cell.col = k % 2;
        cell.width = 10000;
        cell.height = k < 2 ? 82000 : 56000;
        cell.vertAlign = 1;
        cell.listIndex = k;
        t->cells.push_back(cell);
    }
    t->placement.height = 138000;
    model::Paragraph p = linePara(std::u16string(1, model::OBJECT_CHAR), 0, 1000, 20000);
    p.controls.push_back(t);
    doc.sections[0].paragraphs.push_back(p);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    auto ends = ctx.cellPages.find(t.get());
    check(ends != ctx.cellPages.end() && ends->second.size() == 3, "a table stored split cell by cell is planned in three parts");
    if (ends == ctx.cellPages.end() || ends->second.size() != 3) return;
    const std::vector<double>& rowY = render::TableRenderer::geometry(ctx, *t).rowY;
    check(std::fabs(rowY[1] - ends->second[1]) <= 1, "the row before one that does not fit reaches the page end");
    const std::vector<std::vector<double>>& left = ctx.cellTops[&t->lists[0]];
    const std::vector<std::vector<double>>& right = ctx.cellTops[&t->lists[1]];
    const double cut = ends->second[0];
    check(left[39][0] < cut && left[40][0] >= cut && right[38][0] < cut && right[39][0] >= cut,
          "each cell goes on at its own stored restart");
    // 둘째 조각의 가운데: 왼쪽 5줄(300 ~ 7700)과 오른쪽 10줄(0 ~ 15400)의 가운데가 같다 (저장된 위 간격 300 은 내용에 든다).
    const double leftMiddle = (left[40][0] - 300 + left[44][0] + 1000) / 2;
    const double rightMiddle = (right[39][0] + right[48][0] + 1000) / 2;
    check(std::fabs(leftMiddle - rightMiddle) <= 1 && right[39][0] > cut + 1000, "each part of a centred cell is centred in it");
}

void testHwpxColumnBreakWithColumns(const std::string& dir) {
    // [한글] 단 나누기 문단이 단 정의를 품으면 다단 나누기, 아니면 단 나누기다. 크기 고정(protect)도 읽는다.
    hwpimg::io::ZipReader zip(hwpimg::io::FileUtil::readAll(dir + "/sample.hwpx"));
    std::vector<uint8_t> raw = zip.read("Contents/section0.xml");
    for (int32_t zone = 0; zone < 2; zone++) {
        std::string xml(raw.begin(), raw.end());
        const size_t para = xml.find("<hp:p id=\"1\"");
        const size_t flag = xml.find("columnBreak=\"0\"", para);
        const size_t text = xml.find("<hp:t>", para);
        bool ok = para != std::string::npos && flag != std::string::npos && text != std::string::npos;
        if (ok) {
            xml.insert(text, "<hp:checkBtn caption=\"A\" value=\"UNCHECKED\"><hp:sz width=\"1250\" height=\"1250\" protect=\"1\"/>"
                             "<hp:pos treatAsChar=\"1\"/></hp:checkBtn>");
            if (zone != 0) xml.insert(text, "<hp:ctrl><hp:colPr id=\"\" type=\"NEWSPAPER\" layout=\"LEFT\" colCount=\"2\" sameSz=\"1\" sameGap=\"1000\"/></hp:ctrl>");
            xml.replace(flag, 15, "columnBreak=\"1\"");
            std::unique_ptr<model::Document> doc = api::DocumentLoader::load(hwpxWithSection(dir, xml));
            const model::Paragraph& p = doc->sections[0].paragraphs[1];
            ok = (p.breakType & 0xE) == (zone != 0 ? 0x2 : 0x8);
            bool fixed = false;
            for (const auto& c : p.controls) {
                const model::ObjectPlacement* pl = render::LineLayout::placementOf(*c);
                fixed = fixed || (pl != nullptr && pl->sizeProtected());
            }
            check(fixed, "a protected HWPX object size is read");
        }
        check(ok, zone != 0 ? "an HWPX column break with its own columns starts a column region" : "a plain HWPX column break stays one");
    }
}

void testHwpxTableLinesInPageCoordinates(const std::string& dir) {
    // [한글] 칸 줄 위치가 쪽에서 잰 값인 표는 저장된 줄을 버린다. 한 칸이라도 칸에서 잰 값이면 그대로 둔다.
    hwpimg::io::ZipReader zip(hwpimg::io::FileUtil::readAll(dir + "/sample.hwpx"));
    std::vector<uint8_t> raw = zip.read("Contents/section0.xml");
    for (int32_t paged = 0; paged < 2; paged++) {
        std::string xml(raw.begin(), raw.end());
        const size_t para = xml.find("<hp:p id=\"1\"");
        const size_t text = xml.find("<hp:t>", para);
        if (para == std::string::npos || text == std::string::npos) {
            check(false, "the sample HWPX has a text paragraph");
            return;
        }
        std::string table = "<hp:tbl rowCnt=\"1\" colCnt=\"2\"><hp:sz width=\"8000\" height=\"2000\"/><hp:pos treatAsChar=\"1\"/><hp:tr>";
        for (int32_t col = 0; col < 2; col++) {
            const bool inCell = paged == 0 && col == 1;
            table += "<hp:tc><hp:subList><hp:p><hp:run><hp:t>a</hp:t></hp:run><hp:linesegarray><hp:lineseg textpos=\"0\" vertpos=\"" +
                     std::string(inCell ? "0" : "9000") + "\" vertsize=\"1000\" textheight=\"1000\" baseline=\"850\" spacing=\"0\" horzpos=\"" +
                     std::string(inCell ? "0" : "7000") + "\" horzsize=\"3000\"/></hp:linesegarray></hp:p></hp:subList><hp:cellAddr colAddr=\"" +
                     std::to_string(col) + "\" rowAddr=\"0\"/><hp:cellSz width=\"4000\" height=\"2000\"/></hp:tc>";
        }
        xml.insert(text, table + "</hp:tr></hp:tbl>");
        std::unique_ptr<model::Document> doc = api::DocumentLoader::load(hwpxWithSection(dir, xml));
        size_t lists = 0, lines = 0;
        for (const auto& c : doc->sections[0].paragraphs[1].controls) {
            for (const auto& list : c->lists) {
                lists++;
                for (const model::Paragraph& p : list) lines += p.lineSegs.size();
            }
        }
        check(lists == 2 && lines == (paged != 0 ? 0u : 2u),
              paged != 0 ? "cell lines stored in page coordinates are dropped" : "cell lines stored in the cell are kept");
    }
}

/// [한글] 문단 하나(그리기 글상자 하나와 글 두 줄)짜리 HWP 3.x 문서를 만든다. 둘째 줄은 개체 옆에서 좁아졌다.
/// An HWP 3.x document of one paragraph: a drawing with a text box, and two lines, the second narrowed.
std::vector<uint8_t> smallHwp3(uint8_t paraFlags = 0) {
    auto u16 = [](std::vector<uint8_t>& v, uint32_t x) { v.push_back(x & 0xFF); v.push_back((x >> 8) & 0xFF); };
    auto u32 = [&](std::vector<uint8_t>& v, uint32_t x) { u16(v, x & 0xFFFF); u16(v, x >> 16); };
    auto zeros = [](std::vector<uint8_t>& v, size_t n) { v.insert(v.end(), n, 0); };
    auto listEnd = [&](std::vector<uint8_t>& v) { zeros(v, 43); };
    auto paraHead = [&](std::vector<uint8_t>& v, uint32_t chars, uint32_t lines) {
        v.push_back(0);
        u16(v, chars);
        u16(v, lines);
        zeros(v, 7);
        u16(v, 250);  // 글자 크기 10pt
        zeros(v, 29);
        zeros(v, 187);  // 문단 모양
    };
    std::vector<uint8_t> boxText;
    paraHead(boxText, 2, 0);
    u16(boxText, 'B');
    u16(boxText, 13);
    listEnd(boxText);

    std::vector<uint8_t> drawing;
    u32(drawing, 24);
    zeros(drawing, 24);
    std::vector<uint8_t> head(88, 0);
    head[0] = 2;            // 사각형
    head[13] = 4;           // 폭 1024
    head[17] = 2;           // 높이 512
    head[84 + 2] = 1 << 3;  // 비트 19: 글상자
    u32(head, 0);
    u32(head, static_cast<uint32_t>(boxText.size()));
    head.insert(head.end(), boxText.begin(), boxText.end());
    u32(drawing, static_cast<uint32_t>(head.size()));
    drawing.insert(drawing.end(), head.begin(), head.end());
    u32(drawing, 0);
    u32(drawing, 0);

    std::string sig = "HWP Document File V3.00 \x1a\x01\x02\x03\x04\x05";
    std::vector<uint8_t> out(sig.begin(), sig.end());
    std::vector<uint8_t> di;
    zeros(di, 6);
    u16(di, 21047);  // 용지 높이, 폭
    u16(di, 14882);
    u16(di, 1000);
    u16(di, 1000);
    u16(di, 2000);  // 왼쪽, 오른쪽 여백: 단 폭 10882
    u16(di, 2000);
    di.resize(128, 0);
    di[100] = 5;    // 각주 시작 번호
    di[104] = 100;  // 본문과 구분선, 구분선과 각주, 각주와 각주 사이
    di[106] = 50;
    di[108] = 25;
    out.insert(out.end(), di.begin(), di.end());
    zeros(out, 1008);
    zeros(out, 7 * 2 + 2);  // 글꼴 이름과 스타일 없음
    const size_t bodyPara = out.size();
    paraHead(out, 4 + 4 + 1, 2);
    out[bodyPara + 6] = paraFlags;
    const uint32_t lines[2][7] = {{0, 0, 250, 0, 0, 0, 10881}, {6, 0, 250, 400, 0, 0, 7000}};
    for (const auto& l : lines) {
        for (uint32_t v : l) u16(out, v);
    }
    u16(out, 11);  // 그림 개체
    u32(out, 0);
    u16(out, 11);
    std::vector<uint8_t> info(348, 0);
    info[0] = drawing.size() & 0xFF;
    info[1] = static_cast<uint8_t>(drawing.size() >> 8);
    info[74] = 3;
    out.insert(out.end(), info.begin(), info.end());
    out.insert(out.end(), drawing.begin(), drawing.end());
    listEnd(out);  // 캡션
    for (char c : std::string("abcd")) u16(out, static_cast<uint32_t>(c));
    u16(out, 13);
    listEnd(out);
    return out;
}

void testHwp3LineEdgeAndInnerTextBox() {
    std::unique_ptr<model::Document> doc = hwp3::Hwp3Parser::parse(smallHwp3());
    const std::vector<model::Paragraph>& paras = doc->sections[0].paragraphs;
    check(paras.size() == 1 && paras[0].lineSegs.size() == 2, "the small HWP 3.x document has one paragraph of two lines");
    if (paras.size() != 1 || paras[0].lineSegs.size() != 2) return;
    check(paras[0].lineSegs[0].segmentWidth >= 10881 * 4 && paras[0].lineSegs[1].segmentWidth == 7000 * 4,
          "an HWP 3.x line beside an object ends at its stored right edge");
    bool text = false;
    for (const auto& c : paras[0].controls) {
        for (const auto& child : c->children) {
            text = text || (child->lists.size() == 1 && child->lists[0].size() == 1 && child->lists[0][0].text == u"B");
        }
    }
    check(text, "an HWP 3.x text box stored inside the object header keeps its text");
}

void testHwp3NotesAndProtection() {
    // [한글] 한글 3.x 규격 표 3 의 각주 설정과 표 11 의 문단 보호 플래그.
    std::unique_ptr<model::Document> doc = hwp3::Hwp3Parser::parse(smallHwp3(0x40 | 0x08));
    const model::NoteShape& fn = doc->sections[0].footnoteShape;
    check(fn.aboveLine == 400 && fn.belowLine == 200 && fn.betweenNotes == 100, "HWP 3.x footnote gaps come from their own fields");
    check(fn.suffix == 0, "an HWP 3.x footnote number without ')' has no suffix");
    const model::Paragraph& para = doc->sections[0].paragraphs[0];
    auto nn = std::dynamic_pointer_cast<model::GenericControl>(para.controls[0]);
    check(nn && nn->kind() == model::ControlKind::NewNumber && nn->numberType == 1 && nn->newNumber == 5,
          "HWP 3.x footnotes begin at the stored number");
    int64_t attr = doc->docInfo.paraShapes[static_cast<size_t>(para.paraShapeId)].attr1;
    // [한글] 문단 보호(0x08)는 줄을 함께 두는 것까지만 뜻한다: '다음 문단과 함께'(비트 17)는 켜지 않는다.
    check(((attr >> 16) & 7) == 5, "HWP 3.x widow and block protection flags reach the paragraph shape");
}

void testSectionStartNumbersAndRelativeSizes() {
    // [한글] 구역의 시작 번호는 새 번호 컨트롤이 되고, 비율로 적힌 개체 크기는 길이가 된다.
    model::Document doc;
    doc.sections.resize(1);
    model::Section& sec = doc.sections[0];
    sec.pageDef.width = 60000;
    sec.pageDef.height = 80000;
    sec.pageDef.marginLeft = 5000;
    sec.pageDef.marginRight = 5000;
    model::Paragraph p = linePara(u"x", 0, 1000, 50000);
    auto shape = std::make_shared<model::GenericControl>(model::ControlKind::Shape, 0);
    shape->hasPlacement = true;
    shape->placement.width = 5000;  // 50 %
    shape->placement.widthRelTo = 1;
    shape->placement.height = 2500;  // 25 %
    shape->placement.heightRelTo = 0;
    p.controls.push_back(shape);
    sec.paragraphs.push_back(p);
    auto def = std::make_shared<model::SectionDefControl>();
    def->startNumbers[0] = 11;
    sec.sectionDef = def;
    model::finishSections(doc);
    auto nn = std::dynamic_pointer_cast<model::GenericControl>(sec.paragraphs[0].controls[0]);
    check(nn && nn->kind() == model::ControlKind::NewNumber && nn->numberType == 0 && nn->newNumber == 11,
          "the page number a section starts with is applied");
    check(shape->placement.width == 25000 && shape->placement.height == 20000 && shape->placement.widthRelTo == 4,
          "object sizes in percent of the page and paper become lengths");
}

void testNewNumberRestartsFootnotes() {
    // [한글] 각주 '새 번호로 시작'은 그 뒤 첫 각주부터 적용된다.
    model::Document doc;
    doc.sections.resize(1);
    std::vector<std::shared_ptr<model::GenericControl>> notes;
    for (int32_t i = 0; i < 4; i++) {
        model::Paragraph p = linePara(u"x" + std::u16string(1, model::FIELD_CHAR), i * 1600, 1000, 10000);
        if (i == 2) {
            auto nn = std::make_shared<model::GenericControl>(model::ControlKind::NewNumber, 0);
            nn->numberType = 1;
            nn->newNumber = 1;
            doc.sections[0].paragraphs.back().controls.push_back(nn);
        }
        auto note = std::make_shared<model::GenericControl>(model::ControlKind::Footnote, model::ctrlId('f', 'n', ' ', ' '));
        note->lists.push_back({linePara(u"n", 0, 900, 10000)});
        p.controls.push_back(note);
        doc.sections[0].paragraphs.push_back(p);
        notes.push_back(note);
    }
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    pager.paginate();
    check(ctx.noteNumbers[notes[0].get()] == 1 && ctx.noteNumbers[notes[1].get()] == 2 &&
              ctx.noteNumbers[notes[2].get()] == 1 && ctx.noteNumbers[notes[3].get()] == 2,
          "a new footnote number restarts the notes after it");
}

void testPageNumberStartsAtZero() {
    model::Document doc;
    doc.sections.resize(1);
    model::Paragraph first = linePara(u"x", 0, 1000, 10000);
    auto nn = std::make_shared<model::GenericControl>(model::ControlKind::NewNumber, 0);
    nn->numberType = 0;
    nn->newNumber = 0;
    first.controls.push_back(nn);
    model::Paragraph second = linePara(u"y", 0, 1000, 10000);
    second.breakType = 4;
    doc.sections[0].paragraphs = {first, second};
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    check(pages.size() == 2 && pages[0].pageNumber == 0 && pages[1].pageNumber == 1, "a new page number of 0 stays 0");
    check(render::RenderContext::formatNumber(0, 0) == u"0", "number 0 prints as 0");
}

void testPageHideInsideGroupedTextBox() {
    // [한글] 묶은 개체 속 글상자에 든 '쪽 번호 감추기'도 그 쪽에 적용된다.
    model::Document doc;
    doc.sections.resize(1);
    auto hide = std::make_shared<model::GenericControl>(model::ControlKind::PageHide, 0);
    hide->hideFlags = 32;
    model::Paragraph inner = linePara(u"t", 0, 1000, 5000);
    inner.controls.push_back(hide);
    auto box = std::make_shared<model::GenericControl>(model::ControlKind::Shape, 0);
    box->lists.push_back({inner});
    auto group = std::make_shared<model::GenericControl>(model::ControlKind::Shape, 0);
    group->hasPlacement = true;
    group->placement.attr = 1;
    group->placement.width = 5000;
    group->placement.height = 1000;
    group->children.push_back(box);
    model::Paragraph p = linePara(std::u16string(1, model::OBJECT_CHAR), 0, 1000, 10000);
    p.controls.push_back(group);
    doc.sections[0].paragraphs.push_back(p);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    check(pages.size() == 1 && (pages[0].hideFlags & 32) != 0, "a page-number hide inside a grouped text box applies to its page");
}

void testFullPageLinesAtSameSpotTakeTwoPages() {
    // [한글] 쪽 높이만 한 줄이 '문단 위 여백' 자리에 거듭 저장돼 있으면 쪽마다 하나씩 놓는다.
    model::Document doc;
    doc.sections.resize(1);
    model::ParaShape shape;
    shape.spacingBefore = 284;
    doc.docInfo.paraShapes.push_back(shape);
    const int32_t h = static_cast<int32_t>(defaultBodyHeight(doc.sections[0])) - 284;
    for (int32_t i = 0; i < 2; i++) {
        model::Paragraph p = linePara(std::u16string(1, model::OBJECT_CHAR), 284, h, 10000);
        p.controls.push_back(plainTable(1, 10000, h, 1));
        doc.sections[0].paragraphs.push_back(p);
    }
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    check(pages.size() == 2 && pages[0].lines.size() == 1 && pages[1].lines.size() == 1,
          "page-high lines stored at the same spot take a page each");
}

void testOwnTablesStoredStackedDoNotOverlap() {
    model::Document doc;
    doc.sections.resize(1);
    model::Paragraph p = linePara(std::u16string(2, model::OBJECT_CHAR) + u"x", 9000, 1000, 10000);
    p.controls.push_back(plainTable(1, 10000, 4000, PARA_TOP_BOTTOM | (1LL << 14)));
    p.controls.push_back(plainTable(1, 10000, 5000, PARA_TOP_BOTTOM | (1LL << 14)));
    doc.sections[0].paragraphs.push_back(p);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    check(pages.size() == 1 && pages[0].blocks.size() == 2 && pages[0].blocks[1].y >= pages[0].blocks[0].y + 4000 - 1,
          "tables stored one below the other do not overlap even when overlap is allowed");
}

void testRestartedTableDoesNotStartOverEarlierObject() {
    // [한글] 앞 문단의 표가 쪽을 거의 채우면, 새 쪽에서 시작하게 저장된 나눌 수 있는 표를 그 위에 겹쳐 시작하지 않는다.
    model::Document doc;
    doc.sections.resize(1);
    const int32_t bodyH = static_cast<int32_t>(defaultBodyHeight(doc.sections[0]));
    model::Paragraph a = linePara(std::u16string(1, model::OBJECT_CHAR) + u"x", 0, 40000, 10000);
    auto big = plainTable(1, 10000, bodyH - 46000, PARA_TOP_BOTTOM);
    big->placement.vertOffset = 43000;
    a.controls.push_back(big);
    model::Paragraph b = linePara(std::u16string(1, model::OBJECT_CHAR), 0, 1000, 10000);
    b.controls.push_back(plainTable(10, 10000, 2000, PARA_TOP_BOTTOM | (1LL << 14)));
    doc.sections[0].paragraphs = {a, b};
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    check(pages.size() == 2 && pages[0].blocks.size() == 1 && pages[1].blocks.size() == 1,
          "a table stored on the next page does not start over an earlier paragraph's table");
}

void testInlineTablesAtTopOfCellFollowEachOther() {
    model::Document doc;
    doc.sections.resize(1);
    std::vector<model::Paragraph> list;
    for (int32_t i = 0; i < 2; i++) {
        model::Paragraph p = linePara(std::u16string(1, model::OBJECT_CHAR), 0, 5000, 10000);
        p.controls.push_back(plainTable(1, 10000, 5000, 1));
        list.push_back(p);
    }
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    std::vector<std::vector<double>> tops = render::ParagraphRenderer::lineTops(ctx, list, 10000);
    check(tops.size() == 2 && tops[1].size() == 1 && tops[1][0] >= tops[0][0] + 5000 - 1,
          "inline tables both stored at the top of a cell follow each other");
}

void testRowGrowsForLoneNestedTable() {
    // [한글] 글 없이 위아래 배치 표만 품은 칸은 저장 높이가 낡았으면 그 표에 맞춰 커진다.
    model::Document doc;
    doc.sections.resize(1);
    model::TableControl outer;
    outer.rows = 1;
    outer.cols = 1;
    outer.placement.attr = PARA_TOP_BOTTOM;
    outer.placement.width = 20000;
    outer.placement.height = 4333;
    model::TableCell cell;
    cell.width = 20000;
    cell.height = 4333;
    cell.listIndex = 0;
    outer.cells.push_back(cell);
    model::Paragraph p = linePara(std::u16string(1, model::OBJECT_CHAR), 0, 1100, 20000);
    p.controls.push_back(plainTable(17, 19000, 1282, PARA_TOP_BOTTOM));
    outer.lists.push_back({p});
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    check(render::TableRenderer::geometry(ctx, outer).rowY.back() >= 17 * 1282, "a row grows to hold the only table of its cell");
}

void testWideTableSkipsCoveredColumn() {
    // [한글] 두 단을 덮은 표 다음의, 두 단 폭 표를 품은 문단은 둘째 단이 아니라 다음 쪽 첫 단에서 시작한다.
    model::Document doc;
    doc.sections.resize(1);
    const int64_t square = (2LL << 3) | (1LL << 13);
    const int32_t bodyH = static_cast<int32_t>(defaultBodyHeight(doc.sections[0]));
    model::Paragraph a = linePara(std::u16string(1, model::OBJECT_CHAR), bodyH - 1200, 1000, 20000);
    auto cold = std::make_shared<model::GenericControl>(model::ControlKind::ColumnDef, model::ctrlId('c', 'o', 'l', 'd'));
    cold->columnCount = 2;
    cold->columnGap = 1000;
    a.controls.push_back(cold);
    auto t1 = plainTable(1, 42000, bodyH - 3000, square);
    a.controls.push_back(t1);
    model::Paragraph b = linePara(std::u16string(1, model::OBJECT_CHAR), 0, 1000, 0);
    auto t2 = plainTable(1, 42000, 7000, square);
    b.controls.push_back(t2);
    doc.sections[0].paragraphs = {a, b};
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    check(pages.size() == 2 && pages[0].blocks.size() == 1 && pages[1].blocks.size() == 1 &&
              pages[1].blocks[0].control == t2.get(),
          "a table wider than its column skips a column that is already covered");
}

void testLongFootnoteWithoutRoomMovesWhole() {
    // [한글] 앞 각주 아래에 첫 줄도 못 들어가는 긴 각주는 통째로 다음 쪽으로 간다.
    model::Document doc;
    doc.sections.resize(1);
    const int32_t bodyH = static_cast<int32_t>(defaultBodyHeight(doc.sections[0]));
    const int32_t longLines = bodyH / 3 / 1000;
    model::Paragraph p = linePara(u"x" + std::u16string(2, model::FIELD_CHAR), 0, 1000, 10000);
    for (int32_t n = 0; n < 2; n++) {
        auto note = std::make_shared<model::GenericControl>(model::ControlKind::Footnote, model::ctrlId('f', 'n', ' ', ' '));
        std::vector<model::Paragraph> list;
        for (int32_t i = 0; i < (n == 0 ? 3 : longLines); i++) list.push_back(linePara(u"n", i * 1000, 1000, 10000));
        note->lists.push_back(list);
        p.controls.push_back(note);
    }
    const model::NoteShape& ns = doc.sections[0].footnoteShape;
    p.lineSegs[0].vertPos = bodyH - 1000 - (ns.aboveLine + ns.belowLine + 3000) - ns.betweenNotes - 500;
    doc.sections[0].paragraphs.push_back(linePara(u"x", 0, p.lineSegs[0].vertPos, 10000));  // 첫 줄은 쪽 맨 위에서 시작
    splitLine(doc.sections[0].paragraphs.back(), 4);
    doc.sections[0].paragraphs.push_back(p);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    check(pages.size() == 2 && pages[0].notes.size() == 1 && pages[1].notes.size() == 1 && pages[1].notes[0].number == 2,
          "a long footnote with no room for a line moves whole to the next page");
}

void testFacingPagesSwapMargins() {
    // [한글] 맞쪽 편집은 짝수 쪽에서 왼쪽과 오른쪽 여백을 바꾼다. Facing pages swap the side margins on even pages.
    model::Document doc;
    doc.sections.resize(1);
    model::Section& sec = doc.sections[0];
    sec.pageDef.marginLeft = 9000;
    sec.pageDef.marginRight = 4000;
    sec.pageDef.attr = 1 << 1;
    sec.paragraphs.push_back(linePara(u"x", 0, 1000, 10000));
    sec.paragraphs.push_back(linePara(u"y", 0, 1000, 10000));
    sec.paragraphs[1].breakType = 4;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    std::vector<layout::PageLayout> pages = layout::Paginator(ctx).paginate();
    check(pages.size() == 2 && std::fabs(pages[0].bodyX - 9000) < 1 && std::fabs(pages[1].bodyX - 4000) < 1,
          "facing pages swap their side margins on even pages");
}

void testStaleFirstLineStartsAtTop() {
    // [한글] 구역의 첫 줄이 밀어낸 개체 없이 한참 아래에 저장돼 있으면 낡은 배치이므로 쪽 맨 위에서 시작한다.
    // A section's first line stored far down with nothing pushing it starts at the top.
    model::Document doc;
    doc.sections.resize(1);
    model::Section& sec = doc.sections[0];
    sec.paragraphs.push_back(linePara(u"x", 20000, 1000, 10000));
    sec.paragraphs.push_back(linePara(u"y", 21600, 1000, 10000));
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    std::vector<layout::PageLayout> pages = layout::Paginator(ctx).paginate();
    check(pages.size() == 1 && pages[0].lines.size() == 2 && std::fabs(pages[0].lines[0].y - pages[0].bodyY) < 1,
          "a first line stored far below the top starts at the top");
}

void testForeignLayoutIsBrokenAgain() {
    // [한글] 쪽을 나눈 적이 없이 본문 아래로 이어지는 저장 배치는 쓰지 않고 다시 나눈다.
    // A layout running on past the body was never paginated: it is laid out again.
    model::Document doc;
    doc.sections.resize(1);
    model::Section& sec = doc.sections[0];
    const double bodyH = defaultBodyHeight(sec);
    const int32_t n = static_cast<int32_t>(bodyH * 2.5 / 1600);
    for (int32_t i = 0; i < n; i++) sec.paragraphs.push_back(linePara(u"x", i * 1600, 1000, 10000));
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    std::vector<layout::PageLayout> pages = layout::Paginator(ctx).paginate();
    size_t lines = 0;
    bool inside = true;
    for (const layout::PageLayout& p : pages) {
        lines += p.lines.size();
        for (const auto& l : p.lines) inside = inside && l.y >= p.bodyY - 1 && l.y + 900 <= p.bodyY + p.bodyHeight;
    }
    check(pages.size() == 3 && lines == static_cast<size_t>(n) && inside, "a layout never paginated is laid out again");
}

void testEndMarkCountsInLastLineHeight() {
    // [한글] 문단 끝 표시의 글자 크기도 마지막 줄 높이에 든다. The end mark's size counts in the last line's height.
    model::Document doc;
    doc.docInfo.charShapes.resize(2);
    doc.docInfo.charShapes[0].baseSize = 1000;
    doc.docInfo.charShapes[1].baseSize = 2000;
    model::Paragraph p;
    p.text = u"ab";
    p.charShapeRuns.push_back({0, 0});
    p.charShapeRuns.push_back({2, 1});
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    std::vector<model::LineSeg> segs = render::LineBreaker::breakLines(ctx, p, 30000);
    check(segs.size() == 1 && segs[0].lineHeight == 2000, "the paragraph end mark counts in the last line's height");
}

void testSplitTableLeavesCaptionRoom() {
    // [한글] 아래 캡션이 있는 표가 나뉘면 조각마다 캡션 자리를 비운다. 칸 단위로 나누는 표만 그렇다.
    // Every part of a split table leaves room for the caption below it.
    model::Document doc;
    doc.sections.resize(1);
    auto t = plainTable(3, 10000, 1000, 1LL << 21);
    t->caption.side = 3;
    t->caption.gap = 850;
    t->caption.list = 0;
    t->lists.push_back({linePara(u"c", 0, 1000, 10000)});
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    check(std::fabs(render::TableRenderer::captionRoom(ctx, *t) - 1850) < 1, "a split table leaves room for its bottom caption");
    t->pageBreak = 1;
    check(render::TableRenderer::captionRoom(ctx, *t) == 0, "a table split between rows leaves no caption room");
}

/// 그림 하나만 떠 있는 한 칸짜리 표. A one-cell table holding only a floating picture.
std::shared_ptr<model::TableControl> pictureTable(int32_t rowHeight, int32_t pictureHeight, int32_t captionHeight) {
    auto t = plainTable(1, 20000, rowHeight, PARA_TOP_BOTTOM);
    auto pic = std::make_shared<model::PictureControl>();
    pic->placement.attr = PARA_TOP_BOTTOM;
    pic->placement.width = 10000;
    pic->placement.height = pictureHeight;
    if (captionHeight > 0) {
        pic->caption.side = 3;
        pic->caption.gap = 850;
        pic->caption.list = 0;
        pic->lists.push_back({linePara(u"c", 0, captionHeight, 10000)});
    }
    model::Paragraph p = linePara(std::u16string(1, model::OBJECT_CHAR), 0, 1000, 20000);
    p.controls.push_back(pic);
    t->lists.push_back({p});
    t->cells[0].listIndex = 0;
    return t;
}

void testCellPictureCaptionTakesRoom() {
    // [한글] 칸 속 그림의 캡션도 칸 높이에 든다. The caption of a picture in a cell counts for the row's height.
    model::Document doc;
    doc.sections.resize(1);
    font::FontManager fonts;
    auto plain = pictureTable(1000, 8000, 0);
    auto captioned = pictureTable(1000, 8000, 2000);
    render::RenderContext ctx(doc, fonts);
    const double a = render::TableRenderer::geometry(ctx, *plain).rowY.back();
    const double b = render::TableRenderer::geometry(ctx, *captioned).rowY.back();
    check(std::fabs(a - 8000) < 1 && std::fabs(b - a - 2850) < 1, "a caption in a cell takes room below its picture");
}

void testCellPictureIsNotCutInHalf() {
    // [한글] 칸 맨 위의 그림은 쪽 끝에서 반으로 잘리지 않는다: 표가 다음 쪽에서 시작한다.
    // A picture at the top of a cell is not cut in half at the page's end: the table starts on the next page.
    model::Document doc;
    doc.sections.resize(1);
    model::Section& sec = doc.sections[0];
    const int32_t bodyH = static_cast<int32_t>(defaultBodyHeight(sec));
    model::Paragraph filler = linePara(u"abcd", 0, bodyH - 10000, 20000);
    splitLine(filler, 4);
    sec.paragraphs.push_back(filler);
    model::Paragraph owner = linePara(std::u16string(1, model::OBJECT_CHAR), bodyH - 10000, 1000, 20000);
    owner.controls.push_back(pictureTable(20000, 20000, 0));
    sec.paragraphs.push_back(owner);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    std::vector<layout::PageLayout> pages = layout::Paginator(ctx).paginate();
    check(pages.size() == 2 && pages[0].blocks.empty() && pages[1].blocks.size() == 1 && pages[1].blocks[0].sliceTop <= 0,
          "a picture in a cell is not cut at the page's end");
}

void testSavedSplitPictureRowShrinks() {
    // [한글] 쪽 끝에서 나뉘어 저장된 그림 한 칸 표의 행은 그림 높이다 (저장된 칸 높이에는 앞 쪽의 빈 자리가 들어 있다).
    // The row of a one-picture table saved split takes the picture's height.
    model::Document doc;
    doc.sections.resize(1);
    font::FontManager fonts;
    auto split = pictureTable(30000, 20000, 0);
    split->placement.height = 12000;
    auto whole = pictureTable(30000, 20000, 0);
    render::RenderContext ctx(doc, fonts);
    ctx.bodyHeight = 60000;
    check(std::fabs(render::TableRenderer::geometry(ctx, *split).rowY.back() - 20000) < 1 &&
              std::fabs(render::TableRenderer::geometry(ctx, *whole).rowY.back() - 30000) < 1,
          "a picture row saved split takes the picture's height");
}

void testLineBreaksBesideInlinePicture() {
    // [한글] 글자처럼 놓인 그림 앞뒤에서는 낱말 중간이라도 줄을 나눈다. A line may break beside an inline picture.
    model::Document doc;
    doc.docInfo.charShapes.resize(1);
    doc.docInfo.charShapes[0].baseSize = 1000;
    model::Paragraph p;
    p.text = u"word";
    p.text += model::OBJECT_CHAR;
    p.charShapeRuns.push_back({0, 0});
    auto pic = std::make_shared<model::PictureControl>();
    pic->placement.attr = 1;
    pic->placement.width = 9500;
    pic->placement.height = 3000;
    p.controls.push_back(pic);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    std::vector<model::LineSeg> segs = render::LineBreaker::breakLines(ctx, p, 10000);
    check(segs.size() == 2 && segs[1].textStart == 4, "a line breaks before an inline picture that does not fit");
}

void testParaHeads() {
    // Outline numbers count per level and restart deeper levels; bullets show their character.
    model::Document doc;
    doc.sections.resize(1);
    doc.sections[0].outlineNumberingId = 1;
    model::Numbering nb;
    nb.levels[0].format = u"^1.";
    nb.levels[1].format = u"^2.";
    nb.levels[1].numberFormat = 8;  // Hangul syllables
    nb.levels[2].format = u"(^3)";  // 이 수준 번호만 (^N 은 윗단계를 이어 쓴 번호: testFullNumberFormat)
    nb.levels[2].numberFormat = 1;  // circled digits
    doc.docInfo.numberings.push_back(nb);
    model::Bullet bullet;
    bullet.bulletChar = 0xF06C;  // symbol-font black circle
    doc.docInfo.bullets.push_back(bullet);
    const int32_t levels[6] = {0, 1, 1, 2, 0, 1};
    for (int32_t level : levels) {
        model::ParaShape ps;
        ps.attr1 = (1LL << 23) | (static_cast<int64_t>(level) << 25);
        doc.docInfo.paraShapes.push_back(ps);
    }
    model::ParaShape bulletShape;
    bulletShape.attr1 = 3LL << 23;
    bulletShape.numberingId = 1;
    doc.docInfo.paraShapes.push_back(bulletShape);
    for (int32_t i = 0; i < 7; i++) {
        model::Paragraph para;
        para.text = u"x";
        para.paraShapeId = i;
        doc.sections[0].paragraphs.push_back(para);
    }
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    const char16_t* want[7] = {u"1.", u"\uAC00.", u"\uB098.", u"(\u2460)", u"2.", u"\uAC00.", u"\u25CF"};
    bool ok = true;
    for (int32_t i = 0; i < 7; i++) {
        const render::RenderContext::ParaHeadText* h = ctx.paraHead(doc.sections[0].paragraphs[static_cast<size_t>(i)]);
        if (h == nullptr || h->text != want[i]) ok = false;
    }
    check(ok, "outline numbers and bullets");
    check(render::RenderContext::formatNumber(3, 12) == u"\uC0BC" && render::RenderContext::formatNumber(12, 13) == u"\u5341\u4E8C",
          "Hangul and ideograph number words");
}

void testVerticalSectionSwapsBody() {
    // [한글] 세로쓰기 구역의 쪽은 본문 폭과 높이를 바꿔 배치한다 (줄 길이 = 본문 높이). 여백은 한컴 2024처럼
    // 돌아간다: 위·아래 여백이 오른쪽·왼쪽 끝, 왼쪽·오른쪽 여백과 머리말·꼬리말이 위·아래 끝. 다음 가로쓰기
    // 구역의 쪽은 원래대로다.
    // Pages of a vertically written section are laid out with the body's width and height swapped.
    model::Document doc;
    doc.sections.resize(2);
    auto def = std::make_shared<model::SectionDefControl>();
    def->textDirection = 1;
    doc.sections[0].sectionDef = def;
    doc.sections[1].sectionDef = std::make_shared<model::SectionDefControl>();
    model::Paragraph para;
    para.text = u"a";
    doc.sections[0].paragraphs = {para};
    doc.sections[1].paragraphs = {para};
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    const model::PageDef& pd = doc.sections[0].pageDef;
    bool ok = pages.size() == 2 && pages[0].vertical && !pages[1].vertical &&
              std::fabs(pages[0].bodyWidth - (pd.paperHeight() - pd.marginLeft - pd.marginGutter - pd.marginRight -
                                              pd.marginHeader - pd.marginFooter)) < 1 &&
              std::fabs(pages[0].bodyHeight - (pd.paperWidth() - pd.marginTop - pd.marginBottom)) < 1 &&
              std::fabs(pages[0].bodyX - pd.marginBottom) < 1 &&
              std::fabs(pages[0].bodyY - (pd.marginLeft + pd.marginGutter + pd.marginHeader)) < 1 &&
              std::fabs(pages[1].bodyX - (pd.marginLeft + pd.marginGutter)) < 1;
    check(ok, "a vertically written section swaps the body for layout");
}

void testMasterPages() {
    // Odd pages take the odd master page, even pages fall back to the one for every page;
    // a later section without master pages keeps them.
    model::Document doc;
    doc.sections.resize(2);
    auto def = std::make_shared<model::SectionDefControl>();
    def->lists.resize(2);
    def->masterPageTypes = {0, 2};
    doc.sections[0].sectionDef = def;
    model::Paragraph first;
    first.text = u"a";
    model::Paragraph second = first;
    second.breakType = 4;  // new page
    doc.sections[0].paragraphs = {first, second};
    doc.sections[1].paragraphs = {second};
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    check(pages.size() == 3 && pages[0].masterPage == &def->lists[1] && pages[1].masterPage == &def->lists[0] &&
              pages[2].masterPage == &def->lists[1],
          "master pages by page parity, kept across sections");
}

void testLastAndOptionalMasterPages() {
    // [한글] '마지막 쪽' 바탕쪽은 구역의 마지막 쪽에, '임의 쪽' 바탕쪽은 구역 안 지정한 번째 쪽에 쓰고
    // ('겹치게 하기'면 원래 바탕쪽 위에 겹침), 다음 구역의 바탕쪽은 앞 구역 마지막 쪽에 쓰지 않는다.
    // Last-page and optional master pages; a new section's masters stay off the previous section.
    model::Document doc;
    doc.sections.resize(2);
    auto def = std::make_shared<model::SectionDefControl>();
    def->lists.resize(3);
    def->masterPageTypes = {0, 4, 3};
    def->masterPageNumbers = {0, 2, 0};
    def->masterPageDuplicate = {0, 1, 0};
    doc.sections[0].sectionDef = def;
    auto next = std::make_shared<model::SectionDefControl>();
    next->lists.resize(1);
    next->masterPageTypes = {0};
    doc.sections[1].sectionDef = next;
    model::Paragraph first;
    first.text = u"a";
    model::Paragraph more = first;
    more.breakType = 4;  // new page
    doc.sections[0].paragraphs = {first, more, more};
    doc.sections[1].paragraphs = {first};
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    check(pages.size() == 4 && pages[0].masterPage == &def->lists[0] && pages[0].masterPageOver == nullptr &&
              pages[1].masterPage == &def->lists[0] && pages[1].masterPageOver == &def->lists[1] &&
              pages[2].masterPage == &def->lists[2] && pages[3].masterPage == &next->lists[0],
          "last-page and optional master pages, new section's masters start on its own page");
}

void testTextBelowGrownTable() {
    // A table placed above and below text comes out taller than the stored layout had it;
    // the next paragraph moves below it instead of overlapping it.
    model::Document doc;
    doc.sections.resize(1);
    model::Section& sec = doc.sections[0];
    auto table = std::make_shared<model::TableControl>();
    table->placement.attr = (2 << 3) | (1LL << 21);  // relative to the paragraph, top and bottom
    table->placement.width = 10000;
    table->placement.height = 2000;
    table->rows = 1;
    table->cols = 1;
    model::TableCell cell;
    cell.width = 10000;
    cell.height = 20000;  // the row is taller than the stored object height
    table->cells.push_back(cell);
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.lineSpacing = 600;
    seg.segmentWidth = 10000;
    model::Paragraph anchor;
    anchor.text = std::u16string(1, model::OBJECT_CHAR);
    anchor.controls.push_back(table);
    anchor.lineSegs.push_back(seg);
    model::Paragraph after;
    after.text = u"after";
    seg.vertPos = 3000;  // stored just below the stored table height
    after.lineSegs.push_back(seg);
    sec.paragraphs = {anchor, after};
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    bool ok = !pages.empty() && pages[0].lines.size() == 2 && pages[0].blocks.size() == 1;
    if (ok) {
        double tableBottom = pages[0].blocks[0].y + 20000;
        ok = pages[0].lines[1].y >= tableBottom - 1;
    }
    check(ok, "text after a grown table goes below it");
}

void testSplitListPositions() {
    // A cell list whose stored positions start again at 0 where the authoring program split it
    // across pages runs on after the previous line.
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    std::vector<model::Paragraph> list(3);
    int32_t vps[3] = {0, 1300, 0};
    for (int i = 0; i < 3; i++) {
        model::LineSeg seg;
        seg.vertPos = vps[i];
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.lineSpacing = 300;
        list[static_cast<size_t>(i)].text = u"x";
        list[static_cast<size_t>(i)].lineSegs.push_back(seg);
    }
    std::vector<std::vector<double>> tops = render::ParagraphRenderer::lineTops(ctx, list, 10000);
    check(tops.size() == 3 && tops[2].size() == 1 && std::fabs(tops[2][0] - 2600) < 0.5, "split list positions run on");
    check(std::fabs(render::ParagraphRenderer::listHeight(ctx, list, 10000) - 3600) < 0.5, "split list height");
}

void testNestedTableCutAtRows() {
    // 여러 쪽에 걸친 칸 안의 한 쪽보다 긴 표는 글만 있는 행의 위 경계에서 잘린다 (행 가운데를
    // 가로지르지 않는다). A table taller than a page inside a page-spanning cell is cut at the top
    // of the text row crossing the page end.
    auto inner = std::make_shared<model::TableControl>();
    inner->rows = 40;
    inner->cols = 1;
    inner->placement.attr = (2LL << 3) | (1LL << 21);  // 문단 기준, 위아래 배치
    inner->placement.width = 3000;
    inner->placement.height = 40000;
    for (int32_t r = 0; r < 40; r++) {
        model::TableCell cell;
        cell.row = r; cell.width = 3000; cell.height = 1000;
        inner->cells.push_back(cell);
    }
    model::Paragraph host;
    host.text = std::u16string(1, model::OBJECT_CHAR);
    host.controls.push_back(inner);
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.segmentWidth = 4000;
    seg.vertPos = 1600;
    host.lineSegs.push_back(seg);
    // 칸 맨 위의 개체는 자르는 위치 계산에서 빠지므로 앞에 글 한 줄을 둔다.
    model::Paragraph lead;
    lead.text = u"x";
    seg.vertPos = 0;
    lead.lineSegs.push_back(seg);
    model::TableControl outer;
    outer.rows = 1;
    outer.cols = 1;
    outer.pageBreak = 2;
    outer.placement.width = 5000;
    outer.placement.height = 45000;
    model::TableCell big;
    big.width = 5000; big.height = 45000; big.listIndex = 0;
    outer.cells = {big};
    outer.lists.push_back({lead, host});
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    double a = render::TableRenderer::cut(ctx, outer, 0, 10500, 20000);
    double b = render::TableRenderer::cut(ctx, outer, 0, 10530, 20000);
    check(std::fabs(a - b) < 0.5 && a < 10500 - 0.5, "table in a page-spanning cell is cut at its row boundary");
}

void testNestedBoxSplitsBetweenLines() {
    // [한글] 여러 쪽에 걸친 칸 안에 나뉘어도 되는(pageBreak 2) 한 행짜리 상자 표가 쪽 끝에 걸리면
    // 한컴 2024는 상자를 통째로 다음 쪽으로 넘기지 않고 상자 안의 줄 사이에서 자른다.
    // A splittable one-row box table inside a page-spanning cell is cut between its lines.
    auto inner = std::make_shared<model::TableControl>();
    inner->rows = 1;
    inner->cols = 1;
    inner->pageBreak = 2;
    inner->placement.attr = (2LL << 3) | (1LL << 21);  // 문단 기준, 위아래 배치
    inner->placement.width = 4000;
    inner->placement.height = 20000;
    model::Paragraph text;
    text.text = u"x";
    model::LineSeg line;
    line.lineHeight = 1000;
    line.textHeight = 1000;
    line.segmentWidth = 3000;
    for (int32_t i = 0; i < 20; i++) {
        line.vertPos = i * 1000;
        line.textStart = 0;
        text.lineSegs.push_back(line);
    }
    model::TableCell boxCell;
    boxCell.width = 4000; boxCell.height = 20000; boxCell.listIndex = 0;
    inner->cells = {boxCell};
    inner->lists.push_back({text});
    model::Paragraph host;
    host.text = std::u16string(1, model::OBJECT_CHAR);
    host.controls.push_back(inner);
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.segmentWidth = 5000;
    seg.vertPos = 1600;
    host.lineSegs.push_back(seg);
    model::Paragraph lead;
    lead.text = u"x";
    seg.vertPos = 0;
    lead.lineSegs.push_back(seg);
    model::TableControl outer;
    outer.rows = 1;
    outer.cols = 1;
    outer.pageBreak = 2;
    outer.placement.width = 6000;
    outer.placement.height = 30000;
    model::TableCell big;
    big.width = 6000; big.height = 30000; big.listIndex = 0;
    outer.cells = {big};
    outer.lists.push_back({lead, host});
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    double at = render::TableRenderer::cut(ctx, outer, 0, 10500, 40000);
    check(at > 5000, "a splittable box in a page-spanning cell is cut between its lines, not moved whole");
}

// [한글] 행마다 글 한 줄짜리 칸 하나인 표 (칸 안 여백 141, 행 안에서도 나눔).
static model::TableControl rowsTable(const std::vector<int32_t>& heights) {
    model::TableControl t;
    t.rows = static_cast<int32_t>(heights.size());
    t.cols = 1;
    t.pageBreak = 2;
    t.placement.width = 5000;
    for (int32_t& p : t.padding) p = 141;
    int32_t total = 0;
    for (size_t r = 0; r < heights.size(); r++) {
        model::TableCell c;
        c.row = static_cast<int32_t>(r);
        c.width = 5000;
        c.height = heights[r];
        c.listIndex = static_cast<int32_t>(r);
        t.cells.push_back(c);
        model::Paragraph p;
        p.text = u"x";
        model::LineSeg seg;
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 4000;
        p.lineSegs.push_back(seg);
        t.lists.push_back({p});
        total += heights[r];
    }
    t.placement.height = total;
    return t;
}

void testCutInTopPaddingMovesRowWhole() {
    // [한글] 자르는 위치가 행의 위 여백 안이면(그 행의 첫 줄도 안 들어감) 행 위 경계에서 자른다.
    // 위 여백만 앞 단에 남기면 같은 행이 두 조각 끝과 맨 위에 두 번 보인다.
    // A cut inside a row's top padding moves to the row's top.
    model::TableControl t = rowsTable({1848, 1848, 1848});
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    double at = render::TableRenderer::cut(ctx, t, 0, 3696 + 100, 40000);
    check(std::fabs(at - 3696) < 0.5, "a cut inside a row's top padding moves to the row's top");
}

void testEmptyRowRestIsSkipped() {
    // [한글] 조각이 행 안에서 끝났는데 그 행에 남은 줄이 없으면(저장된 행 높이의 빈 자리뿐) 다음 조각은
    // 그 행 아래 경계에서 시작한다. The next part skips the empty rest of the row.
    model::TableControl t = rowsTable({1848, 6000, 1848});
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    check(std::fabs(render::TableRenderer::nextPartTop(ctx, t, 1848 + 3000) - 7848) < 0.5,
          "the next part starts below a row whose rest is empty");
    check(std::fabs(render::TableRenderer::nextPartTop(ctx, t, 1848 + 500) - 2348) < 0.5,
          "the next part starts at the cut while the row still has lines below it");
}

void testSplitCellDrawsWholeLines() {
    // [한글] 조각 경계에 걸친 칸은 칸마다 온전한 줄만 그린다. 아래 경계에 걸친 줄은 다음 조각에서
    // 위 여백 아래로 내려 처음부터 그린다 (반쪽 줄이 양쪽에 남지 않음).
    // A split cell draws whole lines only; the line crossing the cut starts the next part.
    model::TableControl t;
    t.rows = 1;
    t.cols = 2;
    t.pageBreak = 2;
    t.placement.width = 20000;
    t.placement.height = 30000;
    for (int32_t col = 0; col < 2; col++) {
        model::TableCell c;
        c.col = col; c.width = 10000; c.height = 30000; c.listIndex = col;
        t.cells.push_back(c);
        std::vector<model::Paragraph> list;
        int32_t pitch = col == 0 ? 1000 : 1300;  // 두 칸의 줄 간격이 달라 한 위치로는 둘 다 줄 경계가 아님
        for (int32_t i = 0; i < 20; i++) {
            model::Paragraph p;
            p.text = u"x";
            model::LineSeg seg;
            seg.vertPos = i * pitch;
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.segmentWidth = 9000;
            p.lineSegs.push_back(seg);
            list.push_back(p);
        }
        t.lists.push_back(list);
    }
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    render::Device::GlyphAudit& a = render::Device::audit();
    a.enabled = true;
    a.boxes.clear();
    raster::Bitmap bmp(400, 800, raster::Bitmap::argb(255, 255, 255, 255));
    render::Device dev(bmp, fonts.glyphCache(), 72);
    const double cutAt = 10150;  // 왼쪽 칸 10000~11000 줄, 오른쪽 칸 9100~10100 줄 아래
    render::TableRenderer::drawSlice(ctx, dev, t, 0, 0, 0, cutAt);
    render::TableRenderer::drawSlice(ctx, dev, t, 0, 40000, cutAt, -1);
    a.enabled = false;
    int32_t whole = 0, cut = 0;
    for (const auto& b : a.boxes) {
        if (b.clipped) continue;
        if (b.cut) cut++;
        else whole++;
    }
    a.boxes.clear();
    check(cut == 0 && whole == 40, "a split cell draws each line whole exactly once");
}

void testSplitRowKeepsFittingLinesOfOtherCells() {
    // [한글] 한 행 안에서 자를 때, 다른 칸의 줄이 쪽에 다 들어가면 그 줄 아래까지 이 쪽에 둔다
    // (한컴 2024는 칸마다 들어가는 줄까지 그린다). 그 아래에 걸친 다른 칸의 줄은 다음 쪽 맨 위로 가고,
    // 각 줄은 두 조각 중 한 곳에만 온전히 그려진다.
    // Cutting inside a row keeps a crossing line of another cell that fits; every line is drawn
    // whole in one of the two parts.
    model::TableControl t;
    t.rows = 1;
    t.cols = 2;
    t.pageBreak = 2;
    t.placement.width = 20000;
    t.placement.height = 5000;
    for (int32_t col = 0; col < 2; col++) {
        model::TableCell c;
        c.col = col; c.width = 10000; c.height = 5000; c.listIndex = col;
        t.cells.push_back(c);
        std::vector<model::Paragraph> list;
        int32_t pitch = col == 0 ? 1300 : 1600;
        for (int32_t i = 0; i < 3; i++) {
            model::Paragraph p;
            p.text = u"x";
            model::LineSeg seg;
            seg.vertPos = i * pitch;
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.segmentWidth = 9000;
            p.lineSegs.push_back(seg);
            list.push_back(p);
        }
        t.lists.push_back(list);
    }
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    // 왼쪽 칸 셋째 줄 2600~3600 은 쪽(3700)에 들어가고, 오른쪽 칸 셋째 줄 3200~4200 은 걸친다.
    double at = render::TableRenderer::cut(ctx, t, 0, 3700, 40000);
    check(std::fabs(at - 3600) < 0.5, "a split row keeps a crossing line of another cell that fits on the page");
    render::Device::GlyphAudit& a = render::Device::audit();
    a.enabled = true;
    a.boxes.clear();
    raster::Bitmap bmp(400, 400, raster::Bitmap::argb(255, 255, 255, 255));
    render::Device dev(bmp, fonts.glyphCache(), 72);
    render::TableRenderer::drawSlice(ctx, dev, t, 0, 0, 0, at);
    render::TableRenderer::drawSlice(ctx, dev, t, 0, 10000, at, -1);
    a.enabled = false;
    int32_t whole = 0, cut = 0;
    for (const auto& b : a.boxes) {
        if (b.clipped) continue;
        if (b.cut) cut++;
        else whole++;
    }
    a.boxes.clear();
    check(cut == 0 && whole == 6, "each line of the split row is drawn whole once");
}

void testPackageWithoutPreviewShowsLabel() {
    // [한글] 미리보기가 없는 꾸러미 OLE 개체(첨부 PDF 등)는 한컴처럼 이름표(파일 이름)를 그린 그림으로 바꾼다.
    // A package OLE object without a preview becomes a picture of its label.
    // 최소 복합 문서: 0번 FAT, 1번 디렉터리, 2~9번 "\x01Ole10Native" 스트림(4096바이트, 작은 스트림을 피함).
    std::vector<uint8_t> f(512 * 11, 0);
    auto put32 = [&f](size_t at, uint32_t v) { for (int32_t i = 0; i < 4; i++) f[at + i] = static_cast<uint8_t>(v >> (8 * i)); };
    auto put16 = [&f](size_t at, uint32_t v) { f[at] = static_cast<uint8_t>(v); f[at + 1] = static_cast<uint8_t>(v >> 8); };
    const uint8_t sig[8] = {0xD0, 0xCF, 0x11, 0xE0, 0xA1, 0xB1, 0x1A, 0xE1};
    std::memcpy(f.data(), sig, 8);
    put16(24, 0x3E); put16(26, 3); put16(28, 0xFFFE); put16(30, 9); put16(32, 6);
    put32(44, 1); put32(48, 1); put32(56, 4096); put32(60, 0xFFFFFFFE); put32(68, 0xFFFFFFFE);
    put32(76, 0);
    for (size_t i = 80; i < 512; i += 4) put32(i, 0xFFFFFFFF);
    size_t fat = 512;
    for (size_t i = 0; i < 128; i++) put32(fat + 4 * i, 0xFFFFFFFF);
    put32(fat, 0xFFFFFFFD);
    put32(fat + 4, 0xFFFFFFFE);
    for (uint32_t i = 2; i < 10; i++) put32(fat + 4 * i, i == 9 ? 0xFFFFFFFE : i + 1);
    size_t dir = 1024;
    auto entry = [&](size_t at, const std::u16string& name, uint8_t type, uint32_t child, uint32_t start, uint32_t size) {
        for (size_t i = 0; i < name.size(); i++) put16(at + 2 * i, name[i]);
        put16(at + 64, static_cast<uint32_t>((name.size() + 1) * 2));
        f[at + 66] = type;
        f[at + 67] = 1;
        put32(at + 68, 0xFFFFFFFF); put32(at + 72, 0xFFFFFFFF); put32(at + 76, child);
        put32(at + 116, start); put32(at + 120, size);
    };
    entry(dir, u"Root Entry", 5, 1, 0xFFFFFFFE, 0);
    entry(dir + 128, u"\x01Ole10Native", 2, 0xFFFFFFFF, 2, 4096);
    for (size_t e = 2; e < 4; e++) { put32(dir + 128 * e + 68, 0xFFFFFFFF); put32(dir + 128 * e + 72, 0xFFFFFFFF); put32(dir + 128 * e + 76, 0xFFFFFFFF); }
    size_t data = 512 * 3;
    put32(data, 4092);
    put16(data + 4, 2);
    const char* label = "notice.pdf";
    std::memcpy(f.data() + data + 6, label, std::strlen(label) + 1);
    std::vector<uint8_t> pic = metafile::OlePreview::extract(f);
    bool ok = metafile::WmfPlayer::isWmf(pic);
    std::string text(pic.begin(), pic.end());
    check(ok && text.find("notice.pdf") != std::string::npos, "a package OLE object without a preview shows its label");
}

void testFormBoxCaption() {
    // [한글] 양식 개체: 선택된 선택 상자는 ☑, 라디오 단추는 ◉ 기호와 이름을 한 줄로 쓰고 틀은 그리지 않는다.
    // 입력 상자는 틀을 그린다. 이름의 '&&' 는 '&', 홀로 쓴 '&' 는 빠진다.
    // Form objects: box symbol and caption on one line; frames only for the other kinds.
    model::GenericControl check(model::ControlKind::Shape, 0);
    check.placement.width = 6000;
    check.placement.height = 1500;
    model::makeFormBox(check, model::FORM_CHECK, u"&Yes && No", true, 3, 1000, true, 0, 0xFFFFFF, true);
    model::GenericControl radio(model::ControlKind::Shape, 0);
    model::makeFormBox(radio, model::FORM_RADIO, u"A", false, 0, 1000, true, 0, 0xFFFFFF, true);
    model::GenericControl edit(model::ControlKind::Shape, 0);
    model::makeFormBox(edit, model::FORM_EDIT, u"", false, 0, 1000, true, 0, 0xFFFFFF, true);
    bool ok = check.lists.size() == 1 && check.lists[0][0].text == u"\u2611 Yes & No" &&
              check.lists[0][0].lineSegs.size() == 1 && check.lists[0][0].charShapeRuns[0].charShapeId == 3 &&
              check.geometry.lineType == 0 && check.geometry.originalWidth == 6000;
    ok = ok && radio.lists.size() == 1 && radio.lists[0][0].text == u"\u25CB A";
    ok = ok && edit.lists.empty() && edit.geometry.lineType == 1 && edit.geometry.fill.fillType == 1;
    ::check(ok, "form objects draw their box symbol and caption, frames only for the other kinds");
}

void testCenteredOneLineRowMovesWhole() {
    // [한글] 칸마다 한 줄뿐인 가운데 정렬 행이 쪽 끝에 걸칠 때, 그 줄을 칸 맨 위에 올려도 쪽에 다 들어가지 않으면 행을 통째로
    // 다음 쪽으로 넘기고, 들어가면 행을 쪽 끝에 맞춰 줄여 이 쪽에 둔다 (n029 의 한컴 2024 PDF).
    // A row of one-line centred cells moves whole only when the line does not fit even at the cell's top.
    auto make = [](int32_t lines) {
        model::TableControl t;
        t.rows = 2;
        t.cols = 1;
        t.pageBreak = 2;
        t.placement.width = 10000;
        t.placement.height = 6000;
        for (int32_t row = 0; row < 2; row++) {
            model::TableCell c;
            c.row = row; c.width = 10000; c.height = 3000; c.listIndex = row; c.vertAlign = 1;
            t.cells.push_back(c);
            std::vector<model::Paragraph> list;
            for (int32_t i = 0; i < (row == 1 ? lines : 1); i++) {
                model::Paragraph p;
                p.text = u"x";
                model::LineSeg seg;
                seg.vertPos = i * 1000;
                seg.lineHeight = 1000;
                seg.textHeight = 1000;
                seg.segmentWidth = 9000;
                p.lineSegs.push_back(seg);
                list.push_back(p);
            }
            t.lists.push_back(list);
        }
        return t;
    };
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    // 둘째 행 3000~6000: 줄을 맨 위에 두면 3000~4000 이다. 쪽 끝 3800 에는 안 들어가고 4600 에는 들어간다.
    model::TableControl one = make(1);
    check(render::TableRenderer::cut(ctx, one, 0, 4600, 40000) > 4000 - 0.5, "a centred one-line row is shortened to the page end");
    double at = render::TableRenderer::cut(ctx, one, 0, 3800, 40000);
    check(std::fabs(at - 3000) < 0.5, "a centred one-line row crossing the page end moves whole");
    model::TableControl two = make(2);
    at = render::TableRenderer::cut(ctx, two, 0, 4600, 40000);
    check(at > 3000.5, "a row of several lines still splits between its lines");
}

void testSpannedRowSplitsWhenFirstLineFits() {
    // [한글] 쪽 끝에 걸친 한 줄짜리 가운데 정렬 행이라도, 그 행에서 시작해 아래 행까지 합친 한 줄짜리 칸의 줄이 위에
    // 붙여 놓았을 때 쪽 끝 위에 들어가면 행을 통째로 넘기지 않고 나눈다 (한컴 2024). 줄 간격은 보지 않는다.
    // 줄이 들어가지 않으면 통째로 넘긴다.
    // A centred one-line row with a cell spanning down splits when that cell's first line fits at the top.
    auto make = [](int32_t spacing) {
        model::TableControl t;
        t.rows = 3;
        t.cols = 2;
        t.pageBreak = 2;
        t.placement.width = 10000;
        t.placement.height = 9000;
        auto cell = [&](int32_t row, int32_t col, int32_t span) {
            model::TableCell c;
            c.row = row; c.col = col; c.rowSpan = span; c.width = 5000; c.height = 3000 * span;
            c.vertAlign = 1;
            c.listIndex = static_cast<int32_t>(t.lists.size());
            t.cells.push_back(c);
            model::Paragraph p;
            p.text = u"x";
            model::LineSeg seg;
            seg.lineHeight = 1000;
            seg.textHeight = 1000;
            seg.lineSpacing = spacing;
            seg.segmentWidth = 4000;
            p.lineSegs.push_back(seg);
            t.lists.push_back({p});
        };
        cell(0, 0, 1); cell(0, 1, 1);
        cell(1, 0, 2); cell(1, 1, 1);
        cell(2, 1, 1);
        return t;
    };
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    // 둘째 행 3000~6000: 오른쪽 칸의 가운데 줄 4000~5000 은 쪽 끝 4600 에 걸치지만, 합친 왼쪽 칸의 첫 줄을
    // 위에 붙이면 3000~4000 이라 들어간다.
    model::TableControl fits = make(0);
    double at = render::TableRenderer::cut(ctx, fits, 0, 4600, 40000);
    check(at > 3000.5, "a row with a cell spanning down splits when that cell's first line fits");
    model::TableControl spaced = make(700);
    check(render::TableRenderer::cut(ctx, spaced, 0, 4600, 40000) > 3000.5, "the first line's spacing need not fit");
    at = render::TableRenderer::cut(ctx, spaced, 0, 3800, 40000);
    check(std::fabs(at - 3000) < 0.5, "the row moves whole when the first line does not fit");
}

void testNestedTableCutInsideSpannedCell() {
    // [한글] 한 쪽보다 긴 칸 속 표를 행 경계에서 자를 때, 여러 행에 걸친 칸이 걸려도 그 칸 맨 위까지
    // 올리지 않고 걸친 행의 위 경계에서 자른다 (한컴 2024는 걸친 칸을 나눈다).
    // A nested table cut at its rows is not cut at the top of a cell spanning several rows.
    auto inner = std::make_shared<model::TableControl>();
    inner->rows = 40;
    inner->cols = 2;
    inner->placement.attr = (2LL << 3) | (1LL << 21);  // 문단 기준, 위아래 배치
    inner->placement.width = 4000;
    inner->placement.height = 40000;
    model::TableCell span;
    span.row = 5; span.col = 0; span.rowSpan = 10; span.width = 1000; span.height = 10000; span.listIndex = 0;
    inner->cells.push_back(span);
    model::Paragraph name;
    name.text = u"a";
    inner->lists.push_back({name});
    for (int32_t r = 0; r < 40; r++) {
        if (r < 5 || r >= 15) {
            model::TableCell left;
            left.row = r; left.col = 0; left.width = 1000; left.height = 1000;
            inner->cells.push_back(left);
        }
        model::TableCell cell;
        cell.row = r; cell.col = 1; cell.width = 3000; cell.height = 1000;
        inner->cells.push_back(cell);
    }
    model::Paragraph host;
    host.text = std::u16string(1, model::OBJECT_CHAR);
    host.controls.push_back(inner);
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.segmentWidth = 4000;
    seg.vertPos = 1600;
    host.lineSegs.push_back(seg);
    model::Paragraph lead;
    lead.text = u"x";
    seg.vertPos = 0;
    lead.lineSegs.push_back(seg);
    model::TableControl outer;
    outer.rows = 1;
    outer.cols = 1;
    outer.pageBreak = 2;
    outer.placement.width = 5000;
    outer.placement.height = 45000;
    model::TableCell big;
    big.width = 5000; big.height = 45000; big.listIndex = 0;
    outer.cells = {big};
    outer.lists.push_back({lead, host});
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    double at = render::TableRenderer::cut(ctx, outer, 0, 10500, 20000);
    double innerTop = at - std::fmod(at, 1.0);
    check(innerTop > 1600 + 5000 + 500 && at < 10500, "a nested table is cut at the crossing row, not at the top of a spanning cell");
}

void testSpannedCellLineCutAtRowEdge() {
    // [한글] 여러 행에 걸친 칸의 줄이 쪽 끝에 걸리면 그 줄 위와 쪽 끝 사이의 행 경계에서 자른다
    // (다른 칸의 행은 이 쪽에 두고 걸린 줄만 다음 쪽으로 넘긴다).
    // A spanning cell's line crossing the cut moves the cut to the row edge below the line's top.
    model::TableControl t;
    t.rows = 3;
    t.cols = 2;
    t.pageBreak = 2;
    t.placement.width = 6000;
    t.placement.height = 3000;
    auto line = [](int32_t vp) {
        model::Paragraph p;
        p.text = u"x";
        model::LineSeg seg;
        seg.vertPos = vp;
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 2000;
        p.lineSegs.push_back(seg);
        return p;
    };
    model::TableCell span;
    span.row = 0; span.col = 0; span.rowSpan = 3; span.width = 3000; span.height = 3000; span.listIndex = 0;
    t.lists.push_back({line(0), line(1500)});
    for (int32_t r = 0; r < 3; r++) {
        model::TableCell c;
        c.row = r; c.col = 1; c.width = 3000; c.height = 1000; c.listIndex = r + 1;
        t.cells.push_back(c);
        t.lists.push_back({line(0)});
    }
    t.cells.push_back(span);  // 걸친 칸을 나중에 본다
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    double at = render::TableRenderer::cut(ctx, t, 0, 2100, 40000);
    check(std::fabs(at - 2000) < 0.5, "a spanning cell's crossing line moves the cut to the row edge");
}

void testLayeredObjectExtent() {
    // [한글] 글 앞·글 뒤 배치로 문단 기준에 놓인 개체가 목록 맨 위에서 닿는 깊이. 칸·글상자의 가운데·아래
    // 정렬은 이 깊이가 칸 아래를 넘지 않을 만큼만 내린다 (한컴 2024). 위아래 배치 개체는 세지 않는다.
    // Objects in front of or behind the text reach this far; other wraps do not count.
    auto make = [](int64_t wrap) {
        auto box = std::make_shared<model::TableControl>();
        box->rows = 1;
        box->cols = 1;
        box->placement.attr = (2LL << 3) | (wrap << 21);  // 문단 기준
        box->placement.vertOffset = 500;
        box->placement.width = 3000;
        box->placement.height = 5000;
        model::TableCell c;
        c.width = 3000; c.height = 5000; c.listIndex = 0;
        box->cells.push_back(c);
        box->lists.push_back({model::Paragraph()});
        model::Paragraph p;
        p.text = std::u16string(1, model::OBJECT_CHAR);
        p.controls.push_back(box);
        model::LineSeg seg;
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 9000;
        p.lineSegs.push_back(seg);
        return std::vector<model::Paragraph>{p};
    };
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    double front = render::ParagraphRenderer::layeredExtent(ctx, make(3), 10000);
    check(std::fabs(front - 5500) < 0.5, "an object in front of the text reaches its offset plus height");
    double behind = render::ParagraphRenderer::layeredExtent(ctx, make(2), 10000);
    check(std::fabs(behind - 5500) < 0.5, "an object behind the text counts too");
    double square = render::ParagraphRenderer::layeredExtent(ctx, make(1), 10000);
    check(square == 0, "an object placed above and below the text does not count");
}

void testNestedTableHeaderRepeats() {
    // [한글] 바깥 표가 제목 행 반복을 끈 채 쪽에서 나뉘어도, 칸 속 표가 제목 행 반복을 켜 두었고 조각
    // 경계가 그 표를 가로지르면 이어지는 조각 맨 위에 그 표의 제목 행을 다시 그린다 (한컴 2024).
    // A table inside a cell repeats its title rows at the top of a continued part of the outer table.
    auto inner = std::make_shared<model::TableControl>();
    inner->rows = 10;
    inner->cols = 1;
    inner->pageBreak = 2;
    inner->repeatHeader = true;
    inner->placement.attr = (2LL << 3) | (1LL << 21);  // 문단 기준, 위아래 배치
    inner->placement.width = 30000;
    inner->placement.height = 30000;
    for (int32_t r = 0; r < 10; r++) {
        model::TableCell c;
        c.row = r; c.width = 30000; c.height = 3000; c.header = r == 0;
        inner->cells.push_back(c);
    }
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.segmentWidth = 30000;
    model::Paragraph host;
    host.text = std::u16string(1, model::OBJECT_CHAR) + u"x";
    host.controls.push_back(inner);
    host.lineSegs.push_back(seg);
    auto outer = std::make_shared<model::TableControl>();
    outer->rows = 1;
    outer->cols = 1;
    outer->pageBreak = 2;
    outer->placement.attr = (2LL << 3) | (1LL << 21);
    outer->placement.width = 30000;
    outer->placement.height = 32000;
    model::TableCell cell;
    cell.width = 30000; cell.height = 32000; cell.listIndex = 0;
    outer->cells = {cell};
    outer->lists = {{host}};
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    render::TableRenderer::NestedHeader at = render::TableRenderer::nestedHeader(ctx, *outer, 15000);
    check(at.titles.size() == 1 && at.titles[0].table == inner.get() && std::abs(at.height - 3000) < 1,
          "a nested table repeats its title rows");
    // [한글] 나란한 두 칸에 반복 표가 하나씩 있으면 둘 다 반복한다 (n075 25쪽).
    auto pair = std::make_shared<model::TableControl>(*outer);
    pair->cols = 2;
    pair->placement.width = 60000;
    pair->cells.push_back(cell);
    pair->cells[1].col = 1;
    pair->cells[1].listIndex = 1;
    pair->lists.push_back({host});
    render::RenderContext ctxPair(doc, fonts);
    const render::TableRenderer::NestedHeader both = render::TableRenderer::nestedHeader(ctxPair, *pair, 15000);
    check(both.titles.size() == 2, "tables in cells side by side both repeat");
    check(render::TableRenderer::nestedHeader(ctx, *outer, 2000).height <= 0,
          "nothing repeats when the cut is inside the nested title rows");
    check(render::TableRenderer::nestedHeader(ctx, *outer, 0).height <= 0, "the first part repeats nothing");
    inner->repeatHeader = false;
    render::RenderContext ctx2(doc, fonts);
    check(render::TableRenderer::nestedHeader(ctx2, *outer, 15000).height <= 0,
          "a nested table without repeat keeps its title rows once");
}

void testOldHciFaceUsesSubstitute() {
    // [한글] 한컴 2024에 없는 옛 HCI 글꼴은 문서가 적어 둔 대체 글꼴 너비로 영문 글자를 잰다. 공백은 바꾸지 않는다.
    // An old HCI face measures Latin text by the document's substitute; spaces keep the old width.
    model::Document doc;
    model::FaceName latin;
    latin.name = u"HCI Poppy";
    latin.substituteName = u"\ud55c\ucef4\ubc14\ud0d5";  // 한컴바탕
    latin.substituteType = 1;
    model::FaceName hangul;
    hangul.name = u"\ud734\uba3c\uba85\uc870";  // 휴먼명조
    doc.docInfo.faceNames[model::LANG_HANGUL].push_back(hangul);
    doc.docInfo.faceNames[model::LANG_LATIN].push_back(latin);
    doc.docInfo.charShapes.push_back(model::CharShape());
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    check(ctx.style(0, model::LANG_LATIN).metrics == font::HancomMetrics::find(latin.substituteName),
          "an old HCI face uses the substitute's widths");
    check(ctx.styleFor(0, 0x20).metrics == font::HancomMetrics::find(latin.name),
          "a space keeps the old HCI face's width");
    doc.docInfo.faceNames[model::LANG_LATIN][0].substituteName.clear();
    render::RenderContext ctx2(doc, fonts);
    check(ctx2.style(0, model::LANG_LATIN).metrics == font::HancomMetrics::find(latin.name),
          "an old HCI face without a substitute stays");
    // [한글] 옛 HFT 글꼴의 가운뎃점은 0.386 em (한컴 2024).
    check(font::HancomMetrics::width(font::HancomMetrics::find(u"\ud55c\uc591\uc2e0\uba85\uc870"), 0xB7) == 386,
          "the old HFT faces' middle dot is 0.386 em");
    // [한글] Wingdings ❍(U+F06D)는 내장 글꼴에서 ○ 위에 그림자를 그린다.
    auto serif = fonts.resolve(u"\ubc14\ud0d5", false, false);
    check(font::FontSet::symbolLookAlike(0xF06D) == 0x274D, "Wingdings 0x6D is a shadowed white circle");
    int32_t g1 = 0, g2 = 0;
    bool same = serif->find(0x274D, g1) == serif->find(0x25CB, g2) && g1 == g2;
    check(serif->markOver(0xF06D) == (same ? 3 : 0), "a shadowed white circle drawn as a white circle gets a shadow");
    // [한글] 작은 검은 삼각형 ▸ 는 내장 글꼴에 없어도 ▶ 글리프로 그린다 (빈자리로 두지 않음).
    int32_t gs = 0, gb = 0;
    serif->find(0x25B8, gs);
    serif->find(0x25B6, gb);
    check(gs != 0 && gs == gb, "a small black triangle is drawn with the black triangle glyph");
}

void testParaRelativeObjectUsesParaMargins() {
    // [한글] 문단 기준(가로) 개체는 문단의 왼쪽 여백만큼 오른쪽에서, 오른쪽 정렬이면 오른쪽 여백 안쪽에서 잰다.
    // 한컴 2024: 왼쪽 여백 2331 인 문단의 표가 단 왼쪽보다 2331 오른쪽에 놓인다.
    // Objects placed by the paragraph are measured inside the paragraph's margins.
    model::Document doc;
    model::ParaShape ps;
    ps.leftMargin = 2331;
    ps.rightMargin = 1000;
    doc.docInfo.paraShapes.push_back(ps);
    auto left = std::make_shared<model::PictureControl>();
    left->placement.attr = (2LL << 3) | (3LL << 8) | (1LL << 21);  // 문단 기준, 왼쪽, 위아래 배치
    left->placement.width = 10000;
    left->placement.height = 2000;
    auto right = std::make_shared<model::PictureControl>();
    right->placement.attr = (2LL << 3) | (3LL << 8) | (2LL << 10) | (1LL << 21);  // 문단 기준, 오른쪽
    right->placement.width = 10000;
    right->placement.height = 2000;
    model::Paragraph para;
    para.text = std::u16string(2, model::OBJECT_CHAR);
    para.controls.push_back(left);
    para.controls.push_back(right);
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.segmentWidth = 40000;
    para.lineSegs.push_back(seg);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    std::vector<render::ParagraphRenderer::FloatSpot> spots =
        render::ParagraphRenderer::floatSpots(ctx, para, 0, 1000, 40000, 0);
    double lx = -1, rx = -1;
    for (const auto& sp : spots) (sp.control == left.get() ? lx : rx) = sp.x;
    check(spots.size() == 2 && std::abs(lx - 3331) < 1, "a paragraph-placed object starts after the paragraph's left margin");
    check(std::abs(rx - (1000 + 40000 - 1000 - 10000)) < 1, "a right-aligned paragraph-placed object ends at the paragraph's right margin");
}

void testCellObjectsStayBelowCellTop() {
    // [한글] 칸 맨 앞 문단의 위로 비켜 놓은 그림: 저장된 첫 줄은 오프셋 0 으로 본 그림 아래(위 간격 없이)에 있고,
    // 그림은 칸 위 끝보다 위로 나가지 않는다 (한컴 2024 표지).
    // Objects moved above the first paragraph of a cell stay below the cell's top.
    model::Document doc;
    model::ParaShape ps;
    ps.spacingBefore = 200;
    doc.docInfo.paraShapes.push_back(ps);
    auto logo = std::make_shared<model::PictureControl>();
    logo->placement.attr = (2LL << 3) | (1LL << 21);  // 문단 기준, 위아래 배치
    logo->placement.vertOffset = -1559;
    logo->placement.width = 12600;
    logo->placement.height = 3240;
    auto back = std::make_shared<model::PictureControl>();
    back->placement.attr = (2LL << 3) | (2LL << 21);  // 문단 기준, 글 뒤로
    back->placement.vertOffset = -1774;
    back->placement.width = 40000;
    back->placement.height = 19794;
    model::Paragraph first;
    first.text = std::u16string(2, model::OBJECT_CHAR) + u"x";
    first.controls.push_back(back);
    first.controls.push_back(logo);
    model::LineSeg seg;
    seg.vertPos = 3240;
    seg.lineHeight = 1100;
    seg.textHeight = 1100;
    seg.segmentWidth = 40000;
    first.lineSegs.push_back(seg);
    std::vector<model::Paragraph> list = {first};
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    std::vector<std::vector<double>> tops = render::ParagraphRenderer::lineTops(ctx, list, 40000);
    std::vector<double> anchors = render::ParagraphRenderer::floatTops(ctx, list, 40000, tops);
    check(anchors.size() == 1 && std::abs(anchors[0]) < 1, "a first paragraph pushed below raised objects starts at the top");
    std::vector<render::ParagraphRenderer::FloatSpot> spots =
        render::ParagraphRenderer::floatSpots(ctx, list[0], anchors[0], 0, 40000, 0);
    bool below = spots.size() == 2;
    for (const auto& sp : spots) below = below && sp.y >= -0.5 && sp.y < 1;
    check(below, "objects of a cell do not go above the cell's top");
    check(std::abs(render::ParagraphRenderer::layeredExtent(ctx, list, 40000, true) - 19794) < 1,
          "a cell measures objects from its top");
}

void testCellKeepsHeightForPictureBehindText() {
    // [한글] 쪽 경계에서 나뉘는 표(pageBreak 2)의 긴 행은 내용 높이로 줄이지만, 칸 속 글 뒤 그림이 닿는
    // 높이는 필요한 높이로 친다. 표지처럼 글 뒤 그림으로 만든 칸은 표의 저장 높이를 지킨다 (한컴 2024).
    // A cell holding a picture behind its text keeps the room the picture needs.
    auto table = std::make_shared<model::TableControl>();
    table->rows = 2;
    table->cols = 1;
    table->pageBreak = 2;
    table->placement.attr = (2LL << 3) | (1LL << 21);  // 문단 기준, 위아래 배치
    table->placement.width = 40000;
    table->placement.height = 22000;
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.segmentWidth = 40000;
    std::vector<model::Paragraph> cover;
    for (int32_t k = 0; k < 12; k++) {  // 12000 높이의 글 (줄이기 규칙의 대상)
        model::Paragraph p;
        p.text = u"x";
        model::LineSeg s = seg;
        s.vertPos = k * 1000;
        p.lineSegs.push_back(s);
        cover.push_back(p);
    }
    auto pic = std::make_shared<model::PictureControl>();
    pic->placement.attr = (2LL << 3) | (2LL << 21) | (1LL << 13);  // 문단 기준, 글 뒤로
    pic->placement.width = 40000;
    pic->placement.height = 20000;
    cover[0].text = std::u16string(1, model::OBJECT_CHAR) + u"x";
    cover[0].controls.push_back(pic);
    model::TableCell top;
    top.row = 0; top.width = 40000; top.height = 282; top.listIndex = 0;
    top.padding[2] = 141; top.padding[3] = 141;
    model::TableCell band;
    band.row = 1; band.width = 40000; band.height = 1765; band.listIndex = 1;
    table->cells = {top, band};
    model::Paragraph empty;
    empty.text = u"y";
    empty.lineSegs.push_back(seg);
    table->lists = {cover, {empty}};
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    const render::TableGeometry& g = render::TableRenderer::geometry(ctx, *table);
    check(g.rowY.size() == 3 && g.rowY[1] >= 20000 + 282 - 1, "a cell keeps the height of the picture behind its text");
    // [한글] 쪽 영역 안으로 제한하지 않은 그림이 넘쳐도 칸은 저장 높이를 지킨다 (표가 아래로 밀리지 않음).
    // A cell keeps its stored height under a picture that is not restricted to the page body.
    pic->placement.attr &= ~(1LL << 13);
    table->cells[0].height = 15000;
    render::RenderContext ctx2(doc, fonts);
    const render::TableGeometry& g2 = render::TableRenderer::geometry(ctx2, *table);
    check(g2.rowY.size() == 3 && std::abs(g2.rowY[1] - 15000) < 1, "a stored cell height is not grown for a layered picture");
}

void testNestedSplittableTableCutBetweenLines() {
    // [한글] 한 쪽보다 긴 칸 속 표가 행 안에서 나뉘는 표(pageBreak 2)면 쪽 끝의 행을 통째로 넘기지 않고
    // 그 행의 줄 사이에서 자른다. 행 단위로 나뉘는 표(pageBreak 1)는 전처럼 행 위 경계에서 자른다.
    // A nested table longer than a page that splits inside rows is cut between the lines of the row.
    auto make = [](int32_t pageBreak) {
        auto inner = std::make_shared<model::TableControl>();
        inner->rows = 30;
        inner->cols = 1;
        inner->pageBreak = pageBreak;
        inner->placement.attr = (2LL << 3) | (1LL << 21);  // 문단 기준, 위아래 배치
        inner->placement.width = 4000;
        inner->placement.height = 60000;
        for (int32_t r = 0; r < 30; r++) {
            model::TableCell c;
            c.row = r; c.width = 4000; c.height = 2000; c.listIndex = r;
            inner->cells.push_back(c);
            model::Paragraph p;
            p.text = u"xy";
            for (int32_t i = 0; i < 2; i++) {
                model::LineSeg seg;
                seg.textStart = i;
                seg.vertPos = i * 1000;
                seg.lineHeight = 1000;
                seg.textHeight = 1000;
                seg.segmentWidth = 3000;
                p.lineSegs.push_back(seg);
            }
            inner->lists.push_back({p});
        }
        model::Paragraph host;
        host.text = std::u16string(1, model::OBJECT_CHAR);
        host.controls.push_back(inner);
        model::LineSeg seg;
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 4000;
        seg.vertPos = 1600;
        host.lineSegs.push_back(seg);
        model::Paragraph lead;  // 칸 맨 위에 붙은 개체는 자르는 위치를 옮기지 않으므로 앞 문단을 둔다
        lead.text = u"x";
        seg.vertPos = 0;
        lead.lineSegs.push_back(seg);
        model::TableControl outer;
        outer.rows = 1;
        outer.cols = 1;
        outer.pageBreak = 2;
        outer.placement.width = 5000;
        outer.placement.height = 61000;
        model::TableCell big;
        big.width = 5000; big.height = 61000; big.listIndex = 0;
        outer.cells = {big};
        outer.lists.push_back({lead, host});
        return outer;
    };
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    model::TableControl rows = make(1);
    model::TableControl lines = make(2);
    double atRows = render::TableRenderer::cut(ctx, rows, 0, 13400, 20000);
    double atLines = render::TableRenderer::cut(ctx, lines, 0, 13400, 20000);
    check(atLines > atRows + 500 && atLines <= 13400, "a nested table splitting inside rows is cut between the row's lines");
}

// [한글] 칸 속 셀 나눔 표(30행 2열, 첫 열은 한 줄짜리 항목 이름, 둘째 열은 두 줄)를 품은 1×1 셀 나눔 표 (시험용).
// innerBorder: 칸 속 표 칸의 테두리 번호, innerMarginBottom: 칸 속 표의 아래 바깥 여백.
static model::TableControl nestedLabelTable(bool centredLabel, int32_t innerBorder = 0, int32_t innerMarginBottom = 0) {
    auto inner = std::make_shared<model::TableControl>();
    inner->rows = 30;
    inner->cols = 2;
    inner->pageBreak = 2;
    inner->placement.attr = (2LL << 3) | (1LL << 21);  // 문단 기준, 위아래 배치
    inner->placement.width = 6000;
    inner->placement.height = 60000;
    inner->placement.outerMargin[3] = innerMarginBottom;
    for (int32_t r = 0; r < 30; r++) {
        for (int32_t col = 0; col < 2; col++) {
            model::TableCell c;
            c.row = r; c.col = col; c.width = 3000; c.height = 2000;
            c.listIndex = static_cast<int32_t>(inner->lists.size());
            c.vertAlign = (col == 0 && centredLabel) ? 1 : 0;
            c.borderFillId = innerBorder;
            inner->cells.push_back(c);
            model::Paragraph p;
            p.text = col == 0 ? u"x" : u"xy";
            for (int32_t i = 0; i < (col == 0 ? 1 : 2); i++) {
                model::LineSeg seg;
                seg.textStart = i;
                seg.vertPos = i * 1000;
                seg.lineHeight = 1000;
                seg.textHeight = 1000;
                seg.segmentWidth = 2500;
                p.lineSegs.push_back(seg);
            }
            inner->lists.push_back({p});
        }
    }
    model::Paragraph host;
    host.text = std::u16string(1, model::OBJECT_CHAR);
    host.controls.push_back(inner);
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.segmentWidth = 6000;
    seg.vertPos = 1600;
    host.lineSegs.push_back(seg);
    model::Paragraph lead;  // 칸 맨 위에 붙은 개체는 자르는 위치를 옮기지 않으므로 앞 문단을 둔다
    lead.text = u"x";
    seg.vertPos = 0;
    lead.lineSegs.push_back(seg);
    model::TableControl outer;
    outer.rows = 1;
    outer.cols = 1;
    outer.pageBreak = 2;
    outer.placement.width = 7000;
    outer.placement.height = 61000;
    model::TableCell big;
    big.width = 7000; big.height = 61000; big.listIndex = 0;
    outer.cells = {big};
    outer.lists.push_back({lead, host});
    return outer;
}

void testNestedTableCutThroughCenteredCell() {
    // [한글] 칸 속 셀 나눔 표의 쪽 끝 행에 가운데 정렬 칸(항목 이름처럼 한 줄짜리)이 있어도 그 행을 통째로 넘기지 않고
    // 줄 사이에서 자른다 (한컴 2024). 칸 속 표는 조각마다 나눠 그리고 정렬 칸은 조각 안에서 다시 정렬한다.
    // A nested cell-split table is cut between lines even when the crossing row has a centred cell.
    auto make = [](bool centredLabel) { return nestedLabelTable(centredLabel); };
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    model::TableControl plain = make(false);
    model::TableControl centred = make(true);
    double atPlain = render::TableRenderer::cut(ctx, plain, 0, 13400, 20000);
    double atCentred = render::TableRenderer::cut(ctx, centred, 0, 13400, 20000);
    check(std::fabs(atCentred - atPlain) < 1, "a nested row with a centred cell is cut between lines like a plain row");
}

void testTopNestedTableCutBetweenLines() {
    // [한글] 칸 맨 위에 개체 문자만 있는 문단으로 놓인 칸 속 셀 나눔 표(여러 행, 한 쪽보다 짧음)는 바깥 표를 통째로
    // 넘기지 않고 그 표의 규칙대로 줄 사이에서 자른다 (한컴 2024). 전에는 그 문단의 줄로 칸 위에서 잘라 표가 통째로
    // 다음 쪽으로 넘어갔다.
    // A cell-split table at the very top of a cell is cut between its own lines.
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    model::TableControl outer = nestedLabelTable(false);
    outer.lists[0].erase(outer.lists[0].begin());  // 앞 문단을 빼 칸 속 표를 칸 맨 위에 둔다
    outer.lists[0][0].lineSegs[0].vertPos = 0;
    double at = render::TableRenderer::cut(ctx, outer, 0, 13400, 80000);
    // 쪽 한계(13400)는 칸 속 표의 줄에 걸린다: 줄 사이(그 아래 경계 13000 이하)에서 잘라야 한다.
    check(at > 5000 && at < 13300, "a nested cell-split table at the top of a cell is cut between its lines");
}

void testNestedSliceStretchesInFilledCell() {
    // [한글] 쪽 끝까지 늘려 그린 나뉜 칸(partFill) 속의 셀 나눔 표도, 한컴 2024처럼 나뉜 행을 늘린 칸 끝(칸 아래 안쪽
    // 여백과 칸 속 표의 아래 바깥 여백만큼 위)까지 늘려 그린다. 전에는 칸 자르기 영역에 막혀 조각 끝에서 끊겼다.
    // A nested cell-split table in a filled split cell stretches down to the filled end too.
    model::Document doc;
    model::BorderFill bf;
    bf.top.type = 1;
    bf.top.width = 8;
    bf.bottom = bf.left = bf.right = bf.top;
    doc.docInfo.borderFills.push_back(bf);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    model::TableControl outer = nestedLabelTable(true, 1, 500);
    double cutAt = render::TableRenderer::cut(ctx, outer, 0, 13400, 20000);
    const double fill = 4000;
    const int32_t* pad = render::TableRenderer::padding(outer, outer.cells[0]);
    double innerEnd = cutAt + fill - pad[3] - 500;
    raster::Bitmap bmp(100, 220, raster::Bitmap::argb(255, 255, 255, 255));
    render::Device dev(bmp, fonts.glyphCache(), 72);  // 1 화소 = 100
    render::TableRenderer::drawSlice(ctx, dev, outer, 0, 0, 0, cutAt, fill);
    auto inkRow = [&](double y) {
        int32_t py = static_cast<int32_t>(y / 100);
        for (int32_t px = 0; px < 100; px++) {
            if ((bmp.get(px, py) & 0xFFFFFF) != 0xFFFFFF) return true;
        }
        return false;
    };
    check(innerEnd > cutAt + 1500, "nested fill test setup leaves room below the cut");
    check(inkRow(cutAt + 1000), "a nested slice in a filled cell draws its column lines below the part end");
    check(!inkRow(innerEnd + 250), "the nested slice stops its bottom outer margin above the filled end");
}

void testRowWithSpanningCellMovesWhole() {
    // [한글] 쪽 끝에 걸친 행에 그 행에서 시작해 아래로 걸친 칸이 있어도, 한 줄짜리 칸들과 걸친 칸의 첫 줄이
    // (정렬한 자리에서) 모두 쪽에 들어가지 않으면 행을 통째로 다음 쪽으로 넘긴다 (한컴 2024).
    // A row whose one-line cells and spanning cell's first line all miss the page end moves whole.
    auto line = [](int32_t vp) {
        model::Paragraph p;
        p.text = u"x";
        model::LineSeg seg;
        seg.vertPos = vp;
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 2000;
        p.lineSegs.push_back(seg);
        return p;
    };
    model::TableControl t;
    t.rows = 3;
    t.cols = 2;
    t.pageBreak = 2;
    t.placement.width = 6000;
    t.placement.height = 9000;
    for (int32_t col = 0; col < 2; col++) {
        model::TableCell c;
        c.row = 0; c.col = col; c.width = 3000; c.height = 3000; c.listIndex = col; c.vertAlign = 1;
        t.cells.push_back(c);
        t.lists.push_back({line(0)});
    }
    model::TableCell span;  // 둘째 행에서 시작해 셋째 행까지, 세 줄 가운데 정렬 (맨 위에 두면 첫 줄 3000~4000)
    span.row = 1; span.col = 0; span.rowSpan = 2; span.width = 3000; span.height = 6000; span.listIndex = 2; span.vertAlign = 1;
    t.cells.push_back(span);
    t.lists.push_back({line(0), line(1000), line(2000)});
    for (int32_t row = 1; row < 3; row++) {
        model::TableCell c;
        c.row = row; c.col = 1; c.width = 3000; c.height = 3000; c.listIndex = 2 + row; c.vertAlign = 1;
        t.cells.push_back(c);
        t.lists.push_back({line(0)});
    }
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    double at = render::TableRenderer::cut(ctx, t, 0, 3800, 40000);
    check(std::fabs(at - 3000) < 0.5, "a row starting a spanning cell moves whole when no first line fits");
}

void testVerticalTextBoxColumns() {
    // [한글] 세로쓰기 글상자: 저장된 줄 하나가 세로 단 하나다. 첫 단은 오른쪽, 다음 단은 그 왼쪽에 놓이고,
    // 단 안의 글자는 위에서 아래로 쌓인다 (가로 한 줄로 그리지 않는다).
    // Vertical writing: the first stored line is the rightmost column, characters go top to bottom.
    model::Paragraph p;
    p.text = u"\uAC00\uB098\uB2E4";
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.segmentWidth = 20000;
    p.lineSegs.push_back(seg);  // 첫 단: 가나
    seg.textStart = 2;
    seg.vertPos = 1600;
    p.lineSegs.push_back(seg);  // 둘째 단: 다
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    render::Device::GlyphAudit& a = render::Device::audit();
    a.enabled = true;
    a.boxes.clear();
    raster::Bitmap bmp(400, 400, raster::Bitmap::argb(255, 255, 255, 255));
    render::Device dev(bmp, fonts.glyphCache(), 72);
    render::ParagraphRenderer::drawListVertical(ctx, dev, {p}, 10000, 1000, 20000);
    a.enabled = false;
    const render::Device::GlyphAudit::Box* box[3] = {nullptr, nullptr, nullptr};
    for (const auto& b : a.boxes) {
        if (b.codePoint >= 0xAC00 && b.codePoint <= 0xB2E4) {
            int32_t k = b.codePoint == 0xAC00 ? 0 : b.codePoint == 0xB098 ? 1 : 2;
            box[k] = &b;
        }
    }
    bool ok = box[0] != nullptr && box[1] != nullptr && box[2] != nullptr;
    check(ok && std::fabs(box[0]->x0 - box[1]->x0) < 1 && box[1]->y0 > box[0]->y1 - 1 && box[2]->x1 < box[0]->x0 + 1,
          "vertical text stacks characters down a column and puts the next column on the left");
    a.boxes.clear();
}

void testVerticalCellText() {
    // [한글] 세로쓰기 칸: 글자를 위에서 아래로 쌓고, 가운데 정렬이면 단을 칸 너비 가운데에 둔다. 행은 커지지 않는다.
    // A cell written vertically stacks its characters, centred across the cell, and does not grow its row.
    model::TableControl t;
    t.rows = 1; t.cols = 1;
    t.placement.width = 3000; t.placement.height = 8000;
    model::TableCell c;
    c.width = 3000; c.height = 8000; c.listIndex = 0; c.vertAlign = 1; c.textDirection = 1;
    t.cells.push_back(c);
    model::Paragraph p;
    p.text = u"\uAC00\uB098\uB2E4";
    model::LineSeg seg;
    seg.lineHeight = 1000; seg.textHeight = 1000; seg.baselineGap = 500; seg.segmentWidth = 8000;
    p.lineSegs.push_back(seg);
    t.lists.push_back({p});
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    render::Device::GlyphAudit& a = render::Device::audit();
    a.enabled = true;
    a.boxes.clear();
    raster::Bitmap bmp(200, 200, raster::Bitmap::argb(255, 255, 255, 255));
    render::Device dev(bmp, fonts.glyphCache(), 72);
    render::TableRenderer::drawSlice(ctx, dev, t, 1000, 1000, 0, 8000);
    a.enabled = false;
    bool ok = a.boxes.size() == 3;
    for (size_t k = 0; ok && k < 3; k++) {
        ok = std::fabs((a.boxes[k].x0 + a.boxes[k].x1) / 2 - 25) < 1.5;
        if (k > 0) ok = ok && std::fabs(a.boxes[k].y0 - a.boxes[k - 1].y0 - 10) < 1;
    }
    check(ok, "vertical cell text stacks down the middle of the cell");
    check(std::fabs(render::TableRenderer::geometry(ctx, t).rowY.back() - 8000) < 1, "vertical cell keeps its row height");
    a.boxes.clear();
}

void testSpreadComposeInFrame() {
    // [한글] 네모 안에 나란히 쓰는 두 글자('10')는 전각 한 칸을 차지하고 서로 겹치지 않는다.
    // Two characters spread inside a rectangle take one full-width cell and stand side by side.
    auto g = std::make_shared<model::GenericControl>(model::ControlKind::Compose, 0);
    g->composeText = u"10";
    g->composeFrame = 3;
    g->composeSpread = true;
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    double size = ctx.style(0, model::LANG_HANGUL).size;
    check(std::fabs(render::LineLayout::composeWidth(ctx, 0, *g) - size) < 1, "spread characters take a full-width cell");
    model::Paragraph p;
    p.text.push_back(model::FIELD_CHAR);
    p.controls.push_back(g);
    model::LineSeg seg;
    seg.lineHeight = 1000; seg.textHeight = 1000; seg.baselineGap = 850; seg.segmentWidth = 8000;
    p.lineSegs.push_back(seg);
    render::Device::GlyphAudit& a = render::Device::audit();
    a.enabled = true;
    a.boxes.clear();
    raster::Bitmap bmp(200, 200, raster::Bitmap::argb(255, 255, 255, 255));
    render::Device dev(bmp, fonts.glyphCache(), 72);
    render::ParagraphRenderer::drawList(ctx, dev, {p}, 1000, 1000, 8000);
    a.enabled = false;
    check(a.boxes.size() == 2 && a.boxes[1].x0 > a.boxes[0].x0 + 1, "spread characters stand side by side");
    a.boxes.clear();
}

void testFollowingFloatKeepsBelow() {
    // [한글] 첫 문단의 표가 다음 문단까지의 빈칸을 채우면, 다음 문단의 표는 그 빈칸이 아니라 자기 줄 자리에 놓인다.
    // The room the first paragraph's table fills is not taken for the next paragraph's table.
    auto para = [](int32_t vert, int32_t height) {
        model::Paragraph p;
        p.text.push_back(model::OBJECT_CHAR);
        auto t = std::make_shared<model::TableControl>();
        t->rows = 1; t->cols = 1;
        t->placement.width = 5000; t->placement.height = height;
        t->placement.attr = (1LL << 21) | (2LL << 3) | (2LL << 8);
        model::TableCell c;
        c.width = 5000; c.height = height; c.listIndex = 0;
        t->cells.push_back(c);
        t->lists.push_back({model::Paragraph()});
        p.controls.push_back(t);
        model::LineSeg seg;
        seg.vertPos = vert; seg.lineHeight = 100; seg.textHeight = 100; seg.baselineGap = 85; seg.segmentWidth = 9000;
        p.lineSegs.push_back(seg);
        return p;
    };
    std::vector<model::Paragraph> list = {para(0, 7000), para(7000, 6500)};
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    std::vector<double> at =
        render::ParagraphRenderer::floatTops(ctx, list, 9000, render::ParagraphRenderer::lineTops(ctx, list, 9000));
    check(at.size() == 2 && std::fabs(at[1] - 7000) < 1, "a table below another paragraph's table keeps its own place");
}

void testLineAlignmentBaseline() {
    // [한글] 문단 세로 정렬이 위면 저장된 기준선 0 에서 글꼴 어센트만큼, 가운데면 절반 자리에서 0.35배만큼 아래가 기준선이다.
    // Top and centre line alignment: the stored baseline is the alignment point, not the text baseline.
    auto top = [](int64_t align, int32_t gap) {
        model::Document doc;
        doc.docInfo.paraShapes.resize(1);
        doc.docInfo.paraShapes[0].attr1 = align << 20;
        model::Paragraph p;
        p.text = u"\uAC00";
        model::LineSeg seg;
        seg.lineHeight = 1000; seg.textHeight = 1000; seg.baselineGap = gap; seg.segmentWidth = 8000;
        p.lineSegs.push_back(seg);
        font::FontManager fonts;
        render::RenderContext ctx(doc, fonts);
        render::Device::GlyphAudit& a = render::Device::audit();
        a.enabled = true;
        a.boxes.clear();
        raster::Bitmap bmp(400, 400, raster::Bitmap::argb(255, 255, 255, 255));
        render::Device dev(bmp, fonts.glyphCache(), 720);
        render::ParagraphRenderer::drawList(ctx, dev, {p}, 1000, 1000, 8000);
        a.enabled = false;
        double y = a.boxes.empty() ? -1 : a.boxes[0].y0;
        a.boxes.clear();
        return y;
    };
    const double base = top(0, 850);  // 한컴 글꼴의 기준선 0.85
    check(std::fabs(top(2, 500) - base) < 1.0, "centre line alignment puts the baseline 0.35 em below the middle");
    check(std::fabs(top(1, 0) - base - 1.0) < 1.5, "top line alignment puts the baseline one ascent below the top");
}

void testPageBackgroundFirstPageOnPaper() {
    // [한글] 쪽 테두리/배경: 배경은 '채울 영역'이 종이면 종이 전체에, '첫 쪽에만'이면 구역 첫 쪽에만 그린다
    // (한컴 2024). 테두리 선은 그대로 테두리 자리에 남는다.
    // The page background fills the whole paper and only the section's first page.
    model::Document doc;
    doc.sections.resize(1);
    model::BorderFill bf;
    bf.fillType = 1;
    bf.backgroundColor = 0x0000FF;  // COLORREF red
    doc.docInfo.borderFills.push_back(bf);
    auto def = std::make_shared<model::SectionDefControl>();
    def->firstPageOnly = 16;
    doc.sections[0].sectionDef = def;
    doc.sections[0].pageBorder.borderFillId = 1;
    doc.sections[0].pageBorder.fillArea = 0;
    model::Paragraph first;
    first.text = u"a";
    model::Paragraph second = first;
    second.breakType = 4;  // new page
    doc.sections[0].paragraphs = {first, second};
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    check(pages.size() == 2 && (pages[0].hideFlags & 16) == 0 && (pages[1].hideFlags & 16) != 0,
          "background shown on the section's first page only");
    raster::Bitmap one = render::PageRenderer::render(ctx, pages[0], 20, raster::Bitmap::argb(255, 255, 255, 255));
    raster::Bitmap two = render::PageRenderer::render(ctx, pages[1], 20, raster::Bitmap::argb(255, 255, 255, 255));
    // [한글] 종이 모서리(본문·테두리 바깥)까지 채워진다.
    check((one.get(1, 1) & 0xFFFFFF) == 0xFF0000 && (two.get(1, 1) & 0xFFFFFF) == 0xFFFFFF,
          "background fills the paper corner on the first page only");
}

void testFooterBottomAlignment() {
    // [한글] 꼬리말 영역의 세로 정렬이 '아래'면 내용을 영역 아래 끝에 맞춘다 (한컴 2024). 꼬리말 문단에 붙은
    // 개체(표·글상자)도 함께 내려간다.
    // A footer aligned to the bottom of its area sits on the area's bottom edge.
    auto glyphTop = [](int32_t align) {
        model::Document doc;
        doc.sections.resize(1);
        auto footer = std::make_shared<model::GenericControl>(model::ControlKind::Footer, 0);
        footer->textVertAlign = align;
        model::Paragraph line;
        line.text = u"x";
        model::LineSeg seg;
        seg.lineHeight = 1000;
        seg.textHeight = 1000;
        seg.segmentWidth = 20000;
        line.lineSegs.push_back(seg);
        footer->lists.push_back({line});
        model::Paragraph body;
        body.text = std::u16string(1, model::OBJECT_CHAR) + u"y";
        body.controls.push_back(footer);
        body.lineSegs.push_back(seg);
        doc.sections[0].paragraphs = {body};
        font::FontManager fonts;
        render::RenderContext ctx(doc, fonts);
        layout::Paginator pager(ctx);
        std::vector<layout::PageLayout> pages = pager.paginate();
        render::Device::GlyphAudit& a = render::Device::audit();
        a.enabled = true;
        a.boxes.clear();
        render::PageRenderer::render(ctx, pages[0], 72, raster::Bitmap::argb(255, 255, 255, 255));
        a.enabled = false;
        double top = -1;
        for (const auto& b : a.boxes) {
            if (b.codePoint == 'x') top = b.y0;
        }
        a.boxes.clear();
        return top;
    };
    model::PageDef pd;
    double shift = (pd.marginFooter - 1000) / 100.0;  // 72 dpi: 100 HU = 1 px
    double atTop = glyphTop(0);
    double atBottom = glyphTop(2);
    check(atTop > 0 && std::fabs(atBottom - atTop - shift) < 1.5, "a footer aligned to the bottom sits on the bottom of its area");
}

void testHeaderInEmptyCellParagraphIgnored() {
    // [한글] 표 칸 속 빈 문단(글자 없음)에 딸린 머리말은 쓰지 않는다. 글자가 있는 칸 속 문단의 머리말은 쓴다.
    // A header of an empty paragraph inside a cell is not applied; one of a cell paragraph with text is.
    auto build = [](bool emptyText) {
        model::Document doc;
        doc.sections.resize(1);
        auto header = std::make_shared<model::GenericControl>(model::ControlKind::Header, 0);
        model::Paragraph cellPara;
        if (!emptyText) cellPara.text = std::u16string(1, model::OBJECT_CHAR);
        cellPara.controls.push_back(header);
        auto table = std::make_shared<model::TableControl>();
        table->rows = 1;
        table->cols = 1;
        table->placement.attr = 1;  // 글자처럼
        table->placement.width = 10000;
        table->placement.height = 1000;
        model::TableCell cell;
        cell.width = 10000;
        cell.height = 1000;
        cell.listIndex = 0;
        table->cells.push_back(cell);
        table->lists.push_back({cellPara});
        model::Paragraph body;
        body.text = std::u16string(1, model::OBJECT_CHAR);
        body.controls.push_back(table);
        doc.sections[0].paragraphs = {body};
        font::FontManager fonts;
        render::RenderContext ctx(doc, fonts);
        layout::Paginator pager(ctx);
        std::vector<layout::PageLayout> pages = pager.paginate();
        return !pages.empty() && pages[0].header != nullptr;
    };
    check(!build(true) && build(false), "a header of an empty paragraph in a cell is not applied");
}

void testFloatAnchorBeforeSpacing() {
    // [한글] 글 앞 개체(문단 기준)만 있는 문단은 개체 위치를 문단 위 간격 앞(문단 위 끝)에서 잰다 (한컴 2024).
    // A paragraph-relative object in front of text counts from the paragraph's top, before its spacing.
    model::Document doc;
    doc.sections.resize(1);
    model::ParaShape spaced;
    spaced.spacingBefore = 400;
    doc.docInfo.paraShapes.push_back(spaced);
    auto t = std::make_shared<model::TableControl>();
    t->rows = 1;
    t->cols = 1;
    t->placement.attr = (2LL << 3) | (3LL << 21);  // 문단 기준, 글 앞
    t->placement.vertOffset = 56;
    t->placement.height = 2000;
    model::Paragraph para;
    para.text = std::u16string(1, model::OBJECT_CHAR);
    para.controls.push_back(t);
    model::LineSeg seg;
    seg.vertPos = 400;
    seg.lineHeight = 1000;
    para.lineSegs.push_back(seg);
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    check(std::fabs(render::ParagraphRenderer::floatAnchorTop(ctx, para, 400, 0)) < 1,
          "an object in front of text counts from the paragraph's top, before its spacing");
}

void testBottomPageNumberOnFooterBottom() {
    // [한글] 아래쪽 쪽 번호는 한컴 2024처럼 꼬리말 영역 맨 아래(종이 아래 끝 - 아래 여백)에 글자 아래를
    // 맞춘다. 기본 쪽(높이 84188, 아래 여백 4252)을 72dpi로 그리면 글자 아래 끝이 799화소 근처.
    // A bottom page number rests on the bottom of the footer area (Hancom 2024).
    model::Document doc;
    doc.sections.resize(1);
    auto pn = std::make_shared<model::GenericControl>(model::ControlKind::PageNumberPos, 0);
    pn->pageNumberPosition = 5;  // 아래 가운데
    pn->sideChar = u'-';
    model::Paragraph body;
    body.text = std::u16string(1, model::OBJECT_CHAR) + u"y";
    body.controls.push_back(pn);
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.segmentWidth = 42520;
    body.lineSegs.push_back(seg);
    doc.sections[0].paragraphs = {body};
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    raster::Bitmap bmp = render::PageRenderer::render(ctx, pages[0], 72, raster::Bitmap::argb(255, 255, 255, 255));
    int lowest = -1;
    for (int y = bmp.height() / 2; y < bmp.height(); y++) {
        for (int x = 0; x < bmp.width(); x++) {
            if ((bmp.get(x, y) & 0xFF) < 128) lowest = y;
        }
    }
    check(lowest >= 794 && lowest <= 800, "a bottom page number rests on the bottom of the footer area");
}

void testSameLookBordersJoin() {
    // [한글] 번호가 다른 두 테두리라도 선이 같고 실제로 칠해지는 배경이 같으면(색 없음의 단색 = 배경 없음)
    // 보기에 같은 테두리로 보고 문단 상자를 하나로 잇는다. 선 종류가 다르면 잇지 않는다.
    // Border fills with equal lines and the same effective fill look the same.
    model::BorderFill a;
    a.left.type = a.right.type = a.top.type = a.bottom.type = 3;
    a.left.width = a.right.width = a.top.width = a.bottom.width = 1;
    model::BorderFill b = a;
    b.fillType = 1;
    b.backgroundColor = -1;
    model::BorderFill c = a;
    c.bottom.type = 1;
    check(render::BorderPainter::sameLook(a, b) && !render::BorderPainter::sameLook(a, c),
          "border fills with the same lines and no visible fill look the same");
}

void testRoundRectFollowsCurrentSize() {
    // [한글] 둥근 사각형의 둥근 정도는 그려지는 크기의 짧은 변 기준이다. 원래 2825x1274를 8427x1133으로
    // 늘린 50% 알약은 원래 좌표에서 가로 반지름이 566 x 2825/8427 = 190 (짧은 변 1274 기준이면 637).
    // The corner radius of a stretched rounded rectangle follows its drawn size.
    model::ShapeGeometry g;
    g.type = model::ShapeGeometry::RECT;
    g.roundRate = 50;
    g.originalWidth = 2825;
    g.originalHeight = 1274;
    g.currentWidth = 8427;
    g.currentHeight = 1133;
    raster::Path p = render::ShapeRenderer::outline(g);
    double firstX = p.coords().empty() ? -1 : p.coords()[0];
    check(std::fabs(firstX - 566.5 * 2825 / 8427) < 2, "a stretched rounded rectangle keeps round ends");
}

void testFooterParagraphBorderLine() {
    // [한글] 꼬리말 문단의 테두리 선(위 선)은 그린다 (한컴 2024). 칸·글상자 속 문단은 배경만 그린다.
    // A footer paragraph's border line is drawn, as Hancom 2024 does.
    model::Document doc;
    doc.sections.resize(1);
    model::BorderFill bf;
    bf.top.type = 1;
    bf.top.width = 3;
    doc.docInfo.borderFills.push_back(bf);
    model::ParaShape plain;
    doc.docInfo.paraShapes.push_back(plain);
    model::ParaShape boxed;
    boxed.borderFillId = 1;
    doc.docInfo.paraShapes.push_back(boxed);
    auto footer = std::make_shared<model::GenericControl>(model::ControlKind::Footer, 0);
    model::Paragraph line;
    line.text = u"x";
    line.paraShapeId = 1;
    model::LineSeg seg;
    seg.lineHeight = 1000;
    seg.textHeight = 1000;
    seg.segmentWidth = 42520;
    line.lineSegs.push_back(seg);
    footer->lists.push_back({line});
    model::Paragraph body;
    body.text = std::u16string(1, model::OBJECT_CHAR) + u"y";
    body.controls.push_back(footer);
    body.lineSegs.push_back(seg);
    doc.sections[0].paragraphs = {body};
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    layout::Paginator pager(ctx);
    std::vector<layout::PageLayout> pages = pager.paginate();
    raster::Bitmap bmp = render::PageRenderer::render(ctx, pages[0], 72, raster::Bitmap::argb(255, 255, 255, 255));
    int best = 0;
    for (int y = bmp.height() / 2; y < bmp.height(); y++) {
        int dark = 0;
        for (int x = 0; x < bmp.width(); x++) {
            if ((bmp.get(x, y) & 0xFF) < 128) dark++;
        }
        best = std::max(best, dark);
    }
    check(best > 300, "a footer paragraph draws its top border line");
}

void testFooterAlignmentKeepsLayeredObjectInside() {
    // [한글] 꼬리말 문단에 글 앞 개체(문단 기준)가 있으면, 아래 정렬은 그 개체가 영역 아래를 넘지 않을 만큼만
    // 내린다 (칸·글상자와 같은 규칙). 글줄(900)이 아니라 개체 아래 끝(100 + 1784)에 맞춘다.
    // The footer's bottom alignment keeps an object in front of the text inside the area.
    auto glyphTop = [](bool withLogo) {
        model::Document doc;
        doc.sections.resize(1);
        auto footer = std::make_shared<model::GenericControl>(model::ControlKind::Footer, 0);
        footer->textVertAlign = 2;
        model::Paragraph line;
        line.text = u"x";
        model::LineSeg seg;
        seg.lineHeight = 900;
        seg.textHeight = 900;
        seg.segmentWidth = 20000;
        line.lineSegs.push_back(seg);
        if (withLogo) {
            auto logo = std::make_shared<model::TableControl>();
            logo->rows = 1;
            logo->cols = 1;
            logo->placement.attr = (2LL << 3) | (3LL << 21);  // 문단 기준, 글 앞
            logo->placement.vertOffset = 100;
            logo->placement.horzOffset = 30000;
            logo->placement.width = 5000;
            logo->placement.height = 1784;
            model::TableCell cell;
            cell.width = 5000; cell.height = 1784; cell.listIndex = 0;
            logo->cells.push_back(cell);
            logo->lists.push_back({model::Paragraph()});
            line.text = std::u16string(1, model::OBJECT_CHAR) + u"x";
            line.controls.push_back(logo);
        }
        footer->lists.push_back({line});
        model::Paragraph body;
        body.text = std::u16string(1, model::OBJECT_CHAR) + u"y";
        body.controls.push_back(footer);
        body.lineSegs.push_back(seg);
        doc.sections[0].paragraphs = {body};
        font::FontManager fonts;
        render::RenderContext ctx(doc, fonts);
        layout::Paginator pager(ctx);
        std::vector<layout::PageLayout> pages = pager.paginate();
        render::Device::GlyphAudit& a = render::Device::audit();
        a.enabled = true;
        a.boxes.clear();
        render::PageRenderer::render(ctx, pages[0], 72, raster::Bitmap::argb(255, 255, 255, 255));
        a.enabled = false;
        double top = -1;
        for (const auto& b : a.boxes) {
            if (b.codePoint == 'x') top = b.y0;
        }
        a.boxes.clear();
        return top;
    };
    double plain = glyphTop(false);
    double withLogo = glyphTop(true);
    check(plain > 0 && std::fabs(plain - withLogo - (1884 - 900) / 100.0) < 1.5,
          "a footer object in front of the text stays inside the area when aligned to the bottom");
}

void testSameStoredLineInParagraph() {
    // A later line of one paragraph stored at the same position as the line before it (a cell
    // stored with height 0) follows that line instead of printing on top of it.
    // [한글] 한 문단 안 둘째 줄이 첫 줄과 같은 저장 위치이면 겹치지 않게 앞 줄 다음에 놓는다.
    model::Document doc;
    font::FontManager fonts;
    render::RenderContext ctx(doc, fonts);
    std::vector<model::Paragraph> list(1);
    list[0].text = std::u16string(81, u'x');
    int32_t vps[3] = {0, 0, 1920};
    uint32_t starts[3] = {0, 39, 78};
    for (int i = 0; i < 3; i++) {
        model::LineSeg seg;
        seg.textStart = starts[i];
        seg.vertPos = vps[i];
        seg.lineHeight = 1200;
        seg.textHeight = 1200;
        seg.lineSpacing = 720;
        seg.segmentWidth = 40712;
        list[0].lineSegs.push_back(seg);
    }
    std::vector<std::vector<double>> tops = render::ParagraphRenderer::lineTops(ctx, list, 40712);
    bool ok = tops.size() == 1 && tops[0].size() == 3 && std::fabs(tops[0][1] - 1920) < 0.5 &&
              tops[0][2] >= tops[0][1] + 1920 - 0.5;
    check(ok, "lines stored at the same position in one paragraph do not overlap");
}

std::vector<uint8_t> hexBytes(const char* hex) {
    std::vector<uint8_t> out;
    for (size_t i = 0; hex[i] != 0 && hex[i + 1] != 0; i += 2) {
        out.push_back(static_cast<uint8_t>(std::stoi(std::string(hex + i, 2), nullptr, 16)));
    }
    return out;
}

void testLineMetrics() {
    using hwpimg::font::HancomMetrics;
    int32_t hcr = HancomMetrics::find(u"\ud568\ucd08\ub86c\ubc14\ud0d5");  // 함초롬바탕
    check(hcr >= 0, "Hancom metrics know HCR Batang");
    check(HancomMetrics::width(hcr, 0xAC00) == 970, "HCR Batang Hangul width");
    check(HancomMetrics::width(hcr, ' ') == 300, "HCR Batang's own space is 0.3 em");
    check(HancomMetrics::find(u"times new roman") == HancomMetrics::find(u"Times New Roman"),
          "face lookup ignores case");
    check(HancomMetrics::width(HancomMetrics::find(u"Times New Roman"), 0xAC00) == 1000,
          "Hangul in a Latin font takes Haansoft Batang's width");
    check(HancomMetrics::find(u"Unknown Latin Face") < 0, "unknown Latin face");
    using hwpimg::render::LineBreaker;
    std::u16string t = u"\uac00\ub098 abc(\ub2e4)";  // 가나 abc(다)
    check(LineBreaker::canBreakBefore(t, 3, 0, 0), "break after a space");
    check(!LineBreaker::canBreakBefore(t, 1, 0, 0), "word unit keeps Hangul words");
    check(LineBreaker::canBreakBefore(t, 1, 0, 1), "character unit splits Hangul");
    check(!LineBreaker::canBreakBefore(t, 4, 0, 1), "Latin words stay whole");
    check(!LineBreaker::canBreakBefore(t, 8, 0, 1), "no line starts with a closing bracket");
    check(!LineBreaker::canBreakBefore(t, 7, 0, 1), "no line ends with an opening bracket");
    // [한글] HWPX 숨은 하이픈: 폭 없이 안 보이고, 그 뒤에서 영문 단어를 나눌 수 있다. 글 속 U+00AD 는 보인다.
    std::u16string soft = u"Word\ufff0processor";
    check(LineBreaker::canBreakBefore(soft, 5, 0, 0), "break after a soft hyphen");
    check(!LineBreaker::canBreakBefore(soft, 4, 0, 0), "no break before a soft hyphen");
    // 저장된 줄에서 확인한 규칙 / rules read from stored lines
    check(LineBreaker::canBreakBefore(u"----", 2, 2, 1), "character unit splits a run of hyphens");
    check(!LineBreaker::canBreakBefore(u"----", 2, 0, 1), "word unit keeps a run of hyphens");
    check(LineBreaker::canBreakBefore(u"BAS(\uBE4C\uB529)", 3, 0, 1), "break before a bracket that holds Hangul");
    check(!LineBreaker::canBreakBefore(u"unit(SU)", 4, 0, 1), "no break before a bracket that holds Latin");
    check(LineBreaker::canBreakBefore(u"\uC81C\u318D\uAC1C", 1, 0, 1), "break before the letter used as a middle dot");
    check(!LineBreaker::canBreakBefore(u"\uC81C\u318D\uAC1C", 1, 0, 0), "word unit keeps the letter used as a middle dot");
    check(LineBreaker::canBreakBefore(u"5\uFF5E9", 2, 0, 1), "break after a full-width tilde");
    check(!LineBreaker::canBreakBefore(u"5\uFF5E9", 1, 0, 1), "no break before a full-width tilde");
    check(!LineBreaker::canBreakBefore(u"<\uC81C", 1, 0, 1), "no line ends with a less-than sign");
    check(hwpimg::font::TextPainter::isInvisible(hwpimg::model::SOFT_HYPHEN), "a soft hyphen is not drawn inside a line");
    check(!hwpimg::font::TextPainter::isInvisible(0xAD), "a U+00AD in the text is drawn");
    // [한글] 한 자리 네모 숫자 (U+F02B6 = 네모 6), 두 자리 네모 10.
    int32_t frame = 0;
    check(hwpimg::render::LineLayout::circledNumber(u"\U000F02B6", &frame) == 6 && frame == 3, "one-digit boxed number");
    check(hwpimg::render::LineLayout::circledNumber(u"\U000F02BA\U000F02C3", &frame) == 10 && frame == 3, "two-digit boxed number");
}

void testCrypto() {
    // FIPS-197 appendix C vectors.
    std::vector<uint8_t> block = hexBytes("00112233445566778899aabbccddeeff");
    crypto::Aes a128(hexBytes("000102030405060708090a0b0c0d0e0f"));
    a128.encryptBlock(block.data());
    check(block == hexBytes("69c4e0d86a7b0430d8cdb78070b4c55a"), "aes-128 encrypt");
    a128.decryptBlock(block.data());
    check(block == hexBytes("00112233445566778899aabbccddeeff"), "aes-128 decrypt");
    crypto::Aes a256(hexBytes("000102030405060708090a0b0c0d0e0f101112131415161718191a1b1c1d1e1f"));
    a256.encryptBlock(block.data());
    check(block == hexBytes("8ea2b7ca516745bfeafc49904b496089"), "aes-256 encrypt");
    a256.decryptBlock(block.data());
    check(block == hexBytes("00112233445566778899aabbccddeeff"), "aes-256 decrypt");

    std::vector<uint8_t> abc = {'a', 'b', 'c'};
    check(crypto::Sha::sha1(abc) == hexBytes("a9993e364706816aba3e25717850c26c9cd0d89d"), "sha-1");
    check(crypto::Sha::sha256(abc) == hexBytes("ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad"), "sha-256");
    std::vector<uint8_t> pw = {'p', 'a', 's', 's', 'w', 'o', 'r', 'd'};
    std::vector<uint8_t> salt = {'s', 'a', 'l', 't'};
    check(crypto::Sha::pbkdf2(crypto::Sha::SHA1, pw, salt, 2, 20) == hexBytes("ea6c014dc72d6f8ccd1ed92ace1d41f0d8de8957"),
          "pbkdf2-hmac-sha1 (RFC 6070)");
    check(crypto::Sha::pbkdf2(crypto::Sha::SHA256, pw, salt, 1, 32) ==
              hexBytes("120fb6cffcf8b32c43e7225256c4f837a86548c92ccc35480805987cb70be17b"),
          "pbkdf2-hmac-sha256");
    check(crypto::OdfCrypto::base64("SGVsbG8=") == std::vector<uint8_t>({'H', 'e', 'l', 'l', 'o'}), "base64");

    // HWP 5.0 password stream (AES-128 CFB-1), vector shared with other HWP readers.
    std::vector<uint8_t> cipher;
    for (int32_t i = 0; i < 32; i++) cipher.push_back(static_cast<uint8_t>(i));
    check(crypto::HwpCrypto::decryptHwp5Stream(cipher, crypto::HwpCrypto::hwp5PasswordKey("helloworld")) ==
              hexBytes("00013eec903dbc26faff9c6cfb354800bcaa147b0ed15c32211737fa971de379"),
          "hwp5 password stream");
}

void testHwp3() {
    // FIPS 46 worked example (key 133457799BBCDFF1).
    std::vector<uint8_t> key = hexBytes("133457799bbcdff1");
    crypto::Des des(key.data());
    std::vector<uint8_t> block = hexBytes("0123456789abcdef");
    des.encryptBlock(block.data());
    check(block == hexBytes("85e813540f0ab405"), "des encrypt");
    des.decryptBlock(block.data());
    check(block == hexBytes("0123456789abcdef"), "des decrypt");

    // Johab: 0x8861 is the syllable "가".
    std::u16string out;
    check(hwp3::Johab::decode(0x8861, out) && out == u"\uAC00", "johab syllable");

    std::string sig = "HWP Document File V3.00 \x1a\x01\x02\x03\x04\x05";
    std::vector<uint8_t> head(sig.begin(), sig.end());
    head.resize(2048, 0);
    check(hwp3::Hwp3Parser::isHwp3(head), "hwp3 signature detected");
    head[0] = 'X';
    check(!hwp3::Hwp3Parser::isHwp3(head), "non-hwp3 rejected");
}

namespace {
bool contains(const std::vector<uint8_t>& data, const std::string& what) {
    return std::search(data.begin(), data.end(), what.begin(), what.end()) != data.end();
}
} // namespace

void testVectorPdf() {
    font::FontManager fonts;
    std::shared_ptr<font::FontSet> set = fonts.resolve(u"\uBC14\uD0D5", false, false);  // 바탕
    int32_t glyph = 0;
    int32_t face = set->find(0xAC00, glyph);  // 가
    const font::FontFace& ff = set->faces()[static_cast<size_t>(face)];
    check(glyph != 0, "font has a glyph for the vector test");

    // Subset keeps the glyph's outline at the same index and is much smaller than the font.
    std::vector<uint8_t> sub = font::FontSubsetter::subset(ff.font(), {glyph});
    auto data = std::make_shared<const std::vector<uint8_t>>(sub);
    std::shared_ptr<font::TrueTypeFont> back = font::TrueTypeFont::load(data, 0);
    raster::Path a, b;
    ff.font().appendOutline(glyph, a);
    back->appendOutline(glyph, b);
    check(back->numGlyphs() == ff.font().numGlyphs() && a.coords() == b.coords(), "subset font keeps the glyph");
    check(sub.size() * 10 < ff.font().data().size(), "subset font is small");

    pdf::PdfVectorWriter w;
    w.beginPage(59528, 84188);
    raster::Path rect;
    rect.addRect(7200, 7200, 14400, 7200);
    w.fillPath(rect, raster::Rasterizer::NONZERO, raster::Bitmap::argb(128, 255, 0, 0));
    w.strokeLine(0, 0, 7200, 7200, 50, raster::Bitmap::argb(255, 0, 0, 0), {100, 100});
    w.pushClip(0, 0, 30000, 30000, nullptr);
    raster::Bitmap img(2, 2, raster::Bitmap::argb(255, 0, 128, 255));
    img.set(0, 0, 0);
    w.drawImage(img, 0, 0, 2, 2, 100, 100, 7200, 7200);
    w.drawImage(img, 0, 0, 2, 2, 9000, 100, 7200, 7200);
    w.popClip();
    w.drawGlyph(ff, glyph, 0xAC00, 7200, 14400, 1000, 1.0, 0, raster::Bitmap::argb(255, 0, 0, 0), 0);
    w.endPage();
    std::vector<uint8_t> out = w.finish();
    std::string head(out.begin(), out.begin() + 8);
    check(head == "%PDF-1.4", "vector PDF header");
    check(contains(out, "/FontFile2") && contains(out, "/ToUnicode") && contains(out, "/Identity-H"),
          "vector PDF embeds the font with a ToUnicode map");
    check(contains(out, "/SMask") && contains(out, "/GS128"), "vector PDF keeps transparency");
    size_t images = 0;
    std::string tag = "/Subtype /Image /Width 2";
    for (auto it = out.begin(); (it = std::search(it, out.end(), tag.begin(), tag.end())) != out.end(); ++it) images++;
    check(images == 2, "a picture drawn twice is stored once (plus its mask)");

    // [한글] 같은 글리프를 두 글자로 쓰면(글꼴에 없는 ▸ 를 ▶ 글리프로 글자 층에 넣을 때) 글꼴을 한 벌 더 넣어
    // ToUnicode 가 두 글자를 모두 제 글자로 적는다. 같은 글자를 다시 쓰면 벌을 늘리지 않는다.
    // One glyph used for two characters goes into a second copy of the font, so both map right.
    auto countOf = [](const std::vector<uint8_t>& bytes, const std::string& t) {
        size_t n = 0;
        for (auto it = bytes.begin(); (it = std::search(it, bytes.end(), t.begin(), t.end())) != bytes.end(); ++it) n++;
        return n;
    };
    pdf::PdfVectorWriter w2;
    w2.beginPage(59528, 84188);
    w2.drawGlyph(ff, glyph, 0x25B6, 7200, 14400, 1000, 1.0, 0, raster::Bitmap::argb(255, 0, 0, 0), 0);
    w2.drawTextOnly(ff, glyph, 0x25B8, 9000, 14400, 1000, 1.0, 0);
    w2.drawGlyph(ff, glyph, 0x25B6, 11000, 14400, 1000, 1.0, 0, raster::Bitmap::argb(255, 0, 0, 0), 0);
    w2.endPage();
    std::vector<uint8_t> two = w2.finish();
    check(countOf(two, "/ToUnicode") == 2, "one glyph used for two characters maps each to its own character");
}

void testSmallTriangleStaysInPdfText() {
    // [한글] 벡터 PDF: 도형으로 그린 작은 삼각형(▸)도 글자 층에는 그 글자로 남아 찾기·복사가 된다.
    // Vector PDF: a small triangle drawn as a shape still goes into the text layer as that character.
    struct Text : render::VectorSink {
        int32_t paths = 0;
        int32_t textOnly = 0;
        int32_t codePoint = 0;
        void fillPath(const raster::Path&, int32_t, int32_t) override { paths++; }
        void strokeLine(double, double, double, double, double, int32_t, const std::vector<double>&) override {}
        void drawImage(const raster::Bitmap&, double, double, double, double, double, double, double, double) override {}
        void drawGlyph(const font::FontFace&, int32_t, int32_t, double, double, double, double, double, int32_t,
                       double) override {}
        void drawTextOnly(const font::FontFace&, int32_t, int32_t cp, double, double, double, double, double) override {
            textOnly++;
            codePoint = cp;
        }
        void pushClip(double, double, double, double, const raster::Path*) override {}
        void popClip() override {}
    } sink;
    font::FontManager fonts;
    std::shared_ptr<font::FontSet> set = fonts.resolve(u"Batang", false, false);
    render::Device dev(sink, fonts.glyphCache(), 72);
    dev.drawChar(*set, 0x25B8, 1000, 10000, 1000, 1.0, raster::Bitmap::argb(255, 0, 0, 0));
    check(sink.paths == 1 && sink.textOnly == 1 && sink.codePoint == 0x25B8,
          "a small triangle drawn as a shape stays in the PDF text layer");
}

void testMostlyClippedGlyphLeftOutOfPdfText() {
    // [한글] 벡터 PDF: 자르기 영역에 반 넘게 잘린 글자(나뉜 표 행 끝의 조각)는 글자 층에 넣지 않는다.
    // 다음 조각에 온전히 그려지는 같은 줄이 복사·검색할 때 두 번 나오지 않게 한다.
    // Vector PDF: a glyph mostly outside the clip is left out of the text layer.
    struct Count : render::VectorSink {
        int32_t glyphs = 0;
        void fillPath(const raster::Path&, int32_t, int32_t) override {}
        void strokeLine(double, double, double, double, double, int32_t, const std::vector<double>&) override {}
        void drawImage(const raster::Bitmap&, double, double, double, double, double, double, double, double) override {}
        void drawGlyph(const font::FontFace&, int32_t, int32_t, double, double, double, double, double, int32_t,
                       double) override { glyphs++; }
        void pushClip(double, double, double, double, const raster::Path*) override {}
        void popClip() override {}
    } sink;
    font::FontManager fonts;
    std::shared_ptr<font::FontSet> set = fonts.resolve(u"\uBC14\uD0D5", false, false);  // 바탕
    render::Device dev(sink, fonts.glyphCache(), 72);
    // 글자 크기 1000, 기준선 10000: 글자 높이 9200~10200. 자르기 아래 끝 9400 이면 거의 다 잘린다.
    dev.pushClip(0, 0, 50000, 9400);
    dev.drawChar(*set, 0xAC00, 1000, 10000, 1000, 1.0, raster::Bitmap::argb(255, 0, 0, 0));
    int32_t mostlyCut = sink.glyphs;
    dev.popClip();
    // 자르기 아래 끝 10000 이면 글자 대부분이 보인다.
    dev.pushClip(0, 0, 50000, 10000);
    dev.drawChar(*set, 0xAC00, 1000, 10000, 1000, 1.0, raster::Bitmap::argb(255, 0, 0, 0));
    int32_t mostlyShown = sink.glyphs - mostlyCut;
    dev.popClip();
    check(mostlyCut == 0 && mostlyShown == 1, "a glyph mostly outside the clip is left out of the PDF text");
}

void testVectorPdfSample(const std::string& dir) {
    try {
        std::shared_ptr<const model::Document> doc(api::DocumentLoader::loadFile(dir + "/sample.hwp", "").release());
        api::DocumentRenderer r(doc, std::make_shared<font::FontManager>());
        api::RenderOptions o;
        o.format = api::ImageFormat::Pdf;
        o.vectorPdf = true;
        std::vector<uint8_t> pdf = r.renderVectorPdf(0, r.pageCount() - 1, o);
        check(contains(pdf, "/Count 3") && contains(pdf, "/FontFile2"), "sample as vector PDF");
    } catch (const HwpException& e) {
        check(false, e.what());
    }
}

namespace {
// [한글] 글꼴 하나, 글자 모양 하나, 문단 모양 하나인 문서. A document with one face and one paragraph shape.
void oneFaceDocument(model::Document& doc, const std::u16string& face, int64_t paraAttr, int32_t leftMargin = 0) {
    model::FaceName f;
    f.name = face;
    for (int32_t l = 0; l < model::LANG_COUNT; l++) doc.docInfo.faceNames[l].push_back(f);
    doc.docInfo.charShapes.push_back(model::CharShape());
    model::ParaShape ps;
    ps.attr1 = paraAttr;
    ps.leftMargin = leftMargin;
    doc.docInfo.paraShapes.push_back(ps);
}

model::Paragraph textLines(const std::u16string& text, const std::vector<int32_t>& starts, int32_t width) {
    model::Paragraph p;
    p.text = text;
    for (size_t i = 0; i < starts.size(); i++) {
        model::LineSeg s;
        s.textStart = starts[i];
        s.vertPos = static_cast<int32_t>(i) * 1600;
        s.lineHeight = 1000;
        s.textHeight = 1000;
        s.lineSpacing = 600;
        s.segmentWidth = width;
        p.lineSegs.push_back(s);
    }
    return p;
}

const char16_t* const HAANSOFT_BATANG_NAME = u"\uD55C\uCEF4\uBC14\uD0D5";  // 한컴바탕
const char16_t* const HANYANG_NAME = u"\uD55C\uC591\uC2E0\uBA85\uC870";    // 한양신명조
const char16_t* const NANUM_NAME = u"\uB098\uB214\uACE0\uB515";            // 나눔고딕
} // namespace

void testMeasuredFaceWidths() {
    // [한글] 한컴 2024 PDF에서 잰 글자 폭과 글꼴 대신하기. Widths and stand-in faces measured in Hancom 2024 PDFs.
    using font::HancomMetrics;
    const int32_t batang = HancomMetrics::find(HAANSOFT_BATANG_NAME);
    const int32_t hanyang = HancomMetrics::find(HANYANG_NAME);
    const int32_t malgun = HancomMetrics::find(u"\uB9D1\uC740 \uACE0\uB515");
    check(HancomMetrics::find(NANUM_NAME) == batang, "a Korean face Hancom lacks is set in Haansoft Batang");
    check(HancomMetrics::find(HANYANG_NAME, 1, u"") == batang, "an old face recorded as TrueType falls back to Haansoft Batang");
    check(HancomMetrics::find(HANYANG_NAME, 1, HANYANG_NAME) == hanyang, "a substitute that is an old face keeps its widths");
    check(HancomMetrics::find(HANYANG_NAME, 2, u"") == hanyang, "an HFT face keeps its own widths");
    check(HancomMetrics::oldHancomFont(HancomMetrics::find(NANUM_NAME, 2, u"")), "an unknown HFT face uses the old faces' widths");
    check(HancomMetrics::boldExtra(hanyang, 0xAC00) == 50 && HancomMetrics::boldExtra(hanyang, ' ') == 0 &&
          HancomMetrics::boldExtra(malgun, 0xAC00) == 0, "only the old faces grow in bold, and not their spaces");
    check(HancomMetrics::ownWidths(HAANSOFT_BATANG_NAME, batang) && !HancomMetrics::ownWidths(NANUM_NAME, batang) &&
          !HancomMetrics::ownWidths(HANYANG_NAME, hanyang), "a stand-in or an old face has no widths of its own");
    check(HancomMetrics::width(hanyang, 0x25CB) == 1000 && HancomMetrics::width(hanyang, 0x2027) == 500,
          "symbols of the old faces take a full cell, the hyphenation point half");
}

void testSymbolShapes() {
    // [한글] 글꼴에 없는 한컴 기호는 도형으로 그린다. Symbols no font has are drawn as shapes.
    font::FontManager fonts;
    std::shared_ptr<font::FontSet> set = fonts.resolve(u"\uBC14\uD0D5", false, false);
    check(set->drawsShape(0xF0806) && !set->drawsShape(0xAC00), "a private-use box line is drawn as a shape");
    check(std::fabs(font::TextPainter::advance(*set, 0xF0806, 1000, 1.0) - 500) < 0.01, "a box line takes half an em");
    std::vector<double> b;
    check(font::SymbolShapes::path(0x25FC, 0, 0, 1000, 1.0).bounds(b) && std::fabs(b[0] - 237) < 0.01 &&
          std::fabs(b[2] - 747) < 0.01 && std::fabs(b[3] + 30) < 0.01, "a medium black square has its measured size");
    check(font::FontSet::boxedSyllable(font::FontSet::CIRCLED_WOO) == 0xC6B0 && font::FontSet::inCircle(font::FontSet::CIRCLED_WOO),
          "the postcode mark is a syllable in a circle");
    int32_t dot = 0, point = 0, box = 0, lone = 0;
    set->find(0xB7, dot);
    set->find(0x2027, point);
    set->find(0x25A1, box);
    set->find(0xD834, lone);
    check(dot != 0 && dot == point, "a hyphenation point is drawn as a middle dot");
    check(box != 0 && box == lone, "a lone surrogate is drawn as a white square");
}

void testLineSpacesAndTabs() {
    // [한글] 넘치는 줄은 빈칸부터 좁히고, 줄 첫머리 빈칸은 늘리지 않으며, 나눔 정렬은 낱말 사이만 벌리고, 탭 자리는
    // 왼쪽 여백이 시작하는 곳에서 잰다.
    // An overfull line narrows its spaces first; leading spaces keep their width; Divide spreads words
    // only; tab stops count from where the left margin starts.
    font::FontManager fonts;
    auto lay = [&fonts](model::Document& doc, const model::Paragraph& p) {
        render::RenderContext ctx(doc, fonts);
        return render::LineLayout::layout(ctx, p, p.lineSegs, 0, p.lineSegs[0].segmentWidth);
    };
    const std::u16string seven = u"\uAC00\uB098\uB2E4\uB77C \uB9C8\uBC14\uC0AC";  // 빈칸 하나, 7500
    {
        model::Document doc;
        oneFaceDocument(doc, HAANSOFT_BATANG_NAME, 20LL << 9);
        std::vector<render::LineLayout::Item> it = lay(doc, textLines(seven, {0}, 7450));
        check(std::fabs(it[4].width - 450) < 1 && std::fabs(it[0].squeeze - 1) < 1e-9, "an overfull line narrows its spaces first");
        it = lay(doc, textLines(seven, {0}, 7000));
        check(std::fabs(it[4].width - 400) < 1 && std::fabs(it[0].squeeze - (1 - 400.0 / 7000)) < 1e-6,
              "past the minimum space the characters narrow too");
        it = lay(doc, textLines(u" \uAC00 \uB098 \uB2E4", {0, 5}, 4000));
        check(std::fabs(it[0].width - 500) < 1 && std::fabs(it[2].width - 1500) < 1, "a space at the start of a justified line is not spread");
        render::RenderContext ctx(doc, fonts);
        const render::CharStyle& st = ctx.style(0, model::LANG_LATIN);
        check(std::fabs(render::LineLayout::advance(st, 0xA0, 1000) - 500) < 0.5, "a non-breaking space is half an em");
    }
    {
        model::Document doc;
        oneFaceDocument(doc, HAANSOFT_BATANG_NAME, 5LL << 2);
        std::vector<render::LineLayout::Item> it = lay(doc, textLines(u"\uAC00\uB098", {0}, 4000));
        check(std::fabs(it[1].x - 1000) < 1, "a divided line without spaces stays left");
        it = lay(doc, textLines(u"\uAC00\uB098 \uB2E4", {0}, 5000));
        check(std::fabs(it[1].x - 1000) < 1 && std::fabs(it[3].x - 4000) < 1, "a divided line spreads its words");
    }
    {
        model::Document doc;
        oneFaceDocument(doc, HAANSOFT_BATANG_NAME, 1LL << 2, 1000);
        model::TabDef tabs;
        model::TabStop stop;
        stop.position = 4000;
        tabs.stops.push_back(stop);
        doc.docInfo.tabDefs.push_back(tabs);
        std::vector<render::LineLayout::Item> it = lay(doc, textLines(u"\uAC00\t\uB098", {0}, 20000));
        check(std::fabs(it[2].x - 3000) < 1, "a tab stop counts from where the left margin starts");
    }
}

void testStoredLinesFarTooWide() {
    // [한글] 자기 폭 표가 있는 글꼴의 줄이 너비의 1.125배를 넘으면 문단의 줄을 다시 나눈다.
    // Stored lines over 1.125 times their width are broken again, for faces with their own widths only.
    font::FontManager fonts;
    auto broken = [&fonts](const char16_t* face, int32_t width) {
        model::Document doc;
        oneFaceDocument(doc, face, 0);
        const model::Paragraph p = textLines(std::u16string(24, u'\uAC00'), {0, 12}, width);
        render::RenderContext ctx(doc, fonts);
        ctx.lineSegs(p, width);
        return ctx.synthesized(p);
    };
    check(broken(HAANSOFT_BATANG_NAME, 10000), "a line 1.2 times its width is broken again");
    check(!broken(HAANSOFT_BATANG_NAME, 11000), "a line 1.09 times its width keeps its break");
    check(!broken(NANUM_NAME, 10000), "a face set in a stand-in keeps its stored lines");
}

void testBalancedColumnBreaks() {
    // [한글] 배분 다단의 마지막 단에서 단을 나누면 새 쪽이 아니라 그 아래에서 단을 다시 시작한다.
    // A column break in the last of balanced columns starts the columns again below, not on a new page.
    auto pageCount = [](int32_t columnType) {
        model::Document doc;
        doc.sections.resize(1);
        model::Section& sec = doc.sections[0];
        for (int32_t i = 0; i < 3; i++) {
            model::Paragraph p = textLines(u"x", {0}, 10000);
            if (i > 0) p.breakType = 8;
            if (i == 0) {
                auto cold = std::make_shared<model::GenericControl>(model::ControlKind::ColumnDef, model::ctrlId('c', 'o', 'l', 'd'));
                cold->columnCount = 2;
                cold->columnGap = 1000;
                cold->columnType = columnType;
                p.controls.push_back(cold);
            }
            sec.paragraphs.push_back(p);
        }
        font::FontManager fonts;
        render::RenderContext ctx(doc, fonts);
        layout::Paginator pager(ctx);
        return pager.paginate().size();
    };
    check(pageCount(1) == 1, "balanced columns go on below after their last column");
    check(pageCount(0) == 2, "ordinary columns go on on the next page");
}

void testNoteSeparatorLength() {
    // [한글] 각주 구분선 길이: 5 cm, 2 cm, 단의 1/3, 단 너비. Note separator lengths.
    model::NoteShape ns;
    check(ns.separatorLength(40000) == 14173 && ns.separatorLength(9000) == 9000, "the default separator is 5 cm, within the column");
    ns.lineLength = -2;
    check(ns.separatorLength(40000) == 5669, "separator length -2 is 2 cm");
    ns.lineLength = -3;
    check(ns.separatorLength(39000) == 13000, "separator length -3 is a third of the column");
    ns.lineLength = -4;
    check(ns.separatorLength(39000) == 39000, "separator length -4 is the column");
}

void testLargeImageFillIsReduced() {
    // [한글] 원래 크기로 채우는 그림이 상자보다 크면 상자에 맞춰 줄인다. A larger picture fill is reduced to the box.
    raster::Bitmap img(400, 10, raster::Bitmap::argb(255, 255, 0, 0));
    for (int32_t y = 0; y < 10; y++) {
        for (int32_t x = 200; x < 400; x++) img.set(x, y, raster::Bitmap::argb(255, 0, 0, 255));
    }
    font::FontManager fonts;
    raster::Bitmap bmp(100, 100, raster::Bitmap::argb(255, 255, 255, 255));
    render::Device dev(bmp, fonts.glyphCache(), 72);
    render::BorderPainter::drawImageFill(dev, img, 9, 0, 0, 10000, 10000);  // 왼쪽 가운데
    const int32_t left = bmp.get(10, 50), right = bmp.get(90, 50);
    check(((left >> 16) & 0xFF) > 200 && (right & 0xFF) > 200 && ((right >> 16) & 0xFF) < 50, "a picture fill wider than the box is reduced to it");
}

void testHwpxHiddenDeletions(const std::string& dir) {
    // [한글] 감춘 삭제(hide="1")의 글은 읽지 않고, 통째로 지워진 문단은 뺀다.
    // Text of deletions recorded as hidden is left out, and so is a paragraph deleted whole.
    hwpimg::io::ZipReader zip(hwpimg::io::FileUtil::readAll(dir + "/sample.hwpx"));
    std::vector<uint8_t> raw = zip.read("Contents/header.xml");
    std::string head(raw.begin(), raw.end());
    raw = zip.read("Contents/section0.xml");
    std::string xml(raw.begin(), raw.end());
    const size_t refEnd = head.find("</hh:refList>");
    const size_t at = xml.find("<hp:t>", xml.find("<hp:p id=\"1\""));
    const size_t next = xml.find("<hp:p id=\"2\"");
    check(refEnd != std::string::npos && at != std::string::npos && next != std::string::npos, "sample has the parts to change");
    if (refEnd == std::string::npos || at == std::string::npos || next == std::string::npos) return;
    head.insert(refEnd + 13, "<hh:trackChanges itemCnt=\"1\"><hh:trackChange type=\"Delete\" hide=\"1\" id=\"7\"/></hh:trackChanges>");
    xml.insert(next, "<hp:p id=\"9\" paraPrIDRef=\"0\" styleIDRef=\"0\"><hp:run charPrIDRef=\"0\"><hp:t><hp:deleteBegin Id=\"3\" TcId=\"7\"/>"
                     "WHOLE<hp:deleteEnd Id=\"3\" TcId=\"7\" paraend=\"1\"/></hp:t></hp:run></hp:p>");
    xml.insert(at + 6, "KEEP<hp:deleteBegin Id=\"2\" TcId=\"7\"/>GONE<hp:deleteEnd Id=\"2\" TcId=\"7\" paraend=\"0\"/>");
    const size_t before = api::DocumentLoader::load(hwpimg::io::FileUtil::readAll(dir + "/sample.hwpx"))->sections[0].paragraphs.size();
    std::unique_ptr<model::Document> doc = api::DocumentLoader::load(hwpxWithPart(hwpxWithSection(dir, xml), "Contents/header.xml", head));
    const std::vector<model::Paragraph>& paras = doc->sections[0].paragraphs;
    check(paras.size() == before, "a paragraph deleted whole is dropped");
    check(paras[1].text.compare(0, 4, u"KEEP") == 0 && paras[1].text.find(u"GONE") == std::u16string::npos && paras[1].reflow,
          "hidden deleted text is left out");
}

void testHwpxOldUnitsAndDamagedSize(const std::string& dir) {
    // [한글] 문단 여백의 두 배 값은 xmlVersion 1.4 미만에서만이고, 4096pt 를 넘는 글자 크기는 버린다.
    // Paragraph margins are doubled only below xmlVersion 1.4; a size beyond 4096 pt is dropped.
    const std::vector<uint8_t> file = hwpimg::io::FileUtil::readAll(dir + "/sample.hwpx");
    hwpimg::io::ZipReader zip(file);
    std::vector<uint8_t> raw = zip.read("version.xml");
    std::string version(raw.begin(), raw.end());
    raw = zip.read("Contents/header.xml");
    std::string head(raw.begin(), raw.end());
    const size_t v = version.find("xmlVersion=\"1.4\"");
    const size_t h = head.find("height=\"1600\"");
    check(v != std::string::npos && h != std::string::npos, "sample has a version and a size to change");
    if (v == std::string::npos || h == std::string::npos) return;
    version.replace(v, 16, "xmlVersion=\"1.2\"");
    head.replace(h, 13, "height=\"99999999\"");
    std::unique_ptr<model::Document> now = api::DocumentLoader::load(hwpxWithPart(file, "Contents/header.xml", head));
    std::unique_ptr<model::Document> old = api::DocumentLoader::load(hwpxWithPart(file, "version.xml", version));
    check(now->docInfo.paraShapes[0].spacingAfter == 600, "margins of xmlVersion 1.4 are read as they are");
    check(old->docInfo.paraShapes[0].spacingAfter == 300, "margins of older files are halved");
    check(now->docInfo.charShapes[1].baseSize == 1000, "a damaged character size becomes 10 pt");
    check(now->docInfo.faceNames[0][0].type == 1, "the kind of a face is read");
}

void testHwpxTextBoxInPaperCoordinates(const std::string& dir) {
    // [한글] 종이 기준으로 적힌 글상자 줄 위치는 상자 안으로 되돌리고, 옆 캡션의 세로 정렬을 읽는다.
    // Text box lines stored in paper coordinates move back into the box; a side caption's alignment is read.
    hwpimg::io::ZipReader zip(hwpimg::io::FileUtil::readAll(dir + "/sample.hwpx"));
    std::vector<uint8_t> raw = zip.read("Contents/section0.xml");
    std::string xml(raw.begin(), raw.end());
    const size_t at = xml.find("<hp:t>", xml.find("<hp:p id=\"1\""));
    check(at != std::string::npos, "sample has a text run");
    if (at == std::string::npos) return;
    xml.insert(at, "<hp:rect><hp:sz width=\"9000\" height=\"3000\"/><hp:pos treatAsChar=\"0\" vertRelTo=\"PAPER\" horzRelTo=\"PAPER\" "
                   "vertAlign=\"TOP\" horzAlign=\"LEFT\" vertOffset=\"20000\" horzOffset=\"7000\"/>"
                   "<hp:drawText><hp:subList><hp:p id=\"0\" paraPrIDRef=\"0\"><hp:run charPrIDRef=\"0\"><hp:t>A</hp:t></hp:run>"
                   "<hp:linesegarray><hp:lineseg textpos=\"0\" vertpos=\"20000\" vertsize=\"1000\" textheight=\"1000\" baseline=\"850\" "
                   "spacing=\"600\" horzpos=\"7000\" horzsize=\"9000\"/></hp:linesegarray></hp:p></hp:subList></hp:drawText>"
                   "<hp:caption side=\"RIGHT\" width=\"3000\" gap=\"100\"><hp:subList vertAlign=\"CENTER\"><hp:p id=\"0\" paraPrIDRef=\"0\">"
                   "<hp:run charPrIDRef=\"0\"><hp:t>B</hp:t></hp:run></hp:p></hp:subList></hp:caption></hp:rect>");
    std::unique_ptr<model::Document> doc = api::DocumentLoader::load(hwpxWithSection(dir, xml));
    const model::Control* box = nullptr;
    for (const auto& c : doc->sections[0].paragraphs[1].controls) box = c.get();
    const bool ok = box != nullptr && box->lists.size() == 2 && box->lists[0][0].lineSegs.size() == 1;
    check(ok && box->lists[0][0].lineSegs[0].vertPos == 0 && box->lists[0][0].lineSegs[0].columnStart == 0,
          "text box lines in paper coordinates move into the box");
    check(ok && box->caption.list == 1 && box->caption.side == 1 && box->caption.vertAlign == 1, "a shape's caption is read with its alignment");
}

int main(int argc, char** argv) {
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
    testBallotBoxMark();
    testSmallTriangleShape();
    testFullNumberFormat();
    testBorderCornerReach();
    testCellPictureGrowsRow();
    testNestedInlineTableGrowsCell();
    testCellFloatingTableGrowsRow();
    testEmptyRowLeavesPictureSlack();
    testSquareObjectAnchorsAtParagraphTop();
    testColumnTableFillsBothColumns();
    testSpacingPushedEmptyParagraphStays();
    testWideSquareTableAnchorsAboveSpacing();
    testStoredFirstPartHeight();
    testCellSplitFirstPartLeavesMargin();
    testMovedTableKeepsTopMargin();
    testCellSplitTableKeepsTopMargin();
    testInlineTableFittingPageKeepsStoredRows();
    testUnsplitSavedRowKeepsStoredHeight();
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
    testRowSplitTableKeepsMergedCellWhole();
    testStaleSpanKeepsOneRowHeights();
    testLastEmptyParagraphOpensPage();
    testOverflowingBlankMovesInColumns();
    testTextParagraphTableAnchorsAboveSpacing();
    testLineStoredBackOverBlankLinesStays();
    testLineMovedByNextLineRestartGoesToNextPage();
    testTableWithOnlyTitleRowsFittingMoves();
    testObjectAnchoredOnLaterLineStandsAboveIt();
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
    testStaleRowsShrinkToTableHeight();
    testOneRowTableWithoutStoredLines();
    testDiscardedLinesKeepBreaks();
    testDanglingStoredLineRelaid();
    testSplitCellAlignsInPart();
    testSplitCellCentresFromContentTop();
    testRightAlignedObjectKeepsOuterMargin();
    testCenteredCellCountsLayeredObject();
    testSplitCellWithNegativePaddingAligns();
    testPushedLineStartsNextPart();
    testRowWithNothingDrawnMovesWhole();
    testCharTableRowsFillTableHeight();
    testCarriedLinesFitTheirRow();
    testFilledPartCarriesSkippedLine();
    testFilledPartDrawsEndingCellWhole();
    testNegativeHeightCellKeepsRow();
    testIndentWiderThanCellIsDropped();
    testSplitRowFillsToPageEnd();
    testContinuedTitledPartLeavesTopMargin();
    testFilledPartTopUsesRowSlack();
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
    testSpanSplitFillsRowsAbove();
    testLineGridCentersLines();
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
    testNestedBoxSplitsBetweenLines();
    testCutInTopPaddingMovesRowWhole();
    testEmptyRowRestIsSkipped();
    testSplitCellDrawsWholeLines();
    testNestedTableCutInsideSpannedCell();
    testCenteredOneLineRowMovesWhole();
    testSpannedRowSplitsWhenFirstLineFits();
    testFormBoxCaption();
    testPackageWithoutPreviewShowsLabel();
    testSpannedCellLineCutAtRowEdge();
    testLayeredObjectExtent();
    testNestedSplittableTableCutBetweenLines();
    testNestedTableCutThroughCenteredCell();
    testNestedSliceStretchesInFilledCell();
    testTopNestedTableCutBetweenLines();
    testRowWithSpanningCellMovesWhole();
    testVerticalTextBoxColumns();
    testVerticalCellText();
    testSpreadComposeInFrame();
    testFollowingFloatKeepsBelow();
    testLineAlignmentBaseline();
    testFooterBottomAlignment();
    testCellKeepsHeightForPictureBehindText();
    testNestedTableHeaderRepeats();
    testOldHciFaceUsesSubstitute();
    testCellObjectsStayBelowCellTop();
    testParaRelativeObjectUsesParaMargins();
    testPageBackgroundFirstPageOnPaper();
    testFooterAlignmentKeepsLayeredObjectInside();
    testBottomPageNumberOnFooterBottom();
    testSameLookBordersJoin();
    testRoundRectFollowsCurrentSize();
    testFooterParagraphBorderLine();
    testFloatAnchorBeforeSpacing();
    testHeaderInEmptyCellParagraphIgnored();
    testSplitRowKeepsFittingLinesOfOtherCells();
    testTableAvoidsEarlierParagraphTableBelow();
    testLineAfterOwnSplitTableFollowsIt();
    testShortFootnoteSplitsAtPageEnd();
    testObjectParagraphStoredAtSameSpotStartsNextPage();
    testNarrowRowDoesNotShrinkLastColumn();
    testFixedWidthSpaceIsQuarterEm();
    testSpaceAndLetterSpacingWidths();
    testClosingMarkStaysOnForcedBreak();
    testEmphasisMarkStyle();
    testSvgPicture();
    testVideoPlayMark();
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
    testLastAndOptionalMasterPages();
    testTextBelowGrownTable();
    testCrypto();
    testLineMetrics();
    testHwp3();
    testVectorPdf();
    testMostlyClippedGlyphLeftOutOfPdfText();
    testSmallTriangleStaysInPdfText();
    testMeasuredFaceWidths();
    testSymbolShapes();
    testLineSpacesAndTabs();
    testStoredLinesFarTooWide();
    testBalancedColumnBreaks();
    testNoteSeparatorLength();
    testLargeImageFillIsReduced();
    if (argc > 1) {
        std::string dir = argv[1];
        testHwpxHiddenDeletions(dir);
        testHwpxOldUnitsAndDamagedSize(dir);
        testHwpxTextBoxInPaperCoordinates(dir);
        testVectorPdfSample(dir);
        testExportThreads(dir);
        testHwpxColumnBreakWithColumns(dir);
        testHwpxTableLinesInPageCoordinates(dir);
    testHwpxFormCheckBox(dir);
        testHwpxPageNumberFormatAndHyphen(dir);
        testHwpxTrackChanges(dir);
        testBreakBeforeParagraphShape(dir);
        testEncryptedAndDamagedDocumentsAreRejected(dir);
        testSample(dir, "sample.hwp", "\xEA\xB0\x80\xEB\x82\x98\xEB\x8B\xA4\xEB\x9D\xBC");   // "가나다라"
        testSample(dir, "sample.hwpx", "\xEA\xB0\x80\xEB\x82\x98\xEB\x8B\xA4\xEB\x9D\xBC");  // "가나다라"
        testRenderSample(dir, "sample.hwp", 3);
        testRenderSample(dir, "sample.hwpx", 3);
        // Public statute forms: same page count as the reference print next to each
        // (public/pages.tsv: file, tab, pages).
        std::ifstream list(dir + "/public/pages.tsv");
        check(list.good(), "public/pages.tsv");
        std::string row;
        int32_t forms = 0;
        while (std::getline(list, row)) {
            size_t tab = row.find('\t');
            if (tab == std::string::npos) continue;
            testPageCount(dir, ("public/" + row.substr(0, tab)).c_str(), std::atoi(row.c_str() + tab + 1));
            forms++;
        }
        check(forms > 0, "public forms listed");
    }
    std::printf("%d passed, %d failed\n", g_passed, g_failed);
    return g_failed == 0 ? 0 : 1;
}
