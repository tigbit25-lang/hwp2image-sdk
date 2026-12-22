// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.hwp3.Johab
//
// [한글] 조합형 한글 코드를 유니코드로 바꾼다.
//
// HWP 3.x stores text as 16-bit "hchar" codes: KSSM johab (상용조합형) Hangul with the
// top bit set, johab-coded symbols and hanja (converted to KS X 1001 and decoded with
// the CP949 table), and Hancom's private 0x0080-0x7FFF area for symbols and hanja laid
// out by KS X 1001 rows.
#pragma once

#include <cstdint>
#include <string>

namespace hwpimg {
namespace hwp3 {

class Johab {
public:
    /// Appends the UTF-16 text of one hchar to `out`. Returns false (and appends nothing)
    /// for codes with no known mapping. Syllables with arae-a become old Hangul jamo.
    static bool decode(int32_t ch, std::u16string& out);

    /// kchar string: ASCII bytes and big-endian johab pairs, NUL terminated.
    static std::u16string decodeKchar(const uint8_t* data, size_t length);
    /// hchar array (little-endian 16-bit codes), NUL terminated.
    static std::u16string decodeHchar(const uint8_t* data, size_t length);
};

} // namespace hwp3
} // namespace hwpimg
