// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.render.EquationRenderer
//
// [한글] 수식을 그린다.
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
