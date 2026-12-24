// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.layout.PageLayout (Line, Block, Note -> nested classes)
//
// [한글] 쪽 나누기 결과: 쪽마다 줄과 개체의 위치.
//
// What goes on one page: body lines (stored line segments with their page
// position), floating objects (with a row range for split tables),
// footnotes, header/footer and page-number settings. HWPUNIT throughout.
#pragma once

#include "hwpimg/model/Document.h"

#include <cstdint>
#include <vector>

namespace hwpimg {
namespace layout {

class PageLayout {
public:
    class Line {
    public:
        const model::Paragraph* para = nullptr;
        int32_t seg = 0;
        double x = 0;       // left edge of the column
        double y = 0;       // top of the line
        double width = 0;   // column width
        int32_t noteNumber = 0;  // endnote lines: the note's number (0 for body text)
    };

    /// A straight rule, such as the endnote separator.
    class Rule {
    public:
        double x = 0;
        double y = 0;
        double length = 0;
        int32_t lineType = 1;   // border line type
        int32_t lineWidth = 0;  // border width index
        int32_t color = 0;      // COLORREF
    };

    class Block {
    public:
        const model::Control* control = nullptr;
        double x = 0;       // top-left of the object box
        double y = 0;
        // Tables: the vertical part drawn on this page, in table coordinates
        // (sliceBottom < 0 = the whole table).
        double sliceTop = 0;
        double sliceBottom = -1;
        // Title rows (0 to headerHeight) drawn above a continued slice.
        double headerHeight = 0;
        // [한글] 나뉜 행의 남은 부분으로 시작하는 조각에서 그 행의 빈 나머지 중 빼는 높이 (아래 행이 올라감).
        // Blank rest of the split row this part starts in that is left out (TableRenderer::sliceSkip).
        double skip = 0;
        int32_t layer = 0;    // 2 behind text, 0 with text, 3 in front of text
        int32_t zOrder = 0;
    };

    class Note {
    public:
        const model::Control* control = nullptr;
        int32_t number = 1;
        // Part of the note's text on this page, in its list's coordinates (a long note
        // continues on the next page); sliceBottom < 0 = to the end.
        double sliceTop = 0;
        double sliceBottom = -1;
    };

    int32_t sectionIndex = 0;
    int32_t pageNumber = 1;      // number shown on the page
    int32_t hideFlags = 0;       // PageHide flags: 1 header, 2 footer, 32 page number
    model::PageDef pageDef;
    double bodyX = 0;
    double bodyY = 0;
    double bodyWidth = 0;
    double bodyHeight = 0;

    std::vector<Line> lines;
    std::vector<Block> blocks;
    std::vector<Note> notes;
    std::vector<Rule> rules;
    /// Master page drawn behind the body (a list of the section definition), or null.
    const std::vector<model::Paragraph>* masterPage = nullptr;
    /// Master page drawn over masterPage ('겹치게 하기' of a last-page or optional master), or null.
    const std::vector<model::Paragraph>* masterPageOver = nullptr;
    const model::Control* header = nullptr;
    const model::Control* footer = nullptr;
    const model::GenericControl* pageNumberPos = nullptr;
    /// True once header, footer, master page and page-number position are fixed for this page.
    /// A page that a later parallel column re-enters keeps the settings it was first finished with.
    bool controlsSettled = false;
};

} // namespace layout
} // namespace hwpimg
