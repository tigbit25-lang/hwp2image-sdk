// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.equation;

import hwpimg.util.Lists;

import java.util.ArrayList;

/**
 * [한글] 한글 수식 스크립트를 구문 트리로 읽는다.
 *
 * Builds an EqNode tree from the tokens of an HWP equation script
 * (Hancom equation editor syntax: over, sqrt, root of, ^, _, left/right,
 * matrix, cases, pile, eqalign, sum/int with from/to, decorations, rm/it/bold).
 */
public final class EqParser {
    private static final int MAX_DEPTH = 64;
    private static final NameKind[] MATRICES = {new NameKind("MATRIX", EqNode.MATRIX_PLAIN),
            new NameKind("PMATRIX", EqNode.MATRIX_PAREN), new NameKind("BMATRIX", EqNode.MATRIX_BRACKET),
            new NameKind("DMATRIX", EqNode.MATRIX_BAR), new NameKind("CASES", EqNode.CASES),
            new NameKind("PILE", EqNode.PILE_CENTER), new NameKind("CPILE", EqNode.PILE_CENTER),
            new NameKind("LPILE", EqNode.PILE_LEFT), new NameKind("RPILE", EqNode.PILE_RIGHT),
            new NameKind("EQALIGN", EqNode.EQALIGN)};
    private static final NameKind[] DECORATIONS = {new NameKind("BAR", EqNode.DECO_BAR),
            new NameKind("OVERLINE", EqNode.DECO_BAR), new NameKind("HAT", EqNode.DECO_HAT),
            new NameKind("WIDEHAT", EqNode.DECO_HAT), new NameKind("VEC", EqNode.DECO_VEC),
            new NameKind("DOT", EqNode.DECO_DOT), new NameKind("DDOT", EqNode.DECO_DDOT),
            new NameKind("TILDE", EqNode.DECO_TILDE), new NameKind("WIDETILDE", EqNode.DECO_TILDE),
            new NameKind("UNDER", EqNode.DECO_UNDERLINE), new NameKind("UNDERLINE", EqNode.DECO_UNDERLINE),
            new NameKind("CHECK", EqNode.DECO_CHECK), new NameKind("ACUTE", EqNode.DECO_ACUTE),
            new NameKind("GRAVE", EqNode.DECO_GRAVE), new NameKind("ARCH", EqNode.DECO_ARCH),
            new NameKind("DYAD", EqNode.DECO_DYAD), new NameKind("BOX", EqNode.DECO_BOX),
            new NameKind("NOT", EqNode.DECO_STRIKE)};
    private static final Pair[] SYMBOL_MAP = {new Pair("-", "\u2212"), new Pair("<=", "\u2264"),
            new Pair(">=", "\u2265"), new Pair("!=", "\u2260"), new Pair("==", "\u2261"), new Pair("<<", "\u226A"),
            new Pair(">>", "\u226B"), new Pair("->", "\u2192"), new Pair("<-", "\u2190"), new Pair("+-", "\u00B1"),
            new Pair("-+", "\u2213"), new Pair("'", "\u2032"), new Pair("*", "\u2217"), new Pair("\uE04D", "|")};

    private static final Pair[] NAMES = {new Pair("LBRACE", "{"), new Pair("RBRACE", "}"),
            new Pair("LANGLE", "\u3008"), new Pair("RANGLE", "\u3009"), new Pair("LCEIL", "\u2308"),
            new Pair("RCEIL", "\u2309"), new Pair("LFLOOR", "\u230A"), new Pair("RFLOOR", "\u230B"),
            new Pair("LVERT", "|"), new Pair("RVERT", "|"), new Pair("LLVERT", "\u2016"),
            new Pair("RRVERT", "\u2016")};

    private ArrayList<EqToken> tokens;
    private int pos = 0;
    private int style = EqNode.STYLE_ITALIC;

    private static class NameKind {
        public String name = null;
        public int kind;

        public NameKind() {}

        public NameKind(String name, int kind) {
            this.name = name;
            this.kind = kind;
        }
    }

    private static class Pair {
        public String from = null;
        public String to = null;

        public Pair() {}

        public Pair(String from, String to) {
            this.from = from;
            this.to = to;
        }
    }

    private EqParser(ArrayList<EqToken> tokens) { this.tokens = tokens; }
    private EqToken peek() { return tokens.get(pos); }

    // namespace
    public static EqNode parse(String script) {
        EqParser p = new EqParser(EqTokenizer.tokenize(script));
        // The top level may hold several lines (#) and alignment marks (&).
        ArrayList<EqNode> rows = new ArrayList<>();
        EqNode row = EqNode.make(EqNode.ROW);
        boolean aligned = false;
        while (true) {
            EqNode cell = p.parseRow(true, 0);
            row.children.add(cell);
            EqToken t = p.peek();
            if (t.type == EqToken.ALIGN) {
                aligned = true;
                p.next();
            } else if (t.type == EqToken.NEWLINE) {
                p.next();
                rows.add(row);
                row = EqNode.make(EqNode.ROW);
            } else if (t.type == EqToken.END) {
                break;
            } else {
                p.next(); // stray } or RIGHT
                row.children.add(EqNode.make(EqNode.ROW));
            }
        }
        rows.add(row);
        if (rows.size() == 1 && rows.get(0).children.size() == 1) {
            EqNode only = rows.get(0).children.get(0);
            if (only.type == EqNode.ROW && only.children.size() == 1 && only.children.get(0) != null) {
                return only.children.get(0);
            }
            return only;
        }
        if (rows.size() == 1 && !aligned) {
            EqNode all = EqNode.make(EqNode.ROW);
            all.children = new ArrayList<>(rows.get(0).children);
            return all;
        }
        EqNode m = EqNode.make(EqNode.MATRIX);
        m.kind = aligned ? EqNode.EQALIGN : EqNode.PILE_LEFT;
        m.children = rows;
        return m;
    }

    private EqToken next() {
        EqToken t = tokens.get(pos).copy();
        if (pos + 1 < tokens.size()) {
            pos++;
        }
        return t;
    }

    private boolean atWord(String upperName) {
        EqToken t = peek();
        return t.type == EqToken.WORD && EqSymbols.upper(t.text).equals(upperName);
    }

    /** Parses items until `}`, the end, or (when `cells`) `#`/`&`; RIGHT always stops. */
    private EqNode parseRow(boolean cells, int depth) {
        EqNode row = EqNode.make(EqNode.ROW);
        int saved = style;
        ArrayList<EqNode> items = row.children;
        while (true) {
            EqToken t = peek();
            if (t.type == EqToken.END || t.type == EqToken.RBRACE) break;
            if (t.type == EqToken.NEWLINE || t.type == EqToken.ALIGN) {
                if (cells) break;
                next();
                continue;
            }
            if (t.type == EqToken.SUP || t.type == EqToken.SUB) {
                attachScript(items, t.type == EqToken.SUB ? 1 : 2, depth);
                continue;
            }
            if (t.type == EqToken.WORD) {
                String up = EqSymbols.upper(t.text);
                if (up.equals("RIGHT")) break;
                if (up.equals("SUB") || up.equals("FROM")) {
                    attachScript(items, 1, depth);
                    continue;
                }
                if (up.equals("SUP") || up.equals("TO")) {
                    attachScript(items, 2, depth);
                    continue;
                }
                if (up.equals("OVER") || up.equals("ATOP") || up.equals("CHOOSE")) {
                    next();
                    EqNode num = null;
                    if (!items.isEmpty()) {
                        num = Lists.back(items);
                        items.remove(items.size() - 1);
                    } else {
                        num = EqNode.make(EqNode.ROW);
                    }
                    EqNode den = parseArgument(depth + 1);
                    if (den == null) {
                        den = EqNode.make(EqNode.ROW);
                    }
                    EqNode f = EqNode.make(EqNode.FRACTION);
                    f.kind = up.equals("OVER") ? 0 : 1;
                    f.children.add(num);
                    f.children.add(den);
                    if (up.equals("CHOOSE")) {
                        EqNode fence = EqNode.make(EqNode.FENCE);
                        fence.left = "(";
                        fence.right = ")";
                        fence.children.add(f);
                        items.add(fence);
                    } else {
                        items.add(f);
                    }
                    continue;
                }
            }
            EqNode atom = parseAtom(depth + 1);
            if (atom != null) {
                items.add(atom);
            }
        }
        style = saved;
        return row;
    }

    private void attachScript(ArrayList<EqNode> items, int slot, int depth) {
        next();
        EqNode arg = parseArgument(depth + 1);
        if (arg == null) {
            arg = EqNode.make(EqNode.ROW);
        }
        if (items.isEmpty()) {
            items.add(EqNode.make(EqNode.ROW));
        }
        EqNode base = Lists.back(items);
        if (base.type != EqNode.SCRIPT || base.children.get(slot) != null) {
            EqNode s = EqNode.make(EqNode.SCRIPT);
            s.children.add(base);
            s.children.add(null);
            s.children.add(null);
            items.set(items.size() - 1, s);
            base = s;
        }
        base.children.set(slot, arg);
    }

    /** An argument: an atom, skipping style switches. */
    private EqNode parseArgument(int depth) {
        while (true) {
            EqToken t = peek();
            if (t.type == EqToken.END || t.type == EqToken.RBRACE || t.type == EqToken.NEWLINE
                    || t.type == EqToken.ALIGN) {
                return null;
            }
            if (t.type == EqToken.WORD && EqSymbols.upper(t.text).equals("RIGHT")) return null;
            EqNode a = parseAtom(depth);
            if (a != null) return a;
        }
    }

    /** One atom (no scripts); null for tokens that only change state. */
    private EqNode parseAtom(int depth) {
        EqToken t = next();
        if (depth > MAX_DEPTH) return null;
        switch (t.type) {
            case EqToken.LBRACE:
                {
                    EqNode row = parseRow(false, depth + 1);
                    if (peek().type == EqToken.RBRACE) {
                        next();
                    }
                    return row;
                }
            case EqToken.NUMBER:
                {
                    EqNode n = EqNode.make(EqNode.TEXT);
                    n.text = t.text;
                    n.style = style == EqNode.STYLE_BOLD ? EqNode.STYLE_BOLD : EqNode.STYLE_ROMAN;
                    return n;
                }
            case EqToken.QUOTED:
                {
                    EqNode n = EqNode.make(EqNode.TEXT);
                    n.text = t.text;
                    n.style = EqNode.STYLE_ROMAN;
                    return n;
                }
            case EqToken.SPACE:
                {
                    EqNode n = EqNode.make(EqNode.SPACE);
                    n.amount = t.text.equals("~") ? 0.5 : 0.125;
                    return n;
                }
            case EqToken.SYMBOL:
                {
                    String text = t.text;
                    for (Pair p : SYMBOL_MAP) {
                        if (text.equals(p.from)) {
                            text = p.to;
                            break;
                        }
                    }
                    char c = (char) (text.isEmpty() ? 0 : text.charAt(0));
                    boolean letterLike = c >= 0x80 && !(c >= 0x2000 && c <= 0x2BFF) && c != 0x00B1 && c != 0x00D7
                            && c != 0x00F7;
                    if (letterLike) {
                        // Hangul, CJK and other text typed directly.
                        EqNode n = EqNode.make(EqNode.TEXT);
                        n.text = text;
                        n.style = c >= 0x0370 && c <= 0x03FF ? style : EqNode.STYLE_ROMAN;
                        return n;
                    }
                    EqNode n = EqNode.make(EqNode.SYMBOL);
                    n.text = text;
                    n.cls = EqSymbols.classOf(t.text.equals("-") ? "-" : text);
                    return n;
                }
            case EqToken.WORD:
                return parseWord(t.text, depth);
            default:
                return null;
        }
    }

    private EqNode parseWord(String w, int depth) {
        String up = EqSymbols.upper(w);
        if (up.equals("RM")) {
            style = EqNode.STYLE_ROMAN;
            return null;
        }
        if (up.equals("IT")) {
            style = EqNode.STYLE_ITALIC;
            return null;
        }
        if (up.equals("BOLD") || up.equals("BF")) {
            style = EqNode.STYLE_BOLD;
            return null;
        }
        if (up.equals("SQRT")) {
            EqNode n = EqNode.make(EqNode.ROOT);
            EqNode body = parseArgument(depth + 1);
            EqNode index = null;
            if (atWord("OF")) { // sqrt n of x = root n of x
                next();
                index = body;
                body = parseArgument(depth + 1);
            }
            n.children.add(body != null ? body : EqNode.make(EqNode.ROW));
            if (index != null) {
                n.children.add(index);
            }
            return n;
        }
        if (up.equals("ROOT")) {
            EqNode n = EqNode.make(EqNode.ROOT);
            EqNode index = parseArgument(depth + 1);
            if (atWord("OF")) {
                next();
            }
            EqNode body = parseArgument(depth + 1);
            n.children.add(body != null ? body : EqNode.make(EqNode.ROW));
            n.children.add(index != null ? index : EqNode.make(EqNode.ROW));
            return n;
        }
        if (up.equals("LEFT")) {
            EqNode n = EqNode.make(EqNode.FENCE);
            n.left = parseDelimiter();
            n.children.add(parseRow(false, depth + 1));
            if (atWord("RIGHT")) {
                next();
                n.right = parseDelimiter();
            }
            return n;
        }
        for (NameKind m : MATRICES) {
            if (up.equals(m.name)) return parseMatrix(m.kind, depth);
        }
        for (NameKind d : DECORATIONS) {
            if (up.equals(d.name)) {
                EqNode n = EqNode.make(EqNode.DECORATION);
                n.kind = d.kind;
                EqNode body = parseArgument(depth + 1);
                n.children.add(body != null ? body : EqNode.make(EqNode.ROW));
                return n;
            }
        }
        if (up.equals("BINOM")) {
            EqNode a = parseArgument(depth + 1);
            EqNode b = parseArgument(depth + 1);
            EqNode f = EqNode.make(EqNode.FRACTION);
            f.kind = 1;
            f.children.add(a != null ? a : EqNode.make(EqNode.ROW));
            f.children.add(b != null ? b : EqNode.make(EqNode.ROW));
            EqNode fence = EqNode.make(EqNode.FENCE);
            fence.left = "(";
            fence.right = ")";
            fence.children.add(f);
            return fence;
        }
        if (up.equals("COLOR")) {
            parseArgument(depth + 1); // colour values are not used
            return null;
        }
        if (up.equals("QUAD") || up.equals("QQUAD")) {
            EqNode n = EqNode.make(EqNode.SPACE);
            n.amount = up.equals("QUAD") ? 1.0 : 2.0;
            return n;
        }
        if (up.equals("LIM")) {
            EqNode n = EqNode.make(EqNode.FUNCTION);
            n.text = w.equals("Lim") ? "Lim" : "lim";
            return n;
        }
        StringBuilder value = new StringBuilder();
        boolean[] side = {false};
        if (EqSymbols.bigOperator(w, value, side)) {
            EqNode n = EqNode.make(EqNode.BIGOP);
            n.text = value.toString();
            n.sideLimits = side[0];
            return n;
        }
        if (EqSymbols.isFunction(w)) {
            EqNode n = EqNode.make(EqNode.FUNCTION);
            n.text = w;
            return n;
        }
        int[] cls = {0};
        if (EqSymbols.lookup(w, value, cls)) {
            EqNode n = EqNode.make(EqNode.SYMBOL);
            n.text = value.toString();
            n.cls = cls[0];
            // Greek letters are letters: they follow the current style.
            if (value.length() == 1 && value.charAt(0) >= 0x0370 && value.charAt(0) <= 0x03FF) {
                n.type = EqNode.TEXT;
                n.style = style;
            }
            return n;
        }
        EqNode n = EqNode.make(EqNode.TEXT);
        n.text = w;
        n.style = style;
        return n;
    }

    private String parseDelimiter() {
        while (peek().type == EqToken.SPACE) {
            next();
        }
        EqToken t = peek();
        if (t.type == EqToken.LBRACE) {
            next();
            return "{";
        }
        if (t.type == EqToken.RBRACE) {
            next();
            return "}";
        }
        if (t.type == EqToken.SYMBOL) {
            String s = t.text;
            if (s.equals("(") || s.equals(")") || s.equals("[") || s.equals("]") || s.equals("<") || s.equals(">")
                    || s.equals(".") || s.equals("/") || s.equals("\u2016") || s.equals("\u3008")
                    || s.equals("\u3009")) {
                next();
                return s;
            }
            if (s.equals("|")) {
                next();
                if (peek().type == EqToken.SYMBOL && peek().text.equals("|")) {
                    next();
                    return "\u2016";
                }
                return "|";
            }
            return "";
        }
        if (t.type == EqToken.WORD) {
            String up = EqSymbols.upper(t.text);
            for (Pair p : NAMES) {
                if (up.equals(p.from)) {
                    next();
                    return p.to;
                }
            }
            if (t.text.equals("VERT")) {
                next();
                return "\u2016";
            }
            if (up.equals("VERT")) {
                next();
                return "|";
            }
        }
        return "";
    }

    private EqNode parseMatrix(int kind, int depth) {
        EqNode m = EqNode.make(EqNode.MATRIX);
        m.kind = kind;
        while (peek().type == EqToken.SPACE) {
            next();
        }
        if (peek().type != EqToken.LBRACE) return m;
        next();
        EqNode row = EqNode.make(EqNode.ROW);
        while (true) {
            EqNode cell = parseRow(true, depth + 1);
            // In cases, && only adds room between value and condition.
            if (!(kind == EqNode.CASES && cell.children.isEmpty() && !row.children.isEmpty())) {
                row.children.add(cell);
            }
            int type = peek().type;
            if (type == EqToken.ALIGN) {
                next();
            } else if (type == EqToken.NEWLINE) {
                next();
                m.children.add(row);
                row = EqNode.make(EqNode.ROW);
            } else if (type == EqToken.WORD) {
                next(); // stray RIGHT
            } else {
                if (type == EqToken.RBRACE) {
                    next();
                }
                break;
            }
        }
        m.children.add(row);
        return m;
    }
}
