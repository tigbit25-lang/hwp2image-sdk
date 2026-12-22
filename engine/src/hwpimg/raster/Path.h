// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.raster.Path
//
// [한글] 그리기 경로 (직선, 곡선).
//
// Vector path made of move/line/quadratic/cubic/close commands in double
// coordinates. Glyph outlines and (later) drawing objects are built as paths
// and filled by Rasterizer.
#pragma once

#include <cstdint>
#include <vector>

namespace hwpimg {
namespace raster {

class Path {
public:
    static constexpr int32_t MOVE = 0;
    static constexpr int32_t LINE = 1;
    static constexpr int32_t QUAD = 2;
    static constexpr int32_t CUBIC = 3;
    static constexpr int32_t CLOSE = 4;

    void moveTo(double x, double y);
    void lineTo(double x, double y);
    void quadTo(double cx, double cy, double x, double y);
    void cubicTo(double c1x, double c1y, double c2x, double c2y, double x, double y);
    void close();

    /// Adds an axis-aligned rectangle as a closed sub-path.
    void addRect(double x, double y, double w, double h);

    /// Appends all sub-paths of `other`.
    void append(const Path& other);

    bool isEmpty() const { return verbs_.empty(); }
    const std::vector<int32_t>& verbs() const { return verbs_; }
    const std::vector<double>& coords() const { return coords_; }

    /// Returns a copy with every point mapped by
    ///   x' = a*x + c*y + e,  y' = b*x + d*y + f.
    Path transformed(double a, double b, double c, double d, double e, double f) const;

    /// Bounding box of all points (control points included): {minX, minY, maxX, maxY}.
    /// Returns false when the path has no points.
    bool bounds(std::vector<double>& out) const;

private:
    std::vector<int32_t> verbs_;
    std::vector<double> coords_;
};

} // namespace raster
} // namespace hwpimg
