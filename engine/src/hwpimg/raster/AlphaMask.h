// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.raster.AlphaMask
//
// [한글] 오려내기용 투명도 가면.
//
// 8-bit coverage image placed at (x, y) in device pixels. Produced by the
// rasterizer and composited onto a Bitmap by Canvas.
#pragma once

#include <cstdint>
#include <vector>

namespace hwpimg {
namespace raster {

class AlphaMask {
public:
    AlphaMask() : x_(0), y_(0), width_(0), height_(0) {}
    AlphaMask(int32_t x, int32_t y, int32_t width, int32_t height)
        : x_(x), y_(y), width_(width), height_(height),
          alpha_(static_cast<size_t>(width) * static_cast<size_t>(height), 0) {}

    int32_t x() const { return x_; }
    int32_t y() const { return y_; }
    int32_t width() const { return width_; }
    int32_t height() const { return height_; }
    bool isEmpty() const { return width_ <= 0 || height_ <= 0; }

    /// Coverage 0..255.
    int32_t get(int32_t px, int32_t py) const { return alpha_[static_cast<size_t>(py) * width_ + px] & 0xFF; }
    void set(int32_t px, int32_t py, int32_t value) {
        alpha_[static_cast<size_t>(py) * width_ + px] = static_cast<uint8_t>(value);
    }

private:
    int32_t x_;
    int32_t y_;
    int32_t width_;
    int32_t height_;
    std::vector<uint8_t> alpha_;
};

} // namespace raster
} // namespace hwpimg
