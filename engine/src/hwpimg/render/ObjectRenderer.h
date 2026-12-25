// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.render.ObjectRenderer
//
// [한글] 그림, 도형, 차트, 글맵시 등 개체를 그린다.
//
// Draws tables, pictures and text boxes, and works out where floating
// objects go from their placement (relative to the paper, page, column or
// paragraph, with alignment and offsets).
#pragma once

#include "hwpimg/model/Document.h"
#include "hwpimg/render/Device.h"
#include "hwpimg/render/RenderContext.h"

namespace hwpimg {
namespace render {

class ObjectRenderer {
public:
    /// Play mark over a video's preview picture.
    static void drawPlayMark(Device& dev, double x, double y, double w, double h);
    /// Draws an object with the top-left corner of its box at (x, y).
    static void draw(RenderContext& ctx, Device& dev, const model::Control& control, double x, double y);
    /// The control's caption beside its box (x, y, w, h); `top`/`bottom` say whether the box's
    /// first and last parts are on this page (a split table shows its caption once).
    /// Shift from an object's stored position to its box when a top or left caption takes the
    /// first part of the space the position describes.
    static void captionShift(RenderContext& ctx, const model::Control& control, double w, double& dx, double& dy);
    static void drawCaption(RenderContext& ctx, Device& dev, const model::Control& control, double x, double y,
                            double w, double h, bool top, bool bottom);

    /// Top-left corner of a floating object's box. `paraTop` is the top of the anchoring
    /// paragraph, `areaX`/`areaWidth` the column or cell it is in, `paraLeft`/`paraRight` the
    /// anchoring paragraph's left and right margins (the reference of objects placed by the paragraph).
    static void floatPosition(const RenderContext& ctx, const model::ObjectPlacement& pl, double paraTop,
                              double areaX, double areaWidth, double& x, double& y, double paraLeft = 0,
                              double paraRight = 0);

    /// Draws a picture (with its crop) into the box.
    static void drawPicture(RenderContext& ctx, Device& dev, const model::PictureControl& pic, double x, double y,
                            double w, double h);

private:
    /// Draws a shape mapped by `m`, its text box and its group members (placed from the
    /// top-level group's origin).
    static void drawShape(RenderContext& ctx, Device& dev, const model::GenericControl& g, const double* m,
                          double groupX, double groupY);
    /// Draws a WMF/EMF picture (or the metafile preview of an OLE object) into the box.
    static void drawMetafile(RenderContext& ctx, Device& dev, const model::PictureControl& pic, double x, double y,
                             double w, double h);
    static void drawPictureBorder(Device& dev, const model::PictureControl& pic, double x, double y, double w,
                                  double h);
};

} // namespace render
} // namespace hwpimg
