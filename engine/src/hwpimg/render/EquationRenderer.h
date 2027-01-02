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

    /// [한글] 줄 배치가 저장되지 않은 문단의 수식은 한글이 크기를 다시 잰다. 저장된 상자가 글에 맞지 않으면(다른 프로그램이 대충 적은 값)
    /// 조판한 크기로 바꾼 상자를 ctx 에 적어 두고, 아니면 저장된 상자를 그대로 쓴다.
    /// Hancom measures equations again in paragraphs without stored lines. A stored box that does not suit the
    /// script (written by other programs) is replaced by the laid-out size, kept in the context.
    static const model::ObjectPlacement* refit(RenderContext& ctx, const model::EquationControl& eq);
};

} // namespace render
} // namespace hwpimg
