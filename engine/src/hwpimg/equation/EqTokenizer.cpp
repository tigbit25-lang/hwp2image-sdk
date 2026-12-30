// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/equation/EqTokenizer.h"

namespace hwpimg {
namespace equation {

// [한글] 한글 수식 스크립트(예: 'a over b', 'sqrt {x}')를 토큰으로 나눈다. 영문자/숫자 판별.
bool EqTokenizer::isLetter(char16_t c) {
    return (c >= u'a' && c <= u'z') || (c >= u'A' && c <= u'Z');
}

bool EqTokenizer::isHangul(char16_t c) {
    return (c >= 0xAC00 && c <= 0xD7A3) || (c >= 0x3131 && c <= 0x318E);
}

bool EqTokenizer::isDigit(char16_t c) {
    return c >= u'0' && c <= u'9';
}

// [한글] 토큰 종류: 낱말(명령어나 변수), 숫자, 따옴표 글자, { }, ^ _, 공백(~ `), 줄바꿈(#), 정렬(&),
// 그 밖의 기호 한 글자(서로게이트 쌍은 한 토큰). '\명령' 은 '명령' 과 같다. 끝에 END 토큰을 붙인다.
std::vector<EqToken> EqTokenizer::tokenize(const std::u16string& s) {
    static const char16_t* const TRIPLES[] = {u"<->", u"<<<", u">>>"};
    static const char16_t* const PAIRS[] = {u"<=", u">=", u"!=", u"==", u"<<", u">>", u"->", u"<-", u"+-", u"-+"};
    std::vector<EqToken> out;
    size_t i = 0;
    size_t n = s.size();
    bool gap = false;  // white space before the next token
    while (i < n) {
        char16_t c = s[i];
        EqToken t;
        if (c == u' ' || c == u'\t' || c == u'\r' || c == u'\n') {
            i++;
            gap = true;
            continue;
        }
        t.spaceBefore = gap;
        gap = false;
        if (isLetter(c)) {
            size_t j = i;
            while (j < n && isLetter(s[j])) j++;
            t.type = EqToken::WORD;
            t.text = s.substr(i, j - i);
            i = j;
        } else if (isDigit(c) || (c == u'.' && i + 1 < n && isDigit(s[i + 1]))) {
            size_t j = i;
            while (j < n && (isDigit(s[j]) || (s[j] == u'.' && j + 1 < n && isDigit(s[j + 1])))) j++;
            t.type = EqToken::NUMBER;
            t.text = s.substr(i, j - i);
            i = j;
        } else if (c == u'"') {
            size_t j = i + 1;
            while (j < n && s[j] != u'"') j++;
            t.type = EqToken::QUOTED;
            t.text = s.substr(i + 1, j - i - 1);
            i = j < n ? j + 1 : j;
        } else if (c == u'{' || c == u'}') {
            t.type = c == u'{' ? EqToken::LBRACE : EqToken::RBRACE;
            i++;
        } else if (c == u'^' || c == u'_') {
            t.type = c == u'^' ? EqToken::SUP : EqToken::SUB;
            i++;
        } else if (c == u'~' || c == u'`') {
            t.type = EqToken::SPACE;
            t.text = std::u16string(1, c);
            i++;
        } else if (c == u'#') {
            t.type = EqToken::NEWLINE;
            i++;
        } else if (c == u'&') {
            t.type = EqToken::ALIGN;
            i++;
        } else if (c == u'\\') {
            // LaTeX-style \command: same as the bare word.
            i++;
            continue;
        } else {
            t.type = EqToken::SYMBOL;
            size_t len = 1;
            if (c >= 0xD800 && c <= 0xDBFF && i + 1 < n) len = 2;  // surrogate pair
            for (const char16_t* p : PAIRS) {
                if (i + 1 < n && s[i] == p[0] && s[i + 1] == p[1]) len = 2;
            }
            for (const char16_t* p : TRIPLES) {
                if (i + 2 < n && s[i] == p[0] && s[i + 1] == p[1] && s[i + 2] == p[2]) len = 3;
            }
            // A run of Hangul is one word.
            while (isHangul(c) && i + len < n && isHangul(s[i + len])) len++;
            t.text = s.substr(i, len);
            i += len;
        }
        out.push_back(t);
    }
    EqToken end;
    out.push_back(end);
    return out;
}

} // namespace equation
} // namespace hwpimg
