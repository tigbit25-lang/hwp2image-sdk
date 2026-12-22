// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/raster/Path.h"

namespace hwpimg {
namespace raster {

void Path::moveTo(double x, double y) {
    verbs_.push_back(MOVE);
    coords_.push_back(x);
    coords_.push_back(y);
}

void Path::lineTo(double x, double y) {
    verbs_.push_back(LINE);
    coords_.push_back(x);
    coords_.push_back(y);
}

void Path::quadTo(double cx, double cy, double x, double y) {
    verbs_.push_back(QUAD);
    coords_.push_back(cx);
    coords_.push_back(cy);
    coords_.push_back(x);
    coords_.push_back(y);
}

void Path::cubicTo(double c1x, double c1y, double c2x, double c2y, double x, double y) {
    verbs_.push_back(CUBIC);
    coords_.push_back(c1x);
    coords_.push_back(c1y);
    coords_.push_back(c2x);
    coords_.push_back(c2y);
    coords_.push_back(x);
    coords_.push_back(y);
}

void Path::close() {
    verbs_.push_back(CLOSE);
}

void Path::addRect(double x, double y, double w, double h) {
    moveTo(x, y);
    lineTo(x + w, y);
    lineTo(x + w, y + h);
    lineTo(x, y + h);
    close();
}

void Path::append(const Path& other) {
    verbs_.insert(verbs_.end(), other.verbs_.begin(), other.verbs_.end());
    coords_.insert(coords_.end(), other.coords_.begin(), other.coords_.end());
}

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
