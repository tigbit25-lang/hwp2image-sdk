// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.equation.EqTokenizer
//
// [한글] 수식 스크립트를 낱말로 나눈다.
//
// Splits an HWP equation script into tokens. Blanks only separate tokens;
// spacing in the output comes from ~ and `.
#pragma once

#include "hwpimg/equation/EqToken.h"

#include <string>
#include <vector>

namespace hwpimg {
namespace equation {

class EqTokenizer {
public:
    static std::vector<EqToken> tokenize(const std::u16string& script);

private:
    static bool isLetter(char16_t c);
    static bool isDigit(char16_t c);
    static bool isHangul(char16_t c);
};

} // namespace equation
} // namespace hwpimg
