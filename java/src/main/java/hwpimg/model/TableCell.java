// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

public final class TableCell {
    public int col = 0;
    public int row = 0;
    public int colSpan = 1;
    public int rowSpan = 1;
    public int width = 0;
    public int height = 0;
    public int[] padding = {0, 0, 0, 0}; // left, right, top, bottom
    public int borderFillId = 0;
    public int vertAlign = 0; // 0 top, 1 center, 2 bottom
    public int textDirection = 0; // 0 horizontal, 1 vertical (Latin turned), 2 vertical (all upright)
    public int listIndex = -1; // index into Control.lists
    public boolean header = false; // title cell, repeated on each page when the table asks
    /**
     * [한글] 칸 간격(표의 cellSpacing)으로 칸 테두리가 자리 안쪽에 놓이는 거리 (왼, 오른, 위, 아래). spreadCellSpacing 참고.
     * How far inside its place the cell's box lies because of the table's cell spacing (left, right, top, bottom).
     */
    public int[] gap = {0, 0, 0, 0};
    public boolean ownMargins = false; // 칸 자체 여백 사용 (HWPX hasMargin="1", HWP 칸 속성 bit 0)

    /** Deep copy (C++ value semantics). */
    public TableCell copy() {
        TableCell c = new TableCell();
        c.col = col;
        c.row = row;
        c.colSpan = colSpan;
        c.rowSpan = rowSpan;
        c.width = width;
        c.height = height;
        c.padding = padding.clone();
        c.borderFillId = borderFillId;
        c.vertAlign = vertAlign;
        c.textDirection = textDirection;
        c.listIndex = listIndex;
        c.header = header;
        c.gap = gap.clone();
        c.ownMargins = ownMargins;
        return c;
    }
}
