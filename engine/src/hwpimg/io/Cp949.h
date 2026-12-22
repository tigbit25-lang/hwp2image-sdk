// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.io.Cp949
//
// [한글] CP949(완성형) 와 유니코드 변환.
//
// Decodes code page 949 (Korean Windows ANSI, a superset of EUC-KR) to UTF-16.
#pragma once

#include <cstddef>
#include <cstdint>
#include <string>

namespace hwpimg {
namespace io {

class Cp949 {
public:
    static constexpr int32_t TABLE_SIZE = 126 * 190;

    /// Decodes `length` bytes. Unmapped pairs become U+FFFD; a NUL ends the text.
    static std::u16string decode(const uint8_t* data, size_t length);
    /// One double-byte code (lead, trail) to its UTF-16 unit, 0 when unmapped.
    static char16_t map(int32_t lead, int32_t trail);
    /// UTF-16 글자열을 CP949 바이트로. 없는 글자는 '?'.
    static std::string encode(const std::u16string& text);

private:
    static const uint16_t TABLE[TABLE_SIZE];
};

} // namespace io
} // namespace hwpimg
