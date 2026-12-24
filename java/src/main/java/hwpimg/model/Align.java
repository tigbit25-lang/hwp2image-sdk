// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

public enum Align {
    JUSTIFY(0),
    LEFT(1),
    RIGHT(2),
    CENTER(3),
    DISTRIBUTE(4),
    DIVIDE(5);

    private final int value;

    Align(int value) { this.value = value; }

    /** Number stored in files and used by the C++ and C# versions. */
    public int value() { return value; }

    public static Align fromValue(int value) {
        for (Align v : values()) {
            if (v.value == value) return v;
        }
        return JUSTIFY;
    }
}
