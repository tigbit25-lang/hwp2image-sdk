// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/raster/Canvas.h"

#include "hwpimg/raster/Rasterizer.h"

#include <algorithm>
#include <cmath>

namespace hwpimg {
namespace raster {

namespace {
// [한글] 바탕색 d 위에 argb 를 덮임(0~255) 비율로 섞은 색 (source-over 합성). 완전 불투명이면 그대로 쓴다.
int32_t blend(int32_t d, int32_t argb, int32_t coverage) {
    int32_t sa = ((argb >> 24) & 0xFF) * coverage;  // 0..255*255
    if (sa == 0) return d;
    int32_t sr = (argb >> 16) & 0xFF;
    int32_t sg = (argb >> 8) & 0xFF;
    int32_t sb = argb & 0xFF;
    if (sa == 255 * 255) return Bitmap::argb(255, sr, sg, sb);
    int32_t da = (d >> 24) & 0xFF;
    int32_t dr = (d >> 16) & 0xFF;
    int32_t dg = (d >> 8) & 0xFF;
    int32_t db = d & 0xFF;
    if (da == 255) {
        // Opaque background (nearly every pixel of a page): the total weight is always 255*255.
        const int32_t ONE = 255 * 255;
        int32_t rest = ONE - sa;
        return Bitmap::argb(255, (sr * sa + dr * rest + ONE / 2) / ONE, (sg * sa + dg * rest + ONE / 2) / ONE,
                            (sb * sa + db * rest + ONE / 2) / ONE);
    }
    // Straight-alpha source-over, in units of 1/(255*255).
    int32_t srcA = sa;                                 // alpha_s * 65025
    int32_t dstA = da * (255 * 255 - sa) / 255;        // alpha_d * (1 - alpha_s) * 65025
    int32_t outA = srcA + dstA;
    if (outA <= 0) return d;
    int32_t r = (sr * srcA + dr * dstA + outA / 2) / outA;
    int32_t g = (sg * srcA + dg * dstA + outA / 2) / outA;
    int32_t b = (sb * srcA + db * dstA + outA / 2) / outA;
    int32_t a = (outA + 127) / 255;
    if (a > 255) a = 255;
    return Bitmap::argb(a, r, g, b);
}
} // namespace

Canvas::Canvas(Bitmap& target)
    : target_(target), clipX0_(0), clipY0_(0), clipX1_(target.width()), clipY1_(target.height()) {}

// [한글] 비트맵 캔버스: 자르기 사각형 안에만 그린다. 자르기 설정 (비트맵 범위로 제한).
void Canvas::setClip(int32_t x0, int32_t y0, int32_t x1, int32_t y1) {
    clipX0_ = std::max(0, x0);
    clipY0_ = std::max(0, y0);
    clipX1_ = std::min(target_.width(), x1);
    clipY1_ = std::min(target_.height(), y1);
}

// [한글] 자르기를 비트맵 전체로.
void Canvas::resetClip() {
    setClip(0, 0, target_.width(), target_.height());
}

// [한글] 패스를 래스터화해 색으로 칠한다.
void Canvas::fillPath(const Path& path, int32_t fillRule, int32_t argb) {
    if (clipX1_ <= clipX0_ || clipY1_ <= clipY0_) return;
    AlphaMask mask = Rasterizer::fill(path, fillRule, clipX0_, clipY0_, clipX1_, clipY1_);
    fillMask(mask, argb);
}

// [한글] 사각형 채우기 (가장자리는 부분 덮임으로 안티앨리어싱).
void Canvas::fillRect(double x, double y, double w, double h, int32_t argb) {
    if (!(w > 0) || !(h > 0)) return;
    Path p;
    p.addRect(x, y, w, h);
    fillPath(p, Rasterizer::NONZERO, argb);
}

// [한글] 굵기 있는 선분 (사각형 패스로 채움).
void Canvas::drawLine(double x0, double y0, double x1, double y1, double width, int32_t argb) {
    double dx = x1 - x0;
    double dy = y1 - y0;
    double len = std::sqrt(dx * dx + dy * dy);
    if (!(len > 0) || !(width > 0)) return;
    double nx = -dy / len * width / 2;
    double ny = dx / len * width / 2;
    Path p;
    p.moveTo(x0 + nx, y0 + ny);
    p.lineTo(x1 + nx, y1 + ny);
    p.lineTo(x1 - nx, y1 - ny);
    p.lineTo(x0 - nx, y0 - ny);
    p.close();
    fillPath(p, Rasterizer::NONZERO, argb);
}

// [한글] 알파 마스크로 칠한다 (offset 만큼 옮겨서).
void Canvas::fillMask(const AlphaMask& mask, int32_t argb) {
    fillMaskAt(mask, 0, 0, argb);
}

void Canvas::fillMaskAt(const AlphaMask& mask, int32_t offsetX, int32_t offsetY, int32_t argb) {
    if (mask.isEmpty()) return;
    int32_t baseX = mask.x() + offsetX;
    int32_t baseY = mask.y() + offsetY;
    int32_t my0 = std::max(0, clipY0_ - baseY);
    int32_t my1 = std::min(mask.height(), clipY1_ - baseY);
    int32_t mx0 = std::max(0, clipX0_ - baseX);
    int32_t mx1 = std::min(mask.width(), clipX1_ - baseX);
    if (mx0 >= mx1 || my0 >= my1) return;
    std::vector<int32_t>& px = target_.pixels();
    int32_t width = target_.width();
    for (int32_t my = my0; my < my1; my++) {
        int32_t* row = px.data() + static_cast<size_t>(baseY + my) * width;
        for (int32_t mx = mx0; mx < mx1; mx++) {
            int32_t cov = mask.get(mx, my);
            if (cov != 0) row[baseX + mx] = blend(row[baseX + mx], argb, cov);
        }
    }
}

// [한글] 화소 하나에 색을 덮임(0~255) 비율로 섞는다.
void Canvas::blendPixel(int32_t x, int32_t y, int32_t argb, int32_t coverage) {
    target_.set(x, y, blend(target_.get(x, y), argb, coverage));
}

// [한글] 원본의 (sx,sy,sw,sh) 를 대상 (dx,dy,dw,dh) 로 늘리거나 줄여 그린다.
// 줄일 때는 원본 영역을 상자 필터(최대 8x8 표본)로 평균하고, 대상 가장자리는 부분 덮임으로 처리한다.
void Canvas::drawBitmap(const Bitmap& src, double sx, double sy, double sw, double sh,
                        double dx, double dy, double dw, double dh) {
    if (!(sw > 0) || !(sh > 0) || !(dw > 0) || !(dh > 0)) return;
    int32_t x0 = std::max(clipX0_, static_cast<int32_t>(std::floor(dx)));
    int32_t y0 = std::max(clipY0_, static_cast<int32_t>(std::floor(dy)));
    int32_t x1 = std::min(clipX1_, static_cast<int32_t>(std::ceil(dx + dw)));
    int32_t y1 = std::min(clipY1_, static_cast<int32_t>(std::ceil(dy + dh)));
    if (x1 <= x0 || y1 <= y0) return;
    double kx = sw / dw;  // source pixels per destination pixel
    double ky = sh / dh;
    int32_t sw0 = src.width();
    int32_t sh0 = src.height();
    const bool shrink = kx > 1.0 || ky > 1.0;
    // Box filter over the source footprint (sampled on a grid of at most 8 x 8).
    const int32_t nx = std::min(8, std::max(1, static_cast<int32_t>(std::ceil(kx))));
    const int32_t ny = std::min(8, std::max(1, static_cast<int32_t>(std::ceil(ky))));
    // [한글] 줄일 때 읽을 원본 열은 모든 행에서 같으므로 한 번만 계산해 둔다.
    std::vector<int32_t> columns;
    if (shrink) {
        columns.reserve(static_cast<size_t>(x1 - x0) * nx);
        for (int32_t x = x0; x < x1; x++) {
            double sxc = sx + (x + 0.5 - dx) * kx;
            for (int32_t i = 0; i < nx; i++) {
                double px = sxc + ((i + 0.5) / nx - 0.5) * kx;
                columns.push_back(std::min(sw0 - 1, std::max(0, static_cast<int32_t>(std::floor(px)))));
            }
        }
    }
    for (int32_t y = y0; y < y1; y++) {
        // Vertical coverage of this destination row by the destination rectangle (edges anti-aliased).
        double covY = std::min(static_cast<double>(y + 1), dy + dh) - std::max(static_cast<double>(y), dy);
        if (covY <= 0) continue;
        double syc = sy + (y + 0.5 - dy) * ky;  // source y at the pixel centre
        const int32_t* lines[8] = {nullptr};
        for (int32_t j = 0; j < ny && shrink; j++) {
            double py = syc + ((j + 0.5) / ny - 0.5) * ky;
            int32_t iy = std::min(sh0 - 1, std::max(0, static_cast<int32_t>(std::floor(py))));
            lines[j] = src.pixels().data() + static_cast<size_t>(iy) * sw0;
        }
        for (int32_t x = x0; x < x1; x++) {
            double covX = std::min(static_cast<double>(x + 1), dx + dw) - std::max(static_cast<double>(x), dx);
            if (covX <= 0) continue;
            double sxc = sx + (x + 0.5 - dx) * kx;
            double a = 0, r = 0, g = 0, b = 0, wsum = 0;
            if (shrink) {
                int32_t sumA = 0, sumR = 0, sumG = 0, sumB = 0;  // at most 64 * 255 * 255
                const int32_t* column = columns.data() + static_cast<size_t>(x - x0) * nx;
                for (int32_t j = 0; j < ny; j++) {
                    const int32_t* line = lines[j];
                    for (int32_t i = 0; i < nx; i++) {
                        int32_t p = line[column[i]];
                        int32_t pa = (p >> 24) & 0xFF;
                        sumA += pa;
                        sumR += pa * ((p >> 16) & 0xFF);
                        sumG += pa * ((p >> 8) & 0xFF);
                        sumB += pa * (p & 0xFF);
                    }
                }
                a = sumA;
                r = sumR;
                g = sumG;
                b = sumB;
                wsum = nx * ny;
            } else {
                double fx = sxc - 0.5, fy = syc - 0.5;
                int32_t ix = static_cast<int32_t>(std::floor(fx));
                int32_t iy = static_cast<int32_t>(std::floor(fy));
                double tx = fx - ix, ty = fy - iy;
                for (int32_t j = 0; j < 2; j++) {
                    for (int32_t i = 0; i < 2; i++) {
                        double w = (i == 0 ? 1 - tx : tx) * (j == 0 ? 1 - ty : ty);
                        if (w <= 0) continue;
                        int32_t cx = std::min(sw0 - 1, std::max(0, ix + i));
                        int32_t cy = std::min(sh0 - 1, std::max(0, iy + j));
                        int32_t p = src.get(cx, cy);
                        double pa = ((p >> 24) & 0xFF) * w;
                        a += pa;
                        r += pa * ((p >> 16) & 0xFF);
                        g += pa * ((p >> 8) & 0xFF);
                        b += pa * (p & 0xFF);
                        wsum += w;
                    }
                }
            }
            if (a <= 0 || wsum <= 0) continue;
            int32_t outA = static_cast<int32_t>(a / wsum + 0.5);
            int32_t color = Bitmap::argb(255, static_cast<int32_t>(r / a + 0.5), static_cast<int32_t>(g / a + 0.5),
                                         static_cast<int32_t>(b / a + 0.5));
            int32_t coverage = static_cast<int32_t>(outA * std::min(1.0, covX) * std::min(1.0, covY) + 0.5);
            if (coverage > 0) blendPixel(x, y, color, coverage);
        }
    }
}

} // namespace raster
} // namespace hwpimg
