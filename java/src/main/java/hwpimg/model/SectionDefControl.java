// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

import hwpimg.util.IntList;

public final class SectionDefControl extends Control {
    public PageDef pageDef = new PageDef();
    public int columnGap = 0;
    /**
     * [한글] 세로 줄 격자 간격(HWPUNIT, 0 은 격자 없음). "편집 용지의 줄 격자 사용" 문단의 줄은 이 간격의
     * 배수 칸을 차지하고, 한컴 2024 는 줄을 그 칸의 가운데에 놓는다.
     * Vertical line grid pitch (HWPUNIT, 0 = none).
     */
    public int lineGrid = 0;
    public boolean hideFirstEmptyLine = false;
    /**
     * What the section's first page leaves out, as PageHide flags: 1 header, 2 footer,
     * 4 master page, 8 border, 16 background, 32 page number.
     */
    public int firstPageHide = 0;
    /** What is drawn on the section's first page only, as PageHide flags: 8 border, 16 background. */
    // [한글] 구역의 첫 쪽에만 그리는 것 (8 테두리, 16 배경).
    public int firstPageOnly = 0;
    /** 본문 글자 방향: 0 가로쓰기, 1 세로쓰기(영문 눕힘), 2 세로쓰기(영문 세움). */
    public int textDirection = 0;
    public int outlineNumberingId = 0; // numbering of outline paragraphs (1-based, 0 none)
    /**
     * [한글] 구역의 시작 번호: 쪽, 그림, 표, 수식 (0 은 앞 구역에 이어서).
     * Numbers the section starts at: page, picture, table, equation (0 = run on).
     */
    public int[] startNumbers = {0, 0, 0, 0};
    public NoteShape footnoteShape = new NoteShape();
    public NoteShape endnoteShape = new NoteShape();
    public PageBorder pageBorder = new PageBorder();
    /**
     * Master pages (바탕쪽): lists[i] is drawn behind the body of the pages masterPageTypes[i]
     * names: 0 every page, 1 even pages, 2 odd pages, 3 the last page, 4 optional.
     */
    public IntList masterPageTypes = new IntList();
    /** Optional master pages (type 4): the page of the section they apply to (from 1, 0 none). */
    public IntList masterPageNumbers = new IntList();
    /** Last-page and optional master pages: 1 when drawn over the usual master page (겹치게 하기). */
    public IntList masterPageDuplicate = new IntList();

    public SectionDefControl() {
        super(ControlKind.SECTION_DEF, Document.ctrlId('s', 'e', 'c', 'd'));
    }
}
