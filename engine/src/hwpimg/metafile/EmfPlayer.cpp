// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.metafile.EmfPlayer
#include "hwpimg/metafile/EmfPlayer.h"

#include "hwpimg/metafile/MetaPainter.h"

#include <algorithm>
#include <cmath>
#include <cstring>

namespace hwpimg {
namespace metafile {

namespace {

// [한글] EMF(확장 메타파일) 재생기: 문서 속 EMF 그림을 레코드 단위로 읽어 MetaPainter 로 그린다. 레코드 읽기 도우미 (범위 밖은 0).
class Rec {
public:
    Rec(const std::vector<uint8_t>& d, size_t start, size_t size) : d_(d), start_(start), size_(size) {}
    int64_t u32(size_t o) const {
        if (o + 4 > size_) return 0;
        size_t p = start_ + o;
        return static_cast<int64_t>(d_[p]) | (static_cast<int64_t>(d_[p + 1]) << 8) |
               (static_cast<int64_t>(d_[p + 2]) << 16) | (static_cast<int64_t>(d_[p + 3]) << 24);
    }
    int32_t i32(size_t o) const {
        int64_t v = u32(o);
        return static_cast<int32_t>(v >= 0x80000000LL ? v - 0x100000000LL : v);
    }
    int32_t u16(size_t o) const {
        if (o + 2 > size_) return 0;
        return d_[start_ + o] | (d_[start_ + o + 1] << 8);
    }
    int32_t i16(size_t o) const {
        int32_t v = u16(o);
        return v >= 0x8000 ? v - 0x10000 : v;
    }
    double f32(size_t o) const {
        uint32_t bits = static_cast<uint32_t>(u32(o));
        float f;
        std::memcpy(&f, &bits, 4);
        if (!std::isfinite(f)) return 0;
        return f;
    }
    size_t size() const { return size_; }
    const uint8_t* at(size_t o) const { return d_.data() + start_ + o; }
    bool has(size_t o, size_t len) const { return o <= size_ && len <= size_ - o; }
    /// BITMAPINFO at (offBmi, cbBmi) followed by the bits at (offBits, cbBits), as one packed DIB.
    // [한글] 레코드 안의 비트맵 정보(BITMAPINFO)와 화소를 이어 DIB 하나로 만든다. 범위가 틀리면 빈 벡터.
    std::vector<uint8_t> dib(int64_t offBmi, int64_t cbBmi, int64_t offBits, int64_t cbBits) const {
        std::vector<uint8_t> out;
        if (cbBmi <= 0 || !has(static_cast<size_t>(offBmi), static_cast<size_t>(cbBmi))) return out;
        if (cbBits < 0 || !has(static_cast<size_t>(offBits), static_cast<size_t>(cbBits))) return out;
        out.insert(out.end(), at(static_cast<size_t>(offBmi)), at(static_cast<size_t>(offBmi)) + cbBmi);
        out.insert(out.end(), at(static_cast<size_t>(offBits)), at(static_cast<size_t>(offBits)) + cbBits);
        return out;
    }

private:
    const std::vector<uint8_t>& d_;
    size_t start_;
    size_t size_;
};

// [한글] 2x3 변환 행렬 곱 (SetWorldTransform/ModifyWorldTransform).
void multiply(const double* a, const double* b, double* out) {
    // out = a then b (apply a first): x' = b(a(x)).
    double r[6];
    r[0] = a[0] * b[0] + a[1] * b[2];
    r[1] = a[0] * b[1] + a[1] * b[3];
    r[2] = a[2] * b[0] + a[3] * b[2];
    r[3] = a[2] * b[1] + a[3] * b[3];
    r[4] = a[4] * b[0] + a[5] * b[2] + b[4];
    r[5] = a[4] * b[1] + a[5] * b[3] + b[5];
    for (int32_t i = 0; i < 6; i++) out[i] = r[i];
}

} // namespace

// [한글] EMF 머리(레코드 종류 1, ' EMF' 서명, 머리 크기)로 판별.
bool EmfPlayer::isEmf(const std::vector<uint8_t>& d) {
    if (d.size() < 88) return false;
    Rec h(d, 0, d.size());
    return h.u32(0) == 1 && h.u32(40) == 0x464D4520LL && h.u32(4) >= 88 && h.u32(4) <= static_cast<int64_t>(d.size());
}

// [한글] EMF 를 (x, y, w, h) 상자에 맞춰 그린다. 머리의 그림 틀(frame)을 기준으로 좌표를 맞추고,
// 상태 저장/복원, 변환 행렬, 펜·브러시·글꼴 개체, 패스(Begin/EndPath), 도형, 글자, 비트맵, 자르기 레코드를 처리한다.
// 모르는 레코드는 건너뛴다. 레코드 수와 크기를 확인해 깨진 파일에서도 멈추지 않는다.
void EmfPlayer::play(render::RenderContext& ctx, render::Device& dev, const std::vector<uint8_t>& d, double x,
                     double y, double w, double h) {
    if (!isEmf(d) || w <= 0 || h <= 0) return;
    Rec hdr(d, 0, d.size());
    double bounds[4] = {static_cast<double>(hdr.i32(8)), static_cast<double>(hdr.i32(12)),
                        static_cast<double>(hdr.i32(16)), static_cast<double>(hdr.i32(20))};
    double frame[4] = {static_cast<double>(hdr.i32(24)), static_cast<double>(hdr.i32(28)),
                       static_cast<double>(hdr.i32(32)), static_cast<double>(hdr.i32(36))};
    double devX = hdr.i32(72), devY = hdr.i32(76), mmX = hdr.i32(80), mmY = hdr.i32(84);
    double pxPerMmX = devX > 0 && mmX > 0 ? devX / mmX : 3.78;
    double pxPerMmY = devY > 0 && mmY > 0 ? devY / mmY : 3.78;
    // Picture frame in device pixels.
    double fx0 = frame[0] * pxPerMmX / 100, fy0 = frame[1] * pxPerMmY / 100;
    double fx1 = frame[2] * pxPerMmX / 100, fy1 = frame[3] * pxPerMmY / 100;
    if (fx1 - fx0 < 1 || fy1 - fy0 < 1) {
        fx0 = bounds[0];
        fy0 = bounds[1];
        fx1 = bounds[2] + 1;
        fy1 = bounds[3] + 1;
    }
    if (fx1 <= fx0 || fy1 <= fy0) return;

    MetaPainter painter(ctx, dev);
    painter.setEmf(true);
    painter.setDeviceResolution(pxPerMmX, pxPerMmY);
    double sx = w / (fx1 - fx0), sy = h / (fy1 - fy0);
    painter.setDeviceMap(sx, sy, x - fx0 * sx, y - fy0 * sy);

    bool inPath = false;
    raster::Path path;      // current path bracket (page HWPUNIT)
    bool figureOpen = false;
    auto emit = [&](const raster::Path& p, bool fill, bool stroke) {
        if (inPath) {
            path.append(p);
        } else {
            painter.fillAndStroke(p, fill, stroke);
        }
    };

    dev.pushClip(x, y, w, h);
    size_t pos = 0;
    int32_t n = 0;
    while (pos + 8 <= d.size() && n++ < MAX_RECORDS) {
        Rec head(d, pos, d.size() - pos);
        int64_t type = head.u32(0);
        int64_t size = head.u32(4);
        if (size < 8 || (size & 3) != 0 || static_cast<size_t>(size) > d.size() - pos) break;
        Rec r(d, pos, static_cast<size_t>(size));
        pos += static_cast<size_t>(size);
        MetaPainter::State& st = painter.state();
        if (type == 14) break;  // EOF
        switch (type) {
            case 9:
                st.winExtX = r.i32(8);
                st.winExtY = r.i32(12);
                break;
            case 10:
                st.winOrgX = r.i32(8);
                st.winOrgY = r.i32(12);
                break;
            case 11:
                st.vpExtX = r.i32(8);
                st.vpExtY = r.i32(12);
                break;
            case 12:
                st.vpOrgX = r.i32(8);
                st.vpOrgY = r.i32(12);
                break;
            case 17:
                st.mapMode = r.i32(8);
                break;
            case 18:
                st.bkMode = r.i32(8);
                break;
            case 19:
                st.fillMode = r.i32(8);
                break;
            case 22:
                st.textAlign = r.i32(8);
                break;
            case 24:
                st.textColor = static_cast<int32_t>(r.u32(8) & 0xFFFFFF);
                break;
            case 25:
                st.bkColor = static_cast<int32_t>(r.u32(8) & 0xFFFFFF);
                break;
            case 33:
                painter.save();
                break;
            case 34:
                painter.restore(r.i32(8));
                break;
            case 35:  // SETWORLDTRANSFORM
                for (int32_t i = 0; i < 6; i++) st.world[i] = r.f32(8 + 4 * static_cast<size_t>(i));
                break;
            case 36: {  // MODIFYWORLDTRANSFORM
                double xf[6];
                for (int32_t i = 0; i < 6; i++) xf[i] = r.f32(8 + 4 * static_cast<size_t>(i));
                int64_t mode = r.u32(32);
                if (mode == 1) {
                    double id[6] = {1, 0, 0, 1, 0, 0};
                    std::copy(id, id + 6, st.world);
                } else if (mode == 2) {
                    multiply(xf, st.world, st.world);
                } else if (mode == 3) {
                    multiply(st.world, xf, st.world);
                } else if (mode == 4) {
                    std::copy(xf, xf + 6, st.world);
                }
                break;
            }
            case 37:
                painter.selectObject(r.i32(8));
                break;
            case 40:
                painter.deleteObject(r.i32(8));
                break;
            case 38: {  // CREATEPEN
                MetaObject o;
                o.type = MetaObject::PEN;
                o.pen.style = r.i32(12) & 0xF;
                o.pen.width = std::abs(r.i32(16));
                o.pen.color = static_cast<int32_t>(r.u32(24) & 0xFFFFFF);
                painter.setObject(r.i32(8), o);
                break;
            }
            case 95: {  // EXTCREATEPEN
                MetaObject o;
                o.type = MetaObject::PEN;
                int64_t style = r.u32(28);
                o.pen.style = static_cast<int32_t>(style & 0xF);
                o.pen.width = (style & 0x00010000LL) != 0 ? static_cast<double>(r.u32(32)) : 0.0;
                if (r.u32(36) == 1) o.pen.style = MetaPen::NULL_STYLE;  // BS_NULL brush
                o.pen.color = static_cast<int32_t>(r.u32(40) & 0xFFFFFF);
                painter.setObject(r.i32(8), o);
                break;
            }
            case 39: {  // CREATEBRUSHINDIRECT
                MetaObject o;
                o.type = MetaObject::BRUSH;
                o.brush.style = r.i32(12);
                o.brush.color = static_cast<int32_t>(r.u32(16) & 0xFFFFFF);
                o.brush.hatch = r.i32(20);
                if (o.brush.style > 2) o.brush.style = MetaBrush::SOLID;
                painter.setObject(r.i32(8), o);
                break;
            }
            case 93:    // CREATEDIBPATTERNBRUSHPT
            case 94: {  // CREATEMONOBRUSH
                MetaObject o;
                o.type = MetaObject::BRUSH;
                o.brush.color = MetaPainter::averageColor(r.dib(r.u32(16), r.u32(20), r.u32(24), r.u32(28)));
                painter.setObject(r.i32(8), o);
                break;
            }
            case 82: {  // EXTCREATEFONTINDIRECTW
                MetaObject o;
                o.type = MetaObject::FONT;
                o.font.height = r.i32(12);
                o.font.width = r.i32(16);
                o.font.escapement = r.i32(20);
                o.font.weight = r.i32(28);
                if (r.has(32, 8)) {
                    o.font.italic = *r.at(32) != 0;
                    o.font.underline = *r.at(33) != 0;
                    o.font.strikeOut = *r.at(34) != 0;
                    o.font.charset = *r.at(35);
                }
                for (size_t i = 0; i < 32 && r.has(40 + 2 * i, 2); i++) {
                    int32_t c = r.u16(40 + 2 * i);
                    if (c == 0) break;
                    o.font.face.push_back(static_cast<char16_t>(c));
                }
                painter.setObject(r.i32(8), o);
                break;
            }
            case 49: {  // CREATEPALETTE
                MetaObject o;
                o.type = MetaObject::OTHER;
                painter.setObject(r.i32(8), o);
                break;
            }
            case 27:  // MOVETOEX
                st.curX = r.i32(8);
                st.curY = r.i32(12);
                if (inPath) {
                    painter.moveTo(path, st.curX, st.curY);
                    figureOpen = true;
                }
                break;
            case 54: {  // LINETO
                double nx = r.i32(8), ny = r.i32(12);
                if (inPath) {
                    if (!figureOpen) painter.moveTo(path, st.curX, st.curY);
                    painter.lineTo(path, nx, ny);
                    figureOpen = true;
                } else {
                    raster::Path p;
                    painter.moveTo(p, st.curX, st.curY);
                    painter.lineTo(p, nx, ny);
                    painter.fillAndStroke(p, false, true);
                }
                st.curX = nx;
                st.curY = ny;
                break;
            }
            case 2: case 3: case 4: case 5: case 6:
            case 85: case 86: case 87: case 88: case 89: {
                bool small = type >= 85;
                int64_t kind = small ? type - 83 : type;  // 2 bezier, 3 polygon, 4 polyline, 5 bezierTo, 6 polylineTo
                int64_t count = r.u32(24);
                size_t step = small ? 4 : 8;
                if (count <= 0 || !r.has(28, static_cast<size_t>(count) * step)) break;
                auto px = [&](int64_t i) -> double {
                    size_t o = 28 + static_cast<size_t>(i) * step;
                    return small ? r.i16(o) : r.i32(o);
                };
                auto py = [&](int64_t i) -> double {
                    size_t o = 28 + static_cast<size_t>(i) * step + step / 2;
                    return small ? r.i16(o) : r.i32(o);
                };
                raster::Path p;
                bool to = kind == 5 || kind == 6;
                int64_t first = 0;
                if (to) {
                    if (inPath && figureOpen) {
                        // continue the open figure
                    } else {
                        painter.moveTo(p, st.curX, st.curY);
                    }
                } else {
                    painter.moveTo(p, px(0), py(0));
                    first = 1;
                }
                if (kind == 2 || kind == 5) {
                    for (int64_t i = first; i + 2 < count; i += 3) {
                        painter.cubicTo(p, px(i), py(i), px(i + 1), py(i + 1), px(i + 2), py(i + 2));
                    }
                } else {
                    for (int64_t i = first; i < count; i++) painter.lineTo(p, px(i), py(i));
                }
                if (kind == 3) p.close();
                if (to) {
                    st.curX = px(count - 1);
                    st.curY = py(count - 1);
                }
                if (inPath) {
                    if (to && figureOpen) {
                        // Append without the leading move: replay the segments onto the path.
                        const std::vector<int32_t>& verbs = p.verbs();
                        const std::vector<double>& c = p.coords();
                        size_t ci = 0;
                        for (int32_t v : verbs) {
                            if (v == raster::Path::LINE) {
                                path.lineTo(c[ci], c[ci + 1]);
                                ci += 2;
                            } else if (v == raster::Path::CUBIC) {
                                path.cubicTo(c[ci], c[ci + 1], c[ci + 2], c[ci + 3], c[ci + 4], c[ci + 5]);
                                ci += 6;
                            } else if (v == raster::Path::MOVE) {
                                ci += 2;
                            }
                        }
                    } else {
                        path.append(p);
                    }
                    figureOpen = kind != 3;
                } else {
                    painter.fillAndStroke(p, kind == 3, true);
                }
                break;
            }
            case 7: case 8: case 90: case 91: {  // POLYPOLYLINE(16), POLYPOLYGON(16)
                bool small = type >= 90;
                bool polygon = type == 8 || type == 91;
                int64_t polys = r.u32(24);
                int64_t total = r.u32(28);
                size_t step = small ? 4 : 8;
                if (polys <= 0 || polys > 1000000 || total <= 0) break;
                size_t ptStart = 32 + static_cast<size_t>(polys) * 4;
                if (!r.has(ptStart, static_cast<size_t>(total) * step)) break;
                raster::Path p;
                int64_t idx = 0;
                for (int64_t k = 0; k < polys; k++) {
                    int64_t cnt = r.u32(32 + static_cast<size_t>(k) * 4);
                    if (cnt <= 0 || idx + cnt > total) break;
                    for (int64_t i = 0; i < cnt; i++) {
                        size_t o = ptStart + static_cast<size_t>(idx + i) * step;
                        double vx = small ? r.i16(o) : r.i32(o);
                        double vy = small ? r.i16(o + step / 2) : r.i32(o + step / 2);
                        if (i == 0) painter.moveTo(p, vx, vy);
                        else painter.lineTo(p, vx, vy);
                    }
                    if (polygon) p.close();
                    idx += cnt;
                }
                emit(p, polygon, true);
                break;
            }
            case 42: case 43: case 44: {  // ELLIPSE, RECTANGLE, ROUNDRECT
                double l = r.i32(8), t = r.i32(12), rr = r.i32(16), b = r.i32(20);
                raster::Path p;
                if (type == 42) {
                    painter.ellipse(p, l, t, rr, b);
                } else if (type == 43) {
                    painter.moveTo(p, l, t);
                    painter.lineTo(p, rr, t);
                    painter.lineTo(p, rr, b);
                    painter.lineTo(p, l, b);
                    p.close();
                } else {
                    painter.roundRect(p, l, t, rr, b, r.i32(24), r.i32(28));
                }
                emit(p, true, true);
                break;
            }
            case 45: case 46: case 47: case 55: {  // ARC, CHORD, PIE, ARCTO
                raster::Path p;
                int32_t mode = type == 46 ? 1 : (type == 47 ? 2 : 0);
                bool arcTo = type == 55;
                if (arcTo && !(inPath && figureOpen)) painter.moveTo(p, st.curX, st.curY);
                painter.arc(p, r.i32(8), r.i32(12), r.i32(16), r.i32(20), r.i32(24), r.i32(28), r.i32(32), r.i32(36),
                            mode, arcTo);
                if (arcTo) {
                    // Current position moves to the end of the arc.
                    double cx = (r.i32(8) + r.i32(16)) / 2.0, cy = (r.i32(12) + r.i32(20)) / 2.0;
                    double rx = std::fabs(r.i32(16) - r.i32(8)) / 2.0, ry = std::fabs(r.i32(20) - r.i32(12)) / 2.0;
                    if (rx > 0 && ry > 0) {
                        double a = std::atan2(-(r.i32(36) - cy) / ry, (r.i32(32) - cx) / rx);
                        st.curX = cx + rx * std::cos(a);
                        st.curY = cy - ry * std::sin(a);
                    }
                }
                emit(p, mode != 0, true);
                if (inPath) figureOpen = mode == 0;
                break;
            }
            case 59:  // BEGINPATH
                inPath = true;
                path = raster::Path();
                figureOpen = false;
                break;
            case 60:  // ENDPATH
                inPath = false;
                break;
            case 61:  // CLOSEFIGURE
                if (inPath) {
                    path.close();
                    figureOpen = false;
                }
                break;
            case 68:  // ABORTPATH
                inPath = false;
                path = raster::Path();
                break;
            case 62: case 63: case 64:  // FILLPATH, STROKEANDFILLPATH, STROKEPATH
                inPath = false;
                painter.fillAndStroke(path, type != 64, type != 62);
                path = raster::Path();
                break;
            case 67: {  // SELECTCLIPPATH: approximated by the path's bounding box
                std::vector<double> b;
                if (path.bounds(b)) {
                    // Convert back from page units to device units for clipDevice.
                    double ix0 = (b[0] - (x - fx0 * sx)) / sx, iy0 = (b[1] - (y - fy0 * sy)) / sy;
                    double ix1 = (b[2] - (x - fx0 * sx)) / sx, iy1 = (b[3] - (y - fy0 * sy)) / sy;
                    painter.clipDevice(ix0, iy0, ix1, iy1, r.u32(8) == 5);
                }
                path = raster::Path();
                inPath = false;
                break;
            }
            case 30:  // INTERSECTCLIPRECT
                painter.intersectClip(r.i32(8), r.i32(12), r.i32(16), r.i32(20));
                break;
            case 75: {  // EXTSELECTCLIPRGN
                int64_t cb = r.u32(8);
                int64_t mode = r.u32(12);
                if (cb < 32) {
                    if (mode == 5) painter.resetClip();
                } else if (mode == 5 || mode == 1) {
                    painter.clipDevice(r.i32(32), r.i32(36), r.i32(40), r.i32(44), mode == 5);
                }
                break;
            }
            case 83: case 84: {  // EXTTEXTOUTA, EXTTEXTOUTW
                double tx = r.i32(36), ty = r.i32(40);
                int64_t nChars = r.u32(44);
                int64_t offStr = r.u32(48);
                int32_t options = static_cast<int32_t>(r.u32(52));
                double rect[4] = {static_cast<double>(r.i32(56)), static_cast<double>(r.i32(60)),
                                  static_cast<double>(r.i32(64)), static_cast<double>(r.i32(68))};
                int64_t offDx = r.u32(72);
                if (nChars <= 0 || nChars > 100000) {
                    if ((options & 2) != 0) painter.fillRect(rect[0], rect[1], rect[2], rect[3], st.bkColor);
                    break;
                }
                bool wide = type == 84;
                size_t bytes = static_cast<size_t>(nChars) * (wide ? 2 : 1);
                if (!r.has(static_cast<size_t>(offStr), bytes)) break;
                std::u16string s;
                if (wide) {
                    for (int64_t i = 0; i < nChars; i++) s.push_back(static_cast<char16_t>(r.u16(static_cast<size_t>(offStr + 2 * i))));
                } else {
                    s = MetaPainter::decodeAnsi(r.at(static_cast<size_t>(offStr)), bytes, st.font.charset);
                }
                std::vector<double> dx;
                size_t stride = (options & 0x2000) != 0 ? 8 : 4;  // ETO_PDY: x and y advances
                if (offDx > 0 && r.has(static_cast<size_t>(offDx), static_cast<size_t>(nChars) * stride)) {
                    for (int64_t i = 0; i < nChars && static_cast<size_t>(i) < s.size(); i++)
                        dx.push_back(r.i32(static_cast<size_t>(offDx) + static_cast<size_t>(i) * stride));
                    // Surrogate pairs: the second unit carries no advance of its own.
                }
                bool hasRect = rect[2] > rect[0] && rect[3] > rect[1];
                painter.text(tx, ty, s, dx, options, hasRect ? rect : nullptr);
                break;
            }
            case 81: {  // STRETCHDIBITS
                std::vector<uint8_t> dib = r.dib(r.u32(48), r.u32(52), r.u32(56), r.u32(60));
                painter.bitmap(dib, r.i32(32), r.i32(36), r.i32(40), r.i32(44), r.i32(8 + 16), r.i32(28), r.i32(72),
                               r.i32(76), r.u32(68));
                break;
            }
            case 80: {  // SETDIBITSTODEVICE
                std::vector<uint8_t> dib = r.dib(r.u32(48), r.u32(52), r.u32(56), r.u32(60));
                double cw = r.i32(40), ch = r.i32(44);
                painter.bitmap(dib, r.i32(32), r.i32(36), cw, ch, r.i32(24), r.i32(28), cw, ch, 0x00CC0020LL);
                break;
            }
            case 76: case 77: {  // BITBLT, STRETCHBLT
                double dxp = r.i32(24), dyp = r.i32(28), dw = r.i32(32), dh = r.i32(36);
                int64_t rop = r.u32(40);
                int64_t cbBmi = r.u32(88);
                if (cbBmi == 0) {
                    painter.patBlt(dxp, dyp, dw, dh, rop);
                    break;
                }
                std::vector<uint8_t> dib = r.dib(r.u32(84), cbBmi, r.u32(92), r.u32(96));
                double sw = type == 77 ? r.i32(100) : dw;
                double shh = type == 77 ? r.i32(104) : dh;
                painter.bitmap(dib, r.i32(44), r.i32(48), sw, shh, dxp, dyp, dw, dh, rop);
                break;
            }
            default:
                break;
        }
    }
    dev.popClip();
}

} // namespace metafile
} // namespace hwpimg
