// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.api.TextSampleRenderer
//
// [한글] 시험용: 글꼴 이름으로 글자를 그려 실제로 쓰이는 글꼴을 확인한다.
//
// Draws plain text with a given font name, size and style onto a white image.
// Used by test tools to check fonts and output formats before page layout exists.
#pragma once

#include "hwpimg/api/RenderOptions.h"
#include "hwpimg/font/FontManager.h"
#include "hwpimg/raster/Bitmap.h"

#include <string>

namespace hwpimg {
namespace api {

class TextSampleRenderer {
public:
    /// Lines are separated by '\n'. The image fits the text with a margin of one em.
    static raster::Bitmap render(font::FontManager& fonts, const std::u16string& text,
                                 const std::u16string& faceName, double sizePt, bool bold, bool italic,
                                 const RenderOptions& options);
};

} // namespace api
} // namespace hwpimg
