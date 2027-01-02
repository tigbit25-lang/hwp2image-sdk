// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/equation/EqSymbols.h"

namespace hwpimg {
namespace equation {

namespace {
// [한글] 수식 기호표: 이름 → 유니코드 글자와 갈래(일반/이항 연산/관계/구두점 등; 간격을 정할 때 씀).
struct Entry {
    const char16_t* name;
    const char16_t* value;
    int32_t cls;
};
// [한글] 그리스 소문자 (alpha → α ...).
const Entry GREEK_LOWER[] = {
    {u"alpha", u"\u03B1", EqSymbols::ORD},
    {u"beta", u"\u03B2", EqSymbols::ORD},
    {u"gamma", u"\u03B3", EqSymbols::ORD},
    {u"delta", u"\u03B4", EqSymbols::ORD},
    {u"epsilon", u"\u03B5", EqSymbols::ORD},
    {u"varepsilon", u"\u03B5", EqSymbols::ORD},
    {u"zeta", u"\u03B6", EqSymbols::ORD},
    {u"eta", u"\u03B7", EqSymbols::ORD},
    {u"theta", u"\u03B8", EqSymbols::ORD},
    {u"vartheta", u"\u03D1", EqSymbols::ORD},
    {u"iota", u"\u03B9", EqSymbols::ORD},
    {u"kappa", u"\u03BA", EqSymbols::ORD},
    {u"lambda", u"\u03BB", EqSymbols::ORD},
    {u"mu", u"\u03BC", EqSymbols::ORD},
    {u"nu", u"\u03BD", EqSymbols::ORD},
    {u"xi", u"\u03BE", EqSymbols::ORD},
    {u"omicron", u"\u03BF", EqSymbols::ORD},
    {u"pi", u"\u03C0", EqSymbols::ORD},
    {u"varpi", u"\u03D6", EqSymbols::ORD},
    {u"rho", u"\u03C1", EqSymbols::ORD},
    {u"varrho", u"\u03F1", EqSymbols::ORD},
    {u"sigma", u"\u03C3", EqSymbols::ORD},
    {u"varsigma", u"\u03C2", EqSymbols::ORD},
    {u"tau", u"\u03C4", EqSymbols::ORD},
    {u"upsilon", u"\u03C5", EqSymbols::ORD},
    {u"phi", u"\u03C6", EqSymbols::ORD},
    {u"varupsilon", u"\u03D2", EqSymbols::ORD},
    {u"varphi", u"\u03D5", EqSymbols::ORD},
    {u"chi", u"\u03C7", EqSymbols::ORD},
    {u"psi", u"\u03C8", EqSymbols::ORD},
    {u"omega", u"\u03C9", EqSymbols::ORD},
};
// [한글] 그리스 대문자 (Alpha/ALPHA → Α ...).
const Entry GREEK_UPPER[] = {
    {u"Alpha", u"\u0391", EqSymbols::ORD},
    {u"Beta", u"\u0392", EqSymbols::ORD},
    {u"Gamma", u"\u0393", EqSymbols::ORD},
    {u"Delta", u"\u0394", EqSymbols::ORD},
    {u"Epsilon", u"\u0395", EqSymbols::ORD},
    {u"Zeta", u"\u0396", EqSymbols::ORD},
    {u"Eta", u"\u0397", EqSymbols::ORD},
    {u"Theta", u"\u0398", EqSymbols::ORD},
    {u"Iota", u"\u0399", EqSymbols::ORD},
    {u"Kappa", u"\u039A", EqSymbols::ORD},
    {u"Lambda", u"\u039B", EqSymbols::ORD},
    {u"Mu", u"\u039C", EqSymbols::ORD},
    {u"Nu", u"\u039D", EqSymbols::ORD},
    {u"Xi", u"\u039E", EqSymbols::ORD},
    {u"Omicron", u"\u039F", EqSymbols::ORD},
    {u"Pi", u"\u03A0", EqSymbols::ORD},
    {u"Rho", u"\u03A1", EqSymbols::ORD},
    {u"Sigma", u"\u03A3", EqSymbols::ORD},
    {u"Tau", u"\u03A4", EqSymbols::ORD},
    {u"Upsilon", u"\u03A5", EqSymbols::ORD},
    {u"Phi", u"\u03A6", EqSymbols::ORD},
    {u"Chi", u"\u03A7", EqSymbols::ORD},
    {u"Psi", u"\u03A8", EqSymbols::ORD},
    {u"Omega", u"\u03A9", EqSymbols::ORD},
};
// Matched case-insensitively (stored upper case).
// [한글] 이름 붙은 기호 (연산자, 관계, 화살표, 점, 집합 기호 등).
const Entry NAMED[] = {
    {u"INF", u"\u221E", EqSymbols::ORD},
    {u"INFTY", u"\u221E", EqSymbols::ORD},
    {u"ALEPH", u"\u2135", EqSymbols::ORD},
    {u"HBAR", u"\u210F", EqSymbols::ORD},
    {u"ELL", u"\u2113", EqSymbols::ORD},
    {u"LITER", u"\u2113", EqSymbols::ORD},
    {u"WP", u"\u2118", EqSymbols::ORD},
    {u"IMAG", u"\u2111", EqSymbols::ORD},
    {u"ANGSTROM", u"\u00C5", EqSymbols::ORD},
    {u"OHM", u"\u2126", EqSymbols::ORD},
    {u"IMATH", u"\u0131", EqSymbols::ORD},
    {u"JMATH", u"\u0237", EqSymbols::ORD},
    {u"MHO", u"\u2127", EqSymbols::ORD},
    {u"CDOTS", u"\u22EF", EqSymbols::ORD},
    {u"LDOTS", u"\u2026", EqSymbols::ORD},
    {u"VDOTS", u"\u22EE", EqSymbols::ORD},
    {u"DDOTS", u"\u22F1", EqSymbols::ORD},
    {u"DOTS", u"\u2026", EqSymbols::ORD},
    {u"TRIANGLE", u"\u25B3", EqSymbols::ORD},
    {u"TRIANGLED", u"\u25BD", EqSymbols::ORD},
    {u"ANGLE", u"\u2220", EqSymbols::ORD},
    {u"MSANGLE", u"\u2221", EqSymbols::ORD},
    {u"SANGLE", u"\u2222", EqSymbols::ORD},
    {u"RTANGLE", u"\u22BE", EqSymbols::ORD},
    {u"BOT", u"\u22A5", EqSymbols::REL},
    {u"TOP", u"\u22A4", EqSymbols::ORD},
    {u"LAPLACE", u"\u2112", EqSymbols::ORD},
    {u"CENTIGRADE", u"\u2103", EqSymbols::ORD},
    {u"FAHRENHEIT", u"\u2109", EqSymbols::ORD},
    {u"DEG", u"\u00B0", EqSymbols::ORD},
    {u"PRIME", u"\u2032", EqSymbols::ORD},
    {u"LSLANT", u"/", EqSymbols::ORD},
    {u"RSLANT", u"\\", EqSymbols::ORD},
    {u"ATT", u"\u203B", EqSymbols::ORD},
    {u"HUND", u"\u2030", EqSymbols::ORD},
    {u"THOU", u"\u2031", EqSymbols::ORD},
    {u"WELL", u"#", EqSymbols::ORD},
    {u"BASE", u"\u2302", EqSymbols::ORD},
    {u"BENZENE", u"\u232C", EqSymbols::ORD},
    {u"NABLA", u"\u2207", EqSymbols::ORD},
    {u"TIMES", u"\u00D7", EqSymbols::BIN},
    {u"DIV", u"\u00F7", EqSymbols::BIN},
    {u"DIVIDE", u"\u00F7", EqSymbols::BIN},
    {u"PLUSMINUS", u"\u00B1", EqSymbols::BIN},
    {u"PM", u"\u00B1", EqSymbols::BIN},
    {u"MINUSPLUS", u"\u2213", EqSymbols::BIN},
    {u"MP", u"\u2213", EqSymbols::BIN},
    {u"CDOT", u"\u00B7", EqSymbols::BIN},
    {u"CIRC", u"\u2218", EqSymbols::BIN},
    {u"BULLET", u"\u2022", EqSymbols::BIN},
    {u"AST", u"\u2217", EqSymbols::BIN},
    {u"STAR", u"\u2605", EqSymbols::ORD},
    {u"OPLUS", u"\u2295", EqSymbols::BIN},
    {u"OTIMES", u"\u2297", EqSymbols::BIN},
    {u"ODOT", u"\u2299", EqSymbols::BIN},
    {u"OMINUS", u"\u2296", EqSymbols::BIN},
    {u"OSLASH", u"\u2298", EqSymbols::BIN},
    {u"SQCAP", u"\u2293", EqSymbols::BIN},
    {u"SQCUP", u"\u2294", EqSymbols::BIN},
    {u"UPLUS", u"\u228E", EqSymbols::BIN},
    {u"DSUM", u"\u2214", EqSymbols::BIN},
    {u"NEQ", u"\u2260", EqSymbols::REL},
    {u"NE", u"\u2260", EqSymbols::REL},
    {u"LE", u"\u2264", EqSymbols::REL},
    {u"LEQ", u"\u2264", EqSymbols::REL},
    {u"GE", u"\u2265", EqSymbols::REL},
    {u"GEQ", u"\u2265", EqSymbols::REL},
    {u"LL", u"\u226A", EqSymbols::REL},
    {u"GG", u"\u226B", EqSymbols::REL},
    {u"LLL", u"\u22D8", EqSymbols::REL},
    {u"GGG", u"\u22D9", EqSymbols::REL},
    {u"APPROX", u"\u2248", EqSymbols::REL},
    {u"SIM", u"\u223C", EqSymbols::REL},
    {u"SIMEQ", u"\u2243", EqSymbols::REL},
    {u"CONG", u"\u2245", EqSymbols::REL},
    {u"EQUIV", u"\u2261", EqSymbols::REL},
    {u"ASYMP", u"\u224D", EqSymbols::REL},
    {u"DOTEQ", u"\u2250", EqSymbols::REL},
    {u"IMAGE", u"\u2252", EqSymbols::REL},
    {u"REIMAGE", u"\u2253", EqSymbols::REL},
    {u"PROPTO", u"\u221D", EqSymbols::REL},
    {u"CUP", u"\u222A", EqSymbols::BIN},
    {u"SMALLUNION", u"\u222A", EqSymbols::BIN},
    {u"CAP", u"\u2229", EqSymbols::BIN},
    {u"SMALLINTER", u"\u2229", EqSymbols::BIN},
    {u"SUBSET", u"\u2282", EqSymbols::REL},
    {u"SUPERSET", u"\u2283", EqSymbols::REL},
    {u"SUPSET", u"\u2283", EqSymbols::REL},
    {u"SUBSETEQ", u"\u2286", EqSymbols::REL},
    {u"SUPSETEQ", u"\u2287", EqSymbols::REL},
    {u"SQSUBSET", u"\u228F", EqSymbols::REL},
    {u"SQSUPSET", u"\u2290", EqSymbols::REL},
    {u"SQSUBSETEQ", u"\u2291", EqSymbols::REL},
    {u"SQSUPSETEQ", u"\u2292", EqSymbols::REL},
    {u"IN", u"\u2208", EqSymbols::REL},
    {u"NOTIN", u"\u2209", EqSymbols::REL},
    {u"OWNS", u"\u220B", EqSymbols::REL},
    {u"NI", u"\u220B", EqSymbols::REL},
    {u"PREC", u"\u227A", EqSymbols::REL},
    {u"SUCC", u"\u227B", EqSymbols::REL},
    {u"FORALL", u"\u2200", EqSymbols::ORD},
    {u"EXIST", u"\u2203", EqSymbols::ORD},
    {u"EXISTS", u"\u2203", EqSymbols::ORD},
    {u"LNOT", u"\u00AC", EqSymbols::ORD},
    {u"NEG", u"\u00AC", EqSymbols::ORD},
    {u"WEDGE", u"\u2227", EqSymbols::BIN},
    {u"LAND", u"\u2227", EqSymbols::BIN},
    {u"VEE", u"\u2228", EqSymbols::BIN},
    {u"LOR", u"\u2228", EqSymbols::BIN},
    {u"XOR", u"\u22BB", EqSymbols::BIN},
    {u"PARTIAL", u"\u2202", EqSymbols::ORD},
    {u"EMPTYSET", u"\u2205", EqSymbols::ORD},
    {u"THEREFORE", u"\u2234", EqSymbols::REL},
    {u"BECAUSE", u"\u2235", EqSymbols::REL},
    {u"IDENTICAL", u"\u2237", EqSymbols::REL},
    {u"VDASH", u"\u22A2", EqSymbols::REL},
    {u"HLEFT", u"\u22A3", EqSymbols::REL},
    {u"MODELS", u"\u22A8", EqSymbols::REL},
    {u"DAGGER", u"\u2020", EqSymbols::ORD},
    {u"DDAGGER", u"\u2021", EqSymbols::ORD},
    {u"BIGCIRC", u"\u25CB", EqSymbols::ORD},
    {u"DIAMOND", u"\u22C4", EqSymbols::BIN},
    {u"ISO", u"\u224E", EqSymbols::REL},
    {u"PERP", u"\u22A5", EqSymbols::REL},
    {u"PARALLEL", u"\u2225", EqSymbols::REL},
    {u"LARROW", u"\u2190", EqSymbols::REL},
    {u"RARROW", u"\u2192", EqSymbols::REL},
    {u"UPARROW", u"\u2191", EqSymbols::REL},
    {u"DOWNARROW", u"\u2193", EqSymbols::REL},
    {u"LRARROW", u"\u2194", EqSymbols::REL},
    {u"UDARROW", u"\u2195", EqSymbols::REL},
    {u"NWARROW", u"\u2196", EqSymbols::REL},
    {u"NEARROW", u"\u2197", EqSymbols::REL},
    {u"SWARROW", u"\u2199", EqSymbols::REL},
    {u"SEARROW", u"\u2198", EqSymbols::REL},
    {u"MAPSTO", u"\u21A6", EqSymbols::REL},
    {u"HOOKLEFT", u"\u21A9", EqSymbols::REL},
    {u"HOOKRIGHT", u"\u21AA", EqSymbols::REL},
    {u"GETS", u"\u2190", EqSymbols::REL},
    {u"LEFTARROW", u"\u2190", EqSymbols::REL},
    {u"RIGHTARROW", u"\u2192", EqSymbols::REL},
    {u"IMPLIES", u"\u21D2", EqSymbols::REL},
    {u"IFF", u"\u21D4", EqSymbols::REL},
    {u"VERT", u"|", EqSymbols::ORD},
    {u"LBRACE", u"{", EqSymbols::OPEN},
    {u"RBRACE", u"}", EqSymbols::CLOSE},
    {u"LCEIL", u"\u2308", EqSymbols::OPEN},
    {u"RCEIL", u"\u2309", EqSymbols::CLOSE},
    {u"LFLOOR", u"\u230A", EqSymbols::OPEN},
    {u"RFLOOR", u"\u230B", EqSymbols::CLOSE},
    {u"LANGLE", u"\u3008", EqSymbols::OPEN},
    {u"RANGLE", u"\u3009", EqSymbols::CLOSE},
};
// Upper-case spellings with their own meaning (double arrows).
// [한글] 대문자로만 쓰는 이름 (대소문자를 구분해 비교).
const Entry UPPER_ONLY[] = {
    {u"LARROW", u"\u21D0", EqSymbols::REL},
    {u"RARROW", u"\u21D2", EqSymbols::REL},
    {u"UPARROW", u"\u21D1", EqSymbols::REL},
    {u"DOWNARROW", u"\u21D3", EqSymbols::REL},
    {u"LRARROW", u"\u21D4", EqSymbols::REL},
    {u"UDARROW", u"\u21D5", EqSymbols::REL},
    {u"VERT", u"\u2016", EqSymbols::REL},
};
// [한글] 큰 연산자(합, 곱, 적분 등)와 한계값을 위아래(sideLimits=false)/옆에 붙이는지.
struct BigEntry {
    const char16_t* name;
    const char16_t* value;
    bool side;
};
const BigEntry BIG[] = {
    {u"SUM", u"\u2211", false},
    {u"SMALLSUM", u"\u2211", false},
    {u"PROD", u"\u220F", false},
    {u"SMALLPROD", u"\u220F", false},
    {u"COPROD", u"\u2210", false},
    {u"AMALG", u"\u2210", false},
    {u"UNION", u"\u22C3", false},
    {u"INTER", u"\u22C2", false},
    {u"BIGCUP", u"\u22C3", false},
    {u"BIGCAP", u"\u22C2", false},
    {u"BIGSQCUP", u"\u2A06", false},
    {u"BIGSQCAP", u"\u2A05", false},
    {u"BIGUPLUS", u"\u2A04", false},
    {u"BIGWEDGE", u"\u22C0", false},
    {u"BIGVEE", u"\u22C1", false},
    {u"BIGOPLUS", u"\u2A01", false},
    {u"BIGOTIMES", u"\u2A02", false},
    {u"BIGODOT", u"\u2A00", false},
    {u"INT", u"\u222B", true},
    {u"INTEGRAL", u"\u222B", true},
    {u"SMALLINT", u"\u222B", true},
    {u"DINT", u"\u222C", true},
    {u"IINT", u"\u222C", true},
    {u"TINT", u"\u222D", true},
    {u"IIINT", u"\u222D", true},
    {u"OINT", u"\u222E", true},
    {u"SMALLOINT", u"\u222E", true},
    {u"ODINT", u"\u222F", true},
    {u"OTINT", u"\u2230", true},
};
// [한글] 바로 세워 쓰는 함수 이름 (sin, cos, log ...).
const char16_t* const FUNCTIONS[] = {u"sin", u"cos", u"tan", u"cot", u"sec", u"csc", u"cosec", u"arcsin", u"arccos", u"arctan", u"sinh", u"cosh", u"tanh", u"coth", u"log", u"ln", u"lg", u"exp", u"det", u"dim", u"ker", u"hom", u"arg", u"gcd", u"lcm", u"max", u"min", u"mod", u"lim", u"Lim", u"Pr", u"Exp", u"Max", u"Min", u"Det",
                                     u"arc", u"asin", u"acos", u"atan", u"if", u"for", u"and", u"deg"};
// [한글] "logx", "sinx" 처럼 변수를 붙여 써도 함수로 알아보는 이름 (긴 이름 먼저).
const char16_t* const GLUED_FUNCTIONS[] = {u"arcsin", u"arccos", u"arctan", u"cosec", u"sinh", u"cosh", u"tanh",
                                           u"coth",   u"sin",    u"cos",    u"tan",   u"cot",  u"sec",  u"csc",
                                           u"log",    u"ln",     u"exp"};
} // namespace

// [한글] ASCII 영문을 대문자로 (명령어 비교용). 한글은 over, OVER, Over 만 명령으로 읽고 oVer 처럼 섞어 쓴 낱말은 글자로 찍으므로
// (issue10147 의 한컴 2020 PDF), 그런 낱말은 바꾸지 않고 돌려준다.
// Commands are read in lower case, upper case or with a capital first letter only; other spellings are plain
// letters and come back unchanged, matching no command.
std::u16string EqSymbols::upper(const std::u16string& s) {
    bool low = false;
    bool capital = false;  // after the first letter
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] >= u'a' && s[i] <= u'z') low = true;
        if (i > 0 && s[i] >= u'A' && s[i] <= u'Z') capital = true;
    }
    if (low && capital) return s;
    std::u16string r = s;
    for (char16_t& c : r) {
        if (c >= u'a' && c <= u'z') c = static_cast<char16_t>(c - u'a' + u'A');
    }
    return r;
}

// [한글] 이름으로 기호를 찾는다 (그리스 문자, 이름 붙은 기호). 찾으면 value 와 갈래를 채우고 true.
bool EqSymbols::lookup(const std::u16string& name, std::u16string& value, int32_t& cls) {
    for (const Entry& e : GREEK_LOWER) {
        if (name == e.name) {
            value = e.value;
            cls = e.cls;
            return true;
        }
    }
    std::u16string up = upper(name);
    for (const Entry& e : GREEK_UPPER) {
        // "Sigma" and "SIGMA" are capital sigma.
        if (name == e.name || (name == up && up == upper(e.name))) {
            value = e.value;
            cls = e.cls;
            return true;
        }
    }
    if (name == up) {
        for (const Entry& e : UPPER_ONLY) {
            if (name == e.name) {
                value = e.value;
                cls = e.cls;
                return true;
            }
        }
    }
    for (const Entry& e : NAMED) {
        if (up == e.name) {
            value = e.value;
            cls = e.cls;
            return true;
        }
    }
    return false;
}

// [한글] 이름이 큰 연산자인지. 글자와 한계값 위치를 채운다.
bool EqSymbols::bigOperator(const std::u16string& name, std::u16string& value, bool& sideLimits) {
    std::u16string up = upper(name);
    for (const BigEntry& e : BIG) {
        if (up == e.name) {
            value = e.value;
            sideLimits = e.side;
            return true;
        }
    }
    return false;
}

// [한글] 이름이 함수 이름인지.
bool EqSymbols::isFunction(const std::u16string& name) {
    for (const char16_t* f : FUNCTIONS) {
        if (name == f) return true;
    }
    return false;
}

// [한글] 함수 이름 뒤에 한두 글자 변수가 붙은 낱말이면 함수 이름의 길이, 아니면 0.
size_t EqSymbols::gluedFunction(const std::u16string& name) {
    for (const char16_t* f : GLUED_FUNCTIONS) {
        std::u16string fn(f);
        if (name.size() > fn.size() && name.size() <= fn.size() + 2 && name.compare(0, fn.size(), fn) == 0) return fn.size();
    }
    return 0;
}

// [한글] 기호 글자 하나의 갈래 (+ - 는 이항 연산, = < > 는 관계, , ; 는 구두점 ...).
int32_t EqSymbols::classOf(const std::u16string& ch) {
    static const char16_t* const BINS[] = {u"+", u"-", u"\u2212", u"\u00B1", u"\u2213", u"\u00D7", u"\u00F7", u"*", u"+-", u"-+"};
    static const char16_t* const RELS[] = {u"=", u"<", u">", u"<=", u">=", u"!=", u"==", u"<<", u">>", u"->", u"<-", u"<->", u"<<<", u">>>",
                                           u"\u2264", u"\u2265", u"\u2260", u"\u2248", u"\u2261", u"\u2192", u"\u2190",
                                           u"\u21D2", u"\u21D4", u"\u2194", u"\u226A", u"\u226B", u"\u22D8", u"\u22D9", u"\u2208", u"\u2282", u"\u2283", u":"};
    for (const char16_t* b : BINS) {
        if (ch == b) return BIN;
    }
    for (const char16_t* r : RELS) {
        if (ch == r) return REL;
    }
    if (ch == u"(" || ch == u"[") return OPEN;
    if (ch == u")" || ch == u"]") return CLOSE;
    if (ch == u"," || ch == u";") return PUNCT;
    return ORD;
}

} // namespace equation
} // namespace hwpimg
