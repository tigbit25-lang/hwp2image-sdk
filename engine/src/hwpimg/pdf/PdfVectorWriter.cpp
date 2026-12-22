// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/pdf/PdfVectorWriter.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/codec/JpegDecoder.h"
#include "hwpimg/codec/PngEncoder.h"
#include "hwpimg/font/FontSubsetter.h"
#include "hwpimg/font/GlyphCache.h"
#include "hwpimg/io/ByteReader.h"
#include "hwpimg/io/Deflate.h"
#include "hwpimg/raster/Rasterizer.h"

#include <algorithm>
#include <cmath>
#include <cstdio>

namespace hwpimg {
namespace pdf {

namespace {

const double HU_PER_POINT = 100.0;  // 7200 HWPUNIT per inch, 72 points per inch
const double ITALIC_SHEAR = 0.21;   // same slant as synthetic italic in GlyphCache

std::string hex4(int32_t v) {
    char buf[8];
    std::snprintf(buf, sizeof(buf), "%04X", static_cast<unsigned>(v & 0xFFFF));
    return buf;
}

std::string utf16Hex(int32_t cp) {
    if (cp >= 0x10000) {
        int32_t v = cp - 0x10000;
        return hex4(0xD800 + (v >> 10)) + hex4(0xDC00 + (v & 0x3FF));
    }
    return hex4(cp);
}

std::vector<uint8_t> bytesOf(const std::string& s) {
    return std::vector<uint8_t>(s.begin(), s.end());
}

} // namespace

PdfVectorWriter::PdfVectorWriter() {
    out_.ascii("%PDF-1.4\n");
    out_.u8('%');
    out_.u8(0xE2);
    out_.u8(0xE3);
    out_.u8(0xCF);
    out_.u8(0xD3);
    out_.u8('\n');
    pagesId_ = reserveObject();
    resourcesId_ = reserveObject();
}

std::string PdfVectorWriter::num(double v) {
    if (!std::isfinite(v)) v = 0;
    char buf[40];
    std::snprintf(buf, sizeof(buf), "%.3f", v);
    std::string s = buf;
    while (!s.empty() && s.back() == '0') s.pop_back();
    if (!s.empty() && s.back() == '.') s.pop_back();
    if (s == "-0" || s.empty()) s = "0";
    return s;
}

int32_t PdfVectorWriter::reserveObject() {
    offsets_.push_back(-1);
    return static_cast<int32_t>(offsets_.size());
}

void PdfVectorWriter::beginObject(int32_t id) {
    offsets_[static_cast<size_t>(id) - 1] = out_.size();
    out_.ascii(std::to_string(id) + " 0 obj\n");
}

int32_t PdfVectorWriter::beginObject() {
    int32_t id = reserveObject();
    beginObject(id);
    return id;
}

void PdfVectorWriter::endObject() {
    out_.ascii("\nendobj\n");
}

void PdfVectorWriter::writeStream(int32_t id, const std::string& dict, const std::vector<uint8_t>& data) {
    std::vector<uint8_t> packed = io::Deflate::deflateZlib(data, 6);
    beginObject(id);
    out_.ascii("<< " + dict + (dict.empty() ? "" : " ") + "/Filter /FlateDecode /Length " +
               std::to_string(packed.size()) + " >>\nstream\n");
    out_.bytes(packed);
    out_.ascii("\nendstream");
    endObject();
}

void PdfVectorWriter::beginPage(double width, double height) {
    pageWidth_ = width;
    pageHeight_ = height;
    state_ = State();
    saved_.clear();
    // User space in HWPUNIT with y downwards, as the renderer draws.
    content_ = "q " + num(1 / HU_PER_POINT) + " 0 0 " + num(-1 / HU_PER_POINT) + " 0 " + num(height / HU_PER_POINT) +
               " cm\n";
}

void PdfVectorWriter::endPage() {
    flushText();
    while (!saved_.empty()) popClip();
    content_ += "Q\n";
    int32_t contentId = reserveObject();
    writeStream(contentId, "", bytesOf(content_));
    content_.clear();
    int32_t pageId = beginObject();
    out_.ascii("<< /Type /Page /Parent " + std::to_string(pagesId_) + " 0 R /MediaBox [0 0 " +
               num(pageWidth_ / HU_PER_POINT) + " " + num(pageHeight_ / HU_PER_POINT) + "] /Resources " +
               std::to_string(resourcesId_) + " 0 R /Contents " + std::to_string(contentId) + " 0 R >>");
    endObject();
    pageIds_.push_back(pageId);
}

void PdfVectorWriter::path(const raster::Path& p) {
    const std::vector<int32_t>& verbs = p.verbs();
    const std::vector<double>& c = p.coords();
    size_t k = 0;
    double lastX = 0, lastY = 0, startX = 0, startY = 0;
    for (int32_t v : verbs) {
        switch (v) {
            case raster::Path::MOVE:
                lastX = startX = c[k];
                lastY = startY = c[k + 1];
                content_ += num(c[k]) + " " + num(c[k + 1]) + " m\n";
                k += 2;
                break;
            case raster::Path::LINE:
                lastX = c[k];
                lastY = c[k + 1];
                content_ += num(c[k]) + " " + num(c[k + 1]) + " l\n";
                k += 2;
                break;
            case raster::Path::QUAD: {
                // Quadratic to cubic: control points 2/3 of the way to the quadratic one.
                double qx = c[k], qy = c[k + 1], x = c[k + 2], y = c[k + 3];
                content_ += num(lastX + (qx - lastX) * 2 / 3) + " " + num(lastY + (qy - lastY) * 2 / 3) + " " +
                            num(x + (qx - x) * 2 / 3) + " " + num(y + (qy - y) * 2 / 3) + " " + num(x) + " " + num(y) +
                            " c\n";
                lastX = x;
                lastY = y;
                k += 4;
                break;
            }
            case raster::Path::CUBIC:
                content_ += num(c[k]) + " " + num(c[k + 1]) + " " + num(c[k + 2]) + " " + num(c[k + 3]) + " " +
                            num(c[k + 4]) + " " + num(c[k + 5]) + " c\n";
                lastX = c[k + 4];
                lastY = c[k + 5];
                k += 6;
                break;
            default:
                content_ += "h\n";
                lastX = startX;
                lastY = startY;
                break;
        }
    }
}

void PdfVectorWriter::setAlpha(int32_t alpha) {
    if (alpha == state_.alpha) return;
    alphas_.insert(alpha);
    content_ += "/GS" + std::to_string(alpha) + " gs\n";
    state_.alpha = alpha;
}

void PdfVectorWriter::setFill(int32_t argb) {
    setAlpha((argb >> 24) & 0xFF);
    int32_t rgb = argb & 0xFFFFFF;
    if (rgb == state_.fill) return;
    content_ += num(((rgb >> 16) & 0xFF) / 255.0) + " " + num(((rgb >> 8) & 0xFF) / 255.0) + " " +
                num((rgb & 0xFF) / 255.0) + " rg\n";
    state_.fill = rgb;
}

void PdfVectorWriter::setStroke(int32_t argb) {
    setAlpha((argb >> 24) & 0xFF);
    int32_t rgb = argb & 0xFFFFFF;
    if (rgb == state_.stroke) return;
    content_ += num(((rgb >> 16) & 0xFF) / 255.0) + " " + num(((rgb >> 8) & 0xFF) / 255.0) + " " +
                num((rgb & 0xFF) / 255.0) + " RG\n";
    state_.stroke = rgb;
}

void PdfVectorWriter::fillPath(const raster::Path& p, int32_t fillRule, int32_t argb) {
    flushText();
    if (p.isEmpty() || ((argb >> 24) & 0xFF) == 0) return;
    setFill(argb);
    path(p);
    content_ += fillRule == raster::Rasterizer::EVEN_ODD ? "f*\n" : "f\n";
}

void PdfVectorWriter::strokeLine(double x1, double y1, double x2, double y2, double width, int32_t argb,
                                 const std::vector<double>& dash) {
    flushText();
    if (((argb >> 24) & 0xFF) == 0 || !(width > 0)) return;
    setStroke(argb);
    std::string d = "[";
    for (double v : dash) d += num(v) + " ";
    d += "] 0 d";
    content_ += num(width) + " w 0 J " + d + "\n" + num(x1) + " " + num(y1) + " m " + num(x2) + " " + num(y2) +
                " l S\n";
}

int32_t PdfVectorWriter::imageObject(const raster::Bitmap& image) {
    // Pictures repeated on many pages (logos, watermarks) are stored once.
    uint64_t h = 1469598103934665603ULL;
    for (int32_t p : image.pixels()) {
        h ^= static_cast<uint32_t>(p);
        h *= 1099511628211ULL;
    }
    std::string key = std::to_string(image.width()) + "x" + std::to_string(image.height()) + ":" + std::to_string(h);
    auto found = images_.find(key);
    if (found != images_.end()) return found->second;

    int32_t w = image.width();
    int32_t ht = image.height();
    bool alpha = false;
    for (int32_t p : image.pixels()) {
        if (((p >> 24) & 0xFF) != 0xFF) {
            alpha = true;
            break;
        }
    }
    const std::shared_ptr<const std::vector<uint8_t>>& jpeg = image.jpegSource();
    if (!alpha && jpeg) {
        // The picture came from a JPEG file: embed those bytes (DCTDecode). This keeps the
        // file small and skips the slow re-compression of large photos.
        std::string space = codec::JpegDecoder::pdfColorSpace(*jpeg);
        if (!space.empty()) {
            int32_t id = beginObject();
            out_.ascii("<< /Type /XObject /Subtype /Image /Width " + std::to_string(w) + " /Height " +
                       std::to_string(ht) + " /ColorSpace " + space +
                       " /BitsPerComponent 8 /Filter /DCTDecode /Length " + std::to_string(jpeg->size()) +
                       " >>\nstream\n");
            out_.bytes(*jpeg);
            out_.ascii("\nendstream");
            endObject();
            images_[key] = id;
            imageNames_[id] = "/Im" + std::to_string(id);
            return id;
        }
    }
    int32_t maskId = 0;
    if (alpha) {
        std::vector<uint8_t> a;
        a.reserve(image.pixels().size());
        for (int32_t p : image.pixels()) a.push_back(static_cast<uint8_t>((p >> 24) & 0xFF));
        maskId = reserveObject();
        writeStream(maskId,
                    "/Type /XObject /Subtype /Image /Width " + std::to_string(w) + " /Height " + std::to_string(ht) +
                        " /ColorSpace /DeviceGray /BitsPerComponent 8",
                    a);
    }
    std::vector<uint8_t> rows = codec::PngEncoder::filterRows(image, false);
    std::vector<uint8_t> packed = io::Deflate::deflateZlib(rows, 6);
    int32_t id = beginObject();
    out_.ascii("<< /Type /XObject /Subtype /Image /Width " + std::to_string(w) + " /Height " + std::to_string(ht) +
               " /ColorSpace /DeviceRGB /BitsPerComponent 8" +
               (maskId > 0 ? " /SMask " + std::to_string(maskId) + " 0 R" : std::string()) +
               " /Filter /FlateDecode /DecodeParms << /Predictor 15 /Colors 3 /BitsPerComponent 8 /Columns " +
               std::to_string(w) + " >> /Length " + std::to_string(packed.size()) + " >>\nstream\n");
    out_.bytes(packed);
    out_.ascii("\nendstream");
    endObject();
    images_[key] = id;
    imageNames_[id] = "/Im" + std::to_string(id);
    return id;
}

void PdfVectorWriter::drawImage(const raster::Bitmap& image, double sx, double sy, double sw, double sh, double x,
                                double y, double w, double h) {
    flushText();
    if (image.width() <= 0 || image.height() <= 0 || !(sw > 0) || !(sh > 0)) return;
    int32_t id = imageObject(image);
    double kx = w / sw;
    double ky = h / sh;
    bool whole = sx <= 0 && sy <= 0 && sx + sw >= image.width() && sy + sh >= image.height();
    content_ += "q\n";
    if (!whole) content_ += num(x) + " " + num(y) + " " + num(w) + " " + num(h) + " re W n\n";
    double fw = image.width() * kx;
    double fh = image.height() * ky;
    double fx = x - sx * kx;
    double fy = y - sy * ky;
    // The image's first row goes at the top: flip the unit square in this y-down space.
    content_ += num(fw) + " 0 0 " + num(-fh) + " " + num(fx) + " " + num(fy + fh) + " cm " + imageNames_[id] + " Do\nQ\n";
}

void PdfVectorWriter::drawGlyph(const font::FontFace& face, int32_t glyph, int32_t codePoint, double x,
                                double baseline, double size, double scaleX, double boldWidth, int32_t argb,
                                double advance) {
    if (((argb >> 24) & 0xFF) == 0) return;
    const font::TrueTypeFont& tt = face.font();
    // fsType bit 1: restricted licence; bit 9: bitmap embedding only. Draw those as outlines.
    int32_t fsType = tt.embeddingFlags();
    if ((fsType & 0x0002) != 0 || (fsType & 0x0200) != 0) {
        fillPath(font::GlyphCache::glyphPath(face, glyph, size, scaleX, 0).transformed(1, 0, 0, 1, x, baseline),
                 raster::Rasterizer::NONZERO, argb);
        return;
    }
    FontEntry& f = fonts_[&tt];
    if (f.objectId == 0) {
        f.font = &tt;
        f.objectId = reserveObject();
        f.name = "/F" + std::to_string(fonts_.size());
    }
    f.glyphs.insert(glyph);
    if (f.unicode.find(glyph) == f.unicode.end()) f.unicode[glyph] = codePoint;

    double shear = face.syntheticItalic() ? ITALIC_SHEAR * size : 0.0;
    double unit = size * scaleX / 1000.0;  // user space per text space unit (glyph widths are /1000)
    // The width given to the glyph is the room the layout gave it the first time (Hancom's own
    // widths and letter spacing differ from the font's); text tools then see no gaps inside words.
    auto known = f.widths.find(glyph);
    double width;
    if (known != f.widths.end()) {
        width = known->second;
    } else {
        double own = tt.advanceWidth(glyph) * 1000.0 / tt.unitsPerEm();
        width = own;
        if (advance > 0 && unit > 0) {
            double laid = advance / unit;
            if (laid > own * 0.5 && laid < own * 2 + 200) width = laid;
        }
        width = std::round(width);
        f.widths[glyph] = width;
    }
    bool same = run_.open && run_.font == f.name && run_.size == size && run_.scaleX == scaleX && run_.shear == shear &&
                run_.bold == boldWidth && run_.argb == argb && std::abs(run_.baseline - baseline) < 0.01 && unit > 0;
    if (same) {
        // The gap between where the last glyph left the pen and this glyph, in text space.
        double adjust = (x - run_.nextX) / unit;
        if (std::abs(adjust) > 0.05) content_ += num(-adjust) + " ";
    } else {
        flushText();
        setFill(argb);
        content_ += "BT " + f.name + " 1 Tf ";
        if (boldWidth > 0) {
            setStroke(argb);
            content_ += "2 Tr " + num(boldWidth) + " w 0 j ";
        } else {
            content_ += "0 Tr ";
        }
        content_ += num(size * scaleX) + " 0 " + num(shear) + " " + num(-size) + " " + num(x) + " " + num(baseline) +
                    " Tm [";
        run_.open = true;
        run_.font = f.name;
        run_.size = size;
        run_.scaleX = scaleX;
        run_.shear = shear;
        run_.bold = boldWidth;
        run_.argb = argb;
        run_.baseline = baseline;
    }
    content_ += "<" + hex4(glyph) + ">";
    run_.nextX = x + width * unit;
}

void PdfVectorWriter::flushText() {
    if (!run_.open) return;
    content_ += "] TJ ET\n";
    run_.open = false;
}

void PdfVectorWriter::pushClip(double x, double y, double w, double h, const raster::Path* clip) {
    flushText();
    saved_.push_back(state_);
    content_ += "q\n";
    if (clip != nullptr) {
        path(*clip);
    } else {
        content_ += num(x) + " " + num(y) + " " + num(std::max(0.0, w)) + " " + num(std::max(0.0, h)) + " re\n";
    }
    content_ += "W n\n";
}

void PdfVectorWriter::popClip() {
    flushText();
    if (saved_.empty()) return;
    content_ += "Q\n";
    state_ = saved_.back();
    saved_.pop_back();
}

void PdfVectorWriter::writeFont(const FontEntry& f) {
    const font::TrueTypeFont& tt = *f.font;
    const std::vector<uint8_t>& d = tt.data();
    double em = 1000.0 / tt.unitsPerEm();
    int64_t len = 0;
    int64_t head = tt.table("head", len);
    int32_t bbox[4] = {0, tt.descender(), tt.unitsPerEm(), tt.ascender()};
    if (head >= 0 && len >= 44) {
        bbox[0] = io::ByteReader::i16beAt(d, head + 36);
        bbox[1] = io::ByteReader::i16beAt(d, head + 38);
        bbox[2] = io::ByteReader::i16beAt(d, head + 40);
        bbox[3] = io::ByteReader::i16beAt(d, head + 42);
    }
    // Subset tag: six capital letters, different for each font.
    std::string tag;
    int32_t n = f.objectId;
    for (int i = 0; i < 6; i++) {
        tag += static_cast<char>('A' + n % 26);
        n /= 26;
    }
    std::string baseName = tag + "+HwpFont" + std::to_string(f.objectId);

    std::vector<uint8_t> file = font::FontSubsetter::subset(tt, f.glyphs);
    int32_t fileId = reserveObject();
    writeStream(fileId, "/Length1 " + std::to_string(file.size()), file);

    int32_t descId = beginObject();
    out_.ascii("<< /Type /FontDescriptor /FontName /" + baseName + " /Flags 4 /FontBBox [" + num(bbox[0] * em) + " " +
               num(bbox[1] * em) + " " + num(bbox[2] * em) + " " + num(bbox[3] * em) + "] /ItalicAngle 0 /Ascent " +
               num(tt.ascender() * em) + " /Descent " + num(tt.descender() * em) + " /CapHeight " +
               num(tt.ascender() * em) + " /StemV 80 /FontFile2 " + std::to_string(fileId) + " 0 R >>");
    endObject();

    std::string widths;
    for (int32_t g : f.glyphs) {
        auto w = f.widths.find(g);
        widths += std::to_string(g) + " [" + num(w != f.widths.end() ? w->second : tt.advanceWidth(g) * em) + "] ";
    }
    int32_t cidId = beginObject();
    out_.ascii("<< /Type /Font /Subtype /CIDFontType2 /BaseFont /" + baseName +
               " /CIDSystemInfo << /Registry (Adobe) /Ordering (Identity) /Supplement 0 >> /FontDescriptor " +
               std::to_string(descId) + " 0 R /DW 1000 /W [" + widths + "] /CIDToGIDMap /Identity >>");
    endObject();

    std::string cmap =
        "/CIDInit /ProcSet findresource begin\n12 dict begin\nbegincmap\n"
        "/CIDSystemInfo << /Registry (Adobe) /Ordering (UCS) /Supplement 0 >> def\n"
        "/CMapName /Adobe-Identity-UCS def\n/CMapType 2 def\n"
        "1 begincodespacerange\n<0000> <FFFF>\nendcodespacerange\n";
    std::vector<std::pair<int32_t, int32_t>> pairs(f.unicode.begin(), f.unicode.end());
    for (size_t i = 0; i < pairs.size(); i += 100) {
        size_t end = std::min(pairs.size(), i + 100);
        cmap += std::to_string(end - i) + " beginbfchar\n";
        for (size_t k = i; k < end; k++) cmap += "<" + hex4(pairs[k].first) + "> <" + utf16Hex(pairs[k].second) + ">\n";
        cmap += "endbfchar\n";
    }
    cmap += "endcmap\nCMapName currentdict /CMap defineresource pop\nend\nend\n";
    int32_t cmapId = reserveObject();
    writeStream(cmapId, "", bytesOf(cmap));

    beginObject(f.objectId);
    out_.ascii("<< /Type /Font /Subtype /Type0 /BaseFont /" + baseName + " /Encoding /Identity-H /DescendantFonts [" +
               std::to_string(cidId) + " 0 R] /ToUnicode " + std::to_string(cmapId) + " 0 R >>");
    endObject();
}

std::vector<uint8_t> PdfVectorWriter::finish() {
    if (pageIds_.empty()) throw HwpException(ErrorCode::InvalidArgument, "PDF needs at least one page");
    // 글꼴 개체 순서는 개체 번호 순 (포인터 주소 순이면 실행마다 PDF 바이트가 달라진다).
    std::vector<const FontEntry*> fonts;
    for (const auto& entry : fonts_) fonts.push_back(&entry.second);
    std::sort(fonts.begin(), fonts.end(),
              [](const FontEntry* a, const FontEntry* b) { return a->objectId < b->objectId; });
    for (const FontEntry* f : fonts) writeFont(*f);

    std::string res = "<< /ProcSet [/PDF /Text /ImageC /ImageB]";
    if (!fonts_.empty()) {
        res += " /Font <<";
        for (const FontEntry* f : fonts) res += " " + f->name + " " + std::to_string(f->objectId) + " 0 R";
        res += " >>";
    }
    if (!imageNames_.empty()) {
        res += " /XObject <<";
        for (const auto& entry : imageNames_) res += " " + entry.second + " " + std::to_string(entry.first) + " 0 R";
        res += " >>";
    }
    alphas_.insert(255);
    res += " /ExtGState <<";
    for (int32_t a : alphas_) {
        res += " /GS" + std::to_string(a) + " << /ca " + num(a / 255.0) + " /CA " + num(a / 255.0) + " >>";
    }
    res += " >> >>";
    beginObject(resourcesId_);
    out_.ascii(res);
    endObject();

    beginObject(pagesId_);
    std::string kids;
    for (int32_t id : pageIds_) kids += std::to_string(id) + " 0 R ";
    out_.ascii("<< /Type /Pages /Kids [" + kids + "] /Count " + std::to_string(pageIds_.size()) + " >>");
    endObject();
    int32_t infoId = beginObject();
    out_.ascii("<< /Producer (hwpimg) >>");
    endObject();
    int32_t catalogId = beginObject();
    out_.ascii("<< /Type /Catalog /Pages " + std::to_string(pagesId_) + " 0 R >>");
    endObject();

    int64_t xref = out_.size();
    out_.ascii("xref\n0 " + std::to_string(offsets_.size() + 1) + "\n0000000000 65535 f \n");
    for (int64_t off : offsets_) {
        char line[24];
        std::snprintf(line, sizeof(line), "%010lld 00000 n \n", static_cast<long long>(off < 0 ? 0 : off));
        out_.ascii(line);
    }
    out_.ascii("trailer\n<< /Size " + std::to_string(offsets_.size() + 1) + " /Root " + std::to_string(catalogId) +
               " 0 R /Info " + std::to_string(infoId) + " 0 R >>\nstartxref\n" + std::to_string(xref) + "\n%%EOF\n");
    return out_.take();
}

} // namespace pdf
} // namespace hwpimg
