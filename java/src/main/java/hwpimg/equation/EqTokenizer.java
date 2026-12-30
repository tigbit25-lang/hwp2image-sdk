// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.equation;

import hwpimg.util.Str;

import java.util.ArrayList;

/**
 * [한글] 수식 스크립트를 낱말로 나눈다.
 *
 * Splits an HWP equation script into tokens. Blanks only separate tokens;
 * spacing in the output comes from ~ and `.
 */
public final class EqTokenizer {
    private static final String[] TRIPLES = {"<->", "<<<", ">>>"};
    private static final String[] PAIRS = {"<=", ">=", "!=", "==", "<<", ">>", "->", "<-", "+-", "-+"};

    private static boolean isLetter(char c) {
        return (c >= 'a' && c <= 'z') || (c >= 'A' && c <= 'Z');
    }

    private static boolean isHangul(char c) {
        return (c >= 0xAC00 && c <= 0xD7A3) || (c >= 0x3131 && c <= 0x318E);
    }

    private static boolean isDigit(char c) { return c >= '0' && c <= '9'; }

    public static ArrayList<EqToken> tokenize(String s) {
        ArrayList<EqToken> out = new ArrayList<>();
        int i = 0;
        int n = s.length();
        boolean gap = false; // white space before the next token
        while (i < n) {
            char c = s.charAt(i);
            EqToken t = new EqToken();
            if (c == ' ' || c == '\t' || c == '\r' || c == '\n') {
                i++;
                gap = true;
                continue;
            }
            t.spaceBefore = gap;
            gap = false;
            if (isLetter(c)) {
                int j = i;
                while (j < n && isLetter(s.charAt(j))) {
                    j++;
                }
                t.type = EqToken.WORD;
                t.text = Str.substr(s, i, j - i);
                i = j;
            } else if (isDigit(c) || (c == '.' && i + 1 < n && isDigit(s.charAt(i + 1)))) {
                int j = i;
                while (j < n && (isDigit(s.charAt(j)) || (s.charAt(j) == '.' && j + 1 < n
                        && isDigit(s.charAt(j + 1))))) {
                    j++;
                }
                t.type = EqToken.NUMBER;
                t.text = Str.substr(s, i, j - i);
                i = j;
            } else if (c == '"') {
                int j = i + 1;
                while (j < n && s.charAt(j) != '"') {
                    j++;
                }
                t.type = EqToken.QUOTED;
                t.text = Str.substr(s, i + 1, j - i - 1);
                i = j < n ? j + 1 : j;
            } else if (c == '{' || c == '}') {
                t.type = c == '{' ? EqToken.LBRACE : EqToken.RBRACE;
                i++;
            } else if (c == '^' || c == '_') {
                t.type = c == '^' ? EqToken.SUP : EqToken.SUB;
                i++;
            } else if (c == '~' || c == '`') {
                t.type = EqToken.SPACE;
                t.text = Str.repeat(c, 1);
                i++;
            } else if (c == '#') {
                t.type = EqToken.NEWLINE;
                i++;
            } else if (c == '&') {
                t.type = EqToken.ALIGN;
                i++;
            } else if (c == '\\') {
                // LaTeX-style \command: same as the bare word.
                i++;
                continue;
            } else {
                t.type = EqToken.SYMBOL;
                int len = 1;
                if (c >= 0xD800 && c <= 0xDBFF && i + 1 < n) {
                    len = 2; // surrogate pair
                }
                for (String p : PAIRS) {
                    if (i + 1 < n && s.charAt(i) == p.charAt(0) && s.charAt(i + 1) == p.charAt(1)) {
                        len = 2;
                    }
                }
                for (String p : TRIPLES) {
                    if (i + 2 < n && s.charAt(i) == p.charAt(0) && s.charAt(i + 1) == p.charAt(1)
                            && s.charAt(i + 2) == p.charAt(2)) {
                        len = 3;
                    }
                }
                // A run of Hangul is one word.
                while (isHangul(c) && i + len < n && isHangul(s.charAt(i + len))) {
                    len++;
                }
                t.text = Str.substr(s, i, len);
                i += len;
            }
            out.add(t);
        }
        EqToken end = new EqToken();
        out.add(end);
        return out;
    }

    private EqTokenizer() {}
}
