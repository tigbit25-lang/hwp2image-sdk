// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.font.SymbolShapes
//
// [한글] 내장 글꼴에 없는 한컴 사용자 영역 기호와 기하 도형을 직접 그리는 표.
//
// Shapes and widths, measured in Hancom PDF output, of symbols no bundled font has.
#pragma once

#include "hwpimg/raster/Path.h"

#include <cstdint>

namespace hwpimg {
namespace font {

class SymbolShapes {
public:
    /// [한글] 이 표에 있는 기호인지. True when `codePoint` has a shape here.
    static bool has(int32_t codePoint);

    /// [한글] 글자 폭 (1000 단위). 표에 없으면 -1. Advance in 1/1000 em, or -1.
    static int32_t width(int32_t codePoint);

    /// [한글] 기호의 채우기 패스 (NONZERO). 세로는 기준선에서 잰다.
    /// Fill path (nonzero) with the pen at `x` on `baseline`.
    static raster::Path path(int32_t codePoint, double x, double baseline, double em, double scaleX);
};

} // namespace font
} // namespace hwpimg
