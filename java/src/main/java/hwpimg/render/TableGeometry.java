// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.render;

import hwpimg.util.DoubleList;

/**
 * [한글] 표의 열/행 경계 위치.
 *
 * Column and row boundaries of a table, in HWPUNIT from its top-left corner.
 */
public final class TableGeometry {
    public DoubleList colX = new DoubleList(); // cols + 1 boundaries
    public DoubleList rowY = new DoubleList(); // rows + 1 boundaries
}
