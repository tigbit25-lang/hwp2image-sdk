// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.render.TableGeometry
//
// [한글] 표의 열/행 경계 위치.
//
// Column and row boundaries of a table, in HWPUNIT from its top-left corner.
#pragma once

#include <vector>

namespace hwpimg {
namespace render {

class TableGeometry {
public:
    std::vector<double> colX;  // cols + 1 boundaries
    std::vector<double> rowY;  // rows + 1 boundaries
    // [한글] 행마다, 걸친 칸의 저장 높이를 채우려고 내용보다 키운 높이 (비어 있으면 모두 0).
    // Per row: height added only to reach a spanning cell's stored height (empty: all 0).
    std::vector<double> spare;
    // [한글] 칸마다, 앞 쪽들에서 자기 조각보다 더 쓴 높이 (TableRenderer::settleSpans).
    // Per cell: height used on earlier pages beyond its slices there.
    std::vector<double> taken;
};

} // namespace render
} // namespace hwpimg
