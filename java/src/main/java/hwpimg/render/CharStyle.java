// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.render;

import hwpimg.font.FontSet;

/**
 * [한글] 글자 모양을 그리기용으로 풀어 놓은 값.
 *
 * Resolved character formatting for one CharShape and language slot: the
 * font set, size and spacing in HWPUNIT, and colours as ARGB.
 */
public final class CharStyle {
    public FontSet fonts;
    public double size = 1000; // HWPUNIT (= 1/100 pt)
    public double lineSize = 1000; // [한글] 상대 크기를 곱하기 전 크기. 줄 높이와 기준선은 이 크기로 잡힌다. Size before the relative size.
    public double scaleX = 1.0; // 장평
    public double spacing = 0; // 자간 비율 (글자 폭에 곱해 더함, -0.5..0.5)
    public boolean fontSpace = false; // 글꼴에 어울리는 빈칸 (false 면 빈칸은 글자 크기의 절반 폭)
    public double baselineShift = 0; // HWPUNIT, positive moves the glyph down
    public int color = 0; // ARGB
    public boolean underline = false;
    public boolean underlineAbove = false;
    public int underlineColor = 0;
    public int underlineShape = 1; // Device.LINE_*, or 12 and 13 for one and two waves
    public boolean strike = false;
    public int strikeShape = 1;
    public int strikeColor = 0;
    public int outline = 0; // 외곽선 종류: Device.LINE_*, 0 없음 (굵은 실선은 outlineThick)
    public boolean outlineThick = false;
    public int shadow = 0; // 그림자: 0 없음, 1 비연속, 2 연속
    public int shadowColor = 0;
    public double shadowX = 0; // HWPUNIT, right and down
    public double shadowY = 0;
    public int relief = 0; // 1 양각, -1 음각
    public int shadeColor = 0; // ARGB, alpha 0 = none
    public int emphasis = 0; // 강조점 종류 (HWP 글자 모양 비트 21-24): 0 없음, 1 점, 2 고리, 3 ˇ, 4 물결, 5 옆점, 6 쌍점, ...
    public double ascent = 0.86; // [한글] 글꼴 어센트 (글자 크기 배수). '위쪽' 세로 정렬 문단에서 쓴다. Em ascent of the face.
    public boolean bold = false;
    // [한글] metrics 가 이 글꼴 자신의 폭 표인지. Whether metrics is the face's own table.
    public boolean ownWidths = false;
    public int metrics = -1; // HancomMetrics font index, -1 = use the font's own advances
}
