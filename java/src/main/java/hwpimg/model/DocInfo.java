// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

import hwpimg.util.Lists;

import java.util.ArrayList;

/**
 * [한글] 문서 정보: 글꼴, 글자 모양, 문단 모양, 테두리/배경, 그림 자료.
 *                             ParaHead, Numbering, Bullet, DocInfo}
 *
 * Document-wide formatting tables shared by HWP 5.0 and HWPX. Units:
 *   * lengths are HWPUNIT (1/7200 inch) unless noted,
 *   * font sizes are 1/100 pt,
 *   * colours are 0x00BBGGRR (HWP COLORREF), 0xFFFFFFFF = none.
 */
public final class DocInfo {
    public ArrayList<FaceName>[] faceNames = Lists.arrayOfLists(7);
    public ArrayList<BorderFill> borderFills = new ArrayList<>();
    public ArrayList<CharShape> charShapes = new ArrayList<>();
    public ArrayList<ParaShape> paraShapes = new ArrayList<>();
    public ArrayList<Style> styles = new ArrayList<>();
    public ArrayList<TabDef> tabDefs = new ArrayList<>();
    public ArrayList<BinDataItem> binData = new ArrayList<>();
    public ArrayList<Numbering> numberings = new ArrayList<>(); // ParaShape.numberingId - 1
    public ArrayList<Bullet> bullets = new ArrayList<>(); // ParaShape.numberingId - 1
    /**
     * [한글] 문서의 시작 번호: 쪽, 각주, 미주, 그림, 표, 수식.
     * Numbers the document starts at: page, footnote, endnote, picture, table, equation.
     */
    public int[] beginNumbers = {1, 1, 1, 1, 1, 1};
}
