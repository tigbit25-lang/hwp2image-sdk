// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// imgtest: writes a synthetic test page in every output format, for checking the encoders
// with external viewers.   imgtest <output-dir> [width height]
#include "hwpimg/HwpException.h"
#include "hwpimg/api/ImageExporter.h"
#include "hwpimg/io/FileUtil.h"
#include "hwpimg/raster/Bitmap.h"

#include <cstdio>
#include <cstdlib>
#include <string>

using namespace hwpimg;

namespace {

/// Gradients, thin lines, a checkerboard, solid boxes and a translucent band.
raster::Bitmap testPattern(int32_t w, int32_t h, int32_t variant) {
    raster::Bitmap b(w, h, -1);
    for (int32_t y = 0; y < h; y++) {
        for (int32_t x = 0; x < w; x++) {
            int32_t r = x * 255 / (w - 1);
            int32_t g = y * 255 / (h - 1);
            int32_t bl = (variant * 80 + (x + y) / 4) & 0xFF;
            int32_t argb = static_cast<int32_t>(0xFF000000u | static_cast<uint32_t>(r << 16) | static_cast<uint32_t>(g << 8) | static_cast<uint32_t>(bl));
            if (y > h / 2) {
                bool dark = ((x / 8) + (y / 8)) % 2 == 0;
                argb = dark ? static_cast<int32_t>(0xFF202020u) : -1;
            }
            if (x % 50 == 0 || y % 50 == 0) argb = static_cast<int32_t>(0xFF000000u);
            b.set(x, y, argb);
        }
    }
    for (int32_t y = h / 8; y < h / 4; y++) {
        for (int32_t x = w / 8; x < w / 3; x++) b.set(x, y, static_cast<int32_t>(0xFFE03020u));
    }
    return b;
}

void save(const std::string& path, const std::vector<uint8_t>& data) {
    io::FileUtil::writeAll(path, data);
    std::printf("%s (%d bytes)\n", path.c_str(), static_cast<int>(data.size()));
}

} // namespace

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: imgtest <output-dir> [width height]\n");
        return 2;
    }
    std::string dir = argv[1];
    int32_t w = argc > 3 ? std::atoi(argv[2]) : 640;
    int32_t h = argc > 3 ? std::atoi(argv[3]) : 480;
    try {
        raster::Bitmap page = testPattern(w, h, 0);
        api::RenderOptions o;
        o.dpi = 150;
        o.format = api::ImageFormat::Png;
        save(dir + "/test.png", api::ImageExporter::encode(page, o));
        o.format = api::ImageFormat::Jpeg;
        for (int32_t q : {50, 90, 100}) {
            o.jpegQuality = q;
            save(dir + "/test_q" + std::to_string(q) + ".jpg", api::ImageExporter::encode(page, o));
        }
        const char* names[3] = {"none", "lzw", "packbits"};
        for (int32_t c = 0; c < 3; c++) {
            o.format = api::ImageFormat::Tiff;
            o.tiffCompression = c;
            api::ImageExporter tiff(o);
            for (int32_t p = 0; p < 3; p++) tiff.addPage(testPattern(w, h, p));
            save(dir + "/test_" + names[c] + ".tif", tiff.finish());
        }
        o.format = api::ImageFormat::Pdf;
        api::ImageExporter pdf(o);
        for (int32_t p = 0; p < 3; p++) pdf.addPage(testPattern(w, h, p));
        save(dir + "/test.pdf", pdf.finish());
        return 0;
    } catch (const HwpException& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
}
