// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.metafile.WmfPlayer
//
// [한글] WMF 그림을 그린다.
//
// Plays a Windows Metafile (WMF, with or without the placeable header) into a
// box on the page: pens, brushes, fonts, lines, polygons, rectangles,
// ellipses, arcs, text and device-independent bitmaps.
#pragma once

#include "hwpimg/render/Device.h"
#include "hwpimg/render/RenderContext.h"

#include <cstdint>
#include <vector>

namespace hwpimg {
namespace metafile {

class WmfPlayer {
public:
    static constexpr uint32_t PLACEABLE_KEY = 0x9AC6CDD7u;
    /// Most records played from one metafile.
    static constexpr int32_t MAX_RECORDS = 2000000;

    static bool isWmf(const std::vector<uint8_t>& data);
    static void play(render::RenderContext& ctx, render::Device& dev, const std::vector<uint8_t>& data, double x,
                     double y, double w, double h);
};

} // namespace metafile
} // namespace hwpimg
