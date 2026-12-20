// Java mapping: hwpimg.equation.EqTokenizer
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
};

} // namespace equation
} // namespace hwpimg
