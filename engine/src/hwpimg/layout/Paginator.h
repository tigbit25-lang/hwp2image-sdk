// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.layout.Paginator
//
// [한글] 문서를 쪽으로 나눈다. 한컴이 저장한 줄 정보를 따르고, 쪽을 넘는 표는 행/줄 경계에서 나눠 다음 쪽으로 잇는다. 쪽 수를 한컴과 맞추는 핵심 부분.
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
#include <map>
#include <set>
#include <vector>

namespace hwpimg {
namespace layout {

class Paginator {
public:
    explicit Paginator(render::RenderContext& ctx);

    std::vector<PageLayout> paginate();
    /// [한글] 줄 격자 칸 안에서 줄을 가운데로 내리는 거리 (HWPUNIT, 격자 없으면 0).
    /// Distance a line moves down to sit centred in its line-grid cell.
    static double gridLineOffset(const model::LineSeg& seg, int32_t grid);

private:
    void centerGridLines();
    class Pending {
    public:
        const model::TableControl* table = nullptr;
        double x = 0;
        double sliceTop = 0;  // table coordinate where this page's part starts
        double used = 0;            // see PageLayout::Block::used
        std::vector<double> carry;  // lines carried over from the previous part (TableRenderer::carriedLines)
        int32_t zOrder = 0;
        // Offset from its column's left edge, for a table that fits in one column of a page
        // of several: its rows continue in the next column. -1: at x on the next page.
        double columnOffset = -1;
        // [한글] 앞 표의 마지막 조각 아래에는 통째로 들어갈 때만 놓는다. 아니면 그다음 쪽에서 시작한다.
        // Goes below another table's last part only when it fits there whole.
        bool ownPage = false;
    };
    /// Places the waiting parts of split tables at the top of the current column, going on
    /// into the next columns of the page while rows remain. Returns how far down the current
    /// column the finished tables reach (0 when none finished there).
    /// With columnOnly, only tables that continue column by column are placed.
    double placePending(bool columnOnly = false);
    bool textStoredBelow(const model::TableControl& table, double top, double bodyHeight) const;

    // Whether the first line, stored at the top of the next page, left its objects where the paragraph began.
    bool plainTextAround(const model::Paragraph& para) const;
    bool leavesFloatsBehind(const model::Paragraph& para, const model::LineSeg& first, double startTop) const;
    double unusedTableOffset(const model::Paragraph& para) const;
    bool storedPageStart(const model::Paragraph& para) const;
    void startSection(int32_t index, const model::Section& section);
    /// [한글] 여백을 바꾸기 전의 너비로 저장된 줄을 버린다. 버린 것이 있으면 true.
    /// Drops lines stored for a wider margin than the present one; true when any were.
    bool dropNarrowLines(const model::Section& section);
    void newPage();
    void nextColumn();
    bool nextColumnCovered(const model::Paragraph& para) const;
    bool objectCoversPlacedLines(const model::Paragraph& para) const;
    double ownFloatRoom(const model::Paragraph& para, double room) const;
    void enterPage(int32_t keepColumn);
    double turnedPictureTop(const model::Paragraph& para, const model::Control& c, const model::ObjectPlacement& pl,
                            double paraTop, double y);
    void startColumnRegion(const model::Paragraph& para);
    void finishPage();
    void applyLastMaster(PageLayout& page);
    static int32_t pageParity(const PageLayout& page);
    static void setBody(PageLayout& page, const model::PageDef& pd, bool vertical);
    void addPage();
    void placeParagraph(const model::Paragraph& para);
    void applyPageControls(const model::Paragraph& para, int32_t depth);
    void applyObjectPageControls(const model::Control& object, int32_t depth, int32_t level);
    /// Places the floating objects of `para` whose anchor is in line `line` (-1: all of them).
    /// Objects above and below text anchored after the first line go with their own line;
    /// the others go with the first.
    void placeFloats(const model::Paragraph& para, size_t pageIndex, double paraTop, double colX, int32_t line);
    /// Line whose objects placeFloats() places `control` with.
    int32_t floatLine(const model::Paragraph& para, const model::Control& control);
    void collectNotes(const model::Paragraph& para, int32_t from, int32_t to);
    void collectNestedNotes(const model::Control& object, int32_t depth);
    void gatherNotes(const model::Control& object, int32_t depth, std::vector<const model::Control*>& out);
    /// Adds the notes in the cells of a floating table whose first row starts in [from, to) (the
    /// caption's with the first part): they go on the page that shows those rows. Footnotes that
    /// do not fit below `contentBottom` (body-relative) continue on the next page, as Hancom
    /// prints them.
    void tableNotes(const model::TableControl& table, double from, double to, double contentBottom);
    /// [한글] y 에서 시작하는 표를 칸마다 따로 나눌 표이면 나눈다 (CellPager::plan).
    /// Splits the table starting at `y` cell by cell when it is of that kind.
    bool planCells(const model::TableControl& table, const PageLayout& page, double y);
    std::vector<PageLayout::Note> carriedNotes_;
    struct PendingObject {
        const model::Control* control = nullptr;
        double x = 0;
        int32_t zOrder = 0;
        double y = -1;  // page position to keep (paper- or page-relative objects), or -1: top of the body
        double captionTop = 0;  // [한글] 위에 단 캡션의 높이. Height of a caption above it.
    };
    std::vector<PendingObject> pendingObjects_;  // objects that go to the top of the next page
    // 종이/쪽 기준 개체가 이미 놓인 줄을 덮지만 저장된 줄은 이 쪽에 이어지는 문단: 한컴은
    // 글줄은 이 쪽에 두고 개체만 다음 쪽(같은 위치)으로 보낸다.
    const model::Paragraph* carryCoverObjects_ = nullptr;
    double bottomTableTop(const model::Paragraph& para) const;
    bool storedLineStays(const model::Paragraph& para);
    bool onlyBlankLinesInColumn() const;
    static bool coversText(const model::ObjectPlacement& pl, double columnWidth);
    // Master pages in force: every page, even pages, odd pages (kept from earlier sections
    // until a section defines its own).
    const std::vector<model::Paragraph>* masterPages_[3] = {nullptr, nullptr, nullptr};  // footnotes continued on the next page
    void addNote(const model::Control* c);
    void findNoteRestarts(const std::vector<model::Paragraph>& paras, int32_t* waiting, int32_t depth);
    bool ownTablesStoredStacked(const model::Paragraph& para, double paraTop) const;
    int32_t nextNoteNumber(const model::Control* c);
    void noteCut(const model::Control& c, double from, double avail, double& end, double& bottom);
    void addCarriedNote(const PageLayout::Note& note);  // a footnote numbered on an earlier page
    /// Height of a footnote's text, or of the part from `from` on.
    double noteHeight(const model::Control& c, double from);
    /// Adds a note referred to by content ending at `contentBottom` (body-relative): a footnote
    /// that does not fit below it continues on the next page, as Hancom prints it.
    void placeNote(const model::Control* c, double contentBottom);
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
    // [한글] 이 문단의 나뉘는 표의 저장된 첫 조각이 top 에서 쪽 끝까지와 맞는지 (저장된 줄은 마지막 조각 아래 자리일 때).
    // Whether the stored first part of the paragraph's split table fills the page from `top`.
    bool splitPartFrom(const model::Paragraph& para, double top, double storedTop);
    bool anchorOnlyPara(const model::Paragraph& para) const;
    double columnWidth() const;
    bool unequalColumns() const;
    double columnTotal() const;
    double columnX() const;

    render::RenderContext& ctx_;
    std::vector<PageLayout> pages_;
    int32_t sectionIndex_ = 0;
    // [한글] 지금 구역의 정의(마지막 쪽·임의 쪽 바탕쪽)와 그 구역 첫 쪽의 번호(pages_ 안 위치).
    const model::SectionDefControl* sectionDef_ = nullptr;
    size_t sectionFirstPage_ = 0;
    model::PageDef pageDef_;
    int32_t columnCount_ = 1;
    double columnGap_ = 0;
    // Columns of different widths: stored widths and gaps (scaled to the body width).
    std::vector<int32_t> columnWidths_;
    std::vector<int32_t> columnGaps_;
    // [한글] 단 구분선과, 이 쪽의 지금 단 구역에 구분선을 이미 넣었는지.
    // The column separator line, and whether this page's current column region has its rules.
    int32_t columnLineType_ = 0;
    int32_t columnLineWidth_ = 0;
    int32_t columnLineColor_ = 0;
    bool columnRegionDone_ = false;
    /// Adds the separator lines between the columns of the current column region on this page,
    /// from the region's top to the bottom of its lowest line or table.
    void closeColumnRegion();
    int32_t column_ = 0;
    bool columnHasContent_ = false;
    double prevBottom_ = 0;  // bottom of the last line in the current column (body-relative)
    double prevTop_ = -1;    // top of the last line in the current column
    double flow_ = 0;        // where the next paragraph starts (body-relative)
    std::set<const model::LineSeg*> overflowing_;  // stored lines to move below the page
    // [한글] paginate 끝에서 그리는 위치만 옮길 표 블록 (쪽 번호, 표, 옮길 거리)
    // Java mapping: a small static class with the same three fields.
    struct DrawShift { size_t page; const model::Control* control; double dy; };
    std::vector<DrawShift> drawShifts_;
    bool afterSlice_ = false;  // the last rows of a split table were just placed on this page
    size_t liftedPage_ = 0;    // number of pages when text after a split table was moved up (Paginator.cpp, liftAfterSlice)
    size_t shiftedPage_ = 0;  // page (1-based) that text pushed from its stored place opened
    const model::Paragraph* lastPara_ = nullptr;     // last paragraph of the document
    const model::Paragraph* nextPara_ = nullptr;     // paragraph after the one being placed (same section)
    const model::Paragraph* splitAnchor_ = nullptr;  // anchor of a table continuing on the next page
    double splitTop_ = 0;  // its top on this page
    bool hideFirstEmptyLine_ = false;  // the section hides an empty line at the top of a page
    bool overflowTop_ = false;         // the column was just opened by text running past the last one
    bool neverPaged_ = false;    // the saved layout never broke pages: nothing of it is used
    bool flowRestarts_ = false;  // flowed only because its stored positions keep restarting at 0
    bool flowAll_ = false;   // the section's stored positions are unusable: lines follow each other
    const model::Paragraph* flowFrom_ = nullptr;
    const std::vector<model::Paragraph>* sectionParas_ = nullptr;  // top-level paragraphs of the section  // flowing starts at this paragraph
    double nextLineY_ = 0;   // where the next line of a flowed paragraph starts
    bool runOn_ = false;     // the section's stored positions never restart at page tops
    double notesHeight_ = 0; // footnotes collected on the current page, with their separator
    double regionTop_ = 0;
    // Parallel columns: each column runs down its own pages. The page the columns started on,
    // where they started on it, and the later pages set aside while an earlier page takes the
    // next column.
    bool parallel_ = false;
    bool balanced_ = false;  // [한글] 배분 다단. Balanced newspaper columns.
    size_t regionStartPage_ = 0;
    double regionFirstTop_ = 0;
    std::vector<PageLayout> parked_;
    void parallelColumnBreak();
    void flushParked();   // top of the columns of the column definition in force on this page
    double shift_ = 0;       // added to stored positions on this page (they ran past the previous page)
    bool restoreShift_ = false;  // shift_ to use from the next paragraph on (after a keep-with-next move)
    double nextShift_ = 0;
    const model::Control* headers_[3] = {nullptr, nullptr, nullptr};  // both, even, odd
    const model::Control* footers_[3] = {nullptr, nullptr, nullptr};
    int32_t headerSection_[3] = {0, 0, 0};  // section each one was set in
    int32_t footerSection_[3] = {0, 0, 0};
    const model::GenericControl* pageNumberPos_ = nullptr;
    std::vector<Pending> pending_;
    // Page on which a waiting table was put off to the next page while text flows on (see placePending).
    size_t deferredPage_ = 0;
    int32_t nextPageNumber_ = 1;
    int32_t footnoteCount_ = 0;
    int32_t endnoteCount_ = 0;
    std::map<const model::Control*, int32_t> noteRestarts_;  // notes numbered anew by a new-number control
    std::vector<std::pair<const model::Control*, int32_t>> endnotes_;  // waiting endnotes and their numbers
};

} // namespace layout
} // namespace hwpimg
