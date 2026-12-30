// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.equation.EqToken
//
// [한글] 수식 스크립트의 낱말.
//
// One token of an HWP equation script.
#pragma once

#include <cstdint>
#include <string>

namespace hwpimg {
namespace equation {

struct EqToken {
    static constexpr int32_t END = 0;
    static constexpr int32_t WORD = 1;     // run of Latin letters: command or identifier
    static constexpr int32_t NUMBER = 2;   // digits with an optional decimal point
    static constexpr int32_t SYMBOL = 3;   // any other single character (or a two-character operator)
    static constexpr int32_t QUOTED = 4;   // "text"
    static constexpr int32_t LBRACE = 5;
    static constexpr int32_t RBRACE = 6;
    static constexpr int32_t SUP = 7;      // ^
    static constexpr int32_t SUB = 8;      // _
    static constexpr int32_t SPACE = 9;    // ~ (wide) or ` (narrow)
    static constexpr int32_t NEWLINE = 10; // #
    static constexpr int32_t ALIGN = 11;   // &

    int32_t type = END;
    std::u16string text;
    bool spaceBefore = false;  // white space stands before the token
};

} // namespace equation
} // namespace hwpimg
