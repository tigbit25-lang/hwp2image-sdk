// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.render.Device
//
// [한글] 그리기 대상 (비트맵 또는 벡터 PDF) 의 공통 인터페이스.
//
// Drawing target for the page renderer. Takes coordinates in HWPUNIT
// (1/7200 inch) and converts them to device pixels for one resolution.
// Keeps a stack of clip rectangles. A device made with a VectorSink sends
// shapes, images and glyphs to the sink instead (vector PDF); `dpi` then only
// sets the size of hairlines and of effects drawn as pictures.
#pragma once

#include "hwpimg/font/FontSet.h"
#include "hwpimg/font/GlyphCache.h"
#include "hwpimg/raster/AlphaMask.h"
#include "hwpimg/raster/Bitmap.h"
#include "hwpimg/raster/Canvas.h"
#include "hwpimg/raster/Path.h"
#include "hwpimg/render/VectorSink.h"

#include <cstdint>
#include <vector>

namespace hwpimg {
namespace render {

class Device {
public:
    /// Line types (HWP border line numbering).
    static constexpr int32_t LINE_NONE = 0;
    static constexpr int32_t LINE_SOLID = 1;
    static constexpr int32_t LINE_DASH = 2;
    static constexpr int32_t LINE_DOT = 3;
    static constexpr int32_t LINE_DASH_DOT = 4;
    static constexpr int32_t LINE_DASH_DOT_DOT = 5;
    static constexpr int32_t LINE_LONG_DASH = 6;
    static constexpr int32_t LINE_CIRCLE = 7;
    static constexpr int32_t LINE_DOUBLE = 8;
    static constexpr int32_t LINE_THIN_THICK = 9;
    static constexpr int32_t LINE_THICK_THIN = 10;
    static constexpr int32_t LINE_THIN_THICK_THIN = 11;
    /// [한글] 점선·파선 한 주기가 이 화소 수보다 짧으면 1화소 점으로 촘촘하게 그린다.
    /// Patterns with a shorter period (pixels) are drawn as one-pixel dots.
    static constexpr double PATTERN_MIN_PERIOD = 4.0;

    Device(raster::Bitmap& target, font::GlyphCache& glyphs, double dpi);
    Device(VectorSink& sink, font::GlyphCache& glyphs, double dpi);

    /// True when drawing goes to a VectorSink.
    bool isVector() const { return sink_ != nullptr; }

    /// Device pixels per HWPUNIT.
    double scale() const { return scale_; }
    double toPx(double hu) const { return hu * scale_; }
    raster::Canvas& canvas() { return canvas_; }
    font::GlyphCache& glyphs() { return glyphs_; }

    void fillRect(double x, double y, double w, double h, int32_t argb);
    /// [한글] 비트맵에 그릴 때 좌표를 가장 가까운 화소 경계로 옮긴다 (벡터 출력은 그대로).
    /// Moves a coordinate to the nearest pixel edge when drawing to a bitmap; unchanged for vector output.
    double snap(double v) const;
    /// Fills a box with a gradient. `colors` are ARGB from the centre outwards; type 1 linear
    /// (angle 0 runs upwards, 90 to the right), others radial around the centre (percent of the box).
    void fillGradient(double x, double y, double w, double h, const std::vector<int32_t>& colors, int32_t type,
                      int32_t angle, int32_t centerX, int32_t centerY);
    /// Like fillGradient, limited to the inside of `path` (HWPUNIT); `opacity` 0..255.
    void fillGradientPath(const raster::Path& path, double x, double y, double w, double h,
                          const std::vector<int32_t>& colors, int32_t type, int32_t angle, int32_t centerX,
                          int32_t centerY, int32_t opacity);
    /// Fills a path given in HWPUNIT.
    void fillPath(const raster::Path& path, int32_t argb);
    /// Draws a character turned a quarter to the right: its baseline runs down from (x, y).
    /// [한글] 오른쪽으로 눕힌 글자를 그린다. 기준선은 (x, y) 에서 아래로 간다.
    void drawCharTurned(const font::FontSet& fonts, int32_t codePoint, double x, double y, double size, double scaleX,
                        int32_t argb);
    /// Same with a fill rule (raster::Rasterizer::NONZERO or EVEN_ODD).
    void fillPath(const raster::Path& path, int32_t argb, int32_t fillRule);
    /// Draws a line `width` HWPUNIT wide (at least one pixel) in one of the LINE_* styles.
    void drawLine(double x1, double y1, double x2, double y2, double width, int32_t argb, int32_t type);
    /// Draws the whole bitmap, or the source rectangle (pixels), into the destination box.
    void drawImage(const raster::Bitmap& image, double sx, double sy, double sw, double sh,
                   double x, double y, double w, double h);
    /// Draws one character with its pen at (x, baseline). Size in HWPUNIT. Returns the advance in HWPUNIT.
    /// `advance` is the room the layout gives the character (vector output uses it for text
    /// copy); 0 when the caller has none.
    double drawChar(const font::FontSet& fonts, int32_t codePoint, double x, double baseline, double size,
                    double scaleX, int32_t argb, double advance = 0);

    /// [한글] 글자 모양만 칠한다 (글자 층에는 넣지 않음). 그림자·양각처럼 같은 글자를 겹쳐 그릴 때 쓴다.
    /// Fills only the shape of a character, leaving it out of the text layer: for shadows and relief.
    void fillCharShape(const font::FontSet& fonts, int32_t codePoint, double x, double baseline, double size,
                       double scaleX, int32_t argb);
    /// [한글] 외곽선 글자: 속은 희고 둘레만 `width` 굵기의 선으로 그린다. 글자는 글자 층에 남는다.
    /// Draws a character as an outline, `width` HWPUNIT thick, with a white inside.
    void drawCharOutline(const font::FontSet& fonts, int32_t codePoint, double x, double baseline, double size,
                         double scaleX, int32_t argb, double width, int32_t type, double advance);

    /// Intersects the clip with a rectangle; undo with popClip().
    void pushClip(double x, double y, double w, double h);
    void popClip();

    /// Width in HWPUNIT of a border line width index (0 = 0.1 mm ... 15 = 5 mm).
    static double borderWidth(int32_t index);

    /// Glyph audit for layout checks (tools only; off by default). While `enabled`, every
    /// character the raster path draws is recorded with its box in pixels, and whether the clip
    /// hid it entirely. Per thread. (Java: a ThreadLocal.)
    /// [한글] 배치 점검용 글자 기록 (도구 전용, 기본은 꺼짐). 켜져 있으면 래스터로 그린 글자마다 화소 상자와
    /// 자르기 영역에 완전히 가려졌는지를 남긴다. 칸 밖으로 잘린 글자나 겹쳐 찍힌 글자를 찾는 데 쓴다.
    struct GlyphAudit {
        bool enabled = false;
        struct Box {
            float x0, y0, x1, y1;
            int32_t codePoint;
            bool clipped;
            bool cut;  // 자르기 영역 위·아래 끝이 글자를 가로질러 일부만 보임 (나뉜 줄이 두 번 찍히는 경우)
        };
        std::vector<Box> boxes;
    };
    static GlyphAudit& audit();

private:
    void gradient(double x, double y, double w, double h, const std::vector<int32_t>& colors, int32_t type,
                  int32_t angle, int32_t centerX, int32_t centerY, const raster::AlphaMask* mask, int32_t opacity);
    void solidLine(double x1, double y1, double x2, double y2, double widthPx, int32_t argb);
    void patternLine(double x1, double y1, double x2, double y2, double widthPx, int32_t argb,
                     const std::vector<double>& pattern);

    void vectorLine(double x1, double y1, double x2, double y2, double width, int32_t argb, int32_t type);
    void vectorGradient(const raster::Path* path, double x, double y, double w, double h,
                        const std::vector<int32_t>& colors, int32_t type, int32_t angle, int32_t centerX,
                        int32_t centerY, int32_t opacity);

    raster::Bitmap unused_{1, 1, 0};  // canvas target of a vector device
    raster::Canvas canvas_;
    VectorSink* sink_ = nullptr;
    font::GlyphCache& glyphs_;
    double scale_;
    std::vector<int32_t> clips_;
    // [한글] 벡터 출력(sink_)에서 쌓인 사각 자르기 영역 (HWPUNIT, x0 y0 x1 y1 네 개씩).
    // 자르기 영역 밖의 글자는 PDF 글자 층에 넣지 않는다.
    std::vector<double> sinkClips_;
};

} // namespace render
} // namespace hwpimg
