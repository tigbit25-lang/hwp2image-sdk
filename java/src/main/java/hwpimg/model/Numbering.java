// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

import hwpimg.util.Lists;

public final class Numbering {
    public static final int LEVELS = 10;

    public ParaHead[] levels = Lists.fill(new ParaHead[10], ParaHead::new);
}
