// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

import java.util.ArrayList;

public class Control {
    /** Nested paragraph lists (cells, header/footer bodies, text boxes, footnotes). */
    public ArrayList<ArrayList<Paragraph>> lists = new ArrayList<>();
    /** Member objects of a grouped shape, in drawing order. */
    public ArrayList<Control> children = new ArrayList<>();
    public Caption caption = new Caption();
    private ControlKind kind = ControlKind.fromValue(0);
    private long id;

    public Control(ControlKind kind, long id) {
        this.kind = kind;
        this.id = id;
    }

    public ControlKind kind() { return kind; }
    public long id() { return id; }
}
