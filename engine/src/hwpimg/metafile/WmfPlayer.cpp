// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.metafile.WmfPlayer
#include "hwpimg/metafile/WmfPlayer.h"

#include "hwpimg/metafile/MetaPainter.h"

#include <algorithm>
#include <cmath>

namespace hwpimg {
namespace metafile {

namespace {

// [한글] WMF(윈도우 메타파일) 재생기. 레코드를 16비트 워드 단위로 읽는 도우미 (범위 밖은 0).
class Reader {
public:
    Reader(const std::vector<uint8_t>& d, size_t start, size_t end) : d_(d), start_(start), end_(end) {}
    int32_t u16(size_t word) const {
        size_t o = start_ + word * 2;
        if (o + 2 > end_) return 0;
        return d_[o] | (d_[o + 1] << 8);
    }
    int32_t s16(size_t word) const {
        int32_t v = u16(word);
        return v >= 0x8000 ? v - 0x10000 : v;
    }
    int64_t u32(size_t word) const { return static_cast<int64_t>(u16(word)) | (static_cast<int64_t>(u16(word + 1)) << 16); }
    size_t words() const { return (end_ - start_) / 2; }
    const uint8_t* bytes(size_t word) const { return d_.data() + start_ + word * 2; }
    size_t bytesLeft(size_t word) const {
        size_t o = start_ + word * 2;
        return o >= end_ ? 0 : end_ - o;
    }
    std::vector<uint8_t> copy(size_t word) const {
        size_t o = start_ + word * 2;
        if (o >= end_) return std::vector<uint8_t>();
        return std::vector<uint8_t>(d_.begin() + static_cast<std::ptrdiff_t>(o), d_.begin() + static_cast<std::ptrdiff_t>(end_));
    }

private:
    const std::vector<uint8_t>& d_;
    size_t start_;
    size_t end_;
};

// [한글] 리틀엔디언 정수 읽기 (범위 밖은 0).
uint32_t le32(const std::vector<uint8_t>& d, size_t o) {
    if (o + 4 > d.size()) return 0;
    return static_cast<uint32_t>(d[o]) | (static_cast<uint32_t>(d[o + 1]) << 8) | (static_cast<uint32_t>(d[o + 2]) << 16)
        | (static_cast<uint32_t>(d[o + 3]) << 24);
}

int32_t le16(const std::vector<uint8_t>& d, size_t o) {
    if (o + 2 > d.size()) return 0;
    return d[o] | (d[o + 1] << 8);
}

int32_t s16(const std::vector<uint8_t>& d, size_t o) {
    int32_t v = le16(d, o);
    return v >= 0x8000 ? v - 0x10000 : v;
}

// [한글] 배치 가능(placeable, 0x9AC6CDD7) 머리 22바이트가 있으면 그 뒤가 WMF 머리 시작.
size_t headerStart(const std::vector<uint8_t>& d) {
    return le32(d, 0) == WmfPlayer::PLACEABLE_KEY ? 22 : 0;
}

// Average colour of a packed DIB (COLORREF), for pattern brushes.
// [한글] DIB 의 평균 색 (DIB 브러시를 단색으로 근사할 때).
int32_t averageColor(const std::vector<uint8_t>& dib) {
    return MetaPainter::averageColor(dib);
}

// [한글] 그림의 범위 상자를 점 하나만큼 넓힌다 (창 정보가 없을 때 그림 범위를 구함).
void growBounds(double* b, double x, double y) {
    b[0] = std::min(b[0], x);
    b[1] = std::min(b[1], y);
    b[2] = std::max(b[2], x);
    b[3] = std::max(b[3], y);
}

} // namespace

// [한글] WMF 머리(종류 1/2, 머리 크기 9워드, 버전 0x0100/0x0300)로 판별.
bool WmfPlayer::isWmf(const std::vector<uint8_t>& d) {
    if (d.size() < 18) return false;
    size_t h = headerStart(d);
    if (h == 22 && d.size() < 40) return false;
    int32_t type = le16(d, h);
    int32_t headerSize = le16(d, h + 2);
    int32_t version = le16(d, h + 4);
    return (type == 1 || type == 2) && headerSize == 9 && (version == 0x0100 || version == 0x0300);
}

// [한글] WMF 를 (x, y, w, h) 상자에 맞춰 그린다. 기준 틀은 배치 가능 머리의 범위, 없으면 첫 SetWindowExt/Org,
// 그것도 없으면 그림 전체를 한 번 훑어 구한 범위. 매핑 모드, 개체(펜·브러시·글꼴·팔레트), 도형, 글자,
// 비트맵(StretchDIB 등), 자르기를 처리한다. 레코드 수 상한으로 깨진 파일을 막는다.
void WmfPlayer::play(render::RenderContext& ctx, render::Device& dev, const std::vector<uint8_t>& d, double x,
                     double y, double w, double h) {
    if (!isWmf(d) || w <= 0 || h <= 0) return;
    size_t start = headerStart(d) + 18;

    // Frame: the placeable bounding box, else the first window, else the extent of the drawing.
    double frame[4] = {0, 0, 0, 0};
    bool haveFrame = false;
    if (start == 40) {
        frame[0] = s16(d, 6);
        frame[1] = s16(d, 8);
        frame[2] = s16(d, 10);
        frame[3] = s16(d, 12);
        haveFrame = frame[2] != frame[0] && frame[3] != frame[1];
    }
    bool hasWindow = false;
    double bounds[4] = {1e18, 1e18, -1e18, -1e18};
    {
        size_t p = start;
        int32_t n = 0;
        while (p + 6 <= d.size() && n++ < MAX_RECORDS) {
            uint32_t size = le32(d, p);
            int32_t fn = le16(d, p + 4);
            if (size < 3 || p + static_cast<size_t>(size) * 2 > d.size() || fn == 0) break;
            Reader r(d, p + 6, p + static_cast<size_t>(size) * 2);
            if (fn == 0x020C) hasWindow = true;
            if (!hasWindow && !haveFrame) {
                if (fn == 0x0214 || fn == 0x0213) growBounds(bounds, r.s16(1), r.s16(0));
                else if (fn == 0x041B || fn == 0x0418 || fn == 0x061C) {
                    size_t o = fn == 0x061C ? 2 : 0;
                    growBounds(bounds, r.s16(o + 3), r.s16(o + 2));
                    growBounds(bounds, r.s16(o + 1), r.s16(o));
                } else if (fn == 0x0325 || fn == 0x0324) {
                    int32_t count = r.s16(0);
                    for (int32_t i = 0; i < count && static_cast<size_t>(2 + 2 * i) < r.words(); i++)
                        growBounds(bounds, r.s16(1 + 2 * i), r.s16(2 + 2 * i));
                }
            }
            p += static_cast<size_t>(size) * 2;
        }
    }
    if (!haveFrame && !hasWindow) {
        if (bounds[2] <= bounds[0] || bounds[3] <= bounds[1]) return;
        for (int32_t i = 0; i < 4; i++) frame[i] = bounds[i];
        haveFrame = true;
    }

    MetaPainter painter(ctx, dev);
    painter.setEmf(false);
    painter.setDeviceMap(w, h, x, y);
    MetaPainter::State& st0 = painter.state();
    if (haveFrame) {
        st0.winOrgX = frame[0];
        st0.winOrgY = frame[1];
        st0.winExtX = frame[2] - frame[0];
        st0.winExtY = frame[3] - frame[1];
        st0.winExtSet = true;
    }

    dev.pushClip(x, y, w, h);
    size_t p = start;
    int32_t n = 0;
    while (p + 6 <= d.size() && n++ < MAX_RECORDS) {
        uint32_t size = le32(d, p);
        int32_t fn = le16(d, p + 4);
        if (size < 3 || p + static_cast<size_t>(size) * 2 > d.size() || fn == 0) break;
        Reader r(d, p + 6, p + static_cast<size_t>(size) * 2);
        p += static_cast<size_t>(size) * 2;
        MetaPainter::State& st = painter.state();
        switch (fn) {
            case 0x020B:  // SETWINDOWORG
                st.winOrgX = r.s16(1);
                st.winOrgY = r.s16(0);
                break;
            case 0x020C:  // SETWINDOWEXT (a zero extent is invalid and ignored)
                if (r.s16(1) != 0 && r.s16(0) != 0) {
                    st.winExtX = r.s16(1);
                    st.winExtY = r.s16(0);
                    st.winExtSet = true;
                }
                break;
            case 0x020F:  // OFFSETWINDOWORG
                st.winOrgX += r.s16(1);
                st.winOrgY += r.s16(0);
                break;
            case 0x0410:  // SCALEWINDOWEXT
                if (r.s16(2) != 0 && r.s16(0) != 0) {
                    st.winExtX = st.winExtX * r.s16(3) / r.s16(2);
                    st.winExtY = st.winExtY * r.s16(1) / r.s16(0);
                }
                break;
            case 0x0103:
                st.mapMode = r.u16(0);
                break;
            case 0x0201:
                st.bkColor = static_cast<int32_t>(r.u32(0) & 0xFFFFFF);
                break;
            case 0x0209:
                st.textColor = static_cast<int32_t>(r.u32(0) & 0xFFFFFF);
                break;
            case 0x0102:
                st.bkMode = r.u16(0);
                break;
            case 0x0106:
                st.fillMode = r.u16(0);
                break;
            case 0x012E:
                st.textAlign = r.u16(0);
                break;
            case 0x001E:
                painter.save();
                break;
            case 0x0127:
                painter.restore(r.s16(0));
                break;
            case 0x012D:
                painter.selectObject(r.u16(0));
                break;
            case 0x01F0:
                painter.deleteObject(r.u16(0));
                break;
            case 0x02FA: {  // CREATEPENINDIRECT
                MetaObject o;
                o.type = MetaObject::PEN;
                o.pen.style = r.u16(0);
                o.pen.width = std::abs(r.s16(1));
                o.pen.color = static_cast<int32_t>(r.u32(3) & 0xFFFFFF);
                painter.addObject(o);
                break;
            }
            case 0x02FC: {  // CREATEBRUSHINDIRECT
                MetaObject o;
                o.type = MetaObject::BRUSH;
                o.brush.style = r.u16(0);
                o.brush.color = static_cast<int32_t>(r.u32(1) & 0xFFFFFF);
                o.brush.hatch = r.u16(3);
                if (o.brush.style > 2) o.brush.style = MetaBrush::SOLID;
                painter.addObject(o);
                break;
            }
            case 0x0142:  // DIBCREATEPATTERNBRUSH
            case 0x01F9: {  // CREATEPATTERNBRUSH
                MetaObject o;
                o.type = MetaObject::BRUSH;
                o.brush.color = averageColor(r.copy(2));
                painter.addObject(o);
                break;
            }
            case 0x02FB: {  // CREATEFONTINDIRECT
                MetaObject o;
                o.type = MetaObject::FONT;
                o.font.height = r.s16(0);
                o.font.width = r.s16(1);
                o.font.escapement = r.s16(2);
                o.font.weight = r.s16(4);
                const uint8_t* b = r.bytes(5);
                size_t left = r.bytesLeft(5);
                if (left >= 8) {
                    o.font.italic = b[0] != 0;
                    o.font.underline = b[1] != 0;
                    o.font.strikeOut = b[2] != 0;
                    o.font.charset = b[3];
                    size_t len = 0;
                    while (8 + len < left && len < 32 && b[8 + len] != 0) len++;
                    o.font.face = MetaPainter::decodeAnsi(b + 8, len, o.font.charset == 0 ? 129 : o.font.charset);
                }
                painter.addObject(o);
                break;
            }
            case 0x00F7:  // CREATEPALETTE
            case 0x06FF: {  // CREATEREGION
                MetaObject o;
                o.type = MetaObject::OTHER;
                painter.addObject(o);
                break;
            }
            case 0x0214:  // MOVETO
                st.curX = r.s16(1);
                st.curY = r.s16(0);
                break;
            case 0x0213: {  // LINETO
                raster::Path path;
                painter.moveTo(path, st.curX, st.curY);
                painter.lineTo(path, r.s16(1), r.s16(0));
                painter.fillAndStroke(path, false, true);
                st.curX = r.s16(1);
                st.curY = r.s16(0);
                break;
            }
            case 0x0325:  // POLYLINE
            case 0x0324: {  // POLYGON
                int32_t count = r.s16(0);
                if (count < 2 || static_cast<size_t>(1 + 2 * count) > r.words()) break;
                raster::Path path;
                for (int32_t i = 0; i < count; i++) {
                    if (i == 0) painter.moveTo(path, r.s16(1), r.s16(2));
                    else painter.lineTo(path, r.s16(1 + 2 * i), r.s16(2 + 2 * i));
                }
                if (fn == 0x0324) path.close();
                painter.fillAndStroke(path, fn == 0x0324, true);
                break;
            }
            case 0x0538: {  // POLYPOLYGON
                int32_t polys = r.u16(0);
                size_t pt = 1 + static_cast<size_t>(polys);
                raster::Path path;
                for (int32_t k = 0; k < polys; k++) {
                    int32_t count = r.u16(1 + static_cast<size_t>(k));
                    if (pt + static_cast<size_t>(count) * 2 > r.words()) break;
                    for (int32_t i = 0; i < count; i++) {
                        double px = r.s16(pt + 2 * static_cast<size_t>(i));
                        double py = r.s16(pt + 2 * static_cast<size_t>(i) + 1);
                        if (i == 0) painter.moveTo(path, px, py);
                        else painter.lineTo(path, px, py);
                    }
                    if (count > 0) path.close();
                    pt += static_cast<size_t>(count) * 2;
                }
                painter.fillAndStroke(path, true, true);
                break;
            }
            case 0x041B: {  // RECTANGLE
                raster::Path path;
                double l = r.s16(3), t = r.s16(2), rr = r.s16(1), b = r.s16(0);
                painter.moveTo(path, l, t);
                painter.lineTo(path, rr, t);
                painter.lineTo(path, rr, b);
                painter.lineTo(path, l, b);
                path.close();
                painter.fillAndStroke(path, true, true);
                break;
            }
            case 0x061C: {  // ROUNDRECT
                raster::Path path;
                painter.roundRect(path, r.s16(5), r.s16(4), r.s16(3), r.s16(2), r.s16(1), r.s16(0));
                painter.fillAndStroke(path, true, true);
                break;
            }
            case 0x0418: {  // ELLIPSE
                raster::Path path;
                painter.ellipse(path, r.s16(3), r.s16(2), r.s16(1), r.s16(0));
                painter.fillAndStroke(path, true, true);
                break;
            }
            case 0x0817:  // ARC
            case 0x081A:  // PIE
            case 0x0830: {  // CHORD
                raster::Path path;
                int32_t mode = fn == 0x0817 ? 0 : (fn == 0x081A ? 2 : 1);
                painter.arc(path, r.s16(7), r.s16(6), r.s16(5), r.s16(4), r.s16(3), r.s16(2), r.s16(1), r.s16(0),
                            mode, false);
                painter.fillAndStroke(path, mode != 0, true);
                break;
            }
            case 0x041F: {  // SETPIXEL
                double px = r.s16(3), py = r.s16(2);
                painter.fillRect(px, py, px + 1, py + 1, static_cast<int32_t>(r.u32(0) & 0xFFFFFF));
                break;
            }
            case 0x0521: {  // TEXTOUT
                int32_t len = r.s16(0);
                if (len <= 0 || static_cast<size_t>(len) > r.bytesLeft(1)) break;
                size_t after = 1 + (static_cast<size_t>(len) + 1) / 2;
                std::u16string s = MetaPainter::decodeAnsi(r.bytes(1), static_cast<size_t>(len), st.font.charset);
                painter.text(r.s16(after + 1), r.s16(after), s, std::vector<double>(), 0, nullptr);
                break;
            }
            case 0x0A32: {  // EXTTEXTOUT
                double ty = r.s16(0), tx = r.s16(1);
                int32_t len = r.s16(2);
                int32_t options = r.u16(3);
                size_t at = 4;
                double rect[4] = {0, 0, 0, 0};
                bool hasRect = (options & 6) != 0 && r.words() >= 8;
                if (hasRect) {
                    rect[0] = r.s16(4);
                    rect[1] = r.s16(5);
                    rect[2] = r.s16(6);
                    rect[3] = r.s16(7);
                    at = 8;
                }
                if (len < 0 || static_cast<size_t>(len) > r.bytesLeft(at)) {
                    break;
                }
                std::u16string s = MetaPainter::decodeAnsi(r.bytes(at), static_cast<size_t>(len), st.font.charset);
                std::vector<double> dx;
                size_t dxAt = at + (static_cast<size_t>(len) + 1) / 2;
                if (r.words() >= dxAt + static_cast<size_t>(len)) {
                    // One advance per byte; double-byte characters take the sum of their two entries.
                    size_t bi = 0;
                    const uint8_t* b = r.bytes(at);
                    for (size_t ci = 0; ci < s.size() && bi < static_cast<size_t>(len); ci++) {
                        double a = r.s16(dxAt + bi);
                        bool dbcs = b[bi] >= 0x80 && s[ci] >= 0x80 && bi + 1 < static_cast<size_t>(len);
                        if (dbcs) a += r.s16(dxAt + bi + 1);
                        bi += dbcs ? 2 : 1;
                        dx.push_back(a);
                    }
                }
                painter.text(tx, ty, s, dx, options, hasRect ? rect : nullptr);
                break;
            }
            case 0x0F43: {  // STRETCHDIB
                int64_t rop = r.u32(0);
                painter.bitmap(r.copy(11), r.s16(6), r.s16(5), r.s16(4), r.s16(3), r.s16(10), r.s16(9), r.s16(8),
                               r.s16(7), rop);
                break;
            }
            case 0x0B41: {  // DIBSTRETCHBLT
                int64_t rop = r.u32(0);
                if (size == 0x0B + 3) {
                    painter.patBlt(r.s16(10), r.s16(9), r.s16(8), r.s16(7), rop);
                } else {
                    painter.bitmap(r.copy(10), r.s16(5), r.s16(4), r.s16(3), r.s16(2), r.s16(9), r.s16(8), r.s16(7),
                                   r.s16(6), rop);
                }
                break;
            }
            case 0x0940: {  // DIBBITBLT
                int64_t rop = r.u32(0);
                if (size == 0x09 + 3) {
                    painter.patBlt(r.s16(8), r.s16(7), r.s16(6), r.s16(5), rop);
                } else {
                    double wd = r.s16(5), ht = r.s16(4);
                    painter.bitmap(r.copy(8), r.s16(3), r.s16(2), wd, ht, r.s16(7), r.s16(6), wd, ht, rop);
                }
                break;
            }
            case 0x061D:  // PATBLT
                painter.patBlt(r.s16(5), r.s16(4), r.s16(3), r.s16(2), r.u32(0));
                break;
            case 0x0416:  // INTERSECTCLIPRECT
                painter.intersectClip(r.s16(3), r.s16(2), r.s16(1), r.s16(0));
                break;
            case 0x012C:  // SELECTCLIPREGION
                painter.resetClip();
                break;
            default:
                break;
        }
    }
    dev.popClip();
}

} // namespace metafile
} // namespace hwpimg
