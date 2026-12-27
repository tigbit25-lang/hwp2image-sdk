// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

import hwpimg.util.IntList;

/** Any control that only carries nested paragraph lists or is not rendered yet. */
public class GenericControl extends Control {
    public ObjectPlacement placement = new ObjectPlacement();
    public boolean hasPlacement = false;
    // Shape objects: outline, fill and transform.
    public ShapeGeometry geometry = new ShapeGeometry();
    // Text box: inner margins (left, right, top, bottom) and vertical alignment (0 top, 1 centre, 2 bottom).
    public int[] textMargin = {283, 283, 283, 283};
    public int textVertAlign = 0;
    // Text box: writing direction (0 horizontal, 1 vertical with Latin turned, 2 all characters upright).
    // [한글] 글상자 글자 방향 (0 가로, 1 세로(영문 눕힘), 2 세로(모든 글자 세움)).
    public int textDirection = 0;
    // Header/Footer: pages it applies to (0 both, 1 even, 2 odd).
    public int applyPage = 0;
    // AutoNumber: 0 page, 1 footnote, 2 endnote, 3 picture, 4 table, 5 equation.
    public int numberType = 0;
    // ColumnDef: number of columns and the gap between them (HWPUNIT).
    public int columnCount = 1;
    public int columnGap = 0;
    // 0 normal (text runs on from column to column), 1 distributed, 2 parallel (each column
    // runs down its own pages; a column break goes back to the page the columns started on).
    public int columnType = 0;
    // Columns of different widths: each column's width and the gap after it, in the stored
    // units (scaled to the body width when used); empty when all columns are the same width.
    public IntList columnWidths = new IntList();
    public IntList columnGaps = new IntList();
    // ColumnDef: separator line between the columns (type 0 none, width index, COLORREF).
    // [한글] 단 구분선: 종류(0 없음), 굵기 번호, 색.
    public int columnLineType = 0;
    public int columnLineWidth = 0;
    public int columnLineColor = 0;
    // PageNumberPos: 0 none, 1 top-left, 2 top-centre, 3 top-right, 4 bottom-left,
    // 5 bottom-centre, 6 bottom-right, 7 outside top, 8 outside bottom, 9 inside top, 10 inside bottom.
    public int pageNumberPosition = 0;
    public int numberFormat = 0; // 0 digits, 1 circled, 2 upper roman, 3 lower roman, ...
    public char sideChar = (char) 0; // e.g. '-' for "- 1 -"
    // PageHide: bit flags 1 header, 2 footer, 4 master page, 8 border, 16 fill, 32 page number.
    public int hideFlags = 0;
    // NewNumber: the number to restart at (numberType says which counter).
    public int newNumber = 1;
    // Compose: the characters drawn over each other, and the frame around them
    // (0 none, 1 circle, 2 filled circle, 3 rectangle, 4 filled rectangle, other shapes as none).
    public String composeText = "";
    public int composeFrame = 0;
    /** Compose: the characters stand side by side inside the frame instead of on top of each other. */
    public boolean composeSpread = false;
    // 누름틀(click-here) 필드 시작: 사용자가 아직 내용을 넣지 않아 필드 안 글자가
    // 안내문(Direction)뿐인 경우 true. 한컴은 이 안내문을 화면에만 보이고 인쇄하지 않는다.
    public boolean guideField = false;
    // 덧말(tdut): 본문 글자와 덧말 글자, 위치/크기/정렬 (Paragraph.Ruby 와 같은 뜻).
    public String dutMain = "";
    public Paragraph.Ruby dutRuby = new Paragraph.Ruby();
    // 글맵시(textart): 줄바꿈('\n')으로 나뉜 글자, 글꼴 이름, 진하게, 줄 간격(%), 정렬(0 왼쪽, 1 가운데, 2 오른쪽).
    // 모양(물결, 곡선 등)은 그리지 않고 글자를 개체 상자에 꽉 차게 늘려 그린다.
    public String textArt = "";
    public String textArtFont = "";
    public boolean textArtBold = false;
    public int textArtLineSpacing = 120;
    public int textArtAlign = 1;

    public GenericControl(ControlKind kind, long id) { super(kind, id); }
}
