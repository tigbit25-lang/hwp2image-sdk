// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

public enum SourceFormat {
    HWP5(0),
    HWPX(1),
    HWP3(2);

    private final int value;

    SourceFormat(int value) { this.value = value; }

    /** Number stored in files and used by the C++ and C# versions. */
    public int value() { return value; }

    public static SourceFormat fromValue(int value) {
        for (SourceFormat v : values()) {
            if (v.value == value) return v;
        }
        return HWP5;
    }
}
