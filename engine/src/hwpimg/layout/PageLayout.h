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
        // [한글] 세로선 (단 구분선): x 에서 y 부터 length 만큼 아래로.
        // A vertical rule (column separator) from y down by length.
        bool vertical = false;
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
        // [한글] 앞 조각에서 밀려 그리지 못해 이 조각 맨 위에 그릴 줄의 위 (칸마다, TableRenderer::carriedLines).
        // Per cell, the top of the line carried over from the previous part (-1 or empty: none).
        std::vector<double> carry;
        // [한글] 나뉜 마지막 행의 저장 높이 가운데 앞 조각들이 내용 말고 더 쓴 높이 (TableRenderer::tailBottom).
        // Height of the split last row the earlier parts used beyond their content.
        double used = 0;
        // Title rows (0 to headerHeight) drawn above a continued slice.
        // Includes nestedHeader: the repeated title rows of a table inside a cell, drawn by
        // TableRenderer::drawSlice at the top of the slice itself.
        // [한글] headerHeight 에는 칸 속 표의 반복 제목 행 높이(nestedHeader)도 들어 있다.
        double headerHeight = 0;
        double nestedHeader = 0;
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
    model::NoteShape noteShape;  // spacing and separator of `notes`
    double bodyX = 0;
    double bodyY = 0;
    double bodyWidth = 0;
    double bodyHeight = 0;
    /// [한글] 세로쓰기 구역의 쪽: 배치는 본문 폭과 높이를 바꿔 한다 (줄 길이 = 본문 높이, 줄은 오른쪽에서
    /// 왼쪽으로 쌓임). bodyWidth/bodyHeight 는 바꾼 값이고 그릴 때 되돌린다.
    /// A page of a vertically written section: laid out with the body's width and height swapped.
    bool vertical = false;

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
