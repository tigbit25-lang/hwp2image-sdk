// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

/** Caption of a table, picture or other object: one of the control's lists. */
public final class Caption {
    public int list = -1; // index into Control.lists, -1 none
    public int side = 3; // 0 left, 1 right, 2 top, 3 bottom
    public int width = 0; // left/right captions: width (HWPUNIT)
    public int gap = 850; // between the caption and the object
    public int vertAlign = 0; // left/right captions: 0 top, 1 centre, 2 bottom
}
