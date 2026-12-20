// Java mapping: hwpimg.render.TableGeometry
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
