// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.model.{FaceName, CharShape, ParaShape, TabStop, TabDef, BinDataItem, BorderFill, Style,
//
// [한글] 문서 정보: 글꼴, 글자 모양, 문단 모양, 테두리/배경, 그림 자료.
//                             ParaHead, Numbering, Bullet, DocInfo}
//
// Document-wide formatting tables shared by HWP 5.0 and HWPX. Units:
//   * lengths are HWPUNIT (1/7200 inch) unless noted,
//   * font sizes are 1/100 pt,
//   * colours are 0x00BBGGRR (HWP COLORREF), 0xFFFFFFFF = none.
#pragma once

#include <algorithm>
#include <cstdint>
#include <string>
#include <vector>

namespace hwpimg {
namespace model {

/// Language slots used by CharShape font tables (HWP order).
enum Lang : int32_t {
    LANG_HANGUL = 0,
    LANG_LATIN = 1,
    LANG_HANJA = 2,
    LANG_JAPANESE = 3,
    LANG_OTHER = 4,
    LANG_SYMBOL = 5,
    LANG_USER = 6,
    LANG_COUNT = 7
};

struct FaceName {
    std::u16string name;
    std::u16string substituteName; // alternative font if present
    int32_t substituteType = 0;
    // [한글] 글꼴 종류: 0 모름, 1 트루타입(TTF), 2 한컴 전용(HFT). / Font kind: 0 unknown, 1 TrueType, 2 Hancom's own HFT.
    int32_t type = 0;
};

struct CharShape {
    int32_t faceIds[LANG_COUNT] = {0, 0, 0, 0, 0, 0, 0};
    int32_t ratios[LANG_COUNT] = {100, 100, 100, 100, 100, 100, 100};       // width %, 50..200
    int32_t spacings[LANG_COUNT] = {0, 0, 0, 0, 0, 0, 0};                    // letter spacing %, -50..50
    int32_t relSizes[LANG_COUNT] = {100, 100, 100, 100, 100, 100, 100};     // relative size %
    int32_t offsets[LANG_COUNT] = {0, 0, 0, 0, 0, 0, 0};                     // vertical offset %
    int32_t baseSize = 1000;                                                // 1/100 pt
    int64_t attr = 0;
    int32_t textColor = 0;
    int32_t underlineColor = 0;
    int32_t shadeColor = -1;
    int32_t shadowColor = 0;
    // Shadow distance in percent of the character size, right and down (-100..100).
    int32_t shadowX = 10;
    int32_t shadowY = 10;
    int32_t strikeColor = 0;
    int32_t borderFillId = 0;

    bool italic() const { return (attr & 0x1) != 0; }
    bool bold() const { return (attr & 0x2) != 0; }
    int32_t underlineType() const { return static_cast<int32_t>((attr >> 2) & 0x3); } // 0 none,1 below,3 above
    int32_t underlineShape() const { return static_cast<int32_t>((attr >> 4) & 0xF); }
    int32_t outlineType() const { return static_cast<int32_t>((attr >> 8) & 0x7); }  // 0 none
    int32_t shadowType() const { return static_cast<int32_t>((attr >> 11) & 0x3); }   // 0 none, 1 apart, 2 joined
    bool emboss() const { return (attr & (1LL << 13)) != 0; }
    bool engrave() const { return (attr & (1LL << 14)) != 0; }
    int32_t strikeShape() const { return static_cast<int32_t>((attr >> 26) & 0xF); }
    bool superscript() const { return (attr & (1LL << 15)) != 0; }
    bool subscript() const { return (attr & (1LL << 16)) != 0; }
    // 강조점 종류 (0 없음, 1 위 점, 2 위 고리, 3 ˇ, 4 물결, 5 옆 점, 6 쌍점, 7~11 악센트, 12 아래 점)
    int32_t emphasisMark() const { return static_cast<int32_t>((attr >> 21) & 0xF); }
    // [한글] 글꼴에 어울리는 빈칸: 켜면 빈칸이 글꼴의 빈칸 폭, 끄면(기본) 글자 크기의 절반 폭이다.
    bool useFontSpace() const { return (attr & (1LL << 25)) != 0; }
    // Strikeout type; Hancom also sets these bits on plain text and then stores a shape id
    // (bits 26-29) that is not a line type, so such text has no strikeout.
    int32_t strikeout() const {
        if (((attr >> 26) & 0xF) > 12) return 0;
        return static_cast<int32_t>((attr >> 18) & 0x7);
    }
};

enum class Align : int32_t { Justify = 0, Left = 1, Right = 2, Center = 3, Distribute = 4, Divide = 5 };

enum class LineSpacingType : int32_t { Percent = 0, Fixed = 1, BetweenLines = 2, AtLeast = 3 };

/// Margins, indent and spacing in HWPUNIT (HWP 5.0 values are halved by the parser).
struct ParaShape {
    int64_t attr1 = 0;
    int32_t leftMargin = 0;
    int32_t rightMargin = 0;
    int32_t indent = 0;
    int32_t spacingBefore = 0;
    int32_t spacingAfter = 0;
    int32_t lineSpacing = 160;
    LineSpacingType lineSpacingType = LineSpacingType::Percent;
    int32_t tabDefId = 0;
    int32_t numberingId = 0;
    int32_t borderFillId = 0;
    int32_t borderSpacing[4] = {0, 0, 0, 0}; // left, right, top, bottom
    int64_t attr2 = 0;
    int64_t attr3 = 0;

    Align align() const { return static_cast<Align>((attr1 >> 2) & 0x7); }
    /// Vertical alignment of the characters in a line: 0 baseline, 1 top, 2 centre, 3 bottom.
    /// [한글] 줄 안 글자 세로 정렬: 0 글꼴 기준, 1 위, 2 가운데, 3 아래.
    int32_t lineAlign() const { return static_cast<int32_t>((attr1 >> 20) & 0x3); }
    // Line break unit for Latin text: 0 word, 1 hyphenation, 2 character.
    int32_t latinBreakUnit() const { return static_cast<int32_t>((attr1 >> 5) & 0x3); }
    // Line break unit for other text: 0 word, 1 character.
    int32_t nonLatinBreakUnit() const { return static_cast<int32_t>((attr1 >> 7) & 0x1); }
    /// [한글] 8번 비트: 편집 용지의 줄 격자 사용. Snap lines to the section's line grid.
    bool snapToGrid() const { return ((attr1 >> 8) & 0x1) != 0; }
    // Minimum space, percent (0..75) a space may shrink by to keep a line.
    int32_t minSpace() const { return std::min(75, static_cast<int32_t>((attr1 >> 9) & 0x7F)); }
    /// [한글] 한 줄로 입력(문단 모양 속성2 비트 0-1): 줄을 나누지 않고 글자 사이를 좁혀 한 줄에 넣는다.
    /// The paragraph is kept on one line by narrowing its characters.
    bool oneLine() const { return (attr2 & 0x3) == 1; }
    /// Paragraph head: 0 none, 1 outline (the section's numbering), 2 numbering, 3 bullet.
    int32_t headingType() const { return static_cast<int32_t>((attr1 >> 23) & 0x3); }
    /// Level of an outline or numbered paragraph, 0..9.
    int32_t headingLevel() const { return static_cast<int32_t>((attr1 >> 25) & 0x7); }
};

/// Look of one level of a paragraph number, or of a bullet (HWP "문단 머리").
struct ParaHead {
    int32_t align = 0;            // 0 left, 1 centre, 2 right (inside the number's width)
    bool useInstWidth = true;     // the number is as wide as its text
    bool autoIndent = true;
    int32_t widthAdjust = 0;      // HWPUNIT added to the number's width
    bool textOffsetPercent = true;
    int32_t textOffset = 50;      // gap before the text: percent of the font size, or HWPUNIT
    int32_t charShapeId = -1;     // -1: the paragraph's first character's shape
    int32_t numberFormat = 0;     // RenderContext::formatNumber format of this level's counter
    std::u16string format;        // "^1." : ^n is the counter of level n
    int32_t start = 1;
};

struct Numbering {
    static const int32_t LEVELS = 10;
    ParaHead levels[LEVELS];
};

struct Bullet {
    ParaHead head;
    char16_t bulletChar = 0x25CF;
    bool image = false;
    int32_t imageBinDataId = 0;
};

struct BorderLine {
    int32_t type = 0;   // 0 none, 1 solid, 2 dash, 3 dot, ...
    int32_t width = 0;  // index into the HWP width table (0 = 0.1 mm)
    int32_t color = 0;
};

struct BorderFill {
    int32_t attr = 0;
    BorderLine left;
    BorderLine right;
    BorderLine top;
    BorderLine bottom;
    BorderLine diagonal;
    int64_t fillType = 0;          // bit0 solid colour, bit1 image, bit2 gradient
    int32_t backgroundColor = -1;  // 0xFFFFFFFF = none
    int32_t patternColor = 0;
    // Hatch drawn over the background colour in patternColor: -1 none, 0 horizontal, 1 vertical,
    // 2 back slash, 3 slash, 4 cross, 5 diagonal cross.
    int32_t patternType = -1;
    int32_t alpha = 0;             // transparency of the fill: 0 opaque .. 255 clear
    int32_t imageBinDataId = 0;    // when fillType has the image bit
    // How the image fills the box: 0 tile, 1-4 tile along one edge (top, bottom, left, right),
    // 5 stretch to the box, 6-14 original size placed at the centre / an edge / a corner
    // (centre, centre top, centre bottom, left centre, left top, left bottom, right centre,
    // right top, right bottom), 15 zoom keeping the aspect ratio.
    int32_t imageMode = 5;
    // Picture adjustments in percent (-100..100) and effect (0 none, 1 grey, 2 black and white).
    int32_t imageBrightness = 0;
    int32_t imageContrast = 0;
    int32_t imageEffect = 0;
    // Gradient (fillType bit 2): 1 linear, 2 radial, 3 conical, 4 square; angle in degrees,
    // centre in percent of the box; colours COLORREF from the centre outwards.
    int32_t gradientType = 1;
    int32_t gradientAngle = 0;
    int32_t gradientCenterX = 0;
    int32_t gradientCenterY = 0;
    std::vector<int32_t> gradientColors;
};

struct TabStop {
    int32_t position = 0;  // HWPUNIT from where the left margin starts
    int32_t type = 0;      // 0 left, 1 right, 2 centre, 3 decimal
    int32_t leader = 0;    // 0 none, 1 solid, 2 dash, 3 dot, ... (line types)
};

struct TabDef {
    bool autoTabLeft = false;
    bool autoTabRight = false;  // a tab at the end of the text area for the last tab of the line
    std::vector<TabStop> stops;
};

enum class BinDataType : int32_t { Link = 0, Embedding = 1, Storage = 2 };

struct BinDataItem {
    BinDataType type = BinDataType::Embedding;
    int32_t id = 0;                // 1-based id referenced by pictures (HWP: record order)
    int32_t storageId = 0;         // HWP: number in the BinData/BINxxxx stream name
    std::u16string extension;      // "png", "jpg", "bmp", ...
    int32_t compression = 0;       // 0 = follow document, 1 = compressed, 2 = stored
    std::u16string linkPath;
    std::vector<uint8_t> data;     // filled by the parser (decompressed)
};

struct Style {
    std::u16string name;
    std::u16string englishName;
    int32_t type = 0;
    int32_t paraShapeId = 0;
    int32_t charShapeId = 0;
};

struct DocInfo {
    std::vector<FaceName> faceNames[LANG_COUNT];
    std::vector<BorderFill> borderFills;
    std::vector<CharShape> charShapes;
    std::vector<ParaShape> paraShapes;
    std::vector<Style> styles;
    std::vector<TabDef> tabDefs;
    std::vector<BinDataItem> binData;
    std::vector<Numbering> numberings;  // ParaShape::numberingId - 1
    std::vector<Bullet> bullets;        // ParaShape::numberingId - 1
    /// [한글] 문서의 시작 번호: 쪽, 각주, 미주, 그림, 표, 수식.
    /// Numbers the document starts at: page, footnote, endnote, picture, table, equation.
    int32_t beginNumbers[6] = {1, 1, 1, 1, 1, 1};
};

} // namespace model
} // namespace hwpimg
