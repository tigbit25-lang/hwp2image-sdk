// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.metafile.EmfPlayer
//
// [한글] EMF 그림을 그린다.
//
// Plays an Enhanced Metafile (EMF) into a box on the page: world transform,
// window/viewport mapping, paths, pens, brushes, fonts, Unicode text and
// device-independent bitmaps. EMF+ records in comments are skipped; the GDI
// records that dual EMF+ files carry are drawn.
#pragma once

#include "hwpimg/render/Device.h"
#include "hwpimg/render/RenderContext.h"

#include <cstdint>
#include <vector>

namespace hwpimg {
namespace metafile {

class EmfPlayer {
public:
    static constexpr int32_t MAX_RECORDS = 2000000;

    static bool isEmf(const std::vector<uint8_t>& data);
    static void play(render::RenderContext& ctx, render::Device& dev, const std::vector<uint8_t>& data, double x,
                     double y, double w, double h);
};

} // namespace metafile
} // namespace hwpimg
