// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.render.LineBreaker
//
// [한글] 저장된 줄 정보가 없거나 맞지 않는 문단의 줄을 나눈다.
//
// Breaks a paragraph into lines when the file carries no stored line
// segments (some HWPX writers omit them). Greedy: breaks after spaces,
// or between characters when a word does not fit. Vertical positions
// start at the paragraph's spacing-before and grow by line height plus
// line spacing.
#pragma once

#include "hwpimg/model/Document.h"

#include <vector>

namespace hwpimg {
namespace render {

class RenderContext;

class LineBreaker {
public:
    static std::vector<model::LineSeg> breakLines(RenderContext& ctx, const model::Paragraph& para, double width);
    /// [한글] 줄을 나누는 자리는 주어진 시작 위치(저장된 줄 정보)를 그대로 쓰고, 줄 높이와 세로 위치만 새로 잰다.
    /// Keeps the given line starts (from stored lines) and measures heights and positions again.
    static std::vector<model::LineSeg> breakLines(RenderContext& ctx, const model::Paragraph& para, double width,
                                                  const std::vector<int32_t>* starts);

    /// Line spacing added after a line of height `lineHeight` for a paragraph shape.
    static double lineSpacing(const model::ParaShape& ps, double lineHeight);
    // True when a line may end just before text[k], given the paragraph's break units.
    static bool canBreakBefore(const std::u16string& text, size_t k, int32_t latinUnit, int32_t otherUnit);
};

} // namespace render
} // namespace hwpimg
