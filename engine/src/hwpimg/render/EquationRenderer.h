// Java mapping: hwpimg.render.EquationRenderer
//
// Draws an equation object: parses its script, lays it out and fits the
// result into the object's box with the stored baseline.
#pragma once

#include "hwpimg/model/Document.h"
#include "hwpimg/render/Device.h"
#include "hwpimg/render/RenderContext.h"

namespace hwpimg {
namespace render {

class EquationRenderer {
public:
    static void draw(RenderContext& ctx, Device& dev, const model::EquationControl& eq, double x, double y);
};

} // namespace render
} // namespace hwpimg
