// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.metafile.SvgPlayer
//
// [한글] SVG 그림을 그린다. 자주 쓰는 부분만 다룬다: svg(viewBox), g, rect, circle, ellipse, line,
// polyline, polygon, path(모든 명령), transform, fill/stroke/opacity, style 속성, 선형·원형 그러데이션
// (정지점 색의 평균으로 칠함). 글자(text)와 필터는 그리지 않는다.
//
// Plays an SVG picture into a box on the page: the common shapes, paths, transforms, fill,
// stroke and opacity. Gradients are painted with the average of their stops; text and filters
// are skipped.
#pragma once

#include "hwpimg/render/Device.h"

#include <cstdint>
#include <vector>

namespace hwpimg {
namespace metafile {

class SvgPlayer {
public:
    /// Most elements drawn from one picture.
    static constexpr int32_t MAX_ELEMENTS = 200000;

    static bool isSvg(const std::vector<uint8_t>& data);
    static void play(render::Device& dev, const std::vector<uint8_t>& data, double x, double y, double w, double h);
};

} // namespace metafile
} // namespace hwpimg
