// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.io.Cp949
#include "hwpimg/io/Cp949.h"

#include <vector>

namespace hwpimg {
namespace io {

// [한글] CP949(확장 완성형) 2바이트 → 유니코드. 범위 밖이나 정의 없는 코드는 0.
char16_t Cp949::map(int32_t lead, int32_t trail) {
    if (lead < 0x81 || lead > 0xFE || trail < 0x41 || trail > 0xFE) return 0;
    return static_cast<char16_t>(TABLE[(lead - 0x81) * 190 + (trail - 0x41)]);
}

// [한글] CP949 바이트열 → UTF-16. ASCII 는 그대로, 정의 없는 2바이트는 U+FFFD.
std::u16string Cp949::decode(const uint8_t* data, size_t length) {
    std::u16string out;
    out.reserve(length);
    for (size_t i = 0; i < length; i++) {
        int32_t b = data[i];
        if (b == 0) break;
        if (b < 0x80) {
            out.push_back(static_cast<char16_t>(b));
            continue;
        }
        if (i + 1 < length) {
            char16_t c = map(b, data[i + 1]);
            if (c != 0) {
                out.push_back(c);
                i++;
                continue;
            }
        }
        out.push_back(u'\uFFFD');
    }
    return out;
}

// [한글] UTF-16 → CP949 (암호 키 만들기 등). 표에 없는 글자는 '?'.
std::string Cp949::encode(const std::u16string& text) {
    // 역표: UTF-16 -> 두 바이트 코드. 정적 지역 변수 초기화는 스레드 안전하다.
    struct Reverse {
        std::vector<uint16_t> code;
        Reverse() : code(0x10000, 0) {
            for (int32_t i = TABLE_SIZE - 1; i >= 0; i--) {
                uint16_t u = TABLE[i];
                if (u == 0) continue;
                int32_t lead = 0x81 + i / 190, trail = 0x41 + i % 190;
                code[u] = static_cast<uint16_t>((lead << 8) | trail);
            }
        }
    };
    static const Reverse reverse;
    std::string out;
    for (char16_t c : text) {
        if (c < 0x80) {
            out.push_back(static_cast<char>(c));
            continue;
        }
        uint16_t code = reverse.code[c];
        if (code == 0) {
            out.push_back('?');
            continue;
        }
        out.push_back(static_cast<char>(code >> 8));
        out.push_back(static_cast<char>(code & 0xFF));
    }
    return out;
}

} // namespace io
} // namespace hwpimg
