// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.equation;

/**
 * [한글] 수식 스크립트의 낱말.
 *
 * One token of an HWP equation script.
 */
public final class EqToken {
    public static final int END = 0;
    public static final int WORD = 1; // run of Latin letters: command or identifier
    public static final int NUMBER = 2; // digits with an optional decimal point
    public static final int SYMBOL = 3; // any other single character (or a two-character operator)
    public static final int QUOTED = 4; // "text"
    public static final int LBRACE = 5;
    public static final int RBRACE = 6;
    public static final int SUP = 7; // ^
    public static final int SUB = 8; // _
    public static final int SPACE = 9; // ~ (wide) or ` (narrow)
    public static final int NEWLINE = 10; // #
    public static final int ALIGN = 11; // &

    public int type = END;
    public String text = "";
    public boolean spaceBefore = false; // white space stands before the token

    /** Deep copy (C++ value semantics). */
    public EqToken copy() {
        EqToken c = new EqToken();
        c.type = type;
        c.text = text;
        c.spaceBefore = spaceBefore;
        return c;
    }
}
