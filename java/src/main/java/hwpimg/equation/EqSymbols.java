// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

package hwpimg.equation;

import hwpimg.util.Str;

/**
 * [한글] 수식 기호 이름과 유니코드 글자 대응표.
 *
 * Names of the HWP equation language: symbols (Greek letters, operators,
 * arrows), big operators and function names.
 */
public final class EqSymbols {
    // Spacing classes.
    public static final int ORD = 0;
    public static final int BIN = 1;
    public static final int REL = 2;
    public static final int OPEN = 3;
    public static final int CLOSE = 4;
    public static final int PUNCT = 5;
    private static final Entry[] GREEK_LOWER = {new Entry("alpha", "\u03B1", ORD), new Entry("beta", "\u03B2", ORD),
            new Entry("gamma", "\u03B3", ORD), new Entry("delta", "\u03B4", ORD), new Entry("epsilon", "\u03B5", ORD),
            new Entry("varepsilon", "\u03B5", ORD), new Entry("zeta", "\u03B6", ORD), new Entry("eta", "\u03B7", ORD),
            new Entry("theta", "\u03B8", ORD), new Entry("vartheta", "\u03D1", ORD), new Entry("iota", "\u03B9", ORD),
            new Entry("kappa", "\u03BA", ORD), new Entry("lambda", "\u03BB", ORD), new Entry("mu", "\u03BC", ORD),
            new Entry("nu", "\u03BD", ORD), new Entry("xi", "\u03BE", ORD), new Entry("omicron", "\u03BF", ORD),
            new Entry("pi", "\u03C0", ORD), new Entry("varpi", "\u03D6", ORD), new Entry("rho", "\u03C1", ORD),
            new Entry("varrho", "\u03F1", ORD), new Entry("sigma", "\u03C3", ORD), new Entry("varsigma", "\u03C2",
            ORD), new Entry("tau", "\u03C4", ORD), new Entry("upsilon", "\u03C5", ORD),
            new Entry("phi", "\u03C6", ORD), new Entry("varupsilon", "\u03D2", ORD), new Entry("varphi", "\u03D5",
            ORD), new Entry("chi", "\u03C7", ORD), new Entry("psi", "\u03C8", ORD), new Entry("omega", "\u03C9",
            ORD)};

    // [한글] 그리스 대문자 (Alpha/ALPHA → Α ...).
    private static final Entry[] GREEK_UPPER = {new Entry("Alpha", "\u0391", ORD), new Entry("Beta", "\u0392", ORD),
            new Entry("Gamma", "\u0393", ORD), new Entry("Delta", "\u0394", ORD), new Entry("Epsilon", "\u0395", ORD),
            new Entry("Zeta", "\u0396", ORD), new Entry("Eta", "\u0397", ORD), new Entry("Theta", "\u0398", ORD),
            new Entry("Iota", "\u0399", ORD), new Entry("Kappa", "\u039A", ORD), new Entry("Lambda", "\u039B", ORD),
            new Entry("Mu", "\u039C", ORD), new Entry("Nu", "\u039D", ORD), new Entry("Xi", "\u039E", ORD),
            new Entry("Omicron", "\u039F", ORD), new Entry("Pi", "\u03A0", ORD), new Entry("Rho", "\u03A1", ORD),
            new Entry("Sigma", "\u03A3", ORD), new Entry("Tau", "\u03A4", ORD), new Entry("Upsilon", "\u03A5", ORD),
            new Entry("Phi", "\u03A6", ORD), new Entry("Chi", "\u03A7", ORD), new Entry("Psi", "\u03A8", ORD),
            new Entry("Omega", "\u03A9", ORD)};

    // Matched case-insensitively (stored upper case).
    private static final Entry[] NAMED = {new Entry("INF", "\u221E", ORD), new Entry("INFTY", "\u221E", ORD),
            new Entry("ALEPH", "\u2135", ORD), new Entry("HBAR", "\u210F", ORD), new Entry("ELL", "\u2113", ORD),
            new Entry("LITER", "\u2113", ORD), new Entry("WP", "\u2118", ORD), new Entry("IMAG", "\u2111", ORD),
            new Entry("ANGSTROM", "\u00C5", ORD), new Entry("OHM", "\u2126", ORD), new Entry("IMATH", "\u0131", ORD),
            new Entry("JMATH", "\u0237", ORD), new Entry("MHO", "\u2127", ORD), new Entry("CDOTS", "\u22EF", ORD),
            new Entry("LDOTS", "\u2026", ORD), new Entry("VDOTS", "\u22EE", ORD), new Entry("DDOTS", "\u22F1", ORD),
            new Entry("DOTS", "\u2026", ORD), new Entry("TRIANGLE", "\u25B3", ORD), new Entry("TRIANGLED", "\u25BD",
            ORD), new Entry("ANGLE", "\u2220", ORD), new Entry("MSANGLE", "\u2221", ORD),
            new Entry("SANGLE", "\u2222", ORD), new Entry("RTANGLE", "\u22BE", ORD), new Entry("BOT", "\u22A5", REL),
            new Entry("TOP", "\u22A4", ORD), new Entry("LAPLACE", "\u2112", ORD), new Entry("CENTIGRADE", "\u2103",
            ORD), new Entry("FAHRENHEIT", "\u2109", ORD), new Entry("DEG", "\u00B0", ORD),
            new Entry("PRIME", "\u2032", ORD), new Entry("LSLANT", "/", ORD), new Entry("RSLANT", "\\", ORD),
            new Entry("ATT", "\u203B", ORD), new Entry("HUND", "\u2030", ORD), new Entry("THOU", "\u2031", ORD),
            new Entry("WELL", "#", ORD), new Entry("BASE", "\u2302", ORD), new Entry("BENZENE", "\u232C", ORD),
            new Entry("NABLA", "\u2207", ORD), new Entry("TIMES", "\u00D7", BIN), new Entry("DIV", "\u00F7", BIN),
            new Entry("DIVIDE", "\u00F7", BIN), new Entry("PLUSMINUS", "\u00B1", BIN), new Entry("PM", "\u00B1", BIN),
            new Entry("MINUSPLUS", "\u2213", BIN), new Entry("MP", "\u2213", BIN), new Entry("CDOT", "\u00B7", BIN),
            new Entry("CIRC", "\u2218", BIN), new Entry("BULLET", "\u2022", BIN), new Entry("AST", "\u2217", BIN),
            new Entry("STAR", "\u2605", ORD), new Entry("OPLUS", "\u2295", BIN), new Entry("OTIMES", "\u2297", BIN),
            new Entry("ODOT", "\u2299", BIN), new Entry("OMINUS", "\u2296", BIN), new Entry("OSLASH", "\u2298", BIN),
            new Entry("SQCAP", "\u2293", BIN), new Entry("SQCUP", "\u2294", BIN), new Entry("UPLUS", "\u228E", BIN),
            new Entry("DSUM", "\u2214", BIN), new Entry("NEQ", "\u2260", REL), new Entry("NE", "\u2260", REL),
            new Entry("LE", "\u2264", REL), new Entry("LEQ", "\u2264", REL), new Entry("GE", "\u2265", REL),
            new Entry("GEQ", "\u2265", REL), new Entry("LL", "\u226A", REL), new Entry("GG", "\u226B", REL),
            new Entry("LLL", "\u22D8", REL), new Entry("GGG", "\u22D9", REL), new Entry("APPROX", "\u2248", REL),
            new Entry("SIM", "\u223C", REL), new Entry("SIMEQ", "\u2243", REL), new Entry("CONG", "\u2245", REL),
            new Entry("EQUIV", "\u2261", REL), new Entry("ASYMP", "\u224D", REL), new Entry("DOTEQ", "\u2250", REL),
            new Entry("IMAGE", "\u2252", REL), new Entry("REIMAGE", "\u2253", REL), new Entry("PROPTO", "\u221D",
            REL), new Entry("CUP", "\u222A", BIN), new Entry("SMALLUNION", "\u222A", BIN),
            new Entry("CAP", "\u2229", BIN), new Entry("SMALLINTER", "\u2229", BIN), new Entry("SUBSET", "\u2282",
            REL), new Entry("SUPERSET", "\u2283", REL), new Entry("SUPSET", "\u2283", REL),
            new Entry("SUBSETEQ", "\u2286", REL), new Entry("SUPSETEQ", "\u2287", REL),
            new Entry("SQSUBSET", "\u228F", REL), new Entry("SQSUPSET", "\u2290", REL),
            new Entry("SQSUBSETEQ", "\u2291", REL), new Entry("SQSUPSETEQ", "\u2292", REL),
            new Entry("IN", "\u2208", REL), new Entry("NOTIN", "\u2209", REL), new Entry("OWNS", "\u220B", REL),
            new Entry("NI", "\u220B", REL), new Entry("PREC", "\u227A", REL), new Entry("SUCC", "\u227B", REL),
            new Entry("FORALL", "\u2200", ORD), new Entry("EXIST", "\u2203", ORD), new Entry("EXISTS", "\u2203", ORD),
            new Entry("LNOT", "\u00AC", ORD), new Entry("NEG", "\u00AC", ORD), new Entry("WEDGE", "\u2227", BIN),
            new Entry("LAND", "\u2227", BIN), new Entry("VEE", "\u2228", BIN), new Entry("LOR", "\u2228", BIN),
            new Entry("XOR", "\u22BB", BIN), new Entry("PARTIAL", "\u2202", ORD), new Entry("EMPTYSET", "\u2205",
            ORD), new Entry("THEREFORE", "\u2234", REL), new Entry("BECAUSE", "\u2235", REL),
            new Entry("IDENTICAL", "\u2237", REL), new Entry("VDASH", "\u22A2", REL), new Entry("HLEFT", "\u22A3",
            REL), new Entry("MODELS", "\u22A8", REL), new Entry("DAGGER", "\u2020", ORD),
            new Entry("DDAGGER", "\u2021", ORD), new Entry("BIGCIRC", "\u25CB", ORD), new Entry("DIAMOND", "\u22C4",
            BIN), new Entry("ISO", "\u224E", REL), new Entry("PERP", "\u22A5", REL), new Entry("PARALLEL", "\u2225",
            REL), new Entry("LARROW", "\u2190", REL), new Entry("RARROW", "\u2192", REL),
            new Entry("UPARROW", "\u2191", REL), new Entry("DOWNARROW", "\u2193", REL), new Entry("LRARROW", "\u2194",
            REL), new Entry("UDARROW", "\u2195", REL), new Entry("NWARROW", "\u2196", REL),
            new Entry("NEARROW", "\u2197", REL), new Entry("SWARROW", "\u2199", REL), new Entry("SEARROW", "\u2198",
            REL), new Entry("MAPSTO", "\u21A6", REL), new Entry("HOOKLEFT", "\u21A9", REL),
            new Entry("HOOKRIGHT", "\u21AA", REL), new Entry("GETS", "\u2190", REL), new Entry("LEFTARROW", "\u2190",
            REL), new Entry("RIGHTARROW", "\u2192", REL), new Entry("IMPLIES", "\u21D2", REL),
            new Entry("IFF", "\u21D4", REL), new Entry("VERT", "|", ORD), new Entry("LBRACE", "{", OPEN),
            new Entry("RBRACE", "}", CLOSE), new Entry("LCEIL", "\u2308", OPEN), new Entry("RCEIL", "\u2309", CLOSE),
            new Entry("LFLOOR", "\u230A", OPEN), new Entry("RFLOOR", "\u230B", CLOSE), new Entry("LANGLE", "\u3008",
            OPEN), new Entry("RANGLE", "\u3009", CLOSE)};

    // Upper-case spellings with their own meaning (double arrows).
    private static final Entry[] UPPER_ONLY = {new Entry("LARROW", "\u21D0", REL), new Entry("RARROW", "\u21D2", REL),
            new Entry("UPARROW", "\u21D1", REL), new Entry("DOWNARROW", "\u21D3", REL), new Entry("LRARROW", "\u21D4",
            REL), new Entry("UDARROW", "\u21D5", REL), new Entry("VERT", "\u2016", REL)};
    private static final BigEntry[] BIG = {new BigEntry("SUM", "\u2211", false), new BigEntry("SMALLSUM", "\u2211",
            false), new BigEntry("PROD", "\u220F", false), new BigEntry("SMALLPROD", "\u220F", false),
            new BigEntry("COPROD", "\u2210", false), new BigEntry("AMALG", "\u2210", false),
            new BigEntry("UNION", "\u22C3", false), new BigEntry("INTER", "\u22C2", false),
            new BigEntry("BIGCUP", "\u22C3", false), new BigEntry("BIGCAP", "\u22C2", false),
            new BigEntry("BIGSQCUP", "\u2A06", false), new BigEntry("BIGSQCAP", "\u2A05", false),
            new BigEntry("BIGUPLUS", "\u2A04", false), new BigEntry("BIGWEDGE", "\u22C0", false),
            new BigEntry("BIGVEE", "\u22C1", false), new BigEntry("BIGOPLUS", "\u2A01", false),
            new BigEntry("BIGOTIMES", "\u2A02", false), new BigEntry("BIGODOT", "\u2A00", false),
            new BigEntry("INT", "\u222B", true), new BigEntry("INTEGRAL", "\u222B", true),
            new BigEntry("SMALLINT", "\u222B", true), new BigEntry("DINT", "\u222C", true),
            new BigEntry("IINT", "\u222C", true), new BigEntry("TINT", "\u222D", true),
            new BigEntry("IIINT", "\u222D", true), new BigEntry("OINT", "\u222E", true),
            new BigEntry("SMALLOINT", "\u222E", true), new BigEntry("ODINT", "\u222F", true),
            new BigEntry("OTINT", "\u2230", true)};
    private static final String[] FUNCTIONS = {"sin", "cos", "tan", "cot", "sec", "csc", "cosec", "arcsin", "arccos",
            "arctan", "sinh", "cosh", "tanh", "coth", "log", "ln", "lg", "exp", "det", "dim", "ker", "hom", "arg",
            "gcd", "lcm", "max", "min", "mod", "lim", "Lim", "Pr", "Exp", "Max", "Min", "Det", "arc", "asin", "acos",
            "atan", "if", "for", "and", "deg"};

    // [한글] "logx", "sinx" 처럼 변수를 붙여 써도 함수로 알아보는 이름 (긴 이름 먼저).
    private static final String[] GLUED_FUNCTIONS = {"arcsin", "arccos", "arctan", "cosec", "sinh", "cosh", "tanh",
            "coth", "sin", "cos", "tan", "cot", "sec", "csc", "log", "ln", "exp"};

    private static final String[] BINS = {"+", "-", "\u2212", "\u00B1", "\u2213", "\u00D7", "\u00F7", "*", "+-",
            "-+"};
    private static final String[] RELS = {"=", "<", ">", "<=", ">=", "!=", "==", "<<", ">>", "->", "<-", "<->", "<<<",
            ">>>", "\u2264", "\u2265", "\u2260", "\u2248", "\u2261", "\u2192", "\u2190", "\u21D2", "\u21D4", "\u2194",
            "\u226A", "\u226B", "\u22D8", "\u22D9", "\u2208", "\u2282", "\u2283", ":"};

    private static class Entry {
        public String name = null;
        public String value = null;
        public int cls;

        public Entry() {}

        public Entry(String name, String value, int cls) {
            this.name = name;
            this.value = value;
            this.cls = cls;
        }
    }

    private static class BigEntry {
        public String name = null;
        public String value = null;
        public boolean side;

        public BigEntry() {}

        public BigEntry(String name, String value, boolean side) {
            this.name = name;
            this.value = value;
            this.side = side;
        }
    }

    /**
     * [한글] ASCII 영문을 대문자로 (명령어 비교용). 한글은 over, OVER, Over 만 명령으로 읽고 oVer 처럼 섞어 쓴 낱말은 글자로
     * 찍으므로 그런 낱말은 바꾸지 않고 돌려준다.
     *
     * Commands are read in lower case, upper case or with a capital first letter only; other spellings are
     * plain letters and come back unchanged, matching no command.
     */
    public static String upper(String s) {
        boolean low = false;
        boolean capital = false; // after the first letter
        for (int i = 0; i < s.length(); i++) {
            if (s.charAt(i) >= 'a' && s.charAt(i) <= 'z') low = true;
            if (i > 0 && s.charAt(i) >= 'A' && s.charAt(i) <= 'Z') capital = true;
        }
        if (low && capital) return s;
        StringBuilder r = new StringBuilder(s);
        for (int k = 0; k < r.length(); k++) {
            if (r.charAt(k) >= 'a' && r.charAt(k) <= 'z') {
                r.setCharAt(k, (char) (r.charAt(k) - 'a' + 'A'));
            }
        }
        return r.toString();
    }

    /**
     * Symbol for a name (Hancom spelling rules: Greek letters by case, other names
     * case-insensitive). Returns false when the name is not a symbol.
     */
    public static boolean lookup(String name, StringBuilder value, int[] cls) {
        for (Entry e : GREEK_LOWER) {
            if (name.equals(e.name)) {
                Str.set(value, e.value);
                cls[0] = e.cls;
                return true;
            }
        }
        String up = upper(name);
        for (Entry e : GREEK_UPPER) {
            // "Sigma" and "SIGMA" are capital sigma.
            if (name.equals(e.name) || (name.equals(up) && up.equals(upper(e.name)))) {
                Str.set(value, e.value);
                cls[0] = e.cls;
                return true;
            }
        }
        if (name.equals(up)) {
            for (Entry e : UPPER_ONLY) {
                if (name.equals(e.name)) {
                    Str.set(value, e.value);
                    cls[0] = e.cls;
                    return true;
                }
            }
        }
        for (Entry e : NAMED) {
            if (up.equals(e.name)) {
                Str.set(value, e.value);
                cls[0] = e.cls;
                return true;
            }
        }
        return false;
    }

    /** Big operator (sum, int, ...): its character and whether limits go to the side. */
    public static boolean bigOperator(String name, StringBuilder value, boolean[] sideLimits) {
        String up = upper(name);
        for (BigEntry e : BIG) {
            if (up.equals(e.name)) {
                Str.set(value, e.value);
                sideLimits[0] = e.side;
                return true;
            }
        }
        return false;
    }

    /** Function names drawn upright (sin, log, lim, ...). */
    public static boolean isFunction(String name) {
        for (String f : FUNCTIONS) {
            if (name.equals(f)) return true;
        }
        return false;
    }

    /** Length of the function name a word such as "logx" starts with, 0 when there is none. */
    // [한글] 함수 이름 뒤에 한두 글자 변수가 붙은 낱말이면 함수 이름의 길이, 아니면 0.
    public static int gluedFunction(String name) {
        for (String f : GLUED_FUNCTIONS) {
            String fn = f;
            if (name.length() > fn.length() && name.length() <= fn.length() + 2 && Str.compare(name, 0, fn.length(),
                    fn) == 0) {
                return fn.length();
            }
        }
        return 0;
    }

    /** Spacing class of a single character typed directly. */
    public static int classOf(String ch) {
        for (String b : BINS) {
            if (ch.equals(b)) return BIN;
        }
        for (String r : RELS) {
            if (ch.equals(r)) return REL;
        }
        if (ch.equals("(") || ch.equals("[")) return OPEN;
        if (ch.equals(")") || ch.equals("]")) return CLOSE;
        if (ch.equals(",") || ch.equals(";")) return PUNCT;
        return ORD;
    }

    private EqSymbols() {}
}
