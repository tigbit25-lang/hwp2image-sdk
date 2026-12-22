// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.metafile.OlePreview
//
// [한글] OLE 개체(차트 등)의 미리보기 그림을 꺼낸다.
//
// Finds the picture an embedded OLE object (chart, spreadsheet ...) keeps for
// display: the cached presentation in "\x02OlePres000" (a WMF, an EMF or a DIB),
// or an image file wrapped in "\x01Ole10Native".
#pragma once

#include <cstdint>
#include <vector>

namespace hwpimg {
namespace metafile {

class OlePreview {
public:
    /// True when `data` is an OLE compound file (optionally after a 4-byte length).
    static bool isOle(const std::vector<uint8_t>& data);
    /// The preview: WMF (with metafile header), EMF, packed DIB or image file bytes. Empty when none.
    static std::vector<uint8_t> extract(const std::vector<uint8_t>& data);
};

} // namespace metafile
} // namespace hwpimg
