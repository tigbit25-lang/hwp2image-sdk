// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.metafile.SvgPlayer
//
// [한글] SVG 그림 그리기. 요소마다 채움·선 스타일을 부모에게서 물려받고, 변환 행렬을 곱해 쪽 좌표
// (HWPUNIT)의 패스로 바꿔 Device 로 칠한다. 선은 ShapeRenderer::stroke 와 같은 방식(선분으로 나눠
// 긋기)으로 그린다.
#include "hwpimg/metafile/SvgPlayer.h"

#include "hwpimg/raster/Path.h"
#include "hwpimg/raster/Rasterizer.h"
#include "hwpimg/render/ShapeRenderer.h"
#include "hwpimg/xml/XmlElement.h"

#include <algorithm>
#include <cmath>
#include <cstdlib>
#include <map>
#include <memory>
#include <string>

namespace hwpimg {
namespace metafile {

namespace {

const double PI = 3.14159265358979323846;

// 2차원 변환 행렬 (x' = a x + c y + e, y' = b x + d y + f).
struct Matrix {
    double a = 1, b = 0, c = 0, d = 1, e = 0, f = 0;
    Matrix times(const Matrix& m) const {  // this * m (m 을 먼저 적용)
        Matrix r;
        r.a = a * m.a + c * m.b;
        r.b = b * m.a + d * m.b;
        r.c = a * m.c + c * m.d;
        r.d = b * m.c + d * m.d;
        r.e = a * m.e + c * m.f + e;
        r.f = b * m.e + d * m.f + f;
        return r;
    }
    double scale() const { return std::sqrt(std::fabs(a * d - b * c)); }
};

// 물려받는 스타일.
struct Style {
    int32_t fill = static_cast<int32_t>(0xFF000000u);  // ARGB, 알파 0 = 없음
    int32_t stroke = 0;
    double strokeWidth = 1;
    double fillOpacity = 1;
    double strokeOpacity = 1;
    double opacity = 1;  // 그룹 불투명도를 곱해 내려 준다
    int32_t fillRule = raster::Rasterizer::NONZERO;
};

struct Player {
    render::Device& dev;
    std::map<std::string, int32_t> paints;  // 그러데이션 id -> 평균 색
    int32_t count = 0;
    explicit Player(render::Device& d) : dev(d) {}
};

bool isSpace(char ch) { return ch == ' ' || ch == '\t' || ch == '\n' || ch == '\r' || ch == ','; }

// 문자열에서 숫자를 차례로 읽는다 (쉼표·공백 구분, "1-2" 나 ".5.5" 처럼 붙은 숫자도).
struct NumberReader {
    const std::string& s;
    size_t pos = 0;
    explicit NumberReader(const std::string& text) : s(text) {}
    void skip() {
        while (pos < s.size() && isSpace(s[pos])) pos++;
    }
    bool hasNumber() {
        skip();
        if (pos >= s.size()) return false;
        char ch = s[pos];
        return (ch >= '0' && ch <= '9') || ch == '-' || ch == '+' || ch == '.';
    }
    double next() {
        skip();
        size_t start = pos;
        if (pos < s.size() && (s[pos] == '-' || s[pos] == '+')) pos++;
        bool dot = false;
        while (pos < s.size()) {
            char ch = s[pos];
            if (ch >= '0' && ch <= '9') {
                pos++;
            } else if (ch == '.' && !dot) {
                dot = true;
                pos++;
            } else if ((ch == 'e' || ch == 'E') && pos + 1 < s.size()) {
                pos++;
                if (s[pos] == '-' || s[pos] == '+') pos++;
            } else {
                break;
            }
        }
        if (pos == start) {
            pos++;
            return 0;
        }
        return std::atof(s.substr(start, pos - start).c_str());
    }
    // 원호 깃발: 0 또는 1 한 글자 (공백 없이 붙어 있을 수 있다).
    bool flag() {
        skip();
        if (pos < s.size() && (s[pos] == '0' || s[pos] == '1')) return s[pos++] == '1';
        return next() != 0;
    }
};

// 길이 값 (단위는 px 로 보고 %, mm, pt 등은 대략 바꾼다).
double length(const std::string& v, double fallback, double percentOf = 0) {
    if (v.empty()) return fallback;
    double n = std::atof(v.c_str());
    if (v.find('%') != std::string::npos) return percentOf * n / 100;
    if (v.find("mm") != std::string::npos) return n * 96 / 25.4;
    if (v.find("cm") != std::string::npos) return n * 96 / 2.54;
    if (v.find("in") != std::string::npos) return n * 96;
    if (v.find("pt") != std::string::npos) return n * 96 / 72;
    return n;
}

int32_t hexDigit(char ch) {
    if (ch >= '0' && ch <= '9') return ch - '0';
    if (ch >= 'a' && ch <= 'f') return ch - 'a' + 10;
    if (ch >= 'A' && ch <= 'F') return ch - 'A' + 10;
    return 0;
}

std::string trim(const std::string& v) {
    size_t a = 0, b = v.size();
    while (a < b && (v[a] == ' ' || v[a] == '\t' || v[a] == '\n' || v[a] == '\r')) a++;
    while (b > a && (v[b - 1] == ' ' || v[b - 1] == '\t' || v[b - 1] == '\n' || v[b - 1] == '\r')) b--;
    return v.substr(a, b - a);
}

// 색 값 -> ARGB (불투명). 없음이면 0, 알 수 없으면 fallback.
int32_t parseColor(const std::string& raw, const Player& pl, int32_t fallback) {
    std::string v = trim(raw);
    if (v.empty()) return fallback;
    if (v == "none" || v == "transparent") return 0;
    if (v.compare(0, 4, "url(") == 0) {
        size_t hash = v.find('#');
        size_t close = v.find(')');
        if (hash != std::string::npos && close != std::string::npos && close > hash) {
            auto it = pl.paints.find(v.substr(hash + 1, close - hash - 1));
            if (it != pl.paints.end()) return it->second;
        }
        return fallback;
    }
    int32_t r = 0, g = 0, b = 0;
    if (v[0] == '#') {
        if (v.size() >= 7) {
            r = hexDigit(v[1]) * 16 + hexDigit(v[2]);
            g = hexDigit(v[3]) * 16 + hexDigit(v[4]);
            b = hexDigit(v[5]) * 16 + hexDigit(v[6]);
        } else if (v.size() >= 4) {
            r = hexDigit(v[1]) * 17;
            g = hexDigit(v[2]) * 17;
            b = hexDigit(v[3]) * 17;
        }
    } else if (v.compare(0, 3, "rgb") == 0) {
        size_t open = v.find('(');
        std::string inner = open == std::string::npos ? "" : v.substr(open + 1);
        NumberReader nr(inner);
        double c[3] = {0, 0, 0};
        for (int32_t k = 0; k < 3 && nr.hasNumber(); k++) {
            c[k] = nr.next();
            if (nr.pos < inner.size() && inner[nr.pos] == '%') {
                c[k] = c[k] * 255 / 100;
                nr.pos++;
            }
        }
        r = static_cast<int32_t>(std::max(0.0, std::min(255.0, c[0])));
        g = static_cast<int32_t>(std::max(0.0, std::min(255.0, c[1])));
        b = static_cast<int32_t>(std::max(0.0, std::min(255.0, c[2])));
    } else {
        static const std::pair<const char*, uint32_t> names[] = {
            {"black", 0x000000}, {"white", 0xFFFFFF}, {"red", 0xFF0000}, {"green", 0x008000}, {"blue", 0x0000FF},
            {"yellow", 0xFFFF00}, {"gray", 0x808080}, {"grey", 0x808080}, {"silver", 0xC0C0C0}, {"maroon", 0x800000},
            {"navy", 0x000080}, {"olive", 0x808000}, {"purple", 0x800080}, {"teal", 0x008080}, {"lime", 0x00FF00},
            {"aqua", 0x00FFFF}, {"cyan", 0x00FFFF}, {"fuchsia", 0xFF00FF}, {"magenta", 0xFF00FF},
            {"orange", 0xFFA500}, {"darkgray", 0xA9A9A9}, {"lightgray", 0xD3D3D3}, {"darkblue", 0x00008B},
            {"darkred", 0x8B0000}, {"darkgreen", 0x006400}, {"brown", 0xA52A2A}, {"pink", 0xFFC0CB}};
        bool found = false;
        for (const auto& n : names) {
            if (v == n.first) {
                r = static_cast<int32_t>((n.second >> 16) & 0xFF);
                g = static_cast<int32_t>((n.second >> 8) & 0xFF);
                b = static_cast<int32_t>(n.second & 0xFF);
                found = true;
                break;
            }
        }
        if (!found) return fallback;
    }
    return static_cast<int32_t>(0xFF000000u | (static_cast<uint32_t>(r) << 16) | (static_cast<uint32_t>(g) << 8) |
                                static_cast<uint32_t>(b));
}

// 속성 값: style 속성 안의 선언이 표현 속성보다 앞선다.
std::string prop(const xml::XmlElement& el, const char* name) {
    std::string style = el.attr("style");
    if (!style.empty()) {
        std::string key = name;
        size_t pos = 0;
        while (pos < style.size()) {
            size_t end = style.find(';', pos);
            if (end == std::string::npos) end = style.size();
            std::string decl = style.substr(pos, end - pos);
            size_t colon = decl.find(':');
            if (colon != std::string::npos && trim(decl.substr(0, colon)) == key) return trim(decl.substr(colon + 1));
            pos = end + 1;
        }
    }
    return el.attr(name);
}

Matrix parseTransform(const std::string& t) {
    Matrix m;
    size_t pos = 0;
    while (pos < t.size()) {
        size_t open = t.find('(', pos);
        if (open == std::string::npos) break;
        size_t close = t.find(')', open);
        if (close == std::string::npos) break;
        std::string name = trim(t.substr(pos, open - pos));
        while (!name.empty() && isSpace(name[0])) name.erase(0, 1);
        std::string args = t.substr(open + 1, close - open - 1);
        NumberReader nr(args);
        double v[6] = {0, 0, 0, 0, 0, 0};
        int32_t n = 0;
        while (n < 6 && nr.hasNumber()) v[n++] = nr.next();
        Matrix op;
        if (name == "matrix" && n == 6) {
            op.a = v[0], op.b = v[1], op.c = v[2], op.d = v[3], op.e = v[4], op.f = v[5];
        } else if (name == "translate") {
            op.e = v[0];
            op.f = n > 1 ? v[1] : 0;
        } else if (name == "scale") {
            op.a = v[0];
            op.d = n > 1 ? v[1] : v[0];
        } else if (name == "rotate") {
            double r = v[0] * PI / 180;
            Matrix rot;
            rot.a = std::cos(r), rot.b = std::sin(r), rot.c = -std::sin(r), rot.d = std::cos(r);
            if (n >= 3) {
                Matrix to, back;
                to.e = v[1], to.f = v[2];
                back.e = -v[1], back.f = -v[2];
                op = to.times(rot).times(back);
            } else {
                op = rot;
            }
        } else if (name == "skewX") {
            op.c = std::tan(v[0] * PI / 180);
        } else if (name == "skewY") {
            op.b = std::tan(v[0] * PI / 180);
        }
        m = m.times(op);
        pos = close + 1;
    }
    return m;
}

// 끝점 표기 원호를 3차 곡선들로 바꿔 패스에 잇는다 (SVG 명세 부록의 중심 표기 변환).
void arcTo(raster::Path& path, double x1, double y1, double rx, double ry, double angle, bool large, bool sweep,
           double x2, double y2) {
    if (rx == 0 || ry == 0 || (x1 == x2 && y1 == y2)) {
        path.lineTo(x2, y2);
        return;
    }
    rx = std::fabs(rx);
    ry = std::fabs(ry);
    double phi = angle * PI / 180;
    double cp = std::cos(phi), sp = std::sin(phi);
    double dx = (x1 - x2) / 2, dy = (y1 - y2) / 2;
    double xp = cp * dx + sp * dy, yp = -sp * dx + cp * dy;
    double lambda = (xp * xp) / (rx * rx) + (yp * yp) / (ry * ry);
    if (lambda > 1) {
        double s = std::sqrt(lambda);
        rx *= s;
        ry *= s;
    }
    double num = rx * rx * ry * ry - rx * rx * yp * yp - ry * ry * xp * xp;
    double den = rx * rx * yp * yp + ry * ry * xp * xp;
    double coef = den > 0 ? std::sqrt(std::max(0.0, num / den)) : 0;
    if (large == sweep) coef = -coef;
    double cxp = coef * rx * yp / ry, cyp = -coef * ry * xp / rx;
    double cx = cp * cxp - sp * cyp + (x1 + x2) / 2;
    double cy = sp * cxp + cp * cyp + (y1 + y2) / 2;
    auto ang = [](double ux, double uy, double vx, double vy) {
        double a = std::atan2(ux * vy - uy * vx, ux * vx + uy * vy);
        return a;
    };
    double t1 = ang(1, 0, (xp - cxp) / rx, (yp - cyp) / ry);
    double dt = ang((xp - cxp) / rx, (yp - cyp) / ry, (-xp - cxp) / rx, (-yp - cyp) / ry);
    if (!sweep && dt > 0) dt -= 2 * PI;
    if (sweep && dt < 0) dt += 2 * PI;
    int32_t segs = std::max(1, static_cast<int32_t>(std::ceil(std::fabs(dt) / (PI / 2))));
    double step = dt / segs;
    double k = 4.0 / 3.0 * std::tan(step / 4);
    for (int32_t i = 0; i < segs; i++) {
        double a1 = t1 + i * step, a2 = a1 + step;
        double c1 = std::cos(a1), s1 = std::sin(a1), c2 = std::cos(a2), s2 = std::sin(a2);
        double p1x = c1 - k * s1, p1y = s1 + k * c1;
        double p2x = c2 + k * s2, p2y = s2 - k * c2;
        auto mapX = [&](double ux, double uy) { return cx + rx * ux * cp - ry * uy * sp; };
        auto mapY = [&](double ux, double uy) { return cy + rx * ux * sp + ry * uy * cp; };
        path.cubicTo(mapX(p1x, p1y), mapY(p1x, p1y), mapX(p2x, p2y), mapY(p2x, p2y), mapX(c2, s2), mapY(c2, s2));
    }
}

// path 요소의 d 속성.
raster::Path parsePathData(const std::string& d) {
    raster::Path path;
    NumberReader nr(d);
    char cmd = 0;
    double cx = 0, cy = 0, sx = 0, sy = 0;   // 지금 점, 부분 패스 시작점
    double lcx = 0, lcy = 0;                 // 앞 곡선의 둘째 조절점 (S, T 용)
    char prev = 0;
    bool open = false;
    int32_t guard = 0;
    while (guard++ < 1000000) {
        nr.skip();
        if (nr.pos >= d.size()) break;
        char ch = d[nr.pos];
        if ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z')) {
            cmd = ch;
            nr.pos++;
            if (cmd == 'Z' || cmd == 'z') {
                if (open) path.close();
                cx = sx;
                cy = sy;
                open = false;
                prev = cmd;
                continue;
            }
        } else if (cmd == 0 || !nr.hasNumber()) {
            nr.pos++;
            continue;
        }
        bool rel = cmd >= 'a';
        char up = static_cast<char>(rel ? cmd - 32 : cmd);
        double ox = rel ? cx : 0, oy = rel ? cy : 0;
        if (!nr.hasNumber()) continue;
        switch (up) {
            case 'M': {
                cx = ox + nr.next();
                cy = oy + nr.next();
                path.moveTo(cx, cy);
                sx = cx;
                sy = cy;
                open = true;
                cmd = rel ? 'l' : 'L';  // 이어지는 좌표쌍은 선
                break;
            }
            case 'L':
                cx = ox + nr.next();
                cy = oy + nr.next();
                path.lineTo(cx, cy);
                break;
            case 'H':
                cx = ox + nr.next();
                path.lineTo(cx, cy);
                break;
            case 'V':
                cy = oy + nr.next();
                path.lineTo(cx, cy);
                break;
            case 'C': {
                double x1 = ox + nr.next(), y1 = oy + nr.next();
                double x2 = ox + nr.next(), y2 = oy + nr.next();
                cx = ox + nr.next();
                cy = oy + nr.next();
                path.cubicTo(x1, y1, x2, y2, cx, cy);
                lcx = x2;
                lcy = y2;
                break;
            }
            case 'S': {
                bool smooth = prev == 'C' || prev == 'c' || prev == 'S' || prev == 's';
                double x1 = smooth ? 2 * cx - lcx : cx, y1 = smooth ? 2 * cy - lcy : cy;
                double x2 = ox + nr.next(), y2 = oy + nr.next();
                cx = ox + nr.next();
                cy = oy + nr.next();
                path.cubicTo(x1, y1, x2, y2, cx, cy);
                lcx = x2;
                lcy = y2;
                break;
            }
            case 'Q': {
                double x1 = ox + nr.next(), y1 = oy + nr.next();
                cx = ox + nr.next();
                cy = oy + nr.next();
                path.quadTo(x1, y1, cx, cy);
                lcx = x1;
                lcy = y1;
                break;
            }
            case 'T': {
                bool smooth = prev == 'Q' || prev == 'q' || prev == 'T' || prev == 't';
                double x1 = smooth ? 2 * cx - lcx : cx, y1 = smooth ? 2 * cy - lcy : cy;
                cx = ox + nr.next();
                cy = oy + nr.next();
                path.quadTo(x1, y1, cx, cy);
                lcx = x1;
                lcy = y1;
                break;
            }
            case 'A': {
                double rx = nr.next(), ry = nr.next(), rot = nr.next();
                bool large = nr.flag(), sweep = nr.flag();
                double x2 = ox + nr.next(), y2 = oy + nr.next();
                arcTo(path, cx, cy, rx, ry, rot, large, sweep, x2, y2);
                cx = x2;
                cy = y2;
                break;
            }
            default:
                nr.next();
                break;
        }
        prev = cmd;
    }
    return path;
}

void addEllipse(raster::Path& path, double cx, double cy, double rx, double ry) {
    const double k = 0.5522847498;
    path.moveTo(cx + rx, cy);
    path.cubicTo(cx + rx, cy + k * ry, cx + k * rx, cy + ry, cx, cy + ry);
    path.cubicTo(cx - k * rx, cy + ry, cx - rx, cy + k * ry, cx - rx, cy);
    path.cubicTo(cx - rx, cy - k * ry, cx - k * rx, cy - ry, cx, cy - ry);
    path.cubicTo(cx + k * rx, cy - ry, cx + rx, cy - k * ry, cx + rx, cy);
    path.close();
}

int32_t withAlpha(int32_t argb, double alpha) {
    double a = ((static_cast<uint32_t>(argb) >> 24) & 0xFF) * std::max(0.0, std::min(1.0, alpha));
    return static_cast<int32_t>((static_cast<uint32_t>(std::lround(a)) << 24) | (static_cast<uint32_t>(argb) & 0xFFFFFF));
}

double number(const std::string& v, double fallback) { return v.empty() ? fallback : std::atof(v.c_str()); }

// 그러데이션의 평균 색 (정지점 색과 불투명도의 평균). href 로 다른 그러데이션의 정지점을 빌린다.
void collectPaints(const xml::XmlElement& el, Player& pl, std::map<std::string, const xml::XmlElement*>& grads) {
    if (el.is("linearGradient") || el.is("radialGradient")) {
        std::string id = el.attr("id");
        if (!id.empty()) grads[id] = &el;
    }
    for (const auto& c : el.children) {
        if (!c->isText()) collectPaints(*c, pl, grads);
    }
}

void resolvePaint(const std::string& id, Player& pl, const std::map<std::string, const xml::XmlElement*>& grads) {
    const xml::XmlElement* g = grads.at(id);
    for (int32_t hop = 0; hop < 8 && g != nullptr; hop++) {
        double r = 0, gr = 0, b = 0, a = 0;
        int32_t n = 0;
        for (const xml::XmlElement* s : g->childrenNamed("stop")) {
            int32_t c = parseColor(prop(*s, "stop-color"), pl, static_cast<int32_t>(0xFF000000u));
            double op = number(prop(*s, "stop-opacity"), 1);
            r += (c >> 16) & 0xFF;
            gr += (c >> 8) & 0xFF;
            b += c & 0xFF;
            a += op;
            n++;
        }
        if (n > 0) {
            int32_t color = static_cast<int32_t>(0xFF000000u | (static_cast<uint32_t>(std::lround(r / n)) << 16) |
                                                 (static_cast<uint32_t>(std::lround(gr / n)) << 8) |
                                                 static_cast<uint32_t>(std::lround(b / n)));
            pl.paints[id] = withAlpha(color, a / n);
            return;
        }
        std::string href = g->attr("href");
        if (href.size() < 2 || href[0] != '#') return;
        auto it = grads.find(href.substr(1));
        g = it == grads.end() ? nullptr : it->second;
    }
}

void paint(Player& pl, const raster::Path& local, const Matrix& m, const Style& st) {
    raster::Path path = local.transformed(m.a, m.b, m.c, m.d, m.e, m.f);
    int32_t fill = withAlpha(st.fill, st.fillOpacity * st.opacity);
    if (((fill >> 24) & 0xFF) != 0) pl.dev.fillPath(path, fill, st.fillRule);
    int32_t stroke = withAlpha(st.stroke, st.strokeOpacity * st.opacity);
    if (((stroke >> 24) & 0xFF) != 0 && st.strokeWidth > 0) {
        render::ShapeRenderer::stroke(pl.dev, path, st.strokeWidth * m.scale(), stroke, render::Device::LINE_SOLID);
    }
}

void drawElement(Player& pl, const xml::XmlElement& el, const Matrix& parent, const Style& inherited, double vbw,
                 double vbh) {
    if (++pl.count > SvgPlayer::MAX_ELEMENTS) return;
    if (el.is("defs") || el.is("clipPath") || el.is("mask") || el.is("pattern") || el.is("symbol") ||
        el.is("linearGradient") || el.is("radialGradient") || el.is("style") || el.is("title") || el.is("desc") ||
        el.is("metadata") || el.is("text") || el.is("filter") || el.is("marker")) {
        return;
    }
    if (prop(el, "display") == "none" || prop(el, "visibility") == "hidden") return;
    Style st = inherited;
    std::string v;
    if (!(v = prop(el, "fill")).empty()) st.fill = parseColor(v, pl, st.fill);
    if (!(v = prop(el, "stroke")).empty()) st.stroke = parseColor(v, pl, st.stroke);
    if (!(v = prop(el, "stroke-width")).empty()) st.strokeWidth = length(v, st.strokeWidth, std::sqrt(vbw * vbh));
    if (!(v = prop(el, "fill-opacity")).empty()) st.fillOpacity = number(v, 1);
    if (!(v = prop(el, "stroke-opacity")).empty()) st.strokeOpacity = number(v, 1);
    if (!(v = prop(el, "opacity")).empty()) st.opacity *= number(v, 1);
    if (!(v = prop(el, "fill-rule")).empty()) {
        st.fillRule = v == "evenodd" ? raster::Rasterizer::EVEN_ODD : raster::Rasterizer::NONZERO;
    }
    Matrix m = parent;
    std::string tf = el.attr("transform");
    if (!tf.empty()) m = m.times(parseTransform(tf));

    if (el.is("g") || el.is("svg") || el.is("a") || el.is("switch")) {
        if (el.is("svg")) {
            // 안에 든 svg: x, y 로 옮긴다 (viewBox 는 바깥과 같다고 본다).
            Matrix t;
            t.e = length(el.attr("x"), 0);
            t.f = length(el.attr("y"), 0);
            m = m.times(t);
        }
        for (const auto& c : el.children) {
            if (!c->isText()) drawElement(pl, *c, m, st, vbw, vbh);
        }
        return;
    }
    raster::Path path;
    if (el.is("rect")) {
        double x = length(el.attr("x"), 0, vbw), y = length(el.attr("y"), 0, vbh);
        double w = length(el.attr("width"), 0, vbw), h = length(el.attr("height"), 0, vbh);
        if (w <= 0 || h <= 0) return;
        double rx = length(el.attr("rx"), -1, vbw), ry = length(el.attr("ry"), -1, vbh);
        if (rx < 0) rx = ry;
        if (ry < 0) ry = rx;
        rx = std::min(std::max(0.0, rx), w / 2);
        ry = std::min(std::max(0.0, ry), h / 2);
        if (rx > 0 && ry > 0) {
            const double k = 0.5522847498;
            path.moveTo(x + rx, y);
            path.lineTo(x + w - rx, y);
            path.cubicTo(x + w - rx + k * rx, y, x + w, y + ry - k * ry, x + w, y + ry);
            path.lineTo(x + w, y + h - ry);
            path.cubicTo(x + w, y + h - ry + k * ry, x + w - rx + k * rx, y + h, x + w - rx, y + h);
            path.lineTo(x + rx, y + h);
            path.cubicTo(x + rx - k * rx, y + h, x, y + h - ry + k * ry, x, y + h - ry);
            path.lineTo(x, y + ry);
            path.cubicTo(x, y + ry - k * ry, x + rx - k * rx, y, x + rx, y);
            path.close();
        } else {
            path.moveTo(x, y);
            path.lineTo(x + w, y);
            path.lineTo(x + w, y + h);
            path.lineTo(x, y + h);
            path.close();
        }
    } else if (el.is("circle")) {
        double r = length(el.attr("r"), 0, std::sqrt(vbw * vbh));
        if (r <= 0) return;
        addEllipse(path, length(el.attr("cx"), 0, vbw), length(el.attr("cy"), 0, vbh), r, r);
    } else if (el.is("ellipse")) {
        double rx = length(el.attr("rx"), 0, vbw), ry = length(el.attr("ry"), 0, vbh);
        if (rx <= 0 || ry <= 0) return;
        addEllipse(path, length(el.attr("cx"), 0, vbw), length(el.attr("cy"), 0, vbh), rx, ry);
    } else if (el.is("line")) {
        path.moveTo(length(el.attr("x1"), 0, vbw), length(el.attr("y1"), 0, vbh));
        path.lineTo(length(el.attr("x2"), 0, vbw), length(el.attr("y2"), 0, vbh));
        st.fill = 0;  // 선은 채우지 않는다
    } else if (el.is("polyline") || el.is("polygon")) {
        std::string pts = el.attr("points");
        NumberReader nr(pts);
        bool first = true;
        while (nr.hasNumber()) {
            double x = nr.next();
            if (!nr.hasNumber()) break;
            double y = nr.next();
            if (first) path.moveTo(x, y);
            else path.lineTo(x, y);
            first = false;
        }
        if (first) return;
        if (el.is("polygon")) path.close();
    } else if (el.is("path")) {
        path = parsePathData(el.attr("d"));
    } else {
        return;
    }
    paint(pl, path, m, st);
}

const xml::XmlElement* findSvg(const xml::XmlElement& el, int32_t depth) {
    if (el.is("svg")) return &el;
    if (depth > 4) return nullptr;
    for (const auto& c : el.children) {
        if (c->isText()) continue;
        if (const xml::XmlElement* s = findSvg(*c, depth + 1)) return s;
    }
    return nullptr;
}

} // namespace

// [한글] 앞부분(1KB 안)에 <svg 가 있고 '<' 로 시작하는 글이면 SVG 로 본다.
bool SvgPlayer::isSvg(const std::vector<uint8_t>& data) {
    size_t i = 0;
    if (data.size() >= 3 && data[0] == 0xEF && data[1] == 0xBB && data[2] == 0xBF) i = 3;
    while (i < data.size() && (data[i] == ' ' || data[i] == '\t' || data[i] == '\r' || data[i] == '\n')) i++;
    if (i >= data.size() || data[i] != '<') return false;
    size_t end = std::min(data.size(), static_cast<size_t>(4096));
    std::string head(data.begin() + static_cast<std::ptrdiff_t>(i), data.begin() + static_cast<std::ptrdiff_t>(end));
    return head.find("<svg") != std::string::npos;
}

// [한글] viewBox(없으면 width/height)를 상자에 가운데 맞춰 같은 비율로 넣는다 (preserveAspectRatio 기본값).
void SvgPlayer::play(render::Device& dev, const std::vector<uint8_t>& data, double x, double y, double w, double h) {
    std::shared_ptr<xml::XmlElement> root;
    try {
        bool damaged = false;
        root = xml::XmlParser::parseSalvage(data, damaged);
    } catch (...) {
        return;
    }
    if (!root) return;
    const xml::XmlElement* svg = findSvg(*root, 0);
    if (svg == nullptr) return;
    double vbx = 0, vby = 0, vbw = 0, vbh = 0;
    std::string vb = svg->attr("viewBox");
    if (!vb.empty()) {
        NumberReader nr(vb);
        vbx = nr.next();
        vby = nr.next();
        vbw = nr.next();
        vbh = nr.next();
    }
    if (vbw <= 0 || vbh <= 0) {
        vbw = length(svg->attr("width"), 0);
        vbh = length(svg->attr("height"), 0);
        vbx = vby = 0;
    }
    if (vbw <= 0 || vbh <= 0 || w <= 0 || h <= 0) return;
    Player pl(dev);
    std::map<std::string, const xml::XmlElement*> grads;
    collectPaints(*svg, pl, grads);
    for (const auto& g : grads) resolvePaint(g.first, pl, grads);
    double s = std::min(w / vbw, h / vbh);
    if (svg->attr("preserveAspectRatio").compare(0, 4, "none") == 0) s = 0;
    Matrix m;
    if (s > 0) {
        m.a = m.d = s;
        m.e = x + (w - vbw * s) / 2 - vbx * s;
        m.f = y + (h - vbh * s) / 2 - vby * s;
    } else {
        m.a = w / vbw;
        m.d = h / vbh;
        m.e = x - vbx * m.a;
        m.f = y - vby * m.d;
    }
    Style st;
    for (const auto& c : svg->children) {
        if (!c->isText()) drawElement(pl, *c, m, st, vbw, vbh);
    }
}

} // namespace metafile
} // namespace hwpimg
