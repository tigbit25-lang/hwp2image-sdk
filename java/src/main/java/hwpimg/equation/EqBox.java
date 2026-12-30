// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.equation;

import java.util.ArrayList;

/**
 * [한글] 수식 조판 상자 (너비, 높이, 기준선).
 *
 * Laid-out equation part: size around its baseline and the glyphs and lines
 * to draw, relative to its origin (left end of the baseline; y grows down).
 */
public final class EqBox {
    public double width = 0;
    public double ascent = 0; // above the baseline
    public double descent = 0; // below the baseline
    public int cls = 0; // spacing class of the whole box (EqSymbols)
    public boolean italicEnd = false; // ends with an italic letter (needs a little room before upright text)
    public ArrayList<EqItem> items = new ArrayList<>();

    public double height() { return ascent + descent; }

    /** Adds `other` with its origin at (dx, dy). */
    public void place(EqBox other, double dx, double dy) {
        // 같은 상자를 여러 번 놓을 수 있으므로 항목을 복사한다. The same box may be placed more than once.
        for (EqItem item : other.items) {
            EqItem it = item.copy();
            it.x += dx;
            it.y += dy;
            it.x2 += dx;
            it.y2 += dy;
            items.add(it);
        }
    }

    public void line(double x1, double y1, double x2, double y2, double w) {
        EqItem it = new EqItem();
        it.kind = EqItem.LINE;
        it.x = x1;
        it.y = y1;
        it.x2 = x2;
        it.y2 = y2;
        it.width = w;
        items.add(it);
    }
}
