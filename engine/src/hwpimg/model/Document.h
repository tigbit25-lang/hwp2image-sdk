// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.model.{Paragraph, CharShapeRun, LineSeg, Control, TableControl, TableCell,
//
// [한글] 문서 모델: 구역, 문단, 표, 그림, 도형 등.
//                             SectionDefControl, ParagraphListControl, PictureControl, ShapeGeometry, PageDef, Section, Document}
#pragma once

#include "hwpimg/model/DocInfo.h"

#include <cmath>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

namespace hwpimg {
namespace model {

/// Character placed in Paragraph::text where an object control (table, picture, ...) sits.
const char16_t OBJECT_CHAR = 0xFFFC;
/// HWPX soft hyphen element (hp:hypen): takes one character place, shows '-' only at the end of
/// a line. A U+00AD written in the text itself is drawn as a hyphen everywhere (Hancom 2024).
/// [한글] HWPX 하이픈 요소(hp:hypen)의 내부 글자. 글 속의 U+00AD 와 달리 줄 끝에서만 '-' 로 보인다.
const char16_t SOFT_HYPHEN = 0xFFF0;
/// Character placed where an inline field control sits: footnote/endnote reference or
/// automatic number. Not part of the extracted text.
const char16_t FIELD_CHAR = 0xFFF9;

/// Makes a 4-character control id the way HWP stores it, e.g. ctrlId('t','b','l',' ').
inline int64_t ctrlId(char a, char b, char c, char d) {
    return (static_cast<int64_t>(a) << 24) | (static_cast<int64_t>(b) << 16) | (static_cast<int64_t>(c) << 8)
        | static_cast<int64_t>(d);
}

struct CharShapeRun {
    int32_t start = 0;      // index into Paragraph::text
    int32_t charShapeId = 0;
};

/// Layout result stored by the authoring program (HWP PARA_LINE_SEG / HWPX linesegarray).
struct LineSeg {
    int32_t textStart = 0;  // index into Paragraph::text
    int32_t vertPos = 0;
    int32_t lineHeight = 0;
    int32_t textHeight = 0;
    int32_t baselineGap = 0;
    int32_t lineSpacing = 0;
    int32_t columnStart = 0;
    int32_t segmentWidth = 0;
    int64_t flags = 0;
};

class Control;

struct Paragraph {
    /// Text with control characters normalised:
    ///   '\t' tab, '\n' line break, OBJECT_CHAR for an object control (see controls),
    ///   U+00A0 non-breaking space, U+2007 fixed-width space, '-' soft hyphen.
    std::u16string text;
    int32_t paraShapeId = 0;
    int32_t styleId = 0;
    int32_t breakType = 0;  // bit flags: 1 section, 2 multi-column, 4 page, 8 column
    std::vector<CharShapeRun> charShapeRuns;
    std::vector<LineSeg> lineSegs;
    /// Controls in the order their characters appear in the text (OBJECT_CHAR) plus
    /// non-visual controls (section/column definitions, headers, footnotes, ...).
    std::vector<std::shared_ptr<Control>> controls;
    /// Highlighter pen ranges: characters [start, end) get a background of `color` (COLORREF).
    struct Highlight {
        int32_t start = 0;
        int32_t end = 0;
        int32_t color = 0;
    };
    std::vector<Highlight> highlights;
    /// 변경 추적: 글자 [start, end) 를 넣었거나(type 1) 지웠다(type 2). 한컴 2024 기본 보기는 지운 글자를
    /// 감추지 않고 빨간 가운데 줄로, 넣은 글자는 빨간 밑줄로 보이며 바뀐 줄 왼쪽에 빨간 막대를 둔다.
    /// Tracked changes: characters [start, end) inserted (type 1) or deleted (type 2).
    struct TrackChange {
        int32_t start = 0;
        int32_t end = 0;
        int32_t type = 0;
    };
    std::vector<TrackChange> trackChanges;
    /// Tracked change type at a text index (1 inserted, 2 deleted), or 0.
    int32_t trackChangeAt(int32_t index) const {
        for (const TrackChange& t : trackChanges) {
            if (index >= t.start && index < t.end) return t.type;
        }
        return 0;
    }
    /// 덧말: 본문 글자 [start, end) 위(또는 아래)에 작게 붙는 글자 (루비).
    struct Ruby {
        int32_t start = 0;
        int32_t end = 0;
        std::u16string text;     // 덧말 글자
        int32_t position = 0;    // 0 위, 1 아래
        int32_t sizeRatio = 0;   // 본문 글자 크기에 대한 % (0 이면 기본 50%)
        int32_t align = 3;       // 0 양쪽, 1 왼쪽, 2 오른쪽, 3 가운데
    };
    std::vector<Ruby> rubies;
    /// 저장된 줄 나눔(lineSegs)이 글자와 더 이상 맞지 않음: 인쇄하지 않는 누름틀 안내문을
    /// 뺐을 때처럼. 이때는 줄을 새로 나눈다 (한컴도 인쇄할 때 다시 흘린다).
    bool reflow = false;
    /// [한글] 칸의 줄바꿈 설정이 '한 줄 유지'(자간을 조종하여 한 줄을 유지)인 칸 속 문단.
    /// In a cell set to keep each paragraph on one line.
    bool oneLine = false;

    /// Highlighter colour at a text index, or -1.
    int32_t highlightAt(int32_t index) const {
        for (const Highlight& h : highlights) {
            if (index >= h.start && index < h.end) return h.color;
        }
        return -1;
    }

    int32_t charShapeAt(int32_t index) const {
        int32_t id = charShapeRuns.empty() ? 0 : charShapeRuns[0].charShapeId;
        for (const CharShapeRun& r : charShapeRuns) {
            if (r.start <= index) id = r.charShapeId;
            else break;
        }
        return id;
    }
};

enum class ControlKind : int32_t {
    Unknown = 0,
    SectionDef,
    ColumnDef,
    Table,
    Picture,
    Shape,
    Header,
    Footer,
    Footnote,
    Endnote,
    AutoNumber,
    PageNumberPos,
    PageHide,
    NewNumber,
    Equation,
    Compose,  // overlapping characters (e.g. a box with a check mark), drawn in one character cell
    Other
};

/// True for controls placed like objects (tables, pictures, shapes, equations).
inline bool isObjectKind(ControlKind k) {
    return k == ControlKind::Table || k == ControlKind::Picture || k == ControlKind::Shape || k == ControlKind::Equation;
}

/// Position/size block shared by objects (tables, pictures, shapes): HWP "common object attributes".
struct ObjectPlacement {
    int64_t attr = 0;
    int32_t vertOffset = 0;
    int32_t horzOffset = 0;
    int32_t width = 0;
    int32_t height = 0;
    int32_t zOrder = 0;
    int32_t outerMargin[4] = {0, 0, 0, 0}; // left, right, top, bottom
    // [한글] 크기의 기준 (HWP 5.0 규격 표 70의 15~17, 18~19번 비트). 기준이 '절대값'이 아니면 width/height 는
    // 기준 크기에 대한 비율(1/100 %)이고, resolveRelativeSizes 가 HWPUNIT 으로 바꾼 뒤 '절대값'으로 돌려놓는다.
    // What the size is relative to: width 0 paper, 1 page, 2 column, 3 paragraph, 4 absolute;
    // height 0 paper, 1 page, 2 absolute. A relative size is in 1/100 percent until it is resolved.
    int32_t widthRelTo = 4;
    int32_t heightRelTo = 2;

    bool treatAsChar() const { return (attr & 0x1) != 0; }
    // [한글] '줄 간격에 영향': 글자처럼 놓인 개체의 높이도 퍼센트 줄 간격에 들어간다. The height of the inline object counts for percent spacing.
    bool affectsLineSpacing() const { return (attr & 0x4) != 0; }
    int32_t vertRelTo() const { return static_cast<int32_t>((attr >> 3) & 0x3); }  // 0 paper,1 page,2 para
    int32_t vertAlign() const { return static_cast<int32_t>((attr >> 5) & 0x7); }
    int32_t horzRelTo() const { return static_cast<int32_t>((attr >> 8) & 0x3); }  // 0 paper,1 page,2 column,3 para
    int32_t horzAlign() const { return static_cast<int32_t>((attr >> 10) & 0x7); }
    bool flowWithText() const { return (attr & (1LL << 13)) != 0; }  // kept inside the page body
    bool allowOverlap() const { return (attr & (1LL << 14)) != 0; }
    bool sizeProtected() const { return (attr & (1LL << 20)) != 0; }  // 크기 고정
    /// 0 square (어울림), 1 top and bottom (자리차지), 2 behind text, 3 in front of text.
    int32_t textWrap() const { return static_cast<int32_t>((attr >> 21) & 0x7); }
};

/// Caption of a table, picture or other object: one of the control's lists.
struct Caption {
    int32_t list = -1;   // index into Control::lists, -1 none
    int32_t side = 3;    // 0 left, 1 right, 2 top, 3 bottom
    int32_t width = 0;   // left/right captions: width (HWPUNIT)
    int32_t gap = 850;   // between the caption and the object
    int32_t vertAlign = 0;  // left/right captions: 0 top, 1 centre, 2 bottom
};

class Control {
public:
    explicit Control(ControlKind kind, int64_t id) : kind_(kind), id_(id) {}
    virtual ~Control() = default;

    ControlKind kind() const { return kind_; }
    int64_t id() const { return id_; }

    /// Nested paragraph lists (cells, header/footer bodies, text boxes, footnotes).
    std::vector<std::vector<Paragraph>> lists;
    /// Member objects of a grouped shape, in drawing order.
    std::vector<std::shared_ptr<Control>> children;
    Caption caption;

private:
    ControlKind kind_;
    int64_t id_;
};

struct PageDef {
    int32_t width = 59528;   // A4 portrait in HWPUNIT
    int32_t height = 84188;
    int32_t marginLeft = 8504;
    int32_t marginRight = 8504;
    int32_t marginTop = 5668;
    int32_t marginBottom = 4252;
    int32_t marginHeader = 4252;
    int32_t marginFooter = 4252;
    int32_t marginGutter = 0;
    int64_t attr = 0;

    bool landscape() const { return (attr & 0x1) != 0; }
    /// [한글] 제본 방법: 0 한쪽, 1 맞쪽(짝수 쪽은 왼쪽과 오른쪽 여백이 바뀜), 2 위로 넘기기(제본 여백이 위에 옴).
    /// Binding: 0 single-sided, 1 facing pages (even pages swap the left and right margins), 2 at the top.
    int32_t binding() const { return static_cast<int32_t>((attr >> 1) & 0x3); }
    /// Paper size as laid out (landscape swaps width and height).
    int32_t paperWidth() const { return landscape() ? height : width; }
    int32_t paperHeight() const { return landscape() ? width : height; }
};

/// Footnote or endnote shape: separator line and spacing (HWPUNIT).
struct NoteShape {
    int32_t placement = 0;     // endnotes: 0 end of document, 1 end of section
    int32_t lineLength = -1;   // separator length; -1 = 5 cm, -2 = 2 cm, -3 = a third of the column, -4 = the column
    int32_t lineType = 1;      // border line type (0 none)
    int32_t lineWidth = 1;     // border width index
    int32_t lineColor = 0;     // COLORREF
    int32_t aboveLine = 850;   // body to separator
    int32_t belowLine = 567;   // separator to the first note
    int32_t betweenNotes = 0;  // between two notes
    int32_t numberFormat = 0;  // number shape (0 digits, ...)
    char16_t prefix = 0;       // decoration around the number in the note (0 = none)
    char16_t suffix = u')';
    char16_t userChar = 0;     // the character repeated by number format 0x81
    int32_t startNumber = 1;   // first number (of the document, or of each section with numbering 1)
    int32_t numbering = 0;     // 0 runs on through the document, 1 restarts in each section, 2 on each page

    /// [한글] 단 너비가 width 일 때 구분선의 길이. -1(5 cm)은 단 너비와 상관없이 5 cm 다 (한컴 2024 PDF에서 잼).
    /// Separator length in a column of `width`, never longer than the column.
    double separatorLength(double width) const {
        double length = lineLength > 0 ? lineLength : lineLength == -2 ? 5669 : lineLength == -3 ? width / 3
                        : lineLength == -4 ? width : 14173;
        return length < width ? length : width;
    }
};

/// Page border and background of a section (쪽 테두리/배경), for both odd and even pages.
struct PageBorder {
    int32_t borderFillId = 0;   // 1-based DocInfo border fill, 0 none
    bool paper = false;         // offsets from the paper edge, else from the body
    bool headerInside = false;  // body-relative: the header area is inside the border
    bool footerInside = false;
    int32_t offset[4] = {0, 0, 0, 0};  // left, right, top, bottom (HWPUNIT)
    // Area the background fills: 0 the paper, 1 the page body, 2 inside the border.
    // [한글] 배경을 채울 영역: 0 종이 전체, 1 쪽(본문), 2 테두리 안.
    int32_t fillArea = 2;
};

class SectionDefControl : public Control {
public:
    SectionDefControl() : Control(ControlKind::SectionDef, ctrlId('s', 'e', 'c', 'd')) {}
    PageDef pageDef;
    int32_t columnGap = 0;
    /// [한글] 세로 줄 격자 간격(HWPUNIT, 0 은 격자 없음). "편집 용지의 줄 격자 사용" 문단의 줄은 이 간격의
    /// 배수 칸을 차지하고, 한컴 2024 는 줄을 그 칸의 가운데에 놓는다.
    /// Vertical line grid pitch (HWPUNIT, 0 = none).
    int32_t lineGrid = 0;
    bool hideFirstEmptyLine = false;
    /// What the section's first page leaves out, as PageHide flags: 1 header, 2 footer,
    /// 4 master page, 8 border, 16 background, 32 page number.
    int32_t firstPageHide = 0;
    /// What is drawn on the section's first page only, as PageHide flags: 8 border, 16 background.
    /// [한글] 구역의 첫 쪽에만 그리는 것 (8 테두리, 16 배경).
    int32_t firstPageOnly = 0;
    /// 본문 글자 방향: 0 가로쓰기, 1 세로쓰기(영문 눕힘), 2 세로쓰기(영문 세움).
    int32_t textDirection = 0;
    int32_t outlineNumberingId = 0;  // numbering of outline paragraphs (1-based, 0 none)
    /// [한글] 구역의 시작 번호: 쪽, 그림, 표, 수식 (0 은 앞 구역에 이어서).
    /// Numbers the section starts at: page, picture, table, equation (0 = run on).
    int32_t startNumbers[4] = {0, 0, 0, 0};
    NoteShape footnoteShape;
    NoteShape endnoteShape;
    PageBorder pageBorder;
    /// Master pages (바탕쪽): lists[i] is drawn behind the body of the pages masterPageTypes[i]
    /// names: 0 every page, 1 even pages, 2 odd pages, 3 the last page, 4 optional.
    std::vector<int32_t> masterPageTypes;
    /// Optional master pages (type 4): the page of the section they apply to (from 1, 0 none).
    std::vector<int32_t> masterPageNumbers;
    /// Last-page and optional master pages: 1 when drawn over the usual master page (겹치게 하기).
    std::vector<int32_t> masterPageDuplicate;
};

struct TableCell {
    int32_t col = 0;
    int32_t row = 0;
    int32_t colSpan = 1;
    int32_t rowSpan = 1;
    int32_t width = 0;
    int32_t height = 0;
    int32_t padding[4] = {0, 0, 0, 0}; // left, right, top, bottom
    int32_t borderFillId = 0;
    int32_t vertAlign = 0;             // 0 top, 1 center, 2 bottom
    int32_t textDirection = 0;         // 0 horizontal, 1 vertical (Latin turned), 2 vertical (all upright)
    int32_t listIndex = -1;            // index into Control::lists
    bool header = false;               // title cell, repeated on each page when the table asks
    /// [한글] 칸 간격(표의 cellSpacing)으로 칸 테두리가 자리 안쪽에 놓이는 거리 (왼, 오른, 위, 아래). spreadCellSpacing 참고.
    /// How far inside its place the cell's box lies because of the table's cell spacing (left, right, top, bottom).
    int32_t gap[4] = {0, 0, 0, 0};
    bool ownMargins = false;           // 칸 자체 여백 사용 (HWPX hasMargin="1", HWP 칸 속성 bit 0)
};

class TableControl : public Control {
public:
    TableControl() : Control(ControlKind::Table, ctrlId('t', 'b', 'l', ' ')) {}
    ObjectPlacement placement;
    int32_t rows = 0;
    int32_t cols = 0;
    int32_t cellSpacing = 0;
    int32_t padding[4] = {0, 0, 0, 0};
    int32_t borderFillId = 0;
    // At a page boundary: 0 do not split, 1 split between rows, 2 split inside rows (between lines).
    int32_t pageBreak = 1;
    /// [한글] 셀 너비 자동 조정을 끈 표 (HWP 표 속성 비트 3, HWPX noAdjust). 한컴 2024는 이런 표의 나뉜 조각을 쪽 끝에서
    /// 1pt 띄우지 않는다 (TableRenderer::partGap).
    /// Automatic adjustment is off. Hancom ends the parts of such a table without the 1 pt gap.
    bool noAdjust = false;
    bool repeatHeader = false;  // title rows (leading rows of header cells) repeat on each page
    std::vector<TableCell> cells;
    /// Cell zones (셀 영역): a border fill given to a block of cells, whose background is drawn
    /// under the cells' own.
    struct Zone {
        int32_t row0 = 0, col0 = 0, row1 = 0, col1 = 0;  // inclusive
        int32_t borderFillId = 0;
    };
    std::vector<Zone> zones;
};

/// A cell without its own margins ("hasMargin" off) uses the table's inner margins on all four
/// sides. Older Hancom versions stored row heights with the cell's smaller top and bottom
/// margins, but Hancom 2024 lays the rows out with the table's margins (row pitch measured
/// in its PDFs), so the rows grow to that.
/// [한글] 자체 여백이 없는 칸은 네 방향 모두 표의 안쪽 여백을 쓴다. 옛 버전이 저장한 행 높이는
/// 칸의 작은 위아래 여백 기준이지만, 한컴 2024는 표 여백으로 행을 다시 잡는다(PDF에서 행 간격 확인).
inline void applyTableMargins(TableCell& cell, const TableControl& table) {
    cell.padding[0] = table.padding[0];
    cell.padding[1] = table.padding[1];
    cell.padding[2] = table.padding[2];
    cell.padding[3] = table.padding[3];
}

/// Drawing data of a shape object: its outline, line and fill, and where its own
/// coordinates land on the page.
struct ShapeGeometry {
    static constexpr int32_t NONE = 0;      // group, picture or unknown object
    static constexpr int32_t LINE = 1;
    static constexpr int32_t RECT = 2;
    static constexpr int32_t ELLIPSE = 3;
    static constexpr int32_t ARC = 4;
    static constexpr int32_t POLYGON = 5;
    static constexpr int32_t CURVE = 6;

    int32_t type = NONE;
    // Size of the shape's own coordinate space (HWPUNIT).
    int32_t originalWidth = 0;
    int32_t originalHeight = 0;
    // Size the shape is drawn at (0 when not stored).
    int32_t currentWidth = 0;
    int32_t currentHeight = 0;
    // Member of a group: `matrix` maps own coordinates to the top-level group's box.
    bool inGroup = false;
    // x' = m[0]*x + m[1]*y + m[2],  y' = m[3]*x + m[4]*y + m[5]
    double matrix[6] = {1, 0, 0, 0, 1, 0};
    // Outline: colour COLORREF, width HWPUNIT, type as border lines (0 none, 1 solid, 2 dash, ...).
    int32_t lineColor = 0;
    int32_t lineWidth = 0;
    int32_t lineType = 0;
    // Line ends (open outlines): style 0 none, 1 arrow, 2 spear, 3 concave arrow, 4 diamond, 5 circle,
    // 6 box; size 0..8 = (length small/medium/large) * 3 + (width small/medium/large); fill for 4..6.
    // Shadow: type 0 none, 1-4 parallel (left-top, right-top, left-bottom, right-bottom), 5-8 sheared,
    // 9-12 perspective, 13 smaller, 14 larger; colour COLORREF; offset HWPUNIT; alpha 0 opaque .. 255 clear.
    int32_t shadowType = 0;
    int32_t shadowColor = 0xB2B2B2;
    int32_t shadowOffsetX = 0;
    int32_t shadowOffsetY = 0;
    int32_t shadowAlpha = 0;
    int32_t headStyle = 0;
    int32_t tailStyle = 0;
    int32_t headSize = 0;
    int32_t tailSize = 0;
    bool headFill = true;
    bool tailFill = true;

    /// Sets the line ends from an HWP outline attribute word (bits 10-15/16-21 styles,
    /// 22-25/26-29 sizes, 30/31 fills).
    void setLineEnds(int64_t attr) {
        headStyle = static_cast<int32_t>((attr >> 10) & 0x3F);
        tailStyle = static_cast<int32_t>((attr >> 16) & 0x3F);
        headSize = static_cast<int32_t>((attr >> 22) & 0xF);
        tailSize = static_cast<int32_t>((attr >> 26) & 0xF);
        headFill = ((attr >> 30) & 1) != 0;
        tailFill = ((attr >> 31) & 1) != 0;
    }
    // Fill (fillType, colours, gradient, picture) and its transparency (0 opaque ... 255 clear).
    BorderFill fill;
    int32_t fillAlpha = 0;
    int32_t roundRate = 0;  // RECT: corner radius in percent of the shorter side
    int32_t arcType = 0;    // ARC: 0 arc, 1 pie, 2 chord
    /// [한글] 연결선을 지나는 점의 목록(x, y 쌍, 첫 점이 시작점이고 마지막 점이 끝점)으로 놓는다. route: 0 직선, 1 꺾임, 2 곡선.
    /// 이어진 개체를 옮기면 한컴은 이 목록만 고치고 시작점과 끝점은 그대로 두므로, 목록이 있으면 목록을 따른다.
    /// Sets a connector to the points it passes, its start and end included: 0 straight, 1 bent, 2 curved.
    /// Hancom may leave the plain start and end behind when a joined object moves, so the list wins.
    void setConnector(int32_t route, const std::vector<int32_t>& passed) {
        if (route < 0 || route > 2 || points.size() != 4 || passed.size() < 4) return;
        if (route == 0) {
            points.assign(passed.begin(), passed.begin() + 2);
            points.insert(points.end(), passed.end() - 2, passed.end());
            return;
        }
        points = passed;
        if (route == 2) segmentTypes.assign(1, 1);
    }
    // LINE: start and end (a connector also has the points it passes, segmentTypes[0] = 1 when curved); ARC: centre, axis 1, axis 2; POLYGON/CURVE: the points (x, y pairs).
    std::vector<int32_t> points;
    // CURVE: per segment 0 straight, 1 curved.
    std::vector<int32_t> segmentTypes;
};

class PictureControl : public Control {
public:
    PictureControl() : Control(ControlKind::Picture, ctrlId('$', 'p', 'i', 'c')) {}
    ObjectPlacement placement;
    int32_t binDataId = 0;  // 1-based reference into DocInfo::binData
    // Visible part of the original image, in HWPUNIT of its original size (0,0,0,0 = whole image).
    int32_t cropLeft = 0;
    int32_t cropTop = 0;
    int32_t cropRight = 0;
    int32_t cropBottom = 0;
    // Original image size in HWPUNIT when known (HWPX imgDim), else 0.
    int32_t originalWidth = 0;
    int32_t originalHeight = 0;
    // Picture adjustments: brightness and contrast (-100..100) and effect (0 real, 1 grey
    // scale, 2 black and white); Hancom's watermark is brightness 70, contrast -50.
    int32_t brightness = 0;
    int32_t contrast = 0;
    int32_t effect = 0;
    ShapeGeometry geometry;  // place inside a group
    bool ole = false;        // embedded OLE object: binDataId holds the compound file with its preview
    bool video = false;      // 동영상: binDataId 는 미리보기 그림, 그 위에 재생 표시를 그린다
    // HWPX 차트(hp:chart)의 OOXML 차트 부분 바이트 (미리보기가 없을 때 이것으로 그린다).
    std::shared_ptr<const std::vector<uint8_t>> chartXml;
};

/// Any control that only carries nested paragraph lists or is not rendered yet.
class GenericControl : public Control {
public:
    GenericControl(ControlKind kind, int64_t id) : Control(kind, id) {}
    ObjectPlacement placement;
    bool hasPlacement = false;
    // Shape objects: outline, fill and transform.
    ShapeGeometry geometry;
    // Text box: inner margins (left, right, top, bottom) and vertical alignment (0 top, 1 centre, 2 bottom).
    int32_t textMargin[4] = {283, 283, 283, 283};
    int32_t textVertAlign = 0;
    // Text box: writing direction (0 horizontal, 1 vertical with Latin turned, 2 all characters upright).
    // [한글] 글상자 글자 방향 (0 가로, 1 세로(영문 눕힘), 2 세로(모든 글자 세움)).
    int32_t textDirection = 0;

    // Header/Footer: pages it applies to (0 both, 1 even, 2 odd).
    int32_t applyPage = 0;
    // AutoNumber: 0 page, 1 footnote, 2 endnote, 3 picture, 4 table, 5 equation.
    int32_t numberType = 0;
    // ColumnDef: number of columns and the gap between them (HWPUNIT).
    int32_t columnCount = 1;
    int32_t columnGap = 0;
    // 0 normal (text runs on from column to column), 1 distributed, 2 parallel (each column
    // runs down its own pages; a column break goes back to the page the columns started on).
    int32_t columnType = 0;
    // Columns of different widths: each column's width and the gap after it, in the stored
    // units (scaled to the body width when used); empty when all columns are the same width.
    std::vector<int32_t> columnWidths;
    std::vector<int32_t> columnGaps;
    // ColumnDef: separator line between the columns (type 0 none, width index, COLORREF).
    // [한글] 단 구분선: 종류(0 없음), 굵기 번호, 색.
    int32_t columnLineType = 0;
    int32_t columnLineWidth = 0;
    int32_t columnLineColor = 0;
    // PageNumberPos: 0 none, 1 top-left, 2 top-centre, 3 top-right, 4 bottom-left,
    // 5 bottom-centre, 6 bottom-right, 7 outside top, 8 outside bottom, 9 inside top, 10 inside bottom.
    int32_t pageNumberPosition = 0;
    int32_t numberFormat = 0;      // 0 digits, 1 circled, 2 upper roman, 3 lower roman, ...
    char16_t sideChar = 0;         // e.g. '-' for "- 1 -"
    // PageHide: bit flags 1 header, 2 footer, 4 master page, 8 border, 16 fill, 32 page number.
    int32_t hideFlags = 0;
    // NewNumber: the number to restart at (numberType says which counter).
    int32_t newNumber = 1;
    // Compose: the characters drawn over each other, and the frame around them
    // (0 none, 1 circle, 2 filled circle, 3 rectangle, 4 filled rectangle, other shapes as none).
    std::u16string composeText;
    int32_t composeFrame = 0;
    /// Compose: the characters stand side by side inside the frame instead of on top of each other.
    bool composeSpread = false;
    // 누름틀(click-here) 필드 시작: 사용자가 아직 내용을 넣지 않아 필드 안 글자가
    // 안내문(Direction)뿐인 경우 true. 한컴은 이 안내문을 화면에만 보이고 인쇄하지 않는다.
    bool guideField = false;
    // 덧말(tdut): 본문 글자와 덧말 글자, 위치/크기/정렬 (Paragraph::Ruby 와 같은 뜻).
    std::u16string dutMain;
    Paragraph::Ruby dutRuby;
    // 글맵시(textart): 줄바꿈('\n')으로 나뉜 글자, 글꼴 이름, 진하게, 줄 간격(%), 정렬(0 왼쪽, 1 가운데, 2 오른쪽).
    // 모양(물결, 곡선 등)은 그리지 않고 글자를 개체 상자에 꽉 차게 늘려 그린다.
    std::u16string textArt;
    std::u16string textArtFont;
    bool textArtBold = false;
    int32_t textArtLineSpacing = 120;
    int32_t textArtAlign = 1;
};

/// Equation object: script in the HWP equation language, drawn by equation::EquationRenderer.
class EquationControl : public GenericControl {
public:
    EquationControl() : GenericControl(ControlKind::Equation, ctrlId('e', 'q', 'e', 'd')) { hasPlacement = true; }
    std::u16string script;
    int32_t fontSize = 1000;   // HWPUNIT (1/100 pt)
    int32_t color = 0;         // COLORREF
    int32_t baseline = 0;      // distance of the baseline from the top, in percent of the height (0 = unknown)
    std::u16string fontName;
};

/// True for controls that FIELD_CHAR stands for in the text.
inline bool isFieldControl(ControlKind k) {
    return k == ControlKind::Footnote || k == ControlKind::Endnote || k == ControlKind::AutoNumber ||
           k == ControlKind::Compose;
}

struct Section {
    PageDef pageDef;
    /// An empty line that lands at the top of a page (not after a page break) is not shown.
    bool hideFirstEmptyLine = false;
    int32_t outlineNumberingId = 0;  // numbering of outline paragraphs (1-based, 0 none)
    NoteShape footnoteShape;
    NoteShape endnoteShape;
    PageBorder pageBorder;
    /// The section's definition (master pages among others); null for HWP 3 documents.
    std::shared_ptr<const SectionDefControl> sectionDef;
    std::vector<Paragraph> paragraphs;
};

enum class SourceFormat : int32_t { Hwp5 = 0, Hwpx = 1, Hwp3 = 2 };

struct Document {
    SourceFormat format = SourceFormat::Hwp5;
    std::string version;  // e.g. "5.1.0.1"
    DocInfo docInfo;
    std::vector<Section> sections;
    /// The file was damaged: the parts that could be read were kept and the rest skipped.
    bool damaged = false;

    const BinDataItem* findBinData(int32_t id) const {
        for (const BinDataItem& b : docInfo.binData) {
            if (b.id == id) return &b;
        }
        return nullptr;
    }
};

/// [한글] 비율로 정한 크기는 개체 요소에 한컴이 계산해 둔 현재 크기가 있으면 그것을 쓴다.
/// A relative size takes the size Hancom worked out and stored with the shape, when there is one.
inline void useCurrentSize(ObjectPlacement& p, const ShapeGeometry& g) {
    if (p.widthRelTo != 4 && g.currentWidth > 0) {
        p.width = g.currentWidth;
        p.widthRelTo = 4;
    }
    if (p.heightRelTo != 2 && g.currentHeight > 0) {
        p.height = g.currentHeight;
        p.heightRelTo = 2;
    }
}

/// Sizes that relative object sizes refer to (HWPUNIT).
struct SizeFrame {
    double paperWidth = 0, paperHeight = 0, pageWidth = 0, pageHeight = 0, column = 0;
};

/// [한글] 칸 간격이 있는 표: 칸 사이와 표 둘레가 그만큼 벌어지고 칸마다 테두리를 따로 그린다 (한컴 2020 PDF: 표 너비 = 칸 너비의
/// 합 + (열 수 + 1) x 간격). 칸의 자리를 간격의 반씩(표 끝에서는 전부) 넓히고 넓힌 만큼을 칸 여백에 더해, 줄 나눔과 행 높이는 간격이
/// 없는 표와 같은 식으로 구한다. 테두리와 배경만 gap 만큼 안쪽에 그린다.
/// A table with cell spacing: each cell takes half the spacing around it (all of it at the table's edge) into its
/// place and its padding, so lines and rows are worked out as in any table; only its box is drawn gap inside.
inline void spreadCellSpacing(TableControl& table) {
    const int32_t s = table.cellSpacing;
    if (s <= 0 || s > 5000) return;
    int32_t rows = table.rows, cols = table.cols;
    for (const TableCell& c : table.cells) {
        rows = std::max(rows, c.row + c.rowSpan);
        cols = std::max(cols, c.col + c.colSpan);
    }
    for (TableCell& c : table.cells) {
        const bool own = c.ownMargins || c.padding[0] != 0 || c.padding[1] != 0 || c.padding[2] != 0 || c.padding[3] != 0;
        c.gap[0] = c.col == 0 ? s : s - s / 2;
        c.gap[1] = c.col + c.colSpan == cols ? s : s / 2;
        c.gap[2] = c.row == 0 ? s : s - s / 2;
        c.gap[3] = c.row + c.rowSpan == rows ? s : s / 2;
        for (int32_t k = 0; k < 4; k++) c.padding[k] = (own ? c.padding[k] : table.padding[k]) + c.gap[k];
        c.ownMargins = true;
        c.width += c.gap[0] + c.gap[1];
        if (c.height > 0) c.height += c.gap[2] + c.gap[3];
    }
}

/// [한글] 비율(1/100 %)로 적힌 개체 크기를 HWPUNIT 으로 바꾼다. 500%를 넘는 값은 비율이 아니라 다른 프로그램이
/// 기준만 잘못 적은 길이로 보고 그대로 둔다.
/// Turns relative object sizes into lengths. Values beyond 500 percent are lengths whose reference was
/// written wrongly by another program.
inline void resolveRelativeSizes(const DocInfo& info, std::vector<Paragraph>& paras, const SizeFrame& frame, int32_t depth) {
    if (depth > 16) return;
    const int32_t most = 50000;
    for (Paragraph& para : paras) {
        double paraWidth = frame.column;
        if (para.paraShapeId >= 0 && para.paraShapeId < static_cast<int32_t>(info.paraShapes.size())) {
            const ParaShape& ps = info.paraShapes[static_cast<size_t>(para.paraShapeId)];
            paraWidth = std::max(0.0, paraWidth - ps.leftMargin - ps.rightMargin);
        }
        for (const auto& c : para.controls) {
            auto* table = dynamic_cast<TableControl*>(c.get());
            auto* picture = dynamic_cast<PictureControl*>(c.get());
            auto* generic = dynamic_cast<GenericControl*>(c.get());
            ObjectPlacement* p = table != nullptr ? &table->placement : picture != nullptr ? &picture->placement
                                 : generic != nullptr ? &generic->placement : nullptr;
            if (table != nullptr && p->widthRelTo >= 0 && p->widthRelTo < 4) {
                // [한글] 표의 높이는 행이 정한다. 칸 너비의 합과 맞지 않는 너비 비율은 한컴 PDF 에서 기준 너비 전체가 되고, 더해진
                // 너비는 첫 열이 갖는다 (issue8733).
                // Rows decide a table's height. A width that does not agree with the cells becomes the whole reference width,
                // and the first column takes the difference.
                const double refs[4] = {frame.paperWidth, frame.pageWidth, frame.column, paraWidth};
                const double ref = refs[p->widthRelTo];
                double cells = 0;
                for (const TableCell& cell : table->cells) cells += cell.row == 0 ? cell.width : 0;
                const double wanted = ref * p->width / 10000.0;
                if (cells > 0 && std::fabs(wanted - cells) <= cells * 0.02) {
                    p->width = static_cast<int32_t>(std::lround(wanted));
                } else if (cells > 0 && ref > cells) {
                    for (TableCell& cell : table->cells) cell.width += cell.col == 0 ? static_cast<int32_t>(std::lround(ref - cells)) : 0;
                    p->width = static_cast<int32_t>(std::lround(ref));
                } else {
                    p->width = static_cast<int32_t>(std::lround(cells > 0 ? cells : ref));
                }
                p->widthRelTo = 4;
            }
            if (table != nullptr) p->heightRelTo = 2;
            if (p != nullptr) {
                const double widths[4] = {frame.paperWidth, frame.pageWidth, frame.column, paraWidth};
                if (p->widthRelTo >= 0 && p->widthRelTo < 4 && p->width > 0 && p->width <= most) {
                    p->width = static_cast<int32_t>(std::lround(widths[p->widthRelTo] * p->width / 10000.0));
                }
                if (p->heightRelTo >= 0 && p->heightRelTo < 2 && p->height > 0 && p->height <= most) {
                    p->height = static_cast<int32_t>(
                        std::lround((p->heightRelTo == 0 ? frame.paperHeight : frame.pageHeight) * p->height / 10000.0));
                }
                p->widthRelTo = 4;
                p->heightRelTo = 2;
            }
            SizeFrame inner = frame;
            if (table != nullptr) {
                spreadCellSpacing(*table);
                for (const TableCell& cell : table->cells) {
                    if (cell.listIndex < 0 || cell.listIndex >= static_cast<int32_t>(table->lists.size())) continue;
                    inner.column = std::max(0, cell.width - cell.padding[0] - cell.padding[1]);
                    resolveRelativeSizes(info, table->lists[static_cast<size_t>(cell.listIndex)], inner, depth + 1);
                }
                continue;
            }
            if (generic != nullptr && generic->hasPlacement) {
                inner.column = std::max(0, generic->placement.width - generic->textMargin[0] - generic->textMargin[1]);
            }
            for (auto& list : c->lists) resolveRelativeSizes(info, list, inner, depth + 1);
        }
    }
}

/// A text box whose stored object height was not updated after it grew with its text (its
/// matrix makes it taller, which Hancom draws and lays out): the object takes that height.
inline void adoptCurrentSize(GenericControl& g) {
    const ShapeGeometry& s = g.geometry;
    if (!g.hasPlacement || !g.children.empty() || s.originalWidth <= 0 || s.originalHeight <= 0) return;
    const double* m = s.matrix;
    double w = std::abs(m[0]) * s.originalWidth + std::abs(m[1]) * s.originalHeight;
    double h = std::abs(m[3]) * s.originalWidth + std::abs(m[4]) * s.originalHeight;
    auto near = [](double a, double b) { return std::abs(a - b) <= std::max(2.0, b * 0.02); };
    // The current size, when stored, agrees with the matrix (it can also keep the old height).
    if (s.currentWidth > 0 && !near(w, s.currentWidth)) return;
    // Only a text box that grew taller with its text (same width): a shape scaled as a whole
    // keeps the object size.
    if (g.lists.empty() || !near(g.placement.width, w) || h <= g.placement.height * 1.02 + 2) return;
    g.placement.height = static_cast<int32_t>(std::lround(h));
}

/// Form object kinds (양식 개체).
enum FormKind : int32_t { FORM_CHECK = 1, FORM_RADIO, FORM_BUTTON, FORM_EDIT, FORM_COMBO, FORM_LIST, FORM_SCROLL };

/// [한글] 양식 개체(선택 상자, 라디오 단추, 단추, 입력 상자 등)를 그릴 수 있는 사각형 개체로 만든다.
/// 선택 상자·라디오 단추는 한컴처럼 테두리 없이 상자 기호(☐/☑, ○/◉)와 이름(caption)을 글 상자 글로
/// 쓰고, 나머지는 틀(drawFrame)을 그리고 이름을 안에 쓴다. 크기·위치는 placement 에 미리 읽어 둔다.
/// Makes a form object drawable: a rectangle whose text box holds the box symbol and the
/// caption (check box, radio button) or the caption inside a frame (others).
inline void makeFormBox(GenericControl& g, int32_t kind, const std::u16string& caption, bool checked,
                        int32_t charShapeId, int32_t fontSize, bool frame, int32_t foreColor, int32_t backColor,
                        bool opaque) {
    g.hasPlacement = true;
    ShapeGeometry& sg = g.geometry;
    sg.type = ShapeGeometry::RECT;
    sg.originalWidth = sg.currentWidth = g.placement.width;
    sg.originalHeight = sg.currentHeight = g.placement.height;
    bool button = kind == FORM_CHECK || kind == FORM_RADIO;
    if (frame && !button) {
        sg.lineColor = foreColor;
        sg.lineWidth = 33;  // 0.12 mm
        sg.lineType = 1;    // solid
    }
    if (opaque && !button) {
        sg.fill.fillType = 1;
        sg.fill.backgroundColor = backColor;
    }
    std::u16string text;
    if (kind == FORM_CHECK) text = checked ? u"\u2611 " : u"\u2610 ";
    else if (kind == FORM_RADIO) text = checked ? u"\u25C9 " : u"\u25CB ";
    // [한글] 이름의 '&&' 는 '&' 한 글자, 홀로 쓴 '&' 는 단축키 표시라 그리지 않는다 (한컴과 같음).
    // In a caption "&&" is one '&'; a single '&' marks a shortcut key and is not drawn.
    for (size_t i = 0; i < caption.size(); i++) {
        if (caption[i] == u'&') {
            if (i + 1 < caption.size() && caption[i + 1] == u'&') {
                text.push_back(u'&');
                i++;
            }
            continue;
        }
        text.push_back(caption[i]);
    }
    if (text.empty()) return;
    Paragraph p;
    p.text = text;
    p.charShapeRuns.push_back(CharShapeRun{0, charShapeId});
    // [한글] 한 줄로 저장해 둔다: 양식 개체 이름은 줄을 바꾸지 않는다(한컴 기본 wordWrap 0).
    // Stored as one line: form captions do not wrap.
    LineSeg seg;
    seg.lineHeight = seg.textHeight = fontSize;
    seg.baselineGap = fontSize * 85 / 100;
    p.lineSegs.push_back(seg);
    g.lists.push_back({p});
    g.textVertAlign = 1;
    for (int32_t& m : g.textMargin) m = button ? 0 : 141;
}

/// [한글] 읽은 구역을 마무리한다: 비율로 적힌 개체 크기를 길이로 바꾸고, 문서와 구역의 시작 번호(규격 표 14, 129, 133)를
/// 그 구역 첫 문단의 '새 번호로 시작' 컨트롤로 넣는다.
/// Finishes the sections after reading: relative object sizes become lengths, and the numbers the document and
/// its sections start at become new-number controls of the section's first paragraph.
inline void finishSections(Document& doc) {
    const DocInfo& info = doc.docInfo;
    for (size_t s = 0; s < doc.sections.size(); s++) {
        Section& sec = doc.sections[s];
        const PageDef& pd = sec.pageDef;
        SizeFrame frame;
        frame.paperWidth = pd.paperWidth();
        frame.paperHeight = pd.paperHeight();
        frame.pageWidth = std::max(0, pd.paperWidth() - pd.marginLeft - pd.marginRight - (pd.binding() == 2 ? 0 : pd.marginGutter));
        frame.pageHeight = std::max(0, pd.paperHeight() - pd.marginTop - pd.marginBottom - pd.marginHeader - pd.marginFooter -
                                           (pd.binding() == 2 ? pd.marginGutter : 0));
        frame.column = frame.pageWidth;
        resolveRelativeSizes(info, sec.paragraphs, frame, 0);
        if (sec.paragraphs.empty() || sec.sectionDef == nullptr) continue;
        const SectionDefControl& def = *sec.sectionDef;
        // Number types: 0 page, 1 footnote, 2 endnote, 3 picture, 4 table, 5 equation.
        int32_t start[6] = {def.startNumbers[0], 0, 0, def.startNumbers[1], def.startNumbers[2], def.startNumbers[3]};
        if (def.footnoteShape.numbering == 1) start[1] = std::max(1, def.footnoteShape.startNumber);
        if (def.endnoteShape.numbering == 1) start[2] = std::max(1, def.endnoteShape.startNumber);
        if (s == 0) {
            if (start[1] == 0 && def.footnoteShape.startNumber > 1) start[1] = def.footnoteShape.startNumber;
            if (start[2] == 0 && def.endnoteShape.startNumber > 1) start[2] = def.endnoteShape.startNumber;
            for (int32_t t = 0; t < 6; t++) {
                if (start[t] == 0 && info.beginNumbers[t] > 1) start[t] = info.beginNumbers[t];
            }
        }
        std::vector<std::shared_ptr<Control>> numbers;
        for (int32_t t = 0; t < 6; t++) {
            if (start[t] <= 0) continue;
            auto c = std::make_shared<GenericControl>(ControlKind::NewNumber, 0);
            c->numberType = t;
            c->newNumber = start[t];
            numbers.push_back(c);
        }
        std::vector<std::shared_ptr<Control>>& controls = sec.paragraphs[0].controls;
        controls.insert(controls.begin(), numbers.begin(), numbers.end());
    }
}

} // namespace model
} // namespace hwpimg
