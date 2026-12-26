// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.pdf.PdfVectorWriter (implements hwpimg.render.VectorSink)
//
// [한글] 글자/선/도형을 그대로 넣는 벡터 PDF 쓰기 (글꼴 포함).
//
// PDF 1.4 writer for vector pages: shapes become PDF paths, pictures image
// XObjects (stored once however often they are drawn), and text real glyphs of
// subset TrueType fonts embedded as CID fonts with a ToUnicode map, so the text
// can be searched and copied. Fonts whose licence forbids embedding are drawn as
// outlines. Written from the PDF 1.4 reference.
#pragma once

#include "hwpimg/codec/ByteWriter.h"
#include "hwpimg/render/VectorSink.h"

#include <cstdint>
#include <map>
#include <set>
#include <string>
#include <vector>

namespace hwpimg {
namespace pdf {

class PdfVectorWriter : public render::VectorSink {
public:
    PdfVectorWriter();

    /// Starts a page of the given size in HWPUNIT.
    void beginPage(double width, double height);
    void endPage();
    /// Writes the fonts, the page tree and the trailer; at least one page is needed.
    std::vector<uint8_t> finish();

    void fillPath(const raster::Path& path, int32_t fillRule, int32_t argb) override;
    void strokeLine(double x1, double y1, double x2, double y2, double width, int32_t argb,
                    const std::vector<double>& dash) override;
    void drawImage(const raster::Bitmap& image, double sx, double sy, double sw, double sh, double x, double y,
                   double w, double h) override;
    void drawTextOnly(const font::FontFace& face, int32_t glyph, int32_t codePoint, double x, double baseline,
                      double size, double scaleX, double advance) override;
    void drawGlyph(const font::FontFace& face, int32_t glyph, int32_t codePoint, double x, double baseline,
                   double size, double scaleX, double boldWidth, int32_t argb, double advance) override;
    void pushClip(double x, double y, double w, double h, const raster::Path* path) override;
    void popClip() override;

private:
    struct FontEntry {
        const font::TrueTypeFont* font = nullptr;
        int32_t objectId = 0;
        std::string name;
        std::set<int32_t> glyphs;
        std::map<int32_t, int32_t> unicode;  // glyph -> code point
        std::map<int32_t, double> widths;    // glyph -> width written in /W (text space, 1/1000 em)
    };
    /// Glyphs of one run share a text object: BT, one TJ array with spacing adjustments, ET.
    struct TextRun {
        bool open = false;
        std::string font;
        double size = 0;
        double scaleX = 0;
        double shear = 0;
        double bold = 0;
        int32_t argb = 0;
        double baseline = 0;
        double nextX = 0;  // pen position after the last glyph, user space
    };
    struct State {
        int32_t fill = -1;
        int32_t stroke = -1;
        int32_t alpha = 255;
    };

    int32_t reserveObject();
    void beginObject(int32_t id);
    int32_t beginObject();
    void endObject();
    void writeStream(int32_t id, const std::string& dict, const std::vector<uint8_t>& data);
    static std::string num(double v);
    void path(const raster::Path& p);
    void setFill(int32_t argb);
    void setStroke(int32_t argb);
    void setAlpha(int32_t alpha);
    int32_t imageObject(const raster::Bitmap& image);
    void writeFont(const FontEntry& f);
    /// Closes the open text run, if any. Every other drawing operation calls this first.
    void flushText();

    codec::ByteWriter out_;
    std::vector<int64_t> offsets_;  // byte offset of object i+1
    std::vector<int32_t> pageIds_;
    int32_t pagesId_ = 0;
    int32_t resourcesId_ = 0;
    std::string content_;
    double pageWidth_ = 0;
    double pageHeight_ = 0;
    State state_;
    TextRun run_;
    std::vector<State> saved_;
    std::map<std::pair<const font::TrueTypeFont*, int32_t>, FontEntry> fonts_;  // (글꼴, 몇 번째 벌) -> 글꼴 항목
    std::map<std::string, int32_t> images_;  // content key -> object id
    std::map<int32_t, std::string> imageNames_;
    std::set<int32_t> alphas_;
};

} // namespace pdf
} // namespace hwpimg
