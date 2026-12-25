// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.render.ShapeRenderer
//
// [한글] 선, 사각형, 타원, 다각형, 곡선을 그린다.
//
// Draws drawing objects (line, rectangle, ellipse, arc, polygon, curve):
// builds the outline in the shape's own coordinates, maps it onto the page
// and paints the fill and the outline.
#pragma once

#include "hwpimg/model/Document.h"
#include "hwpimg/raster/Path.h"
#include "hwpimg/render/Device.h"
#include "hwpimg/render/RenderContext.h"

namespace hwpimg {
namespace render {

class ShapeRenderer {
public:
    /// Draws the shape. `m` maps its own coordinates to the page (HWPUNIT):
    /// x' = m[0]*x + m[1]*y + m[2], y' = m[3]*x + m[4]*y + m[5].
    static void draw(RenderContext& ctx, Device& dev, const model::ShapeGeometry& g, const double* m);

    /// Mapping for a shape placed in a box (scales its own size to the box).
    static void boxMatrix(const model::ShapeGeometry& g, double x, double y, double w, double h, double* m);
    /// Mapping for a top-level shape in its box: its own matrix (rotation, flips) when that
    /// matches the box, else a plain scale.
    static void topMatrix(const model::ShapeGeometry& g, double x, double y, double w, double h, double* m);
    /// Mapping for a group member: its matrix moved to the group's origin.
    static void groupMatrix(const model::ShapeGeometry& g, double groupX, double groupY, double* m);
    /// Bounding box on the page of the shape's own box under `m`: {x, y, w, h}.
    static void bounds(const model::ShapeGeometry& g, const double* m, double* box);

    /// How far a top-level shape's body sits from its declared origin: the origin is the top-left
    /// of the body and its shadow together.
    static void shadowOrigin(const model::ShapeGeometry& g, double w, double h, double& dx, double& dy);

    /// Strokes a path (page coordinates) as line segments with the given line type.
    static void stroke(Device& dev, const raster::Path& path, double width, int32_t argb, int32_t type);

    /// [한글] 개체 종류별 외곽 패스 (개체 자신의 좌표계). Outline of the shape in its own coordinates.
    static raster::Path outline(const model::ShapeGeometry& g);

private:
    /// Shadow of the shape (`path` is its outline on the page), drawn before the shape.
    static void drawShadow(Device& dev, const model::ShapeGeometry& g, const double* m, const raster::Path& path,
                           bool fillable);
    /// Mapping from the shape's box to its shadow (Path::transformed order). False for no shadow.
    static bool shadowMatrix(int32_t type, const double* box, double offsetX, double offsetY, double* out);
    /// Arrowheads and other end shapes at the two ends of an open outline (page coordinates).
    static void drawLineEnds(Device& dev, const model::ShapeGeometry& g, const raster::Path& path, double width,
                             int32_t argb);
    /// One end shape with its tip at (x, y); (dx, dy) points out of the line.
    static void drawLineEnd(Device& dev, int32_t style, int32_t size, bool fill, double x, double y, double dx,
                            double dy, double width, int32_t argb);
};

} // namespace render
} // namespace hwpimg
