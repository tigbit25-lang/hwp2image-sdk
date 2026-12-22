// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.io.Cp949
#include "hwpimg/io/Cp949.h"

namespace hwpimg {
namespace io {

char16_t Cp949::map(int32_t lead, int32_t trail) {
    if (lead < 0x81 || lead > 0xFE || trail < 0x41 || trail > 0xFE) return 0;
    return static_cast<char16_t>(TABLE[(lead - 0x81) * 190 + (trail - 0x41)]);
}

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

} // namespace io
} // namespace hwpimg
