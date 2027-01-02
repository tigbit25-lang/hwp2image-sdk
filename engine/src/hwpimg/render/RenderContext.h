// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.render.RenderContext
//
// [한글] 그리기에 필요한 문서 단위 캐시 (글자 모양, 표 배치, 그림).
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
#include <set>
#include <memory>
#include <string>
#include <vector>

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
    /// style() keeping the document's own face even when it is an old HCI face with a substitute
    /// (spaces keep the old face's width: Hancom 2024 does not narrow them to the substitute's).
    const CharStyle& style(int32_t charShapeId, int32_t lang, bool ownFace);
    /// Style used for code point `codePoint` in `charShapeId`. Like style(id, langOf(cp)),
    /// except that a space takes the Hangul slot when the Hangul face is an old HFT face:
    /// Hancom then spaces words by that face's half-em space, not by the Latin face's space.
    /// (한글 글꼴이 옛 HFT 글꼴이면 빈칸은 영문 글꼴이 아니라 그 글꼴의 반 칸 폭을 쓴다.)
    const CharStyle& styleFor(int32_t charShapeId, int32_t codePoint);

    /// Decoded picture for a BinData id, or null when it is missing or not a supported raster image.
    std::shared_ptr<const raster::Bitmap> image(int32_t binDataId);
    /// WMF or EMF bytes for a BinData id (the item itself, or the preview of an OLE object),
    /// or null when it holds no metafile.
    std::shared_ptr<const std::vector<uint8_t>> metafile(int32_t binDataId);
    /// 미리보기가 없는 옛 차트 OLE 개체를 `width` x `height` (HWPUNIT) 상자에 맞춰 그린 WMF,
    /// 차트가 아니면 null. (같은 개체·크기는 한 번만 만든다.)
    std::shared_ptr<const std::vector<uint8_t>> chart(int32_t binDataId, double width, double height);
    /// HWPX OOXML 차트 바이트를 상자에 맞춰 그린 WMF, 차트가 아니면 null.
    std::shared_ptr<const std::vector<uint8_t>> ooxmlChart(const std::shared_ptr<const std::vector<uint8_t>>& xml,
                                                           double width, double height);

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
    /// [한글] 글 끝에서 시작하는 남은 빈 줄이 있는지 (다시 나눌 문단). A stored line left past the text end.
    bool storedLinesDangling(const model::Paragraph& para);
    /// Line whose stored width misses the object placed beside it on its page, or -1.
    int32_t lineBesidePageObject(const model::Paragraph& para) const;
    // [한글] 저장된 줄이 너비의 1.125 배를 넘는지. A stored line is over 1.125 times its width.
    bool storedLinesTooWide(const model::Paragraph& para);
    /// True when lineSegs() had to break the paragraph itself.
    bool synthesized(const model::Paragraph& para) const;

    /// [한글] 다시 잰 수식 상자(EquationRenderer::refit). 재지 않은 개체면 nullptr.
    /// The box of an equation measured again, or null.
    const model::ObjectPlacement* refitted(const model::Control& control) const;
    const model::ObjectPlacement* keepRefitted(const model::Control& control, const model::ObjectPlacement& box, double ascent);
    /// [한글] 수식 상자 위 끝에서 기준선까지 (다시 잰 높이면 조판한 값, 아니면 저장된 기준선 비율).
    /// From the top of an equation's box to its baseline.
    double equationAscent(const model::EquationControl& eq) const;
    /// Has lineSegs() break the paragraph here from now on (its stored lines are stale).
    void discardStoredLines(const model::Paragraph& para) {
        usable_[&para] = false;
        discarded_.insert(&para);
    }
    /// [한글] 줄 나눔까지 믿을 수 없는 문단: 저장된 자리도 지키지 않고 다시 나눈다.
    /// Has lineSegs() break the paragraph anew, without keeping its stored breaks.
    void rebreakLines(const model::Paragraph& para) { usable_[&para] = false; }
    /// True when discardStoredLines() was called for the paragraph.
    /// [한글] 낡은 줄 정보를 버리고 다시 배치하기로 한 문단인지. 목록을 다시 잴 때도 처음과 같이
    /// "다시 배치한 목록"으로 다뤄야 표 높이 계산과 그리기가 같은 위치를 쓴다.
    bool storedLinesDiscarded(const model::Paragraph& para) const { return discarded_.count(&para) != 0; }
    /// [한글] 문단에 쓸 수 있는 줄 정보가 저장되어 있는지 (discardStoredLines 로 버렸더라도).
    /// Whether the paragraph has stored lines that belong to its text, even when they were discarded.
    bool storedLinesFit(const model::Paragraph& para);
    /// [한글] discardStoredLines 를 되돌린다: 저장된 줄을 다시 쓴다 (칸마다 쪽을 나누는 표, CellPager).
    /// Takes discardStoredLines() back.
    void keepStoredLines(const model::Paragraph& para) {
        usable_[&para] = true;
        discarded_.erase(&para);
    }
    /// False when the stored line segments cannot belong to the paragraph's text (fewer lines
    /// than forced line breaks, or far more text on a line than its width holds): such
    /// paragraphs are broken again.
    /// An object placed like a character far taller than every stored line: the stored layout
    /// never laid the paragraph out (written by another program).
    static bool tallInlineObject(const model::Paragraph& para);
    static bool storedLinesUsable(const model::Paragraph& para, const model::DocInfo& info);

    /// Text of a number in an HWP number format (0 digits, 1 circled, 2/3 roman, 4/5 latin letters ...).
    static std::u16string formatNumber(int32_t value, int32_t format);
    /// [한글] 각주·미주 번호의 글자: 앞뒤 장식 문자와 각주 전용 번호 모양(0x80, 0x81)까지 넣는다.
    /// Number of a note with its decoration; also handles the formats only notes have.
    static std::u16string formatNote(int32_t value, const model::NoteShape& shape);
    /// [한글] 각주·미주 컨트롤이 놓인 구역의 각주(미주) 모양.
    /// Note shape of the section a footnote or endnote control belongs to.
    const model::NoteShape& noteShapeOf(const model::Control& note);

    // Numbering state set by the paginator and the page renderer.
    int32_t pageNumber = 1;
    int32_t totalPages = 1;
    int32_t pageNumberFormat = 0;
    /// Footnote/endnote numbers by control.
    std::map<const model::Control*, int32_t> noteNumbers;
    /// Number shown by an AutoNumber control of a picture, table or equation caption (types 3-5):
    /// counted in document order, restarted by NewNumber controls.
    int32_t objectNumber(const model::Control& control);
    /// Number or bullet shown before the first line of a paragraph (outline, numbering or
    /// bullet paragraph head), or null. Numbers are counted in document order.
    struct ParaHeadText {
        std::u16string text;
        const model::ParaHead* head = nullptr;
        bool symbolBullet = false;  // a bullet from a symbol font (Wingdings), drawn with a look-alike
    };
    const ParaHeadText* paraHead(const model::Paragraph& para);
    /// Style the paragraph head is drawn in.
    const CharStyle& paraHeadStyle(const model::Paragraph& para, const ParaHeadText& head);
    /// Width the paragraph head takes before the text (number, its width adjustment and the gap).
    double paraHeadWidth(const model::Paragraph& para, const ParaHeadText& head);
    /// Unicode look of a bullet character (symbol-font code points are mapped).
    static char16_t bulletChar(char16_t c);
    /// Number or bullet of a paragraph head given the counters of all levels (index 0 = level 1).
    static std::u16string formatParaHead(const model::ParaHead* levels, int32_t levelCount, int32_t level,
                                         const int32_t* counters);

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
    /// [한글] 칸마다 따로 쪽을 나눈 표(layout::CellPager)의 조각 끝. / Part ends of tables split cell by cell.
    std::map<const model::TableControl*, std::vector<double>> cellPages;
    /// [한글] 그런 표의 칸 목록마다 정해 둔 줄 위치 (칸 내용 위 끝 기준). ParagraphRenderer::lineTops 가 그대로 돌려준다.
    /// Line positions fixed for the cell lists of such tables, returned by ParagraphRenderer::lineTops.
    std::map<const std::vector<model::Paragraph>*, std::vector<std::vector<double>>> cellTops;
    /// [한글] 그런 칸 속 표의 조각: 표의 from ~ to 를, 표가 놓인 자리에서 y 만큼 아래에 그린다.
    /// A piece of a table inside such a cell: from ~ to of the table, drawn `y` below its place.
    struct NestedPart {
        double y, from, to;
        std::vector<double> carry;  // 앞 조각에서 넘어온 줄 (TableRenderer::carryCrossing) / lines carried over from the piece before
    };
    std::map<const model::TableControl*, std::vector<NestedPart>> nestedParts;
    /// [한글] 본문 폭이 다른 쪽에 맞춰 줄 폭을 고친 머리말·꼬리말 문단 (머리말, 폭 → 문단).
    /// Header/footer paragraphs with their lines fitted to a page of another body width.
    std::map<std::pair<const model::Control*, int32_t>, std::vector<model::Paragraph>> marginLists;
    /// [한글] 표 칸 안에 놓인 표인가 (처음 물을 때 문서 전체를 한 번 훑어 기억한다).
    /// Whether the table sits inside a cell of another table (the document is scanned once).
    bool nestedInCell(const model::TableControl& table);
    /// Nesting depth of tables/text boxes being drawn, to stop runaway recursion.
    int32_t depth = 0;
    /// Top of the header or footer area being drawn: objects there that push text aside stay
    /// inside the area even with a negative offset (as Hancom draws them). Unlimited elsewhere.
    double floatMinY = -1e18;
    /// Top of the cell list that the next drawList call draws (set by TableRenderer just before
    /// it; drawList takes it and resets it). Objects of a cell do not go above the cell's top.
    /// [한글] 다음 drawList 가 그릴 칸 목록의 위 끝. 칸 속 문단 기준 개체는 칸 위로 나가지 않는다.
    double cellListTop = -1e18;
    /// [한글] 쪽에서 나뉜 칸의 내용을 그리는 중이면 그 조각의 위·아래 끝(장치 좌표). 칸 속 셀 나눔 표가 이 끝에
    /// 걸리면 표를 통째로 그려 자르지 않고 그 조각만 나눠 그린다 (가운데 정렬 칸을 조각 안에서 다시 정렬).
    /// 나뉜 칸을 그리지 않을 때는 sliceWinTop > sliceWinBottom.
    /// The part window of a split cell being drawn: a cell-split table inside it that crosses an
    /// edge is drawn as a slice instead of being clipped.
    double sliceWinTop = 1;
    double sliceWinBottom = 0;
    /// [한글] 나뉜 칸이 쪽 끝까지 늘려 그려지면(partFill) 칸 속 셀 나눔 표가 늘어날 아래 끝(장치 좌표, 늘린 칸 끝에서
    /// 칸 아래 안쪽 여백만큼 위). 늘리지 않으면 0. 한컴 2024는 칸 속 표의 나뉜 행도 이 끝까지 늘려 그린다.
    /// The filled end the cell-split table inside a filled split cell stretches down to (0 if none).
    double sliceWinFill = 0;
    /// [한글] 늘린 칸 속 표의 늘어난 부분을 칸 자르기 영역 밖에서 다시 그릴 일 (칸의 글을 다 그린 뒤 TableRenderer 가
    /// 늘어난 띠만 열어 그린다). 칸 자르기 영역은 글이 조각 아래로 나오지 않게 조각 끝에서 막혀 있기 때문이다.
    /// Filled slices of nested tables, drawn again in the band below the cell's clip.
    struct NestedFill {
        const model::TableControl* table;
        double x, y, sliceTop, sliceBottom, fill;
    };
    std::vector<NestedFill> nestedFills;
    /// [한글] 칸 속 글에 고정됐지만 종이나 쪽 기준 자리에 놓이고 쪽 영역 제한이 없는 개체. 칸에서 잘리지 않으므로 가장 바깥
    /// 표를 다 그린 뒤에 그린다. cellFloats 는 그런 개체를 모을 곳이고, 표 밖이거나 나뉜 칸이면 비어 있다(nullptr).
    /// Objects anchored in a cell but placed on the paper or page: the cell does not clip them, so they
    /// are drawn after the outermost table. Null outside tables and in split cells.
    struct CellFloat {
        const model::Control* control;
        double x, y;
    };
    std::vector<CellFloat>* cellFloats = nullptr;
    /// [한글] 머리말·꼬리말 목록을 그리는 중: 문단 테두리 선도 그린다 (칸·글상자 속 문단은 배경만).
    /// Drawing a header or footer list: paragraph border lines are drawn too.
    bool listParagraphBorders = false;
    /// [한글] 바탕쪽을 그리는 중이다 (ParagraphRenderer::drawFloats).
    /// A master page is being drawn.
    bool masterPage = false;
    /// [한글] 세로쓰기 구역의 문단을 나누는 중: 한중일 글자 폭을 글자 크기(정사각 칸)로 잰다.
    /// Breaking paragraphs of a vertical section: CJK characters take a square cell.
    bool verticalText = false;

private:
    const model::Document& doc_;
    font::FontManager& fonts_;
    std::map<int64_t, CharStyle> styles_;
    std::map<const model::Control*, model::ObjectPlacement> refitted_;
    std::map<const model::Control*, double> refittedAscents_;
    std::map<int32_t, bool> hftSpace_;
    std::map<const model::Control*, int32_t> objectNumbers_;
    bool objectNumbersReady_ = false;
    std::map<const model::Control*, const model::Section*> noteSections_;  // footnotes and endnotes
    bool noteSectionsReady_ = false;
    void findNotes(const std::vector<model::Paragraph>& paras, const model::Section& section, int32_t level);
    void countObjectNumbers(const std::vector<model::Paragraph>& paras, int32_t* next);
    std::map<const model::Paragraph*, ParaHeadText> paraHeads_;
    bool paraHeadsReady_ = false;
    static constexpr int32_t DEFAULT_OUTLINE = -1;  // outline numbering of a section that names none
    bool defaultOutlineReady_ = false;
    model::Numbering defaultOutline_;
    const model::Numbering& defaultOutline();
    // Counters by numbering id (levels 1..10, 0 = not started at that level).
    std::map<int32_t, std::vector<int32_t>> headCounters_;
    void countParaHeads(const std::vector<model::Paragraph>& paras, int32_t outlineId);
    std::map<int32_t, std::shared_ptr<const raster::Bitmap>> images_;
    std::map<int32_t, std::shared_ptr<const std::vector<uint8_t>>> metafiles_;
    struct ChartEntry {
        double width = 0, height = 0;
        std::shared_ptr<const std::vector<uint8_t>> wmf;
    };
    std::map<int32_t, ChartEntry> charts_;
    std::map<const void*, ChartEntry> ooxmlCharts_;
    int64_t imagePixels_ = 0;
    model::ParaShape defaultParaShape_;
    std::map<const model::Paragraph*, std::vector<model::LineSeg>> brokenLines_;
    std::map<const model::Paragraph*, bool> usable_;
    std::set<const model::TableControl*> nestedTables_;
    bool nestedScanned_ = false;  // storedLinesUsable() results
    std::set<const model::Paragraph*> discarded_;     // paragraphs given to discardStoredLines()
};

} // namespace render
} // namespace hwpimg
