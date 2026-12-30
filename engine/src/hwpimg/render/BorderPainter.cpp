// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/render/BorderPainter.h"

#include <algorithm>
#include <cmath>

namespace hwpimg {
namespace render {

namespace {
// [한글] 테두리와 배경 채우기. 크기 정보가 없는 그림은 96dpi(화소당 75 HWPUNIT)로 본다. 타일·빗금 개수 상한은 거대한 반복을 막는다.
const double HWPUNIT_PER_PIXEL = 75.0;  // images without a size of their own: 96 dpi
const int32_t MAX_TILES = 400;           // per direction
const double HATCH_GAP = 425;            // HWPUNIT between hatch lines (about 1.5 mm)
const int32_t MAX_HATCH_LINES = 2000;

// [한글] 색의 알파를 opacity(0~255)로 바꾼다.
int32_t withOpacity(int32_t argb, int32_t opacity) {
    return raster::Bitmap::argb(opacity, (argb >> 16) & 0xFF, (argb >> 8) & 0xFF, argb & 0xFF);
}
}

// [한글] 무늬 채우기: 0 가로줄, 1 세로줄, 2 / 빗금, 3 \ 빗금, 4 격자, 5 대각 격자. 줄 간격 약 1.5mm, 굵기 1화소.
void BorderPainter::hatch(Device& dev, int32_t type, int32_t argb, double x, double y, double w, double h) {
    if (w <= 0 || h <= 0) return;
    double lineWidth = 1.0 / dev.scale();  // one device pixel
    dev.pushClip(x, y, w, h);
    auto lines = [&](double dx, double dy) {
        // Lines along (dx, dy) spaced HATCH_GAP apart across the box.
        double nx = -dy;
        double ny = dx;
        double lo = std::min({0.0, w * nx, h * ny, w * nx + h * ny});
        double hi = std::max({0.0, w * nx, h * ny, w * nx + h * ny});
        double len = w + h;
        int32_t count = 0;
        for (double d = std::ceil(lo / HATCH_GAP) * HATCH_GAP; d <= hi && count < MAX_HATCH_LINES; d += HATCH_GAP, count++) {
            double cx = x + nx * d;
            double cy = y + ny * d;
            dev.drawLine(cx - dx * len, cy - dy * len, cx + dx * len, cy + dy * len, lineWidth, argb, Device::LINE_SOLID);
        }
    };
    const double r = std::sqrt(0.5);
    if (type == 0 || type == 4) lines(1, 0);
    if (type == 1 || type == 4) lines(0, 1);
    if (type == 2 || type == 5) lines(r, r);
    if (type == 3 || type == 5) lines(r, -r);
    dev.popClip();
}

// [한글] 채우기 종류 비트별로 차례로 그린다: 1 단색(+무늬, 투명도), 4 그러데이션, 2 그림(밝기·대비·효과 반영).
void BorderPainter::fill(RenderContext& ctx, Device& dev, const model::BorderFill& bf, double x, double y, double w,
                         double h) {
    if ((bf.fillType & 0x1) != 0) {
        int32_t opacity = 255 - std::max(0, std::min(255, bf.alpha));
        if (bf.backgroundColor != -1) dev.fillRect(x, y, w, h, withOpacity(RenderContext::colorRef(bf.backgroundColor), opacity));
        if (bf.patternType >= 0 && bf.patternType <= 5 && bf.patternColor != -1) {
            hatch(dev, bf.patternType, withOpacity(RenderContext::colorRef(bf.patternColor), opacity), x, y, w, h);
        }
    }
    if ((bf.fillType & 0x4) != 0 && bf.gradientColors.size() >= 2) {
        std::vector<int32_t> colors;
        for (int32_t c : bf.gradientColors) colors.push_back(RenderContext::colorRef(c));
        dev.fillGradient(x, y, w, h, colors, bf.gradientType, bf.gradientAngle, bf.gradientCenterX,
                         bf.gradientCenterY);
    }
    if ((bf.fillType & 0x2) != 0 && bf.imageBinDataId > 0) {
        std::shared_ptr<const raster::Bitmap> img = ctx.image(bf.imageBinDataId);
        if (img && (bf.imageBrightness != 0 || bf.imageContrast != 0 || bf.imageEffect != 0)) {
            raster::Bitmap adjusted = adjust(*img, bf.imageBrightness, bf.imageContrast, bf.imageEffect);
            drawImageFill(dev, adjusted, bf.imageMode, x, y, w, h);
        } else if (img) {
            drawImageFill(dev, *img, bf.imageMode, x, y, w, h);
        }
    }
}

// [한글] 그림 밝기(-100~100)·대비(-100~100)와 효과(1 회색조, 2 흑백)를 적용한 복사본.
raster::Bitmap BorderPainter::adjust(const raster::Bitmap& img, int32_t brightness, int32_t contrast,
                                     int32_t effect) {
    raster::Bitmap out(img.width(), img.height(), 0);
    double scale = (100.0 + std::max(-100, std::min(100, contrast))) / 100.0;
    double shift = std::max(-100, std::min(100, brightness)) * 1.28;
    auto clamp = [](double v) { return static_cast<int32_t>(std::max(0.0, std::min(255.0, std::round(v)))); };
    const std::vector<int32_t>& src = img.pixels();
    std::vector<int32_t>& dst = out.pixels();
    for (size_t i = 0; i < src.size(); i++) {
        int32_t p = src[i];
        int32_t a = (p >> 24) & 0xFF;
        double c[3] = {static_cast<double>((p >> 16) & 0xFF), static_cast<double>((p >> 8) & 0xFF),
                       static_cast<double>(p & 0xFF)};
        if (effect == 1 || effect == 2) {
            double grey = 0.299 * c[0] + 0.587 * c[1] + 0.114 * c[2];
            if (effect == 2) grey = grey >= 128 ? 255 : 0;
            c[0] = c[1] = c[2] = grey;
        }
        for (double& v : c) v = (v - 128) * scale + 128 + shift;
        dst[i] = raster::Bitmap::argb(a, clamp(c[0]), clamp(c[1]), clamp(c[2]));
    }
    return out;
}

// [한글] 그림 채우기 방식: 0~4 바둑판(전체/가로 위/가로 아래/세로 왼쪽/세로 오른쪽), 5 크기에 맞춰 늘리기,
// 6~14 원래 크기로 가운데/위/아래 x 가운데/왼쪽/오른쪽, 15 비율 유지하며 맞추기. 알 수 없는 값은 늘리기.
void BorderPainter::drawImageFill(Device& dev, const raster::Bitmap& img, int32_t mode, double x, double y, double w,
                                  double h) {
    double iw = img.width() * HWPUNIT_PER_PIXEL;
    double ih = img.height() * HWPUNIT_PER_PIXEL;
    if (mode == 5 || iw <= 0 || ih <= 0 || mode < 0 || mode > 15) {
        dev.drawImage(img, 0, 0, img.width(), img.height(), x, y, w, h);
        return;
    }
    dev.pushClip(x, y, w, h);
    if (mode == 15) {
        double s = std::min(w / iw, h / ih);
        dev.drawImage(img, 0, 0, img.width(), img.height(), x + (w - iw * s) / 2, y + (h - ih * s) / 2, iw * s, ih * s);
    } else if (mode <= 4) {
        // Tiles from the top-left corner, over the whole box or along one edge.
        double y0 = mode == 2 ? y + h - ih : y;
        double x0 = mode == 4 ? x + w - iw : x;
        int32_t nx = mode == 3 || mode == 4 ? 1 : static_cast<int32_t>(std::ceil(w / iw));
        int32_t ny = mode == 1 || mode == 2 ? 1 : static_cast<int32_t>(std::ceil(h / ih));
        for (int32_t j = 0; j < ny && j < MAX_TILES; j++) {
            for (int32_t i = 0; i < nx && i < MAX_TILES; i++) {
                dev.drawImage(img, 0, 0, img.width(), img.height(), x0 + i * iw, y0 + j * ih, iw, ih);
            }
        }
    } else {
        // [한글] 원래 크기가 상자보다 큰 쪽은 상자 크기로 줄인다 (m043 보기 상자의 한컴 2024 PDF).
        // A side larger than the box is reduced to the box.
        iw = std::min(iw, w);
        ih = std::min(ih, h);
        // Original size: 6-8 centred horizontally, 9-11 left, 12-14 right; centre, top, bottom.
        int32_t col = mode <= 8 ? 1 : (mode <= 11 ? 0 : 2);
        int32_t row = (mode - 6) % 3;  // 0 centre, 1 top, 2 bottom
        double px = col == 0 ? x : (col == 1 ? x + (w - iw) / 2 : x + w - iw);
        double py = row == 1 ? y : (row == 0 ? y + (h - ih) / 2 : y + h - ih);
        dev.drawImage(img, 0, 0, img.width(), img.height(), px, py, iw, ih);
    }
    dev.popClip();
}

// [한글] 테두리 선 하나 (종류 0 은 없음).
void BorderPainter::line(Device& dev, const model::BorderLine& line, double x1, double y1, double x2, double y2) {
    if (line.type == 0) return;
    int32_t color = RenderContext::colorRef(line.color);
    if (line.color == -1) return;
    dev.drawLine(x1, y1, x2, y2, Device::borderWidth(line.width), color, line.type);
}

// [한글] 상자의 네 변과 대각선(/, \) 테두리를 그린다.
// [한글] 테두리 선 하나가 같은지 (선이 없으면 굵기·색은 보지 않는다).
static bool sameLine(const model::BorderLine& a, const model::BorderLine& b) {
    if (a.type == 0 || b.type == 0) return a.type == b.type;
    return a.type == b.type && a.width == b.width && a.color == b.color;
}

// [한글] 실제로 칠해지는 단색 배경 (색이 없음(0xFFFFFFFF)이거나 단색 비트가 없으면 -1).
static int64_t effectiveSolid(const model::BorderFill& f) {
    if ((f.fillType & 1) == 0 || f.backgroundColor == -1) return -1;
    return static_cast<uint32_t>(f.backgroundColor);
}

bool BorderPainter::sameLook(const model::BorderFill& a, const model::BorderFill& b) {
    if ((a.fillType & ~1LL) != 0 || (b.fillType & ~1LL) != 0) return false;
    if (!sameLine(a.left, b.left) || !sameLine(a.right, b.right) || !sameLine(a.top, b.top) ||
        !sameLine(a.bottom, b.bottom)) {
        return false;
    }
    if (effectiveSolid(a) != effectiveSolid(b)) return false;
    int32_t pa = (a.fillType & 1) != 0 ? a.patternType : -1;
    int32_t pb = (b.fillType & 1) != 0 ? b.patternType : -1;
    return pa == pb && (pa < 0 || a.patternColor == b.patternColor);
}

void BorderPainter::borders(Device& dev, const model::BorderFill& bf, double x, double y, double w, double h) {
    // [한글] 한컴 2024는 위·아래 가로선의 양 끝을 왼쪽·오른쪽 세로선 굵기의 절반만큼 늘려 모서리를 채운다
    // (세로선이 없음이어도 그 굵기 값으로). 세로선은 늘리지 않는다. 굵은 테두리 표에서 PDF로 확인.
    // Top and bottom lines reach half the left/right line width past the corners, as Hancom 2024
    // draws them (also when that side has no line); vertical lines are not extended.
    double el = Device::borderWidth(bf.left.width) / 2;
    double er = Device::borderWidth(bf.right.width) / 2;
    line(dev, bf.top, x - el, y, x + w + er, y);
    line(dev, bf.bottom, x - el, y + h, x + w + er, y + h);
    line(dev, bf.left, x, y, x, y + h);
    line(dev, bf.right, x + w, y, x + w, y + h);
    // Diagonals (attr bits 2-4 slash, 5-7 backslash).
    if (((bf.attr >> 2) & 0x7) != 0) line(dev, bf.diagonal, x, y + h, x + w, y);
    if (((bf.attr >> 5) & 0x7) != 0) line(dev, bf.diagonal, x, y, x + w, y + h);
}

} // namespace render
} // namespace hwpimg
