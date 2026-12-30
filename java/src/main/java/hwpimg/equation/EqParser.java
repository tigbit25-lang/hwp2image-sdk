// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.equation;

import hwpimg.util.Lists;
import hwpimg.util.Str;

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
            new Pair("-+", "\u2213"), new Pair("<->", "\u2194"), new Pair("<<<", "\u22D8"), new Pair(">>>", "\u22D9"),
            new Pair("'", "\u2032"), new Pair("*", "\u2217"), new Pair("\uE04D", "|")};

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
        int termStart = 0; // first item of the letters and digits written without a space ("10a^3")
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
                if (up.equals("LSUB") || up.equals("LSUP")) {
                    // x LSUB y: the script stands before x.
                    next();
                    EqNode base = null;
                    if (!items.isEmpty()) {
                        base = Lists.back(items);
                        items.remove(items.size() - 1);
                    }
                    EqNode arg = parseArgument(depth + 1);
                    EqNode s = EqNode.make(EqNode.SCRIPT);
                    Lists.assign(s.children, 3, () -> null);
                    s.children.set(0, EqNode.make(EqNode.ROW));
                    s.children.set(up.equals("LSUB") ? 1 : 2, arg != null ? arg : EqNode.make(EqNode.ROW));
                    EqNode both = EqNode.make(EqNode.ROW);
                    both.children.add(s);
                    if (base != null) {
                        both.children.add(base);
                    }
                    items.add(both);
                    continue;
                }
                if (up.equals("SCALE")) {
                    // The size applies to the rest of the group.
                    next();
                    double percent = 100;
                    if (peek().type == EqToken.NUMBER) {
                        percent = 0;
                        String chars = next().text;
                        for (int k = 0; k < chars.length(); k++) {
                            char c = chars.charAt(k);
                            if (c < '0' || c > '9') break;
                            percent = Math.min(1000.0, percent * 10 + (c - '0'));
                        }
                    }
                    EqNode n = EqNode.make(EqNode.SCALE);
                    n.amount = Math.max(10.0, percent) / 100.0;
                    if (depth < MAX_DEPTH) {
                        n.children.add(parseRow(cells, depth + 1));
                    } else {
                        n.children.add(EqNode.make(EqNode.ROW));
                    }
                    items.add(n);
                    continue;
                }
                if (up.equals("OVER") || up.equals("ATOP") || up.equals("CHOOSE")) {
                    next();
                    EqNode num = null;
                    if (termStart + 1 < items.size()) {
                        num = EqNode.make(EqNode.ROW);
                        num.children.addAll(items.subList(termStart, items.size()));
                        Lists.resize(items, termStart, () -> null);
                    } else if (!items.isEmpty()) {
                        num = Lists.back(items);
                        items.remove(items.size() - 1);
                    } else {
                        num = EqNode.make(EqNode.ROW);
                    }
                    EqNode den = parseTerm(depth + 1);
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
                    termStart = items.size() - 1;
                    continue;
                }
            }
            boolean glued = !t.spaceBefore && (t.type == EqToken.WORD || t.type == EqToken.NUMBER) && !items.isEmpty()
                    && isTerm(Lists.back(items));
            EqNode atom = parseAtom(depth + 1);
            if (atom == null) continue;
            items.add(atom);
            if (!glued || !isTerm(atom)) {
                termStart = items.size() - 1;
            }
        }
        style = saved;
        return row;
    }

    private void attachScript(ArrayList<EqNode> items, int slot, int depth) {
        next();
        EqNode target = items.isEmpty() ? null : Lists.back(items);
        if (target != null && target.type == EqNode.SCRIPT) {
            target = target.children.get(0);
        }
        boolean limit = target != null && (target.type == EqNode.BIGOP || (target.type == EqNode.FUNCTION
                && EqSymbols.upper(target.text).equals("LIM")));
        EqNode arg = limit ? parseLimit(depth + 1) : parseArgument(depth + 1);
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

    /** The argument of a limit typed without braces: "n=1", "N-&gt;inf" up to the next space. */
    // [한글] 큰 연산자와 lim 의 한계값. 중괄호 없이 쓰면 다음 빈칸까지가 한 항이다 (sum_n=1^N, lim_N->inf).
    private EqNode parseLimit(int depth) {
        boolean braces = peek().type == EqToken.LBRACE;
        EqNode first = parseArgument(depth);
        if (first == null || braces) return first;
        EqNode row = EqNode.make(EqNode.ROW);
        row.children.add(first);
        while (true) {
            EqToken t = peek();
            if (t.spaceBefore || (t.type != EqToken.SYMBOL && t.type != EqToken.NUMBER && t.type != EqToken.WORD)) {
                break;
            }
            if (t.type == EqToken.SYMBOL && (t.text.equals("(") || t.text.equals(")") || t.text.equals("[")
                    || t.text.equals("]"))) {
                break;
            }
            if (t.type == EqToken.WORD) {
                String up = EqSymbols.upper(t.text);
                if (up.equals("FROM") || up.equals("TO") || up.equals("SUB") || up.equals("SUP") || up.equals("OVER")
                        || up.equals("RIGHT")) {
                    break;
                }
            }
            EqNode a = parseAtom(depth);
            if (a != null) {
                row.children.add(a);
            }
        }
        return row.children.size() == 1 ? first : row;
    }

    // [한글] 빈칸 없이 이어 쓴 글자와 숫자의 항인지 (첨자가 붙은 것 포함).
    private static boolean isTerm(EqNode node) {
        if (node.type == EqNode.SCRIPT) {
            return node.children.get(0) != null && node.children.get(0).type == EqNode.TEXT;
        }
        return node.type == EqNode.TEXT;
    }

    /** A denominator: a group, or letters, digits and scripts up to the next space. */
    // [한글] 분모: 중괄호가 없으면 빈칸 없이 이어 쓴 글자, 숫자, 첨자까지 한 항이다 (1 over 2^k, b over 2a).
    private EqNode parseTerm(int depth) {
        EqNode first = parseArgument(depth);
        if (first == null || first.type != EqNode.TEXT) return first;
        EqNode row = EqNode.make(EqNode.ROW);
        row.children.add(first);
        while (!peek().spaceBefore) {
            int type = peek().type;
            if (type == EqToken.SUP || type == EqToken.SUB) {
                attachScript(row.children, type == EqToken.SUB ? 1 : 2, depth);
                continue;
            }
            if (type != EqToken.NUMBER && type != EqToken.WORD) break;
            int mark = pos;
            EqNode a = parseAtom(depth);
            if (a == null || !isTerm(a)) {
                pos = mark;
                break;
            }
            row.children.add(a);
        }
        return row.children.size() == 1 ? row.children.get(0) : row;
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
            EqNode n = EqNode.make(EqNode.COLOR);
            n.color = parseColor();
            EqNode body = parseArgument(depth + 1);
            n.children.add(body != null ? body : EqNode.make(EqNode.ROW));
            return n;
        }
        if (up.equals("BIGG")) {
            EqNode n = EqNode.make(EqNode.BIGG);
            EqNode body = parseArgument(depth + 1);
            n.children.add(body != null ? body : EqNode.make(EqNode.ROW));
            return n;
        }
        if (up.equals("REL") || up.equals("BUILDREL")) {
            EqNode n = EqNode.make(EqNode.RELATION);
            EqNode arrow = parseArgument(depth + 1);
            n.text = arrow != null ? arrow.text : "";
            n.cls = EqSymbols.REL;
            n.children.add(parseArgument(depth + 1));
            n.children.add(up.equals("REL") ? parseArgument(depth + 1) : null);
            return n;
        }
        if (up.equals("LADDER") || up.equals("SLADDER")) {
            EqNode n = parseMatrix(EqNode.MATRIX_PLAIN, depth);
            n.type = EqNode.LADDER;
            n.kind = up.equals("LADDER") ? 0 : 1;
            return n;
        }
        if (up.equals("LONGDIV")) {
            EqNode n = EqNode.make(EqNode.LONGDIV);
            for (int k = 0; k < 2; k++) {
                EqNode a = parseArgument(depth + 1);
                n.children.add(a != null ? a : EqNode.make(EqNode.ROW));
            }
            n.children.add(parseMatrix(EqNode.MATRIX_PLAIN, depth));
            return n;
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
        boolean symbol = EqSymbols.lookup(w, value, cls);
        int glued = symbol ? 0 : EqSymbols.gluedFunction(w);
        if (glued > 0) { // "logx" = log x
            EqNode n = EqNode.make(EqNode.ROW);
            n.children.add(EqNode.make(EqNode.FUNCTION));
            n.children.get(0).text = Str.substr(w, 0, glued);
            n.children.add(EqNode.make(EqNode.TEXT));
            n.children.get(1).text = w.substring(glued);
            n.children.get(1).style = style;
            return n;
        }
        if (symbol) {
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

    // [한글] 색 { R, G, B } 를 읽는다. 값이 없으면 -1 (수식 색).
    private int parseColor() {
        while (peek().type == EqToken.SPACE) {
            next();
        }
        if (peek().type != EqToken.LBRACE) return -1;
        next();
        int[] part = {0, 0, 0};
        int count = 0;
        while (peek().type != EqToken.RBRACE && peek().type != EqToken.END) {
            EqToken t = next();
            if (t.type != EqToken.NUMBER || count >= 3) continue;
            int v = 0;
            for (int k = 0; k < t.text.length(); k++) {
                char c = t.text.charAt(k);
                if (c < '0' || c > '9') break;
                v = Math.min(255, v * 10 + (c - '0'));
            }
            part[count++] = v;
        }
        if (peek().type == EqToken.RBRACE) {
            next();
        }
        return count == 3 ? (part[0] << 16) | (part[1] << 8) | part[2] : -1;
    }

    // [한글] 열 단위 행렬 { col {a # b} lcol {c # d} }: col 가운데, lcol 왼쪽, rcol 오른쪽 맞춤.
    private EqNode parseColumns(EqNode m, int depth) {
        ArrayList<EqNode> columns = new ArrayList<>();
        int rows = 0;
        while (peek().type != EqToken.RBRACE && peek().type != EqToken.END) {
            boolean center = atWord("COL");
            boolean left = atWord("LCOL");
            boolean right = atWord("RCOL");
            if (!center && !left && !right) {
                next(); // separators between the columns
                continue;
            }
            next();
            m.aligns.add(left ? 1 : right ? 2 : 0);
            columns.add(depth < MAX_DEPTH ? parseMatrix(EqNode.MATRIX_PLAIN, depth + 1) : EqNode.make(EqNode.MATRIX));
            rows = Math.max(rows, Lists.back(columns).children.size());
        }
        if (peek().type == EqToken.RBRACE) {
            next();
        }
        for (int i = 0; i < rows; i++) {
            EqNode row = EqNode.make(EqNode.ROW);
            for (EqNode c : columns) {
                boolean there = i < c.children.size() && !c.children.get(i).children.isEmpty();
                row.children.add(there ? c.children.get(i).children.get(0) : EqNode.make(EqNode.ROW));
            }
            m.children.add(row);
        }
        return m;
    }

    // [한글] 행렬 { a & b # c & d }: & 는 칸, # 는 줄을 나눈다.
    private EqNode parseMatrix(int kind, int depth) {
        EqNode m = EqNode.make(EqNode.MATRIX);
        m.kind = kind;
        while (peek().type == EqToken.SPACE) {
            next();
        }
        if (peek().type != EqToken.LBRACE) return m;
        next();
        if (atWord("COL") || atWord("LCOL") || atWord("RCOL")) return parseColumns(m, depth);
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
