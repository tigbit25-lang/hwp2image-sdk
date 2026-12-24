// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

public enum BinDataType {
    LINK(0),
    EMBEDDING(1),
    STORAGE(2);

    private final int value;

    BinDataType(int value) { this.value = value; }

    /** Number stored in files and used by the C++ and C# versions. */
    public int value() { return value; }

    public static BinDataType fromValue(int value) {
        for (BinDataType v : values()) {
            if (v.value == value) return v;
        }
        return LINK;
    }
}
