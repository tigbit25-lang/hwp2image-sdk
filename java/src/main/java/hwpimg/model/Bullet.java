// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

public final class Bullet {
    public ParaHead head = new ParaHead();
    public char bulletChar = (char) 0x25CF;
    public boolean image = false;
    public int imageBinDataId = 0;
}
