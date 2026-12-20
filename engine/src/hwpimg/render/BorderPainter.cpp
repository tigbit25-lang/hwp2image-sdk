#include "hwpimg/render/BorderPainter.h"

namespace hwpimg {
namespace render {

void BorderPainter::fill(RenderContext& ctx, Device& dev, const model::BorderFill& bf, double x, double y, double w,
                         double h) {
    if ((bf.fillType & 0x1) != 0 && bf.backgroundColor != -1) {
        dev.fillRect(x, y, w, h, RenderContext::colorRef(bf.backgroundColor));
    }
    if ((bf.fillType & 0x4) != 0 && bf.gradientColors.size() >= 2) {
        std::vector<int32_t> colors;
        for (int32_t c : bf.gradientColors) colors.push_back(RenderContext::colorRef(c));
        dev.fillGradient(x, y, w, h, colors, bf.gradientType, bf.gradientAngle, bf.gradientCenterX,
                         bf.gradientCenterY);
    }
    if ((bf.fillType & 0x2) != 0 && bf.imageBinDataId > 0) {
        std::shared_ptr<const raster::Bitmap> img = ctx.image(bf.imageBinDataId);
        if (img) dev.drawImage(*img, 0, 0, img->width(), img->height(), x, y, w, h);
    }
}

void BorderPainter::line(Device& dev, const model::BorderLine& line, double x1, double y1, double x2, double y2) {
    if (line.type == 0) return;
    int32_t color = RenderContext::colorRef(line.color);
    if (line.color == -1) return;
    dev.drawLine(x1, y1, x2, y2, Device::borderWidth(line.width), color, line.type);
}

void BorderPainter::borders(Device& dev, const model::BorderFill& bf, double x, double y, double w, double h) {
    line(dev, bf.top, x, y, x + w, y);
    line(dev, bf.bottom, x, y + h, x + w, y + h);
    line(dev, bf.left, x, y, x, y + h);
    line(dev, bf.right, x + w, y, x + w, y + h);
    // Diagonals (attr bits 2-4 slash, 5-7 backslash).
    if (((bf.attr >> 2) & 0x7) != 0) line(dev, bf.diagonal, x, y + h, x + w, y);
    if (((bf.attr >> 5) & 0x7) != 0) line(dev, bf.diagonal, x, y, x + w, y + h);
}

} // namespace render
} // namespace hwpimg
