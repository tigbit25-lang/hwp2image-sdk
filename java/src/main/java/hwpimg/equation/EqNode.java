// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.equation;

import hwpimg.util.IntList;

import java.util.ArrayList;

/**
 * [한글] 수식 구문 트리의 마디.
 *
 * Parsed equation tree.
 */
public final class EqNode {
    // Node types.
    public static final int ROW = 0; // children side by side
    public static final int TEXT = 1; // text: letters italic unless `style` says otherwise
    public static final int SYMBOL = 2; // one operator or symbol (text) with spacing class `cls`
    public static final int FRACTION = 3; // children[0] over children[1]; kind 1 = no bar (atop)
    public static final int ROOT = 4; // children[0] body, children[1] optional index
    public static final int SCRIPT = 5; // children[0] base, children[1] sub (or null), children[2] sup (or null)
    public static final int BIGOP = 6; // text = operator; sideLimits; scripts come via SCRIPT
    public static final int FENCE = 7; // left/right delimiters around children[0]
    public static final int MATRIX = 8; // children = rows (ROW of cells); kind = layout
    public static final int DECORATION = 9; // children[0] with an accent; kind = decoration
    public static final int SPACE = 10; // horizontal space, `amount` in em
    public static final int FUNCTION = 11; // upright function name; limitsUnder for lim
    public static final int SCALE = 12; // children[0] at `amount` times the current size
    public static final int COLOR = 13; // children[0] in the colour `color`
    public static final int BIGG = 14; // children[0] enlarged around the math axis
    public static final int RELATION = 15; // text = arrow; children[0] above it, children[1] (or null) below
    public static final int LADDER = 16; // rows (ROW of cells) of divisions; kind 1 = remainders (SLADDER)
    public static final int LONGDIV = 17; // children[0] divisor, children[1] quotient, children[2] rows
    // Styles.
    public static final int STYLE_ITALIC = 0;
    public static final int STYLE_ROMAN = 1;
    public static final int STYLE_BOLD = 2;
    // MATRIX kinds.
    public static final int MATRIX_PLAIN = 0;
    public static final int MATRIX_PAREN = 1;
    public static final int MATRIX_BRACKET = 2;
    public static final int MATRIX_BAR = 3;
    public static final int CASES = 4;
    public static final int PILE_CENTER = 5;
    public static final int PILE_LEFT = 6;
    public static final int PILE_RIGHT = 7;
    public static final int EQALIGN = 8;
    // DECORATION kinds.
    public static final int DECO_BAR = 0;
    public static final int DECO_HAT = 1;
    public static final int DECO_VEC = 2;
    public static final int DECO_DOT = 3;
    public static final int DECO_DDOT = 4;
    public static final int DECO_TILDE = 5;
    public static final int DECO_UNDERLINE = 6;
    public static final int DECO_CHECK = 7;
    public static final int DECO_ACUTE = 8;
    public static final int DECO_GRAVE = 9;
    public static final int DECO_ARCH = 10;
    public static final int DECO_DYAD = 11;
    public static final int DECO_BOX = 12;
    public static final int DECO_STRIKE = 13;

    public int type = ROW;
    public String text = "";
    public int style = STYLE_ITALIC;
    public int cls = 0;
    public int kind = 0;
    public boolean sideLimits = false;
    public double amount = 0;
    public int color = -1; // COLOR: 0x00RRGGBB
    public IntList aligns = new IntList(); // MATRIX: column alignment (0 centre, 1 left, 2 right), empty = by kind
    public String left = ""; // FENCE delimiters ("" or "." = none)
    public String right = "";
    public ArrayList<EqNode> children = new ArrayList<>();

    public static EqNode make(int type) {
        EqNode n = new EqNode();
        n.type = type;
        return n;
    }
}
