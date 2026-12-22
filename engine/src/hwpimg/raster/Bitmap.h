// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.raster.Bitmap
//
// [한글] ARGB 비트맵.
//
// 32-bit ARGB image (0xAARRGGBB per pixel, not premultiplied), rows top to bottom.
// Stored as int32_t so it maps directly to a Java int[].
#pragma once

#include <cstdint>
#include <memory>
#include <vector>

namespace hwpimg {
namespace raster {

class Bitmap {
public:
    Bitmap(int32_t width, int32_t height, int32_t fillArgb);

    int32_t width() const { return width_; }
    int32_t height() const { return height_; }

    int32_t get(int32_t x, int32_t y) const { return pixels_[static_cast<size_t>(y) * width_ + x]; }
    void set(int32_t x, int32_t y, int32_t argb) {
        jpeg_.reset();
        pixels_[static_cast<size_t>(y) * width_ + x] = argb;
    }

    const std::vector<int32_t>& pixels() const { return pixels_; }
    /// Writable pixels: the bitmap no longer matches its JPEG source afterwards.
    std::vector<int32_t>& pixels() {
        jpeg_.reset();
        return pixels_;
    }

    /// The JPEG file this bitmap was decoded from, when it can be embedded in a PDF as it is
    /// (8-bit greyscale or YCbCr); null otherwise or once the pixels were changed.
    const std::shared_ptr<const std::vector<uint8_t>>& jpegSource() const { return jpeg_; }
    void setJpegSource(std::shared_ptr<const std::vector<uint8_t>> jpeg) { jpeg_ = std::move(jpeg); }

    /// Packs 0..255 components into 0xAARRGGBB as a signed int (Java int).
    static int32_t argb(int32_t a, int32_t r, int32_t g, int32_t b) {
        int64_t v = (static_cast<int64_t>(a & 0xFF) << 24) | ((r & 0xFF) << 16) | ((g & 0xFF) << 8) | (b & 0xFF);
        return static_cast<int32_t>(v >= 0x80000000LL ? v - 0x100000000LL : v);
    }

    /// True when every pixel has alpha 0xFF.
    bool isOpaque() const;

    /// Largest bitmap the engine will allocate (about 400 MB of pixels).
    static const int64_t MAX_PIXELS = 100LL * 1000 * 1000;

private:
    int32_t width_;
    int32_t height_;
    std::vector<int32_t> pixels_;
    std::shared_ptr<const std::vector<uint8_t>> jpeg_;
};

} // namespace raster
} // namespace hwpimg
