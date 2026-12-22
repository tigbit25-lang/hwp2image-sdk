// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// fonttest: draws a font specimen with the embedded fonts (and an optional
// font folder) to a PNG, for checking the TrueType reader and rasterizer.
//   fonttest <output.png> [font-dir]
#include "hwpimg/HwpException.h"
#include "hwpimg/api/ImageExporter.h"
#include "hwpimg/font/FontManager.h"
#include "hwpimg/font/TextPainter.h"
#include "hwpimg/io/FileUtil.h"
#include "hwpimg/raster/Canvas.h"

#include <chrono>
#include <cstdio>
#include <string>

using namespace hwpimg;

int main(int argc, char** argv) {
    if (argc < 2) {
        std::fprintf(stderr, "usage: fonttest <output.png> [font-dir]\n");
        return 2;
    }
    try {
        auto t0 = std::chrono::steady_clock::now();
        font::FontManager fonts;
        if (argc > 2) {
            int32_t faces = fonts.addFontDirectory(argv[2]);
            auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
            std::printf("faces in folder: %d (indexed in %lld ms)\n", faces, static_cast<long long>(ms));
        }

        raster::Bitmap page(1240, 1000, -1);
        raster::Canvas canvas(page);
        const int32_t black = raster::Bitmap::argb(255, 0, 0, 0);
        const std::u16string sample = u"한글 문서를 이미지로 변환합니다. HWP → PNG 1234 漢字 ①②③ ※";

        struct Line { const char16_t* face; bool bold; bool italic; double size; double scaleX; };
        const Line lines[] = {
            {u"함초롬바탕", false, false, 32, 1.0},
            {u"함초롬바탕", true, false, 32, 1.0},
            {u"함초롬돋움", false, false, 32, 1.0},
            {u"맑은 고딕", true, false, 32, 1.0},
            {u"바탕", false, true, 32, 1.0},
            {u"굴림", false, false, 32, 0.8},
            {u"HY헤드라인M", false, false, 32, 1.2},
            {u"함초롬바탕", false, false, 13.33, 1.0},
            {u"함초롬돋움", false, false, 13.33, 1.0},
            {u"함초롬바탕", false, false, 10, 1.0},
        };
        double y = 60;
        for (const Line& l : lines) {
            std::shared_ptr<font::FontSet> set = fonts.resolve(l.face, l.bold, l.italic);
            std::u16string label = std::u16string(l.face) + (l.bold ? u" 굵게" : u"") + (l.italic ? u" 기울임" : u"")
                + (l.scaleX != 1.0 ? u" 장평" : u"") + u": ";
            double x = font::TextPainter::drawText(canvas, fonts.glyphCache(), *fonts.resolve(u"돋움", false, false),
                                                   label, 20, y, 14, 1.0, 0, raster::Bitmap::argb(255, 0, 90, 200));
            font::TextPainter::drawText(canvas, fonts.glyphCache(), *set, sample, x + 8, y, l.size, l.scaleX, 0, black);
            y += l.size * 1.6 + 16;
        }
        // Colour, translucency and lines.
        canvas.fillRect(20.5, y, 600, 40, raster::Bitmap::argb(255, 230, 240, 255));
        canvas.drawLine(20, y + 50, 1200, y + 60, 1.5, raster::Bitmap::argb(255, 200, 0, 0));
        font::TextPainter::drawText(canvas, fonts.glyphCache(), *fonts.resolve(u"함초롬바탕", true, false),
                                    u"반투명 빨강 글자 위에 겹치기", 30, y + 30, 28, 1.0, 2,
                                    raster::Bitmap::argb(160, 220, 0, 0));

        api::RenderOptions o;
        o.format = api::ImageFormat::Png;
        io::FileUtil::writeAll(argv[1], api::ImageExporter::encode(page, o));
        auto ms = std::chrono::duration_cast<std::chrono::milliseconds>(std::chrono::steady_clock::now() - t0).count();
        std::printf("%s written in %lld ms\n", argv[1], static_cast<long long>(ms));
        return 0;
    } catch (const HwpException& e) {
        std::fprintf(stderr, "error: %s\n", e.what());
        return 1;
    }
}
