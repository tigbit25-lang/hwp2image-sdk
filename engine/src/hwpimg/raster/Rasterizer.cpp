// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/raster/Rasterizer.h"

#include "hwpimg/HwpException.h"

#include <algorithm>
#include <cmath>

namespace hwpimg {
namespace raster {

namespace {
// Maximum distance (pixels) between a curve and its flattened polyline.
// [한글] 패스 래스터라이저: 곡선을 선분으로 펴서 화소별 덮임(안티앨리어싱 알파)을 누적한다. 펴기 허용 오차 0.1화소.
const double FLATTEN_TOLERANCE = 0.1;
const int32_t MAX_CURVE_SEGMENTS = 256;
}

// [한글] 패스를 자르기 영역 안에서 채운 알파 마스크로. fillRule: NONZERO 또는 EVEN_ODD.
// 범위가 비었거나 값이 유한하지 않으면 빈 마스크, 너무 크면 InvalidArgument.
AlphaMask Rasterizer::fill(const Path& path, int32_t fillRule,
                           int32_t clipX0, int32_t clipY0, int32_t clipX1, int32_t clipY1) {
    std::vector<double> b;
    if (!path.bounds(b)) return AlphaMask();
    for (double v : b) {
        if (!std::isfinite(v)) return AlphaMask();
    }
    double fx0 = std::max(std::floor(b[0]), static_cast<double>(clipX0));
    double fy0 = std::max(std::floor(b[1]), static_cast<double>(clipY0));
    double fx1 = std::min(std::ceil(b[2]), static_cast<double>(clipX1));
    double fy1 = std::min(std::ceil(b[3]), static_cast<double>(clipY1));
    if (fx1 <= fx0 || fy1 <= fy0) return AlphaMask();
    int32_t x0 = static_cast<int32_t>(fx0);
    int32_t y0 = static_cast<int32_t>(fy0);
    int32_t w = static_cast<int32_t>(fx1) - x0;
    int32_t h = static_cast<int32_t>(fy1) - y0;
    if (static_cast<int64_t>(w + 2) * h > MAX_MASK_PIXELS) {
        throw HwpException(ErrorCode::InvalidArgument, "Shape too large to rasterize");
    }
    Rasterizer r(x0, y0, w, h);
    r.addPath(path);
    return r.toMask(fillRule);
}

// [한글] 누적 버퍼: 행마다 폭+2 칸 (선분이 지나는 칸에 면적과 덮임 변화량을 쌓음).
Rasterizer::Rasterizer(int32_t originX, int32_t originY, int32_t width, int32_t height)
    : originX_(originX), originY_(originY), width_(width), height_(height), stride_(width + 2),
      acc_(static_cast<size_t>(width + 2) * static_cast<size_t>(height), 0.0f) {}

// [한글] 패스 명령(이동/직선/2차/3차/닫기)을 선분으로 바꿔 누적한다. 닫지 않은 부분도 채우기 위해 자동으로 닫는다.
void Rasterizer::addPath(const Path& path) {
    const std::vector<int32_t>& verbs = path.verbs();
    const std::vector<double>& c = path.coords();
    size_t ci = 0;
    double startX = 0, startY = 0, curX = 0, curY = 0;
    bool open = false;
    for (int32_t verb : verbs) {
        if (verb == Path::MOVE) {
            if (open) line(curX, curY, startX, startY);
            startX = curX = c[ci] - originX_;
            startY = curY = c[ci + 1] - originY_;
            ci += 2;
            open = true;
        } else if (verb == Path::LINE) {
            double x = c[ci] - originX_, y = c[ci + 1] - originY_;
            line(curX, curY, x, y);
            curX = x;
            curY = y;
            ci += 2;
        } else if (verb == Path::QUAD) {
            double x = c[ci + 2] - originX_, y = c[ci + 3] - originY_;
            quad(curX, curY, c[ci] - originX_, c[ci + 1] - originY_, x, y);
            curX = x;
            curY = y;
            ci += 4;
        } else if (verb == Path::CUBIC) {
            double x = c[ci + 4] - originX_, y = c[ci + 5] - originY_;
            cubic(curX, curY, c[ci] - originX_, c[ci + 1] - originY_,
                  c[ci + 2] - originX_, c[ci + 3] - originY_, x, y);
            curX = x;
            curY = y;
            ci += 6;
        } else {  // CLOSE
            if (open) line(curX, curY, startX, startY);
            curX = startX;
            curY = startY;
            open = false;
        }
    }
    if (open) line(curX, curY, startX, startY);
}

// [한글] 2차 베지어를 길이에 맞는 개수(최대 256)의 선분으로.
void Rasterizer::quad(double x0, double y0, double cx, double cy, double x1, double y1) {
    double ddx = x0 - 2 * cx + x1;
    double ddy = y0 - 2 * cy + y1;
    double dd = std::sqrt(ddx * ddx + ddy * ddy);
    int32_t n = static_cast<int32_t>(std::ceil(std::sqrt(dd / (8 * FLATTEN_TOLERANCE))));
    n = std::max(1, std::min(n, MAX_CURVE_SEGMENTS));
    double px = x0, py = y0;
    for (int32_t i = 1; i <= n; i++) {
        double t = static_cast<double>(i) / n;
        double mt = 1 - t;
        double x = mt * mt * x0 + 2 * mt * t * cx + t * t * x1;
        double y = mt * mt * y0 + 2 * mt * t * cy + t * t * y1;
        line(px, py, x, y);
        px = x;
        py = y;
    }
}

// [한글] 3차 베지어를 선분으로.
void Rasterizer::cubic(double x0, double y0, double c1x, double c1y, double c2x, double c2y,
                       double x1, double y1) {
    double ax = x0 - 2 * c1x + c2x, ay = y0 - 2 * c1y + c2y;
    double bx = c1x - 2 * c2x + x1, by = c1y - 2 * c2y + y1;
    double dd = std::max(std::sqrt(ax * ax + ay * ay), std::sqrt(bx * bx + by * by));
    int32_t n = static_cast<int32_t>(std::ceil(std::sqrt(3 * dd / (4 * FLATTEN_TOLERANCE))));
    n = std::max(1, std::min(n, MAX_CURVE_SEGMENTS));
    double px = x0, py = y0;
    for (int32_t i = 1; i <= n; i++) {
        double t = static_cast<double>(i) / n;
        double mt = 1 - t;
        double x = mt * mt * mt * x0 + 3 * mt * mt * t * c1x + 3 * mt * t * t * c2x + t * t * t * x1;
        double y = mt * mt * mt * y0 + 3 * mt * mt * t * c1y + 3 * mt * t * t * c2y + t * t * t * y1;
        line(px, py, x, y);
        px = x;
        py = y;
    }
}

// Adds the signed area of the segment to the accumulation buffer. Coordinates
// are relative to the mask origin. x is clamped to [0, width]: area left of the
// mask still enters the running sum at column 0, which keeps fills correct.
// [한글] 선분 하나의 부호 있는 덮임(아래로 +1, 위로 -1)을 지나는 화소에 면적 비례로 쌓는다. 가로선은 기여가 없다.
void Rasterizer::line(double ax, double ay, double bx, double by) {
    if (ay == by) return;
    double dir;
    double x0, y0, x1, y1;
    if (ay < by) {
        dir = 1.0;
        x0 = ax; y0 = ay; x1 = bx; y1 = by;
    } else {
        dir = -1.0;
        x0 = bx; y0 = by; x1 = ax; y1 = ay;
    }
    if (y1 <= 0 || y0 >= height_) return;
    double dxdy = (x1 - x0) / (y1 - y0);
    double x = x0;
    if (y0 < 0) {
        x -= y0 * dxdy;
        y0 = 0;
    }
    double yEnd = std::min(y1, static_cast<double>(height_));
    int32_t yStart = static_cast<int32_t>(y0);
    int32_t yStop = static_cast<int32_t>(std::ceil(yEnd));
    double maxX = static_cast<double>(width_);
    for (int32_t y = yStart; y < yStop; y++) {
        size_t row = static_cast<size_t>(y) * stride_;
        double dy = std::min(static_cast<double>(y + 1), yEnd) - std::max(static_cast<double>(y), y0);
        double xNext = x + dxdy * dy;
        double d = dy * dir;
        double xa = std::max(0.0, std::min(maxX, std::min(x, xNext)));
        double xb = std::max(0.0, std::min(maxX, std::max(x, xNext)));
        int32_t xai = static_cast<int32_t>(xa);  // xa and xb are never negative: truncation is floor
        double xaFloor = xai;
        int32_t xbi = static_cast<int32_t>(xb);
        if (xbi < xb) xbi++;
        double xbCeil = xbi;
        if (xbi <= xai + 1) {
            double xmf = 0.5 * (xa + xb) - xaFloor;
            acc_[row + xai] += static_cast<float>(d - d * xmf);
            acc_[row + xai + 1] += static_cast<float>(d * xmf);
        } else {
            double s = 1.0 / (xb - xa);
            double xaf = xa - xaFloor;
            double a0 = 0.5 * s * (1.0 - xaf) * (1.0 - xaf);
            double xbf = xb - xbCeil + 1.0;
            double am = 0.5 * s * xbf * xbf;
            acc_[row + xai] += static_cast<float>(d * a0);
            if (xbi == xai + 2) {
                acc_[row + xai + 1] += static_cast<float>(d * (1.0 - a0 - am));
            } else {
                double a1 = s * (1.5 - xaf);
                acc_[row + xai + 1] += static_cast<float>(d * (a1 - a0));
                for (int32_t xi = xai + 2; xi < xbi - 1; xi++) {
                    acc_[row + xi] += static_cast<float>(d * s);
                }
                double a2 = a1 + (xbi - xai - 3) * s;
                acc_[row + xbi - 1] += static_cast<float>(d * (1.0 - a2 - am));
            }
            acc_[row + xbi] += static_cast<float>(d * am);
        }
        x = xNext;
    }
}

// [한글] 행마다 누적값을 더해 덮임을 구하고 채우기 규칙(nonzero: |값|, 짝홀: 접어서)으로 0~255 알파를 만든다.
AlphaMask Rasterizer::toMask(int32_t fillRule) const {
    AlphaMask mask(originX_, originY_, width_, height_);
    for (int32_t y = 0; y < height_; y++) {
        size_t row = static_cast<size_t>(y) * stride_;
        double sum = 0;
        for (int32_t x = 0; x < width_; x++) {
            sum += acc_[row + x];
            double cov = std::fabs(sum);
            if (fillRule == EVEN_ODD) {
                cov = std::fmod(cov, 2.0);
                if (cov > 1.0) cov = 2.0 - cov;
            } else if (cov > 1.0) {
                cov = 1.0;
            }
            mask.set(x, y, static_cast<int32_t>(cov * 255.0 + 0.5));
        }
    }
    return mask;
}

} // namespace raster
} // namespace hwpimg
