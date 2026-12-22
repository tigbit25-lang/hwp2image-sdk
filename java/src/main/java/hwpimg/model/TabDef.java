// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

import hwpimg.util.Lists;

import java.util.ArrayList;

public final class TabDef {
    public boolean autoTabLeft = false;
    public boolean autoTabRight = false; // a tab at the end of the text area for the last tab of the line
    public ArrayList<TabStop> stops = new ArrayList<>();

    /** Deep copy (C++ value semantics). */
    public TabDef copy() {
        TabDef c = new TabDef();
        c.autoTabLeft = autoTabLeft;
        c.autoTabRight = autoTabRight;
        c.stops = Lists.copy(stops, e -> e.copy());
        return c;
    }
}
