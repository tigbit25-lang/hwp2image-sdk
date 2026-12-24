// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

import java.util.ArrayList;

public final class TableControl extends Control {
    public ObjectPlacement placement = new ObjectPlacement();
    public int rows = 0;
    public int cols = 0;
    public int cellSpacing = 0;
    public int[] padding = {0, 0, 0, 0};
    public int borderFillId = 0;
    // At a page boundary: 0 do not split, 1 split between rows, 2 split inside rows (between lines).
    public int pageBreak = 1;
    public boolean repeatHeader = false; // title rows (leading rows of header cells) repeat on each page
    public ArrayList<TableCell> cells = new ArrayList<>();
    public ArrayList<Zone> zones = new ArrayList<>();

    /**
     * Cell zones (셀 영역): a border fill given to a block of cells, whose background is drawn
     * over the cells' own.
     */
    public static class Zone {
        public int row0 = 0;
        public int col0 = 0;
        public int row1 = 0;
        public int col1 = 0; // inclusive
        public int borderFillId = 0;
    }

    public TableControl() { super(ControlKind.TABLE, Document.ctrlId('t', 'b', 'l', ' ')); }
}
