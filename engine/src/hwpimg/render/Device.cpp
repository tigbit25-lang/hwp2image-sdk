#include "hwpimg/render/Device.h"

#include "hwpimg/font/TextPainter.h"
#include "hwpimg/raster/Rasterizer.h"

#include <algorithm>
#include <cmath>

namespace hwpimg {
namespace render {

namespace {
const double HWPUNIT_PER_INCH = 7200.0;
const double BORDER_WIDTHS_MM[16] = {0.1, 0.12, 0.15, 0.2, 0.25, 0.3, 0.4, 0.5,
                                     0.6, 0.7, 1.0, 1.5, 2.0, 3.0, 4.0, 5.0};
}

Device::Device(raster::Bitmap& target, font::GlyphCache& glyphs, double dpi)
    : canvas_(target), glyphs_(glyphs), scale_(dpi / HWPUNIT_PER_INCH) {}

double Device::borderWidth(int32_t index) {
    if (index < 0) index = 0;
    if (index > 15) index = 15;
    return BORDER_WIDTHS_MM[index] * HWPUNIT_PER_INCH / 25.4;
}

void Device::fillRect(double x, double y, double w, double h, int32_t argb) {
    if (((argb >> 24) & 0xFF) == 0) return;
    canvas_.fillRect(x * scale_, y * scale_, w * scale_, h * scale_, argb);
}

void Device::fillGradient(double x, double y, double w, double h, const std::vector<int32_t>& colors, int32_t type,
                          int32_t angle, int32_t centerX, int32_t centerY) {
    if (colors.empty() || !(w > 0) || !(h > 0)) return;
    if (colors.size() == 1) {
        fillRect(x, y, w, h, colors[0]);
        return;
    }
    gradient(x, y, w, h, colors, type, angle, centerX, centerY, nullptr, 255);
}

void Device::fillGradientPath(const raster::Path& path, double x, double y, double w, double h,
                              const std::vector<int32_t>& colors, int32_t type, int32_t angle, int32_t centerX,
                              int32_t centerY, int32_t opacity) {
    if (colors.empty() || !(w > 0) || !(h > 0) || opacity <= 0) return;
    if (canvas_.clipX1() <= canvas_.clipX0() || canvas_.clipY1() <= canvas_.clipY0()) return;
    raster::AlphaMask mask =
        raster::Rasterizer::fill(path.transformed(scale_, 0, 0, scale_, 0, 0), raster::Rasterizer::NONZERO,
                                 canvas_.clipX0(), canvas_.clipY0(), canvas_.clipX1(), canvas_.clipY1());
    if (mask.isEmpty()) return;
    std::vector<int32_t> ramp = colors;
    if (ramp.size() == 1) ramp.push_back(ramp[0]);
    gradient(x, y, w, h, ramp, type, angle, centerX, centerY, &mask, opacity);
}

void Device::gradient(double x, double y, double w, double h, const std::vector<int32_t>& colors, int32_t type,
                      int32_t angle, int32_t centerX, int32_t centerY, const raster::AlphaMask* mask,
                      int32_t opacity) {
    double px0 = x * scale_, py0 = y * scale_, pw = w * scale_, ph = h * scale_;
    int32_t x0 = std::max(canvas_.clipX0(), static_cast<int32_t>(std::floor(px0)));
    int32_t y0 = std::max(canvas_.clipY0(), static_cast<int32_t>(std::floor(py0)));
    int32_t x1 = std::min(canvas_.clipX1(), static_cast<int32_t>(std::ceil(px0 + pw)));
    int32_t y1 = std::min(canvas_.clipY1(), static_cast<int32_t>(std::ceil(py0 + ph)));
    const double pi = 3.14159265358979323846;
    double rad = (((angle % 360) + 360) % 360) * pi / 180.0;
    double dx = std::sin(rad);
    double dy = -std::cos(rad);
    double cx = px0 + pw / 2;
    double cy = py0 + ph / 2;
    double half = (std::fabs(dx) * pw + std::fabs(dy) * ph) / 2;
    double ox = cx - dx * half;
    double oy = cy - dy * half;
    double len = std::max(1e-9, 2 * half);
    double ccx = px0 + pw * std::max(0, std::min(100, centerX)) / 100.0;
    double ccy = py0 + ph * std::max(0, std::min(100, centerY)) / 100.0;
    double center = type == 1 ? std::max(0.0, std::min(1.0, ((ccx - ox) * dx + (ccy - oy) * dy) / len)) : 0;
    double radius = std::max(1e-9, std::sqrt(pw * pw + ph * ph) / 2);
    size_t n = colors.size();
    for (int32_t py = y0; py < y1; py++) {
        for (int32_t px = x0; px < x1; px++) {
            double fx = px + 0.5, fy = py + 0.5;
            int32_t coverage = opacity;
            if (mask != nullptr) {
                int32_t mx = px - mask->x(), my = py - mask->y();
                if (mx < 0 || my < 0 || mx >= mask->width() || my >= mask->height()) continue;
                coverage = mask->get(mx, my) * opacity / 255;
                if (coverage == 0) continue;
            } else if (fx < px0 || fx > px0 + pw || fy < py0 || fy > py0 + ph) {
                continue;
            }
            double pos;  // 0 = first colour, 1 = last
            if (type == 1) {
                double t = ((fx - ox) * dx + (fy - oy) * dy) / len;
                if (t < center) pos = center > 0 ? (center - t) / center : 0;
                else pos = center < 1 ? (t - center) / (1 - center) : 0;
            } else {
                double ex = fx - ccx, ey = fy - ccy;
                pos = std::sqrt(ex * ex + ey * ey) / radius;
            }
            pos = std::max(0.0, std::min(1.0, pos)) * static_cast<double>(n - 1);
            size_t i = std::min(n - 2, static_cast<size_t>(pos));
            double f = pos - static_cast<double>(i);
            int32_t a = colors[i], b = colors[i + 1];
            auto mix = [f](int32_t ca, int32_t cb, int32_t shift) {
                return static_cast<int32_t>(std::lround(((ca >> shift) & 0xFF) * (1 - f) + ((cb >> shift) & 0xFF) * f));
            };
            canvas_.blendPixel(px, py, raster::Bitmap::argb(mix(a, b, 24), mix(a, b, 16), mix(a, b, 8), mix(a, b, 0)),
                               coverage);
        }
    }
}

void Device::fillPath(const raster::Path& path, int32_t argb) {
    fillPath(path, argb, raster::Rasterizer::NONZERO);
}

void Device::fillPath(const raster::Path& path, int32_t argb, int32_t fillRule) {
    if (((argb >> 24) & 0xFF) == 0) return;
    canvas_.fillPath(path.transformed(scale_, 0, 0, scale_, 0, 0), fillRule, argb);
}

void Device::solidLine(double x1, double y1, double x2, double y2, double w, int32_t argb) {
    if (x1 == x2 || y1 == y2) {
        // Axis-aligned: snap to whole pixels so thin borders stay crisp.
        double t = std::max(1.0, std::round(w));
        if (y1 == y2) {
            double top = std::round(y1 - t / 2);
            double a = std::round(std::min(x1, x2));
            double b = std::round(std::max(x1, x2));
            if (b <= a) b = a + 1;
            canvas_.fillRect(a, top, b - a, t, argb);
        } else {
            double left = std::round(x1 - t / 2);
            double a = std::round(std::min(y1, y2));
            double b = std::round(std::max(y1, y2));
            if (b <= a) b = a + 1;
            canvas_.fillRect(left, a, t, b - a, argb);
        }
        return;
    }
    canvas_.drawLine(x1, y1, x2, y2, std::max(1.0, w), argb);
}

void Device::patternLine(double x1, double y1, double x2, double y2, double w, int32_t argb,
                         const std::vector<double>& pattern) {
    double dx = x2 - x1;
    double dy = y2 - y1;
    double len = std::sqrt(dx * dx + dy * dy);
    if (!(len > 0)) return;
    double ux = dx / len;
    double uy = dy / len;
    double unit = std::max(1.0, w);
    double pos = 0;
    size_t k = 0;
    int32_t guard = 0;
    while (pos < len && guard++ < 100000) {
        double seg = pattern[k % pattern.size()] * unit;
        bool on = (k % 2) == 0;
        double end = std::min(len, pos + seg);
        if (on && end > pos) solidLine(x1 + ux * pos, y1 + uy * pos, x1 + ux * end, y1 + uy * end, w, argb);
        pos = end;
        k++;
    }
}

void Device::drawLine(double x1, double y1, double x2, double y2, double width, int32_t argb, int32_t type) {
    if (type == LINE_NONE || ((argb >> 24) & 0xFF) == 0) return;
    double ax = x1 * scale_, ay = y1 * scale_, bx = x2 * scale_, by = y2 * scale_;
    double w = width * scale_;
    switch (type) {
        case LINE_DASH:
            patternLine(ax, ay, bx, by, w, argb, {4, 2});
            return;
        case LINE_LONG_DASH:
            patternLine(ax, ay, bx, by, w, argb, {8, 3});
            return;
        case LINE_DOT:
        case LINE_CIRCLE:
            patternLine(ax, ay, bx, by, w, argb, {1, 1});
            return;
        case LINE_DASH_DOT:
            patternLine(ax, ay, bx, by, w, argb, {5, 2, 1, 2});
            return;
        case LINE_DASH_DOT_DOT:
            patternLine(ax, ay, bx, by, w, argb, {5, 2, 1, 2, 1, 2});
            return;
        case LINE_DOUBLE:
        case LINE_THIN_THICK:
        case LINE_THICK_THIN:
        case LINE_THIN_THICK_THIN: {
            // Two (or three) parallel strokes inside the total width.
            double len = std::sqrt((bx - ax) * (bx - ax) + (by - ay) * (by - ay));
            if (!(len > 0)) return;
            double nx = -(by - ay) / len;
            double ny = (bx - ax) / len;
            double total = std::max(3.0, w);
            double thin = std::max(1.0, total / 4);
            double thick = type == LINE_DOUBLE ? thin : std::max(1.0, total / 2);
            double first = type == LINE_THICK_THIN ? thick : thin;
            double second = type == LINE_THIN_THICK ? thick : thin;
            double o1 = -total / 2 + first / 2;
            double o2 = total / 2 - second / 2;
            solidLine(ax + nx * o1, ay + ny * o1, bx + nx * o1, by + ny * o1, first, argb);
            solidLine(ax + nx * o2, ay + ny * o2, bx + nx * o2, by + ny * o2, second, argb);
            if (type == LINE_THIN_THICK_THIN) solidLine(ax, ay, bx, by, thin, argb);
            return;
        }
        default:
            solidLine(ax, ay, bx, by, w, argb);
            return;
    }
}

void Device::drawImage(const raster::Bitmap& image, double sx, double sy, double sw, double sh,
                       double x, double y, double w, double h) {
    canvas_.drawBitmap(image, sx, sy, sw, sh, x * scale_, y * scale_, w * scale_, h * scale_);
}

double Device::drawChar(const font::FontSet& fonts, int32_t codePoint, double x, double baseline, double size,
                        double scaleX, int32_t argb) {
    double sizePx = size * scale_;
    double adv = font::TextPainter::drawCodePoint(canvas_, glyphs_, fonts, codePoint, x * scale_,
                                                  baseline * scale_, sizePx, scaleX, argb);
    return adv / scale_;
}

void Device::pushClip(double x, double y, double w, double h) {
    clips_.push_back(canvas_.clipX0());
    clips_.push_back(canvas_.clipY0());
    clips_.push_back(canvas_.clipX1());
    clips_.push_back(canvas_.clipY1());
    int32_t x0 = static_cast<int32_t>(std::floor(x * scale_));
    int32_t y0 = static_cast<int32_t>(std::floor(y * scale_));
    int32_t x1 = static_cast<int32_t>(std::ceil((x + w) * scale_));
    int32_t y1 = static_cast<int32_t>(std::ceil((y + h) * scale_));
    canvas_.setClip(std::max(x0, canvas_.clipX0()), std::max(y0, canvas_.clipY0()),
                    std::min(x1, canvas_.clipX1()), std::min(y1, canvas_.clipY1()));
}

void Device::popClip() {
    if (clips_.size() < 4) return;
    size_t n = clips_.size();
    canvas_.setClip(clips_[n - 4], clips_[n - 3], clips_[n - 2], clips_[n - 1]);
    clips_.resize(n - 4);
}

} // namespace render
} // namespace hwpimg
