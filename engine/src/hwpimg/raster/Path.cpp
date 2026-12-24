// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/raster/Path.h"

namespace hwpimg {
namespace raster {

// [한글] 새 윤곽(하위 경로)을 (x, y)에서 시작한다. 도형·글자 외곽선은 모두 이 경로로 그린다.
void Path::moveTo(double x, double y) {
    verbs_.push_back(MOVE);
    coords_.push_back(x);
    coords_.push_back(y);
}

// [한글] 지금 점에서 (x, y)까지 직선.
void Path::lineTo(double x, double y) {
    verbs_.push_back(LINE);
    coords_.push_back(x);
    coords_.push_back(y);
}

// [한글] 2차 베지어 곡선 (TrueType 글자 외곽선). 제어점 (cx, cy).
void Path::quadTo(double cx, double cy, double x, double y) {
    verbs_.push_back(QUAD);
    coords_.push_back(cx);
    coords_.push_back(cy);
    coords_.push_back(x);
    coords_.push_back(y);
}

// [한글] 3차 베지어 곡선 (도형, EMF/WMF, 둥근 모서리).
void Path::cubicTo(double c1x, double c1y, double c2x, double c2y, double x, double y) {
    verbs_.push_back(CUBIC);
    coords_.push_back(c1x);
    coords_.push_back(c1y);
    coords_.push_back(c2x);
    coords_.push_back(c2y);
    coords_.push_back(x);
    coords_.push_back(y);
}

// [한글] 지금 윤곽을 닫는다 (시작점으로 잇기).
void Path::close() {
    verbs_.push_back(CLOSE);
}

// [한글] 사각형 윤곽 하나를 더한다.
void Path::addRect(double x, double y, double w, double h) {
    moveTo(x, y);
    lineTo(x + w, y);
    lineTo(x + w, y + h);
    lineTo(x, y + h);
    close();
}

// [한글] 다른 경로의 명령을 모두 이어 붙인다.
void Path::append(const Path& other) {
    verbs_.insert(verbs_.end(), other.verbs_.begin(), other.verbs_.end());
    coords_.insert(coords_.end(), other.coords_.begin(), other.coords_.end());
}

// [한글] 아핀 변환 (x' = a*x + c*y + e, y' = b*x + d*y + f) 을 적용한 새 경로 (회전·크기·이동).
Path Path::transformed(double a, double b, double c, double d, double e, double f) const {
    Path out;
    out.verbs_ = verbs_;
    out.coords_.resize(coords_.size());
    for (size_t i = 0; i + 1 < coords_.size(); i += 2) {
        double x = coords_[i];
        double y = coords_[i + 1];
        out.coords_[i] = a * x + c * y + e;
        out.coords_[i + 1] = b * x + d * y + f;
    }
    return out;
}

// [한글] 모든 점(제어점 포함)을 감싸는 사각형을 out = {minX, minY, maxX, maxY} 로. 점이 없으면 false.
bool Path::bounds(std::vector<double>& out) const {
    if (coords_.empty()) return false;
    double minX = coords_[0], minY = coords_[1], maxX = coords_[0], maxY = coords_[1];
    for (size_t i = 0; i + 1 < coords_.size(); i += 2) {
        double x = coords_[i];
        double y = coords_[i + 1];
        if (x < minX) minX = x;
        if (x > maxX) maxX = x;
        if (y < minY) minY = y;
        if (y > maxY) maxY = y;
    }
    out.assign({minX, minY, maxX, maxY});
    return true;
}

} // namespace raster
} // namespace hwpimg
