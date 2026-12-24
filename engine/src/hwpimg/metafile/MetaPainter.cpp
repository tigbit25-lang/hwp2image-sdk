// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.metafile.MetaPainter
#include "hwpimg/metafile/MetaPainter.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/codec/BmpDecoder.h"
#include "hwpimg/font/GlyphCache.h"
#include "hwpimg/io/Cp949.h"
#include "hwpimg/raster/Rasterizer.h"

#include <algorithm>
#include <cmath>

namespace hwpimg {
namespace metafile {

namespace {

// [한글] WMF/EMF 공통 그리기 상태와 연산 (GDI 흉내): 매핑 모드·창/뷰포트, 개체 표, 펜·브러시·글꼴,
// 자르기, 글자 출력. 저장 상태 수와 개체 수에 상한을 두어 깨진 파일을 막는다. 글꼴 이름이 없으면 굴림.
const double PI = 3.14159265358979323846;
const double KAPPA = 0.5522847498;
const size_t MAX_SAVED = 1024;
const size_t MAX_OBJECTS = 65536;
const int32_t CURVE_STEPS = 16;
const char16_t* const DEFAULT_FACE = u"\uAD74\uB9BC";  // 굴림

int32_t argbOf(int32_t colorRef) { return render::RenderContext::colorRef(colorRef & 0xFFFFFF); }

// [한글] GDI 펜 스타일(PS_DASH 등)을 Device 선 종류로.
int32_t lineType(int32_t penStyle) {
    switch (penStyle & 0xF) {
        case 1: return render::Device::LINE_DASH;
        case 2: return render::Device::LINE_DOT;
        case 3: return render::Device::LINE_DASH_DOT;
        case 4: return render::Device::LINE_DASH_DOT_DOT;
        default: return render::Device::LINE_SOLID;
    }
}

} // namespace

// [한글] ctx 는 글꼴·그림 캐시, dev 는 실제 그리기 장치.
MetaPainter::MetaPainter(render::RenderContext& ctx, render::Device& dev) : ctx_(ctx), dev_(dev) {}

// [한글] SaveDC: 현재 상태를 스택에 (상한 1024).
void MetaPainter::save() {
    if (saved_.size() < MAX_SAVED) saved_.push_back(state_);
}

// [한글] RestoreDC: n 이 음수면 그만큼 뒤로, 양수면 그 번째 상태로 되돌린다. 자르기도 함께 되돌린다.
void MetaPainter::restore(int32_t n) {
    if (saved_.empty()) return;
    size_t target;
    if (n < 0) {
        size_t back = static_cast<size_t>(-static_cast<int64_t>(n));
        if (back > saved_.size()) back = saved_.size();
        target = saved_.size() - back;
    } else if (n > 0 && static_cast<size_t>(n) <= saved_.size()) {
        target = static_cast<size_t>(n) - 1;
    } else {
        return;
    }
    state_ = saved_[target];
    saved_.resize(target);
}

// [한글] 장치 좌표 → 쪽(HWPUNIT) 변환 (배율과 이동).
void MetaPainter::setDeviceMap(double sx, double sy, double tx, double ty) {
    devSx_ = sx;
    devSy_ = sy;
    devTx_ = tx;
    devTy_ = ty;
}

// [한글] 장치의 mm 당 화소 수 (미터 단위 매핑 모드 계산용).
void MetaPainter::setDeviceResolution(double pxPerMmX, double pxPerMmY) {
    if (pxPerMmX > 0) pxPerMmX_ = pxPerMmX;
    if (pxPerMmY > 0) pxPerMmY_ = pxPerMmY;
}

// [한글] 장치 좌표를 쪽 좌표로.
void MetaPainter::deviceToPage(double x, double y, double& ox, double& oy) const {
    ox = devSx_ * x + devTx_;
    oy = devSy_ * y + devTy_;
}

// [한글] 논리 좌표 → 쪽 좌표: 월드 변환(EMF) → 창/뷰포트 매핑(매핑 모드별 배율; 등방성은 두 축 같은 배율) → 장치 변환.
void MetaPainter::map(double x, double y, double& ox, double& oy) const {
    const State& s = state_;
    if (!emf_) {
        // WMF: the window is the picture frame.
        if (s.winExtSet && s.winExtX != 0 && s.winExtY != 0) {
            deviceToPage((x - s.winOrgX) / s.winExtX, (y - s.winOrgY) / s.winExtY, ox, oy);
        } else {
            deviceToPage(x, y, ox, oy);
        }
        return;
    }
    double wx = s.world[0] * x + s.world[2] * y + s.world[4];
    double wy = s.world[1] * x + s.world[3] * y + s.world[5];
    double dx, dy;
    double fx = 0;  // device units per logical unit for the metric modes
    switch (s.mapMode) {
        case 2: fx = 0.1; break;      // MM_LOMETRIC
        case 3: fx = 0.01; break;     // MM_HIMETRIC
        case 4: fx = 0.254; break;    // MM_LOENGLISH
        case 5: fx = 0.0254; break;   // MM_HIENGLISH
        case 6: fx = 25.4 / 1440; break;  // MM_TWIPS
        default: break;
    }
    if (fx > 0) {
        dx = (wx - s.winOrgX) * fx * pxPerMmX_ + s.vpOrgX;
        dy = -(wy - s.winOrgY) * fx * pxPerMmY_ + s.vpOrgY;
    } else if ((s.mapMode == 7 || s.mapMode == 8) && s.winExtX != 0 && s.winExtY != 0) {
        double kx = s.vpExtX / s.winExtX;
        double ky = s.vpExtY / s.winExtY;
        if (s.mapMode == 7) {  // MM_ISOTROPIC: same scale on both axes
            double k = std::min(std::fabs(kx), std::fabs(ky));
            kx = kx < 0 ? -k : k;
            ky = ky < 0 ? -k : k;
        }
        dx = (wx - s.winOrgX) * kx + s.vpOrgX;
        dy = (wy - s.winOrgY) * ky + s.vpOrgY;
    } else {
        dx = wx - s.winOrgX + s.vpOrgX;
        dy = wy - s.winOrgY + s.vpOrgY;
    }
    deviceToPage(dx, dy, ox, oy);
}

// [한글] 논리 단위 하나가 쪽에서 차지하는 길이 (선 굵기·글자 크기 환산).
double MetaPainter::scaleX() const {
    double x0, y0, x1, y1;
    map(0, 0, x0, y0);
    map(1, 0, x1, y1);
    return std::hypot(x1 - x0, y1 - y0);
}

double MetaPainter::scaleY() const {
    double x0, y0, x1, y1;
    map(0, 0, x0, y0);
    map(0, 1, x1, y1);
    return std::hypot(x1 - x0, y1 - y0);
}

// [한글] 개체 표의 첫 빈 칸에 개체를 넣는다 (WMF 방식).
void MetaPainter::addObject(const MetaObject& object) {
    for (auto& slot : objects_) {
        if (slot.type == MetaObject::NONE) {
            slot = object;
            return;
        }
    }
    if (objects_.size() < MAX_OBJECTS) objects_.push_back(object);
}

// [한글] 지정 번호 칸에 개체를 넣는다 (EMF 방식, 상한 65536).
void MetaPainter::setObject(int32_t index, const MetaObject& object) {
    if (index < 0 || static_cast<size_t>(index) >= MAX_OBJECTS) return;
    if (static_cast<size_t>(index) >= objects_.size()) objects_.resize(static_cast<size_t>(index) + 1);
    objects_[static_cast<size_t>(index)] = object;
}

// [한글] 개체를 현재 펜/브러시/글꼴로 고른다.
void MetaPainter::selectObject(int32_t index) {
    if (index < 0) {
        selectStock(index & 0x7FFFFFFF);
        return;
    }
    if (static_cast<size_t>(index) >= objects_.size()) return;
    const MetaObject& o = objects_[static_cast<size_t>(index)];
    if (o.type == MetaObject::PEN) state_.pen = o.pen;
    else if (o.type == MetaObject::BRUSH) state_.brush = o.brush;
    else if (o.type == MetaObject::FONT) state_.font = o.font;
}

// [한글] 기본 개체(흰/검은 브러시, 빈 펜 등)를 고른다.
void MetaPainter::selectStock(int32_t stock) {
    static const int32_t GRAYS[5] = {0xFFFFFF, 0xC0C0C0, 0x808080, 0x404040, 0x000000};
    if (stock >= 0 && stock <= 4) {
        state_.brush = MetaBrush();
        state_.brush.color = GRAYS[stock];
    } else if (stock == 5) {
        state_.brush.style = MetaBrush::NULL_STYLE;
    } else if (stock == 6 || stock == 7) {
        state_.pen = MetaPen();
        state_.pen.color = stock == 6 ? 0xFFFFFF : 0;
    } else if (stock == 8) {
        state_.pen.style = MetaPen::NULL_STYLE;
    } else if (stock >= 10 && stock <= 17 && stock != 15) {
        state_.font = MetaFont();
    }
}

// [한글] 개체 표에서 지운다.
void MetaPainter::deleteObject(int32_t index) {
    if (index >= 0 && static_cast<size_t>(index) < objects_.size()) objects_[static_cast<size_t>(index)] = MetaObject();
}

// [한글] 논리 좌표로 패스를 만든다 (쪽 좌표로 바꿔 넣음).
void MetaPainter::moveTo(raster::Path& p, double x, double y) const {
    double px, py;
    map(x, y, px, py);
    p.moveTo(px, py);
}

void MetaPainter::lineTo(raster::Path& p, double x, double y) const {
    double px, py;
    map(x, y, px, py);
    p.lineTo(px, py);
}

void MetaPainter::cubicTo(raster::Path& p, double x1, double y1, double x2, double y2, double x3, double y3) const {
    double a, b, c, d, e, f;
    map(x1, y1, a, b);
    map(x2, y2, c, d);
    map(x3, y3, e, f);
    p.cubicTo(a, b, c, d, e, f);
}

// [한글] 타원/둥근 사각형/호 패스 (호는 시작·끝 점 방향으로 각도를 구하고 그리기 방향을 따른다).
void MetaPainter::ellipse(raster::Path& p, double l, double t, double r, double b) const {
    double cx = (l + r) / 2, cy = (t + b) / 2;
    double rx = (r - l) / 2, ry = (b - t) / 2;
    double kx = rx * KAPPA, ky = ry * KAPPA;
    moveTo(p, cx + rx, cy);
    cubicTo(p, cx + rx, cy + ky, cx + kx, cy + ry, cx, cy + ry);
    cubicTo(p, cx - kx, cy + ry, cx - rx, cy + ky, cx - rx, cy);
    cubicTo(p, cx - rx, cy - ky, cx - kx, cy - ry, cx, cy - ry);
    cubicTo(p, cx + kx, cy - ry, cx + rx, cy - ky, cx + rx, cy);
    p.close();
}

void MetaPainter::roundRect(raster::Path& p, double l, double t, double r, double b, double rw, double rh) const {
    if (l > r) std::swap(l, r);
    if (t > b) std::swap(t, b);
    double rx = std::min(std::fabs(rw) / 2, (r - l) / 2);
    double ry = std::min(std::fabs(rh) / 2, (b - t) / 2);
    double kx = rx * (1 - KAPPA), ky = ry * (1 - KAPPA);
    moveTo(p, l + rx, t);
    lineTo(p, r - rx, t);
    cubicTo(p, r - kx, t, r, t + ky, r, t + ry);
    lineTo(p, r, b - ry);
    cubicTo(p, r, b - ky, r - kx, b, r - rx, b);
    lineTo(p, l + rx, b);
    cubicTo(p, l + kx, b, l, b - ky, l, b - ry);
    lineTo(p, l, t + ry);
    cubicTo(p, l, t + ky, l + kx, t, l + rx, t);
    p.close();
}

void MetaPainter::arc(raster::Path& p, double l, double t, double r, double b, double xs, double ys, double xe,
                      double ye, int32_t mode, bool lineToStart) const {
    double cx = (l + r) / 2, cy = (t + b) / 2;
    double rx = std::fabs(r - l) / 2, ry = std::fabs(b - t) / 2;
    if (rx <= 0 || ry <= 0) return;
    // Angles measured counter-clockwise on screen (y down in logical space).
    double a0 = std::atan2(-(ys - cy) / ry, (xs - cx) / rx);
    double a1 = std::atan2(-(ye - cy) / ry, (xe - cx) / rx);
    double sweep = a1 - a0;
    if (sweep <= 1e-9) sweep += 2 * PI;
    auto px = [&](double a) { return cx + rx * std::cos(a); };
    auto py = [&](double a) { return cy - ry * std::sin(a); };
    if (mode == 2) {
        moveTo(p, cx, cy);
        lineTo(p, px(a0), py(a0));
    } else if (lineToStart) {
        lineTo(p, px(a0), py(a0));
    } else {
        moveTo(p, px(a0), py(a0));
    }
    int32_t parts = static_cast<int32_t>(std::ceil(sweep / (PI / 2)));
    if (parts < 1) parts = 1;
    double step = sweep / parts;
    double k = 4.0 / 3.0 * std::tan(step / 4);
    double a = a0;
    for (int32_t i = 0; i < parts; i++) {
        double b2 = a + step;
        double x0 = px(a), y0 = py(a), x3 = px(b2), y3 = py(b2);
        double d0x = -rx * std::sin(a), d0y = -ry * std::cos(a);
        double d3x = -rx * std::sin(b2), d3y = -ry * std::cos(b2);
        cubicTo(p, x0 + k * d0x, y0 + k * d0y, x3 - k * d3x, y3 - k * d3y, x3, y3);
        a = b2;
    }
    if (mode != 0) p.close();
}

// [한글] 자르기 영역 적용 시작/끝 (Device 자르기 스택).
void MetaPainter::beginClip() {
    clipPushed_ = false;
    if (!state_.clip) return;
    const double* c = state_.clipBox;
    dev_.pushClip(c[0], c[1], std::max(0.0, c[2] - c[0]), std::max(0.0, c[3] - c[1]));
    clipPushed_ = true;
}

void MetaPainter::endClip() {
    if (clipPushed_) dev_.popClip();
    clipPushed_ = false;
}

// [한글] 펜으로 패스 테두리를 그린다 (선 종류, 굵기는 최소 1화소).
void MetaPainter::strokePath(const raster::Path& path, double width, int32_t argb, int32_t type) {
    const std::vector<int32_t>& verbs = path.verbs();
    const std::vector<double>& c = path.coords();
    bool joints = width * dev_.scale() >= 2.5 && type == render::Device::LINE_SOLID;
    auto dot = [&](double x, double y) {
        if (!joints) return;
        raster::Path d;
        double rr = width / 2, k = rr * KAPPA;
        d.moveTo(x + rr, y);
        d.cubicTo(x + rr, y + k, x + k, y + rr, x, y + rr);
        d.cubicTo(x - k, y + rr, x - rr, y + k, x - rr, y);
        d.cubicTo(x - rr, y - k, x - k, y - rr, x, y - rr);
        d.cubicTo(x + k, y - rr, x + rr, y - k, x + rr, y);
        d.close();
        dev_.fillPath(d, argb);
    };
    size_t i = 0;
    double sx = 0, sy = 0, px = 0, py = 0;
    for (int32_t verb : verbs) {
        if (verb == raster::Path::MOVE) {
            px = sx = c[i];
            py = sy = c[i + 1];
            i += 2;
        } else if (verb == raster::Path::LINE) {
            dev_.drawLine(px, py, c[i], c[i + 1], width, argb, type);
            px = c[i];
            py = c[i + 1];
            dot(px, py);
            i += 2;
        } else if (verb == raster::Path::QUAD || verb == raster::Path::CUBIC) {
            bool cubic = verb == raster::Path::CUBIC;
            double x1 = c[i], y1 = c[i + 1], x2 = c[i + 2], y2 = c[i + 3];
            double x3 = cubic ? c[i + 4] : x2, y3 = cubic ? c[i + 5] : y2;
            double x0 = px, y0 = py;
            for (int32_t k = 1; k <= CURVE_STEPS; k++) {
                double t = static_cast<double>(k) / CURVE_STEPS;
                double u = 1 - t;
                double nx, ny;
                if (cubic) {
                    nx = u * u * u * x0 + 3 * u * u * t * x1 + 3 * u * t * t * x2 + t * t * t * x3;
                    ny = u * u * u * y0 + 3 * u * u * t * y1 + 3 * u * t * t * y2 + t * t * t * y3;
                } else {
                    nx = u * u * x0 + 2 * u * t * x1 + t * t * x2;
                    ny = u * u * y0 + 2 * u * t * y1 + t * t * y2;
                }
                dev_.drawLine(px, py, nx, ny, width, argb, type);
                px = nx;
                py = ny;
            }
            dot(px, py);
            i += cubic ? 6 : 4;
        } else if (verb == raster::Path::CLOSE) {
            if (px != sx || py != sy) dev_.drawLine(px, py, sx, sy, width, argb, type);
            px = sx;
            py = sy;
        }
    }
}

// [한글] 현재 브러시로 채우고(채우기 규칙 반영) 현재 펜으로 테두리를 그린다.
void MetaPainter::fillAndStroke(const raster::Path& path, bool fill, bool stroke) {
    if (path.isEmpty()) return;
    beginClip();
    int32_t rule = state_.fillMode == WINDING ? raster::Rasterizer::NONZERO : raster::Rasterizer::EVEN_ODD;
    if (fill && state_.brush.style != MetaBrush::NULL_STYLE) {
        if (state_.brush.style == MetaBrush::HATCHED) {
            if (state_.bkMode == OPAQUE_BK) dev_.fillPath(path, argbOf(state_.bkColor), rule);
            int32_t c = argbOf(state_.brush.color);
            dev_.fillPath(path, (c & 0x00FFFFFF) | 0x60000000, rule);
        } else {
            dev_.fillPath(path, argbOf(state_.brush.color), rule);
        }
    }
    if (stroke && (state_.pen.style & 0xF) != MetaPen::NULL_STYLE) {
        double w = state_.pen.width * (scaleX() + scaleY()) / 2;
        strokePath(path, w, argbOf(state_.pen.color), lineType(state_.pen.style));
    }
    endClip();
}

// [한글] 사각형을 COLORREF 색으로 채운다.
void MetaPainter::fillRect(double x0, double y0, double x1, double y1, int32_t colorRef) {
    raster::Path p;
    moveTo(p, x0, y0);
    lineTo(p, x1, y0);
    lineTo(p, x1, y1);
    lineTo(p, x0, y1);
    p.close();
    beginClip();
    dev_.fillPath(p, argbOf(colorRef), raster::Rasterizer::NONZERO);
    endClip();
}

// [한글] 자르기 영역을 사각형과 겹치는 부분으로 좁힌다.
void MetaPainter::intersectClip(double l, double t, double r, double b) {
    double x0, y0, x1, y1;
    map(l, t, x0, y0);
    map(r, b, x1, y1);
    double box[4] = {std::min(x0, x1), std::min(y0, y1), std::max(x0, x1), std::max(y0, y1)};
    if (state_.clip) {
        box[0] = std::max(box[0], state_.clipBox[0]);
        box[1] = std::max(box[1], state_.clipBox[1]);
        box[2] = std::min(box[2], state_.clipBox[2]);
        box[3] = std::min(box[3], state_.clipBox[3]);
    }
    for (int32_t i = 0; i < 4; i++) state_.clipBox[i] = box[i];
    state_.clip = true;
}

// [한글] 장치 좌표 사각형으로 자르기 (replace 면 바꾸고, 아니면 좁힘).
void MetaPainter::clipDevice(double l, double t, double r, double b, bool replace) {
    double x0, y0, x1, y1;
    deviceToPage(l, t, x0, y0);
    deviceToPage(r, b, x1, y1);
    double box[4] = {std::min(x0, x1), std::min(y0, y1), std::max(x0, x1), std::max(y0, y1)};
    if (state_.clip && !replace) {
        box[0] = std::max(box[0], state_.clipBox[0]);
        box[1] = std::max(box[1], state_.clipBox[1]);
        box[2] = std::min(box[2], state_.clipBox[2]);
        box[3] = std::min(box[3], state_.clipBox[3]);
    }
    for (int32_t i = 0; i < 4; i++) state_.clipBox[i] = box[i];
    state_.clip = true;
}

// [한글] DIB 의 평균 색.
int32_t MetaPainter::averageColor(const std::vector<uint8_t>& dib) {
    try {
        if (!codec::BmpDecoder::isBmp(dib)) return 0xC0C0C0;
        std::unique_ptr<raster::Bitmap> img = codec::BmpDecoder::decode(dib);
        int64_t r = 0, g = 0, b = 0, n = 0;
        for (int32_t px : img->pixels()) {
            r += (px >> 16) & 0xFF;
            g += (px >> 8) & 0xFF;
            b += px & 0xFF;
            n++;
        }
        if (n == 0) return 0xC0C0C0;
        return static_cast<int32_t>((r / n) | ((g / n) << 8) | ((b / n) << 16));
    } catch (const HwpException&) {
        return 0xC0C0C0;
    }
}

// [한글] ANSI 글자를 글꼴 문자 집합에 따라 유니코드로 (한글 문자 집합은 CP949, 기호 문자 집합은 U+F0xx).
std::u16string MetaPainter::decodeAnsi(const uint8_t* data, size_t length, int32_t charset) {
    if (charset == 129 || charset == 1 || charset == 0) {
        // Korean (and the default charset, which on Korean systems is code page 949).
        bool high = false;
        for (size_t i = 0; i < length; i++) high = high || data[i] >= 0x80;
        if (high && charset != 0) return io::Cp949::decode(data, length);
        if (high) {
            std::u16string k = io::Cp949::decode(data, length);
            if (k.find(u'\uFFFD') == std::u16string::npos) return k;
        }
    }
    std::u16string out;
    for (size_t i = 0; i < length && data[i] != 0; i++) {
        uint8_t b = data[i];
        if (charset == 2 && b >= 0x20) out.push_back(static_cast<char16_t>(0xF000 + b));  // SYMBOL_CHARSET
        else out.push_back(static_cast<char16_t>(b));
    }
    return out;
}

// [한글] 글자 출력 (TextOut/ExtTextOut): 글꼴 높이(양수는 셀 높이, 음수는 글자 높이), 기울기, 정렬,
// 글자별 간격(dx), 불투명 배경 사각형, 자르기 사각형을 반영한다.
void MetaPainter::text(double x, double y, const std::u16string& s, const std::vector<double>& dx, int32_t options,
                       const double* rect) {
    const MetaFont& f = state_.font;
    std::shared_ptr<font::FontSet> fonts =
        ctx_.fonts().resolve(f.face.empty() ? std::u16string(DEFAULT_FACE) : f.face, f.weight >= 600, f.italic);
    if (!fonts) return;
    const font::TrueTypeFont& primary = fonts->primary().font();
    double upm = primary.unitsPerEm() > 0 ? primary.unitsPerEm() : 1000;
    double asc = primary.ascender() / upm;
    double desc = -primary.descender() / upm;
    if (asc <= 0) asc = 0.88;
    if (desc <= 0) desc = 0.12;
    double em = std::fabs(f.height) * scaleY();
    if (f.height > 0) em /= (asc + desc);
    if (em <= 0) em = 1000;
    double ascent = em * asc, descent = em * desc;

    double rx, ry;
    bool updateCp = (state_.textAlign & 1) != 0;
    if (updateCp) map(state_.curX, state_.curY, rx, ry);
    else map(x, y, rx, ry);

    // Advances along the baseline.
    std::vector<int32_t> faceIndex(s.size(), 0), glyphs(s.size(), 0);
    std::vector<double> adv(s.size(), 0);
    double total = 0;
    double sx = scaleX();
    for (size_t i = 0; i < s.size(); i++) {
        int32_t cp = s[i];
        int32_t glyph = 0;
        faceIndex[i] = fonts->find(cp, glyph);
        glyphs[i] = glyph;
        if (i < dx.size()) {
            adv[i] = dx[i] * sx;
        } else {
            const font::FontFace& face = fonts->faces()[static_cast<size_t>(faceIndex[i])];
            double fu = face.font().unitsPerEm() > 0 ? face.font().unitsPerEm() : 1000;
            adv[i] = face.font().advanceWidth(glyph) * em / fu;
        }
        total += adv[i];
    }

    double angle = f.escapement / 10.0 * PI / 180.0;
    double ux = std::cos(angle), uy = -std::sin(angle);  // along the baseline
    double vx = -uy, vy = ux;                              // downwards, perpendicular
    double hoff = 0;
    int32_t ha = state_.textAlign & 6;
    if (ha == 2) hoff = -total;
    else if (ha == 6) hoff = -total / 2;
    double voff = 0;
    int32_t va = state_.textAlign & 24;
    if (va == 0) voff = ascent;
    else if (va == 8) voff = -descent;
    double ox = rx + ux * hoff + vx * voff;
    double oy = ry + uy * hoff + vy * voff;

    beginClip();
    bool clipped = (options & 4) != 0 && rect != nullptr;
    if ((options & 2) != 0 && rect != nullptr) {
        endClip();
        fillRect(rect[0], rect[1], rect[2], rect[3], state_.bkColor);
        beginClip();
    } else if (state_.bkMode == OPAQUE_BK && angle == 0 && total > 0) {
        raster::Path bg;
        bg.addRect(std::min(ox, ox + total), oy - ascent, std::fabs(total), ascent + descent);
        dev_.fillPath(bg, argbOf(state_.bkColor), raster::Rasterizer::NONZERO);
    }
    if (clipped) {
        double x0, y0, x1, y1;
        map(rect[0], rect[1], x0, y0);
        map(rect[2], rect[3], x1, y1);
        dev_.pushClip(std::min(x0, x1), std::min(y0, y1), std::fabs(x1 - x0), std::fabs(y1 - y0));
    }
    int32_t color = argbOf(state_.textColor);
    double pen = 0;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] > 0x20) {
            const font::FontFace& face = fonts->faces()[static_cast<size_t>(faceIndex[i])];
            raster::Path g = font::GlyphCache::glyphPath(face, glyphs[i], em, 1.0, 0);
            double ex = ox + ux * pen, ey = oy + uy * pen;
            dev_.fillPath(g.transformed(ux, uy, vx, vy, ex, ey), color, raster::Rasterizer::NONZERO);
        }
        pen += adv[i];
    }
    double lw = std::max(em * 0.05, 1.0 / dev_.scale());
    if (f.underline) {
        double d = descent * 0.45;
        dev_.drawLine(ox + vx * d, oy + vy * d, ox + vx * d + ux * total, oy + vy * d + uy * total, lw, color,
                      render::Device::LINE_SOLID);
    }
    if (f.strikeOut) {
        double d = -ascent * 0.32;
        dev_.drawLine(ox + vx * d, oy + vy * d, ox + vx * d + ux * total, oy + vy * d + uy * total, lw, color,
                      render::Device::LINE_SOLID);
    }
    if (clipped) dev_.popClip();
    endClip();
    if (updateCp) {
        // Advance the current position by the text width (logical units, horizontal text).
        if (sx > 0) state_.curX += total / sx * (ux >= 0 ? 1 : -1);
    }
}

// [한글] DIB 의 (sx,sy,sw,sh) 영역을 대상 사각형에 그린다 (StretchBlt/StretchDIBits).
void MetaPainter::bitmap(const std::vector<uint8_t>& dib, double sx, double sy, double sw, double sh, double dx,
                         double dy, double dw, double dh, int64_t rop) {
    std::unique_ptr<raster::Bitmap> img;
    try {
        if (!codec::BmpDecoder::isBmp(dib)) return;
        img = codec::BmpDecoder::decode(dib);
    } catch (const HwpException&) {
        return;
    }
    if (!img || img->width() <= 0 || img->height() <= 0) return;
    rop &= 0xFFFFFFFFLL;
    // Masking blits: drop the colour the operation leaves unchanged.
    int32_t drop = -1;
    if (rop == 0x008800C6LL) drop = 0xFFFFFF;                          // SRCAND: white keeps the destination
    else if (rop == 0x00EE0086LL || rop == 0x00660046LL) drop = 0;     // SRCPAINT, SRCINVERT: black does
    if (drop >= 0) {
        for (int32_t& px : img->pixels()) {
            if ((px & 0xFFFFFF) == drop) px = 0;
        }
    }
    double iw = img->width(), ih = img->height();
    if (sw <= 0 || sh <= 0) {
        sx = 0;
        sy = 0;
        sw = iw;
        sh = ih;
    }
    sx = std::max(0.0, std::min(sx, iw - 1));
    sy = std::max(0.0, std::min(sy, ih - 1));
    sw = std::max(1.0, std::min(std::fabs(sw), iw - sx));
    sh = std::max(1.0, std::min(std::fabs(sh), ih - sy));
    double x0, y0, x1, y1;
    map(dx, dy, x0, y0);
    map(dx + dw, dy + dh, x1, y1);
    beginClip();
    dev_.drawImage(*img, sx, sy, sw, sh, std::min(x0, x1), std::min(y0, y1), std::fabs(x1 - x0), std::fabs(y1 - y0));
    endClip();
}

// [한글] PatBlt: BLACKNESS/WHITENESS/PATCOPY 만 사각형 채우기로 흉내 낸다.
void MetaPainter::patBlt(double x, double y, double w, double h, int64_t rop) {
    rop &= 0xFFFFFFFFLL;
    if (rop == 0x00000042LL) {
        fillRect(x, y, x + w, y + h, 0);
    } else if (rop == 0x00FF0062LL) {
        fillRect(x, y, x + w, y + h, 0xFFFFFF);
    } else if (rop == 0x00F00021LL && state_.brush.style != MetaBrush::NULL_STYLE) {
        fillRect(x, y, x + w, y + h, state_.brush.color);
    }
}

} // namespace metafile
} // namespace hwpimg
