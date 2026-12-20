// Java mapping: hwpimg.layout.Paginator
//
// Splits a document into pages. Body text follows the line segments the
// authoring program stored: a segment whose vertical position goes back up
// starts a new column or page. Paragraphs without stored segments are
// broken here and flowed down the page. Floating tables that run past the
// bottom of the body continue on the following pages, row by row.
#pragma once

#include "hwpimg/layout/PageLayout.h"
#include "hwpimg/render/RenderContext.h"

#include <cstdint>
#include <set>
#include <vector>

namespace hwpimg {
namespace layout {

class Paginator {
public:
    explicit Paginator(render::RenderContext& ctx);

    std::vector<PageLayout> paginate();

private:
    class Pending {
    public:
        const model::TableControl* table = nullptr;
        double x = 0;
        double sliceTop = 0;  // table coordinate where this page's part starts
        int32_t zOrder = 0;
    };

    void startSection(int32_t index, const model::Section& section);
    void newPage();
    void nextColumn();
    void finishPage();
    void addPage();
    void placeParagraph(const model::Paragraph& para);
    void applyPageControls(const model::Paragraph& para, int32_t depth);
    void placeFloats(const model::Paragraph& para, size_t pageIndex, double paraTop, double colX);
    void collectNotes(const model::Paragraph& para, int32_t from, int32_t to);
    void collectNestedNotes(const model::Control& object, int32_t depth);
    void addNote(const model::Control* c);
    /// Flows the endnotes collected so far after the body text, below a separator.
    void placeEndnotes(const model::NoteShape& shape);
    /// First position at or below `vp` where a line of `height` clears the floating objects
    /// on the current page that text does not run beside.
    double blockHeight(const model::Control& c, const model::ObjectPlacement& pl);
    /// Moves a line at `vp` below the objects placed above and below text on this page
    /// (except those of `owner`; with `placedOnly`, only those that fit on the page).
    double belowFloats(double vp, double height, const model::Paragraph* owner = nullptr,
                       bool placedOnly = false) const;
    /// The paragraph holds only objects placed above and below text (and blanks).
    static bool anchorOnlyPara(const model::Paragraph& para);
    double columnWidth() const;
    double columnX() const;

    render::RenderContext& ctx_;
    std::vector<PageLayout> pages_;
    int32_t sectionIndex_ = 0;
    model::PageDef pageDef_;
    int32_t columnCount_ = 1;
    double columnGap_ = 0;
    int32_t column_ = 0;
    bool columnHasContent_ = false;
    double prevBottom_ = 0;  // bottom of the last line in the current column (body-relative)
    double prevTop_ = -1;    // top of the last line in the current column
    double flow_ = 0;        // where the next paragraph starts (body-relative)
    std::set<const model::LineSeg*> overflowing_;  // stored lines to move below the page
    bool afterSlice_ = false;  // the last rows of a split table were just placed on this page
    const model::Paragraph* splitAnchor_ = nullptr;  // anchor of a table continuing on the next page
    double splitTop_ = 0;  // its top on this page
    bool hideFirstEmptyLine_ = false;  // the section hides an empty line at the top of a page
    bool overflowTop_ = false;         // the column was just opened by text running past the last one
    bool flowAll_ = false;   // the section's stored positions are unusable: lines follow each other
    const model::Paragraph* flowFrom_ = nullptr;  // flowing starts at this paragraph
    double nextLineY_ = 0;   // where the next line of a flowed paragraph starts
    bool runOn_ = false;     // the section's stored positions never restart at page tops
    double notesHeight_ = 0; // footnotes collected on the current page, with their separator
    double shift_ = 0;       // added to stored positions on this page (they ran past the previous page)
    const model::Control* headers_[3] = {nullptr, nullptr, nullptr};  // both, even, odd
    const model::Control* footers_[3] = {nullptr, nullptr, nullptr};
    const model::GenericControl* pageNumberPos_ = nullptr;
    std::vector<Pending> pending_;
    int32_t nextPageNumber_ = 1;
    int32_t footnoteCount_ = 0;
    int32_t endnoteCount_ = 0;
    std::vector<std::pair<const model::Control*, int32_t>> endnotes_;  // waiting endnotes and their numbers
};

} // namespace layout
} // namespace hwpimg
