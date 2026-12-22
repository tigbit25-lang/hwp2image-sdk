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
};

} // namespace render
} // namespace hwpimg
