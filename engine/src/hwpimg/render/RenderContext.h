// Java mapping: hwpimg.render.RenderContext
//
// Per-document rendering state shared by the painters: fonts, resolved
// character styles, decoded pictures and numbering. Not thread-safe.
#pragma once

#include "hwpimg/font/FontManager.h"
#include "hwpimg/model/Document.h"
#include "hwpimg/raster/Bitmap.h"
#include "hwpimg/render/CharStyle.h"
#include "hwpimg/render/TableGeometry.h"

#include <cstdint>
#include <map>
#include <memory>
#include <string>

namespace hwpimg {
namespace render {

class RenderContext {
public:
    RenderContext(const model::Document& doc, font::FontManager& fonts);

    const model::Document& document() const { return doc_; }
    font::FontManager& fonts() { return fonts_; }

    /// Language slot (model::Lang) HWP uses for a character.
    static int32_t langOf(int32_t codePoint);

    /// Style of `charShapeId` for characters of language `lang`.
    const CharStyle& style(int32_t charShapeId, int32_t lang);

    /// Decoded picture for a BinData id, or null when it is missing or not a supported raster image.
    std::shared_ptr<const raster::Bitmap> image(int32_t binDataId);
    /// WMF or EMF bytes for a BinData id (the item itself, or the preview of an OLE object),
    /// or null when it holds no metafile.
    std::shared_ptr<const std::vector<uint8_t>> metafile(int32_t binDataId);

    /// COLORREF (0x00BBGGRR) to ARGB; `none` (0xFFFFFFFF) gives transparent.
    static int32_t colorRef(int32_t colorRef);

    /// Paragraph shape by id (a default shape when out of range).
    const model::ParaShape& paraShape(int32_t id) const;
    /// Border/fill by its 1-based id, or null.
    const model::BorderFill* borderFill(int32_t id) const;
    /// Tab definition by id, or null.
    const model::TabDef* tabDef(int32_t id) const;

    /// Line segments of a paragraph: the stored ones, or lines broken here for
    /// `width` HWPUNIT when the file has none (vertical positions start at 0).
    const std::vector<model::LineSeg>& lineSegs(const model::Paragraph& para, double width);
    /// True when lineSegs() had to break the paragraph itself.
    bool synthesized(const model::Paragraph& para) const;
    /// Has lineSegs() break the paragraph here from now on (its stored lines are stale).
    void discardStoredLines(const model::Paragraph& para) { usable_[&para] = false; }
    /// False when the stored line segments cannot belong to the paragraph's text (fewer lines
    /// than forced line breaks, or far more text on a line than its width holds): such
    /// paragraphs are broken again.
    /// An object placed like a character far taller than every stored line: the stored layout
    /// never laid the paragraph out (written by another program).
    static bool tallInlineObject(const model::Paragraph& para);
    static bool storedLinesUsable(const model::Paragraph& para, const model::DocInfo& info);

    /// Text of a number in an HWP number format (0 digits, 1 circled, 2/3 roman, 4/5 latin letters ...).
    static std::u16string formatNumber(int32_t value, int32_t format);

    // Numbering state set by the paginator and the page renderer.
    int32_t pageNumber = 1;
    int32_t totalPages = 1;
    int32_t pageNumberFormat = 0;
    /// Footnote/endnote numbers by control.
    std::map<const model::Control*, int32_t> noteNumbers;
    /// Number shown by an AutoNumber control of a picture, table or equation caption (types 3-5):
    /// counted in document order, restarted by NewNumber controls.
    int32_t objectNumber(const model::Control& control);
    /// Number of the note whose text is being drawn (for its own AutoNumber).
    int32_t currentNote = 1;
    /// True while drawing endnote text (selects the endnote number decoration).
    bool inEndnote = false;
    model::NoteShape footnoteShape;
    model::NoteShape endnoteShape;

    // Frame of the page being drawn (HWPUNIT), for objects placed relative to the paper or page.
    double paperWidth = 59528;
    double paperHeight = 84188;
    double bodyX = 0;
    double bodyY = 0;
    double bodyWidth = 59528;
    double bodyHeight = 84188;
    /// Solved table boundaries (see TableRenderer::geometry).
    std::map<const model::TableControl*, TableGeometry> tableGeometries;
    /// Nesting depth of tables/text boxes being drawn, to stop runaway recursion.
    int32_t depth = 0;

private:
    const model::Document& doc_;
    font::FontManager& fonts_;
    std::map<int64_t, CharStyle> styles_;
    std::map<const model::Control*, int32_t> objectNumbers_;
    bool objectNumbersReady_ = false;
    void countObjectNumbers(const std::vector<model::Paragraph>& paras, int32_t* next);
    std::map<int32_t, std::shared_ptr<const raster::Bitmap>> images_;
    std::map<int32_t, std::shared_ptr<const std::vector<uint8_t>>> metafiles_;
    int64_t imagePixels_ = 0;
    model::ParaShape defaultParaShape_;
    std::map<const model::Paragraph*, std::vector<model::LineSeg>> brokenLines_;
    std::map<const model::Paragraph*, bool> usable_;  // storedLinesUsable() results
};

} // namespace render
} // namespace hwpimg
