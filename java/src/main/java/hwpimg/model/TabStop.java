// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

public final class TabStop {
    public int position = 0; // HWPUNIT from where the left margin starts
    public int type = 0; // 0 left, 1 right, 2 centre, 3 decimal
    public int leader = 0; // 0 none, 1 solid, 2 dash, 3 dot, ... (line types)

    /** Deep copy (C++ value semantics). */
    public TabStop copy() {
        TabStop c = new TabStop();
        c.position = position;
        c.type = type;
        c.leader = leader;
        return c;
    }
}
