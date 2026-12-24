// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.model;

public enum ControlKind {
    UNKNOWN(0),
    SECTION_DEF(1),
    COLUMN_DEF(2),
    TABLE(3),
    PICTURE(4),
    SHAPE(5),
    HEADER(6),
    FOOTER(7),
    FOOTNOTE(8),
    ENDNOTE(9),
    AUTO_NUMBER(10),
    PAGE_NUMBER_POS(11),
    PAGE_HIDE(12),
    NEW_NUMBER(13),
    EQUATION(14),
    COMPOSE(15), // overlapping characters (e.g. a box with a check mark), drawn in one character cell
    OTHER(16);

    private final int value;

    ControlKind(int value) { this.value = value; }

    /** Number stored in files and used by the C++ and C# versions. */
    public int value() { return value; }

    public static ControlKind fromValue(int value) {
        for (ControlKind v : values()) {
            if (v.value == value) return v;
        }
        return UNKNOWN;
    }
}
