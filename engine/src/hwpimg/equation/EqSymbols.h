// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.equation.EqSymbols
//
// [한글] 수식 기호 이름과 유니코드 글자 대응표.
//
// Names of the HWP equation language: symbols (Greek letters, operators,
// arrows), big operators and function names.
#pragma once

#include <cstdint>
#include <string>

namespace hwpimg {
namespace equation {

class EqSymbols {
public:
    // Spacing classes.
    static constexpr int32_t ORD = 0;
    static constexpr int32_t BIN = 1;
    static constexpr int32_t REL = 2;
    static constexpr int32_t OPEN = 3;
    static constexpr int32_t CLOSE = 4;
    static constexpr int32_t PUNCT = 5;

    /// Symbol for a name (Hancom spelling rules: Greek letters by case, other names
    /// case-insensitive). Returns false when the name is not a symbol.
    static bool lookup(const std::u16string& name, std::u16string& value, int32_t& cls);
    /// Big operator (sum, int, ...): its character and whether limits go to the side.
    static bool bigOperator(const std::u16string& name, std::u16string& value, bool& sideLimits);
    /// Function names drawn upright (sin, log, lim, ...).
    static bool isFunction(const std::u16string& name);
    /// Length of the function name a word such as "logx" starts with, 0 when there is none.
    static size_t gluedFunction(const std::u16string& name);
    /// Spacing class of a single character typed directly.
    static int32_t classOf(const std::u16string& ch);
    static std::u16string upper(const std::u16string& s);
};

} // namespace equation
} // namespace hwpimg
