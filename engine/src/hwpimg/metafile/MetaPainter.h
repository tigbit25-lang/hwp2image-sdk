// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.metafile.MetaPainter
//
// [한글] WMF/EMF 재생기가 쓰는 그리기 도우미.
//
// Graphics state shared by the WMF and EMF players: the object table (pens,
// brushes, fonts), the device context stack, the logical-to-page mapping and
// the drawing primitives, which paint through render::Device in HWPUNIT.
#pragma once

#include "hwpimg/raster/Path.h"
#include "hwpimg/render/Device.h"
#include "hwpimg/render/RenderContext.h"

#include <cstdint>
#include <string>
#include <vector>

namespace hwpimg {
namespace metafile {

struct MetaPen {
    static constexpr int32_t NULL_STYLE = 5;
    int32_t style = 0;     // PS_* (0 solid ... 5 null)
    double width = 0;      // logical units; 0 = one device pixel
    int32_t color = 0;     // COLORREF
};

struct MetaBrush {
    static constexpr int32_t SOLID = 0;
    static constexpr int32_t NULL_STYLE = 1;
    static constexpr int32_t HATCHED = 2;
    int32_t style = SOLID;
    int32_t color = 0xFFFFFF;  // COLORREF
    int32_t hatch = 0;
};

struct MetaFont {
    double height = 0;         // logical units; < 0 character height, > 0 cell height
    double width = 0;
    int32_t escapement = 0;    // tenths of a degree, counter-clockwise
    int32_t weight = 400;
    bool italic = false;
    bool underline = false;
    bool strikeOut = false;
    int32_t charset = 0;
    std::u16string face;
};

struct MetaObject {
    static constexpr int32_t NONE = 0;
    static constexpr int32_t PEN = 1;
    static constexpr int32_t BRUSH = 2;
    static constexpr int32_t FONT = 3;
    static constexpr int32_t OTHER = 4;  // palette, region: occupies a slot, selecting it does nothing
    int32_t type = NONE;
    MetaPen pen;
    MetaBrush brush;
    MetaFont font;
};

class MetaPainter {
public:
    static constexpr int32_t ALTERNATE = 1;
    static constexpr int32_t WINDING = 2;
    static constexpr int32_t TRANSPARENT_BK = 1;
    static constexpr int32_t OPAQUE_BK = 2;

    struct State {
        MetaPen pen;
        MetaBrush brush;
        MetaFont font;
        int32_t textColor = 0;
        int32_t bkColor = 0xFFFFFF;
        int32_t bkMode = OPAQUE_BK;
        int32_t textAlign = 0;
        int32_t fillMode = ALTERNATE;
        int32_t mapMode = 1;
        double winOrgX = 0, winOrgY = 0, winExtX = 1, winExtY = 1;
        double vpOrgX = 0, vpOrgY = 0, vpExtX = 1, vpExtY = 1;
        bool winExtSet = false;
        // World transform (EMF XFORM): x' = w[0]*x + w[2]*y + w[4], y' = w[1]*x + w[3]*y + w[5].
        double world[6] = {1, 0, 0, 1, 0, 0};
        double curX = 0, curY = 0;
        bool clip = false;
        double clipBox[4] = {0, 0, 0, 0};  // page HWPUNIT: x0, y0, x1, y1
    };

    MetaPainter(render::RenderContext& ctx, render::Device& dev);

    State& state() { return state_; }
    void save();
    /// `n` < 0: pops -n saved states; n > 0: returns to the n-th saved state.
    void restore(int32_t n);

    /// Device units (after window/viewport) to page HWPUNIT: x' = sx*x + tx, y' = sy*y + ty.
    void setDeviceMap(double sx, double sy, double tx, double ty);
    /// Millimetres per device unit, for the metric mapping modes (EMF reference device).
    void setDeviceResolution(double pxPerMmX, double pxPerMmY);
    /// True: window/viewport and world transform apply (EMF). False: logical units go through
    /// the window only and the device map takes the window's units (WMF).
    void setEmf(bool emf) { emf_ = emf; }

    void map(double x, double y, double& ox, double& oy) const;
    /// Length of a logical horizontal / vertical distance on the page (HWPUNIT, positive).
    double scaleX() const;
    double scaleY() const;

    // Object table.
    /// WMF: stores in the lowest free slot.
    void addObject(const MetaObject& object);
    /// EMF: stores at a given index.
    void setObject(int32_t index, const MetaObject& object);
    void selectObject(int32_t index);
    /// EMF stock objects (index with the high bit set).
    void selectStock(int32_t stock);
    void deleteObject(int32_t index);

    // Paths in logical coordinates. The players build them, then fill and/or stroke.
    void moveTo(raster::Path& p, double x, double y) const;
    void lineTo(raster::Path& p, double x, double y) const;
    void cubicTo(raster::Path& p, double x1, double y1, double x2, double y2, double x3, double y3) const;
    /// Ellipse inscribed in the logical box, as a closed sub-path.
    void ellipse(raster::Path& p, double l, double t, double r, double b) const;
    void roundRect(raster::Path& p, double l, double t, double r, double b, double rw, double rh) const;
    /// Arc of the ellipse in the box from the radial through (xs, ys) counter-clockwise to (xe, ye).
    /// mode 0 arc, 1 chord, 2 pie. Returns the end point of the arc (logical).
    void arc(raster::Path& p, double l, double t, double r, double b, double xs, double ys, double xe, double ye,
             int32_t mode, bool lineToStart) const;

    /// Fills `path` (already in page HWPUNIT) with the current brush, then strokes it with the pen.
    void fillAndStroke(const raster::Path& path, bool fill, bool stroke);
    void fillRect(double x0, double y0, double x1, double y1, int32_t colorRef);  // logical box

    /// Text at a logical point. `dx` holds per-character advances in logical units (may be empty).
    void text(double x, double y, const std::u16string& s, const std::vector<double>& dx, int32_t options,
              const double* rect);
    /// Draws a packed DIB into a logical box. `rop` is the raster operation.
    void bitmap(const std::vector<uint8_t>& dib, double sx, double sy, double sw, double sh, double dx, double dy,
                double dw, double dh, int64_t rop);
    /// Blit with no source: fills the box by the raster operation.
    void patBlt(double x, double y, double w, double h, int64_t rop);

    /// Intersects the clip with a logical box; resetClip() removes it.
    void intersectClip(double l, double t, double r, double b);
    void resetClip() { state_.clip = false; }

    /// Intersects (or with `replace`, sets) the clip with a box in device units.
    void clipDevice(double l, double t, double r, double b, bool replace);
    /// Average colour of a packed DIB as a COLORREF (light grey when it cannot be read).
    static int32_t averageColor(const std::vector<uint8_t>& dib);

    static std::u16string decodeAnsi(const uint8_t* data, size_t length, int32_t charset);

private:
    void deviceToPage(double x, double y, double& ox, double& oy) const;
    void beginClip();
    void endClip();
    void strokePath(const raster::Path& path, double width, int32_t argb, int32_t type);

    render::RenderContext& ctx_;
    render::Device& dev_;
    State state_;
    std::vector<State> saved_;
    std::vector<MetaObject> objects_;
    bool emf_ = false;
    double devSx_ = 1, devSy_ = 1, devTx_ = 0, devTy_ = 0;
    double pxPerMmX_ = 3.78, pxPerMmY_ = 3.78;
    bool clipPushed_ = false;
};

} // namespace metafile
} // namespace hwpimg
