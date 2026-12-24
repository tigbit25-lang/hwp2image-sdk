// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

public enum LineSpacingType {
    PERCENT(0),
    FIXED(1),
    BETWEEN_LINES(2),
    AT_LEAST(3);

    private final int value;

    LineSpacingType(int value) { this.value = value; }

    /** Number stored in files and used by the C++ and C# versions. */
    public int value() { return value; }

    public static LineSpacingType fromValue(int value) {
        for (LineSpacingType v : values()) {
            if (v.value == value) return v;
        }
        return PERCENT;
    }
}
