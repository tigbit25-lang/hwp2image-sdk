// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/equation/EqParser.h"

#include "hwpimg/equation/EqSymbols.h"
#include "hwpimg/equation/EqTokenizer.h"

namespace hwpimg {
namespace equation {

namespace {
// [한글] 수식 스크립트 → 수식 트리(EqNode) 파서. 중첩 깊이 64 제한 (깨진 문서 보호).
const int32_t MAX_DEPTH = 64;

struct NameKind {
    const char16_t* name;
    int32_t kind;
};

// [한글] 행렬 명령: MATRIX, PMATRIX(괄호), BMATRIX(대괄호), DMATRIX(세로줄), PILE/CPILE/LPILE/RPILE(쌓기), CASES, EQALIGN.
const NameKind MATRICES[] = {
    {u"MATRIX", EqNode::MATRIX_PLAIN}, {u"PMATRIX", EqNode::MATRIX_PAREN}, {u"BMATRIX", EqNode::MATRIX_BRACKET},
    {u"DMATRIX", EqNode::MATRIX_BAR},  {u"CASES", EqNode::CASES},          {u"PILE", EqNode::PILE_CENTER},
    {u"CPILE", EqNode::PILE_CENTER},   {u"LPILE", EqNode::PILE_LEFT},      {u"RPILE", EqNode::PILE_RIGHT},
    {u"EQALIGN", EqNode::EQALIGN},
};

// [한글] 글자 장식 명령: bar, overline, hat, widehat, vec, dot, ddot, tilde, under, underline, check 등.
const NameKind DECORATIONS[] = {
    {u"BAR", EqNode::DECO_BAR},       {u"OVERLINE", EqNode::DECO_BAR},      {u"HAT", EqNode::DECO_HAT},
    {u"WIDEHAT", EqNode::DECO_HAT},   {u"VEC", EqNode::DECO_VEC},           {u"DOT", EqNode::DECO_DOT},
    {u"DDOT", EqNode::DECO_DDOT},     {u"TILDE", EqNode::DECO_TILDE},       {u"WIDETILDE", EqNode::DECO_TILDE},
    {u"UNDER", EqNode::DECO_UNDERLINE}, {u"UNDERLINE", EqNode::DECO_UNDERLINE}, {u"CHECK", EqNode::DECO_CHECK},
    {u"ACUTE", EqNode::DECO_ACUTE},   {u"GRAVE", EqNode::DECO_GRAVE},       {u"ARCH", EqNode::DECO_ARCH},
    {u"DYAD", EqNode::DECO_DYAD},     {u"BOX", EqNode::DECO_BOX},           {u"NOT", EqNode::DECO_STRIKE},
};

struct Pair {
    const char16_t* from;
    const char16_t* to;
};

// [한글] 기호 글자 바꿈 (스크립트의 ASCII 기호 → 수식용 유니코드).
const Pair SYMBOL_MAP[] = {
    {u"-", u"\u2212"}, {u"<=", u"\u2264"}, {u">=", u"\u2265"}, {u"!=", u"\u2260"}, {u"==", u"\u2261"},
    {u"<<", u"\u226A"}, {u">>", u"\u226B"}, {u"->", u"\u2192"}, {u"<-", u"\u2190"}, {u"+-", u"\u00B1"},
    {u"-+", u"\u2213"}, {u"'", u"\u2032"}, {u"*", u"\u2217"}, {u"\uE04D", u"|"},
};

} // namespace

// [한글] 스크립트 전체를 파싱한다. 맨 위에는 여러 줄(#)과 정렬 표시(&)가 올 수 있다.
// 한 줄 한 칸이면 그 내용을, 정렬 없는 한 줄이면 ROW 를, 그 밖은 줄마다 쌓은 행렬(정렬이면 EQALIGN)을 돌려준다.
// 짝이 맞지 않는 } 나 RIGHT 는 건너뛴다 (오류를 내지 않고 최대한 그림).
std::shared_ptr<EqNode> EqParser::parse(const std::u16string& script) {
    EqParser p(EqTokenizer::tokenize(script));
    // The top level may hold several lines (#) and alignment marks (&).
    std::vector<std::shared_ptr<EqNode>> rows;
    auto row = EqNode::make(EqNode::ROW);
    bool aligned = false;
    while (true) {
        auto cell = p.parseRow(true, 0);
        row->children.push_back(cell);
        const EqToken& t = p.peek();
        if (t.type == EqToken::ALIGN) {
            aligned = true;
            p.next();
        } else if (t.type == EqToken::NEWLINE) {
            p.next();
            rows.push_back(row);
            row = EqNode::make(EqNode::ROW);
        } else if (t.type == EqToken::END) {
            break;
        } else {
            p.next();  // stray } or RIGHT
            row->children.push_back(EqNode::make(EqNode::ROW));
        }
    }
    rows.push_back(row);
    if (rows.size() == 1 && rows[0]->children.size() == 1) {
        std::shared_ptr<EqNode> only = rows[0]->children[0];
        if (only->type == EqNode::ROW && only->children.size() == 1 && only->children[0]) return only->children[0];
        return only;
    }
    if (rows.size() == 1 && !aligned) {
        auto all = EqNode::make(EqNode::ROW);
        all->children = rows[0]->children;
        return all;
    }
    auto m = EqNode::make(EqNode::MATRIX);
    m->kind = aligned ? EqNode::EQALIGN : EqNode::PILE_LEFT;
    m->children = rows;
    return m;
}

// [한글] 다음 토큰을 꺼낸다 (END 에서는 더 나아가지 않음).
EqToken EqParser::next() {
    EqToken t = tokens_[pos_];
    if (pos_ + 1 < tokens_.size()) pos_++;
    return t;
}

// [한글] 현재 토큰이 대문자 비교로 그 낱말인지.
bool EqParser::atWord(const char16_t* upperName) const {
    const EqToken& t = peek();
    return t.type == EqToken::WORD && EqSymbols::upper(t.text) == upperName;
}

// [한글] 나란한 항목들(ROW)을 읽는다: 원자, 위/아래 첨자, over(분수), atop, choose 등.
// cells 가 참이면 & # 에서, 아니면 } 에서 멈춘다.
std::shared_ptr<EqNode> EqParser::parseRow(bool cells, int32_t depth) {
    auto row = EqNode::make(EqNode::ROW);
    int32_t saved = style_;
    std::vector<std::shared_ptr<EqNode>>& items = row->children;
    while (true) {
        const EqToken& t = peek();
        if (t.type == EqToken::END || t.type == EqToken::RBRACE) break;
        if (t.type == EqToken::NEWLINE || t.type == EqToken::ALIGN) {
            if (cells) break;
            next();
            continue;
        }
        if (t.type == EqToken::SUP || t.type == EqToken::SUB) {
            attachScript(items, t.type == EqToken::SUB ? 1 : 2, depth);
            continue;
        }
        if (t.type == EqToken::WORD) {
            std::u16string up = EqSymbols::upper(t.text);
            if (up == u"RIGHT") break;
            if (up == u"SUB" || up == u"FROM") {
                attachScript(items, 1, depth);
                continue;
            }
            if (up == u"SUP" || up == u"TO") {
                attachScript(items, 2, depth);
                continue;
            }
            if (up == u"OVER" || up == u"ATOP" || up == u"CHOOSE") {
                next();
                std::shared_ptr<EqNode> num;
                if (!items.empty()) {
                    num = items.back();
                    items.pop_back();
                } else {
                    num = EqNode::make(EqNode::ROW);
                }
                std::shared_ptr<EqNode> den = parseArgument(depth + 1);
                if (!den) den = EqNode::make(EqNode::ROW);
                auto f = EqNode::make(EqNode::FRACTION);
                f->kind = up == u"OVER" ? 0 : 1;
                f->children.push_back(num);
                f->children.push_back(den);
                if (up == u"CHOOSE") {
                    auto fence = EqNode::make(EqNode::FENCE);
                    fence->left = u"(";
                    fence->right = u")";
                    fence->children.push_back(f);
                    items.push_back(fence);
                } else {
                    items.push_back(f);
                }
                continue;
            }
        }
        std::shared_ptr<EqNode> atom = parseAtom(depth + 1);
        if (atom) items.push_back(atom);
    }
    style_ = saved;
    return row;
}

// [한글] 바로 앞 항목에 위(slot 0)/아래(slot 1) 첨자를 붙인다. 앞 항목이 없으면 빈 항목에 붙인다.
void EqParser::attachScript(std::vector<std::shared_ptr<EqNode>>& items, int32_t slot, int32_t depth) {
    next();
    std::shared_ptr<EqNode> arg = parseArgument(depth + 1);
    if (!arg) arg = EqNode::make(EqNode::ROW);
    if (items.empty()) items.push_back(EqNode::make(EqNode::ROW));
    std::shared_ptr<EqNode> base = items.back();
    if (base->type != EqNode::SCRIPT || base->children[static_cast<size_t>(slot)]) {
        auto s = EqNode::make(EqNode::SCRIPT);
        s->children.push_back(base);
        s->children.push_back(nullptr);
        s->children.push_back(nullptr);
        items.back() = s;
        base = s;
    }
    base->children[static_cast<size_t>(slot)] = arg;
}

// [한글] 명령의 인수 하나: { ... } 묶음이나 원자 하나.
std::shared_ptr<EqNode> EqParser::parseArgument(int32_t depth) {
    while (true) {
        const EqToken& t = peek();
        if (t.type == EqToken::END || t.type == EqToken::RBRACE || t.type == EqToken::NEWLINE ||
            t.type == EqToken::ALIGN) {
            return nullptr;
        }
        if (t.type == EqToken::WORD && EqSymbols::upper(t.text) == u"RIGHT") return nullptr;
        std::shared_ptr<EqNode> a = parseAtom(depth);
        if (a) return a;
    }
}

// [한글] 원자 하나: { } 묶음, 숫자, 따옴표 글자, 낱말(명령/기호/변수), 기호 글자.
std::shared_ptr<EqNode> EqParser::parseAtom(int32_t depth) {
    EqToken t = next();
    if (depth > MAX_DEPTH) return nullptr;
    switch (t.type) {
        case EqToken::LBRACE: {
            std::shared_ptr<EqNode> row = parseRow(false, depth + 1);
            if (peek().type == EqToken::RBRACE) next();
            return row;
        }
        case EqToken::NUMBER: {
            auto n = EqNode::make(EqNode::TEXT);
            n->text = t.text;
            n->style = style_ == EqNode::STYLE_BOLD ? EqNode::STYLE_BOLD : EqNode::STYLE_ROMAN;
            return n;
        }
        case EqToken::QUOTED: {
            auto n = EqNode::make(EqNode::TEXT);
            n->text = t.text;
            n->style = EqNode::STYLE_ROMAN;
            return n;
        }
        case EqToken::SPACE: {
            auto n = EqNode::make(EqNode::SPACE);
            n->amount = t.text == u"~" ? 0.5 : 0.125;
            return n;
        }
        case EqToken::SYMBOL: {
            std::u16string text = t.text;
            for (const Pair& p : SYMBOL_MAP) {
                if (text == p.from) {
                    text = p.to;
                    break;
                }
            }
            char16_t c = text.empty() ? 0 : text[0];
            bool letterLike = c >= 0x80 && !(c >= 0x2000 && c <= 0x2BFF) && c != 0x00B1 && c != 0x00D7 && c != 0x00F7;
            if (letterLike) {
                // Hangul, CJK and other text typed directly.
                auto n = EqNode::make(EqNode::TEXT);
                n->text = text;
                n->style = (c >= 0x0370 && c <= 0x03FF) ? style_ : EqNode::STYLE_ROMAN;
                return n;
            }
            auto n = EqNode::make(EqNode::SYMBOL);
            n->text = text;
            n->cls = EqSymbols::classOf(t.text == u"-" ? std::u16string(u"-") : text);
            return n;
        }
        case EqToken::WORD:
            return parseWord(t.text, depth);
        default:
            return nullptr;
    }
}

// [한글] 낱말 처리: 글꼴 명령(rm, it, bold), sqrt/root, left ... right, binom, color(값은 무시),
// quad 간격, lim, 행렬·장식 명령, 큰 연산자(sum, int ...), 함수 이름(sin ...), 그리스 문자와 이름 붙은 기호.
// 그 밖은 글자 그대로의 변수(기울임).
std::shared_ptr<EqNode> EqParser::parseWord(const std::u16string& w, int32_t depth) {
    std::u16string up = EqSymbols::upper(w);
    if (up == u"RM") {
        style_ = EqNode::STYLE_ROMAN;
        return nullptr;
    }
    if (up == u"IT") {
        style_ = EqNode::STYLE_ITALIC;
        return nullptr;
    }
    if (up == u"BOLD" || up == u"BF") {
        style_ = EqNode::STYLE_BOLD;
        return nullptr;
    }
    if (up == u"SQRT") {
        auto n = EqNode::make(EqNode::ROOT);
        std::shared_ptr<EqNode> body = parseArgument(depth + 1);
        std::shared_ptr<EqNode> index;
        if (atWord(u"OF")) {  // sqrt n of x = root n of x
            next();
            index = body;
            body = parseArgument(depth + 1);
        }
        n->children.push_back(body ? body : EqNode::make(EqNode::ROW));
        if (index) n->children.push_back(index);
        return n;
    }
    if (up == u"ROOT") {
        auto n = EqNode::make(EqNode::ROOT);
        std::shared_ptr<EqNode> index = parseArgument(depth + 1);
        if (atWord(u"OF")) next();
        std::shared_ptr<EqNode> body = parseArgument(depth + 1);
        n->children.push_back(body ? body : EqNode::make(EqNode::ROW));
        n->children.push_back(index ? index : EqNode::make(EqNode::ROW));
        return n;
    }
    if (up == u"LEFT") {
        auto n = EqNode::make(EqNode::FENCE);
        n->left = parseDelimiter();
        n->children.push_back(parseRow(false, depth + 1));
        if (atWord(u"RIGHT")) {
            next();
            n->right = parseDelimiter();
        }
        return n;
    }
    for (const NameKind& m : MATRICES) {
        if (up == m.name) return parseMatrix(m.kind, depth);
    }
    for (const NameKind& d : DECORATIONS) {
        if (up == d.name) {
            auto n = EqNode::make(EqNode::DECORATION);
            n->kind = d.kind;
            std::shared_ptr<EqNode> body = parseArgument(depth + 1);
            n->children.push_back(body ? body : EqNode::make(EqNode::ROW));
            return n;
        }
    }
    if (up == u"BINOM") {
        std::shared_ptr<EqNode> a = parseArgument(depth + 1);
        std::shared_ptr<EqNode> b = parseArgument(depth + 1);
        auto f = EqNode::make(EqNode::FRACTION);
        f->kind = 1;
        f->children.push_back(a ? a : EqNode::make(EqNode::ROW));
        f->children.push_back(b ? b : EqNode::make(EqNode::ROW));
        auto fence = EqNode::make(EqNode::FENCE);
        fence->left = u"(";
        fence->right = u")";
        fence->children.push_back(f);
        return fence;
    }
    if (up == u"COLOR") {
        parseArgument(depth + 1);  // colour values are not used
        return nullptr;
    }
    if (up == u"QUAD" || up == u"QQUAD") {
        auto n = EqNode::make(EqNode::SPACE);
        n->amount = up == u"QUAD" ? 1.0 : 2.0;
        return n;
    }
    if (up == u"LIM") {
        auto n = EqNode::make(EqNode::FUNCTION);
        n->text = w == u"Lim" ? u"Lim" : u"lim";
        return n;
    }
    std::u16string value;
    bool side = false;
    if (EqSymbols::bigOperator(w, value, side)) {
        auto n = EqNode::make(EqNode::BIGOP);
        n->text = value;
        n->sideLimits = side;
        return n;
    }
    if (EqSymbols::isFunction(w)) {
        auto n = EqNode::make(EqNode::FUNCTION);
        n->text = w;
        return n;
    }
    int32_t cls = 0;
    if (EqSymbols::lookup(w, value, cls)) {
        auto n = EqNode::make(EqNode::SYMBOL);
        n->text = value;
        n->cls = cls;
        // Greek letters are letters: they follow the current style.
        if (value.size() == 1 && value[0] >= 0x0370 && value[0] <= 0x03FF) {
            n->type = EqNode::TEXT;
            n->style = style_;
        }
        return n;
    }
    auto n = EqNode::make(EqNode::TEXT);
    n->text = w;
    n->style = style_;
    return n;
}

// [한글] left/right 뒤의 괄호 글자 (( [ { | ‖ ⟨ 등; '.' 은 없음).
std::u16string EqParser::parseDelimiter() {
    while (peek().type == EqToken::SPACE) next();
    const EqToken& t = peek();
    if (t.type == EqToken::LBRACE) {
        next();
        return u"{";
    }
    if (t.type == EqToken::RBRACE) {
        next();
        return u"}";
    }
    if (t.type == EqToken::SYMBOL) {
        std::u16string s = t.text;
        if (s == u"(" || s == u")" || s == u"[" || s == u"]" || s == u"<" || s == u">" || s == u"." || s == u"/" ||
            s == u"\u2016" || s == u"\u3008" || s == u"\u3009") {
            next();
            return s;
        }
        if (s == u"|") {
            next();
            if (peek().type == EqToken::SYMBOL && peek().text == u"|") {
                next();
                return u"\u2016";
            }
            return u"|";
        }
        return u"";
    }
    if (t.type == EqToken::WORD) {
        std::u16string up = EqSymbols::upper(t.text);
        static const Pair NAMES[] = {
            {u"LBRACE", u"{"},      {u"RBRACE", u"}"},      {u"LANGLE", u"\u3008"}, {u"RANGLE", u"\u3009"},
            {u"LCEIL", u"\u2308"},  {u"RCEIL", u"\u2309"},  {u"LFLOOR", u"\u230A"}, {u"RFLOOR", u"\u230B"},
            {u"LVERT", u"|"},       {u"RVERT", u"|"},       {u"LLVERT", u"\u2016"}, {u"RRVERT", u"\u2016"},
        };
        for (const Pair& p : NAMES) {
            if (up == p.from) {
                next();
                return p.to;
            }
        }
        if (t.text == u"VERT") {
            next();
            return u"\u2016";
        }
        if (up == u"VERT") {
            next();
            return u"|";
        }
    }
    return u"";
}

// [한글] 행렬 { a & b # c & d }: & 는 칸, # 는 줄을 나눈다.
std::shared_ptr<EqNode> EqParser::parseMatrix(int32_t kind, int32_t depth) {
    auto m = EqNode::make(EqNode::MATRIX);
    m->kind = kind;
    while (peek().type == EqToken::SPACE) next();
    if (peek().type != EqToken::LBRACE) return m;
    next();
    auto row = EqNode::make(EqNode::ROW);
    while (true) {
        auto cell = parseRow(true, depth + 1);
        // In cases, && only adds room between value and condition.
        if (!(kind == EqNode::CASES && cell->children.empty() && !row->children.empty())) {
            row->children.push_back(cell);
        }
        int32_t type = peek().type;
        if (type == EqToken::ALIGN) {
            next();
        } else if (type == EqToken::NEWLINE) {
            next();
            m->children.push_back(row);
            row = EqNode::make(EqNode::ROW);
        } else if (type == EqToken::WORD) {
            next();  // stray RIGHT
        } else {
            if (type == EqToken::RBRACE) next();
            break;
        }
    }
    m->children.push_back(row);
    return m;
}

} // namespace equation
} // namespace hwpimg
