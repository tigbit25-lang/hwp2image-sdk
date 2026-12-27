// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/render/ShapeRenderer.h"

#include "hwpimg/render/BorderPainter.h"

#include <algorithm>
#include <cmath>

namespace hwpimg {
namespace render {

namespace {
// [한글] 그리기 개체(선, 사각형, 타원, 호, 다각형, 곡선) 그리기.
// KAPPA: 4분원을 3차 베지어로 근사하는 계수. 선 굵기가 없으면 0.1mm, 화살표 머리는 최소 크기를 둔다 (한컴과 같게).
const double KAPPA = 0.5522847498;  // cubic Bezier approximation of a quarter circle
const double PI = 3.14159265358979323846;
const double DEFAULT_LINE_WIDTH = 28;  // 0.1 mm when a line has no width
const double MIN_ARROW_UNIT = 288;     // smallest arrowhead unit (Hancom draws heads for hairlines at this size)
const int32_t CURVE_STEPS = 16;
const int32_t ARC_STEPS = 48;

// [한글] (x,y,w,h) 상자에 내접하는 타원 패스 (베지어 4개).
void addEllipse(raster::Path& p, double x, double y, double w, double h) {
    double rx = w / 2;
    double ry = h / 2;
    double cx = x + rx;
    double cy = y + ry;
    double kx = rx * KAPPA;
    double ky = ry * KAPPA;
    p.moveTo(cx + rx, cy);
    p.cubicTo(cx + rx, cy + ky, cx + kx, cy + ry, cx, cy + ry);
    p.cubicTo(cx - kx, cy + ry, cx - rx, cy + ky, cx - rx, cy);
    p.cubicTo(cx - rx, cy - ky, cx - kx, cy - ry, cx, cy - ry);
    p.cubicTo(cx + kx, cy - ry, cx + rx, cy - ky, cx + rx, cy);
    p.close();
}

// [한글] 모서리 반지름 r 인 둥근 사각형 패스.
// [한글] 모서리를 가로 rx, 세로 ry 반지름의 타원 호로 깎은 사각형 (늘린 뒤 원이 되도록 rx, ry 를 따로 줌).
void addRoundRect(raster::Path& p, double w, double h, double rx, double ry) {
    double kx = rx * (1 - KAPPA);
    double ky = ry * (1 - KAPPA);
    p.moveTo(rx, 0);
    p.lineTo(w - rx, 0);
    p.cubicTo(w - kx, 0, w, ky, w, ry);
    p.lineTo(w, h - ry);
    p.cubicTo(w, h - ky, w - kx, h, w - rx, h);
    p.lineTo(rx, h);
    p.cubicTo(kx, h, 0, h - ky, 0, h - ry);
    p.lineTo(0, ry);
    p.cubicTo(0, ky, kx, 0, rx, 0);
    p.close();
}

// [한글] 투명도(0 불투명 ~ 255 투명)를 알파로 바꿔 색에 넣는다.
int32_t withAlpha(int32_t argb, int32_t transparency) {
    int32_t a = 255 - std::max(0, std::min(255, transparency));
    return raster::Bitmap::argb(a, (argb >> 16) & 0xFF, (argb >> 8) & 0xFF, argb & 0xFF);
}
}

// [한글] 개체의 원래 크기를 배치 상자(x,y,w,h)로 늘리는 변환 행렬 (회전 없이).
void ShapeRenderer::boxMatrix(const model::ShapeGeometry& g, double x, double y, double w, double h, double* m) {
    double sx = g.originalWidth > 0 ? w / g.originalWidth : 1.0;
    double sy = g.originalHeight > 0 ? h / g.originalHeight : 1.0;
    m[0] = sx;
    m[1] = 0;
    m[2] = x;
    m[3] = 0;
    m[4] = sy;
    m[5] = y;
}

// [한글] 최상위 개체의 변환 행렬. 저장된 행렬로 변환한 경계가 배치 크기와 5% 안에서 맞으면 그 행렬을 쓰되
// 위치만 배치 상자에 맞춘다 (회전·대칭 유지). 맞지 않거나 값이 이상하면 단순히 상자에 늘린다.
void ShapeRenderer::topMatrix(const model::ShapeGeometry& g, double x, double y, double w, double h, double* m) {
    groupMatrix(g, 0, 0, m);
    double box[4];
    bounds(g, m, box);
    bool finite = true;
    for (int32_t k = 0; k < 6; k++) finite = finite && std::isfinite(m[k]);
    double tolW = std::max(1.0, w * 0.05);
    double tolH = std::max(1.0, h * 0.05);
    if (finite && g.originalWidth > 0 && g.originalHeight > 0 && std::abs(box[2] - w) <= tolW &&
        std::abs(box[3] - h) <= tolH) {
        // Keep the shape inside its box whatever the matrix translation says.
        m[2] += x - box[0];
        m[5] += y - box[1];
        return;
    }
    boxMatrix(g, x, y, w, h, m);
}

// [한글] 묶음 안 개체의 행렬: 저장된 행렬에 묶음의 위치를 더한다.
void ShapeRenderer::groupMatrix(const model::ShapeGeometry& g, double groupX, double groupY, double* m) {
    for (int32_t k = 0; k < 6; k++) m[k] = g.matrix[k];
    m[2] += groupX;
    m[5] += groupY;
}

// [한글] 원래 크기의 네 모서리를 행렬로 변환한 경계 상자 (x, y, w, h).
void ShapeRenderer::bounds(const model::ShapeGeometry& g, const double* m, double* box) {
    double xs[4] = {0, static_cast<double>(g.originalWidth), 0, static_cast<double>(g.originalWidth)};
    double ys[4] = {0, 0, static_cast<double>(g.originalHeight), static_cast<double>(g.originalHeight)};
    double minX = 1e300, minY = 1e300, maxX = -1e300, maxY = -1e300;
    for (int32_t k = 0; k < 4; k++) {
        double px = m[0] * xs[k] + m[1] * ys[k] + m[2];
        double py = m[3] * xs[k] + m[4] * ys[k] + m[5];
        minX = std::min(minX, px);
        minY = std::min(minY, py);
        maxX = std::max(maxX, px);
        maxY = std::max(maxY, py);
    }
    box[0] = minX;
    box[1] = minY;
    box[2] = maxX - minX;
    box[3] = maxY - minY;
}

// [한글] 개체 종류별 외곽 패스 (개체 자신의 좌표계): 사각형(둥근 정도), 타원, 호/부채꼴/활꼴, 다각형, 곡선, 선.
raster::Path ShapeRenderer::outline(const model::ShapeGeometry& g) {
    raster::Path p;
    double w = g.originalWidth;
    double h = g.originalHeight;
    const std::vector<int32_t>& pts = g.points;
    switch (g.type) {
        case model::ShapeGeometry::RECT: {
            // [한글] 둥근 정도는 그려지는 크기(현재 크기)의 짧은 변 기준이다 (한컴 2024): 원래 크기를 가로로만
            // 늘린 알약 모양도 끝이 반원으로 남는다. 원래 크기 좌표계에서는 가로·세로 반지름을 따로 잡는다.
            // The corner radius follows the shorter side of the drawn (current) size, so a stretched
            // pill keeps round ends; in the original coordinates the radii differ per axis.
            double cw = g.currentWidth > 0 ? g.currentWidth : w;
            double ch = g.currentHeight > 0 ? g.currentHeight : h;
            double r = std::min(cw, ch) * std::max(0, std::min(50, g.roundRate)) / 100.0;
            double rx = cw > 0 ? std::min(w / 2, r * w / cw) : 0;
            double ry = ch > 0 ? std::min(h / 2, r * h / ch) : 0;
            if (rx > 0 && ry > 0) addRoundRect(p, w, h, rx, ry);
            else p.addRect(0, 0, w, h);
            break;
        }
        case model::ShapeGeometry::ELLIPSE:
            addEllipse(p, 0, 0, w, h);
            break;
        case model::ShapeGeometry::LINE:
            if (pts.size() >= 4) {
                const size_t n = pts.size() / 2;
                p.moveTo(pts[0], pts[1]);
                // [한글] 곡선 연결선: 안쪽 점은 모서리다. 하나면 4분의 1 타원 하나, 둘이면 두 점의 가운데에서 이어지는 둘.
                // A curved connector rounds its corner points with a quarter ellipse each.
                const bool curved = !g.segmentTypes.empty() && (n == 3 || n == 4);
                const double k = 0.5522847498;
                auto corner = [&](double x0, double y0, double cx, double cy, double x1, double y1) {
                    p.cubicTo(x0 + (cx - x0) * k, y0 + (cy - y0) * k, x1 + (cx - x1) * k, y1 + (cy - y1) * k, x1, y1);
                };
                if (curved && n == 3) {
                    corner(pts[0], pts[1], pts[2], pts[3], pts[4], pts[5]);
                } else if (curved) {
                    const double mx = (pts[2] + pts[4]) / 2.0;
                    const double my = (pts[3] + pts[5]) / 2.0;
                    corner(pts[0], pts[1], pts[2], pts[3], mx, my);
                    corner(mx, my, pts[4], pts[5], pts[6], pts[7]);
                } else {
                    for (size_t i = 1; i < n; i++) p.lineTo(pts[2 * i], pts[2 * i + 1]);
                }
            }
            break;
        case model::ShapeGeometry::ARC: {
            if (pts.size() < 6) break;
            double cx = pts[0], cy = pts[1];
            double rx = std::max(std::abs(pts[2] - cx), std::abs(pts[4] - cx));
            double ry = std::max(std::abs(pts[3] - cy), std::abs(pts[5] - cy));
            if (!(rx > 0) || !(ry > 0)) break;
            double a1 = std::atan2((pts[3] - cy) / ry, (pts[2] - cx) / rx);
            double a2 = std::atan2((pts[5] - cy) / ry, (pts[4] - cx) / rx);
            double sweep = a2 - a1;
            while (sweep <= 0) sweep += 2 * PI;
            p.moveTo(cx + rx * std::cos(a1), cy + ry * std::sin(a1));
            for (int32_t k = 1; k <= ARC_STEPS; k++) {
                double a = a1 + sweep * k / ARC_STEPS;
                p.lineTo(cx + rx * std::cos(a), cy + ry * std::sin(a));
            }
            if (g.arcType == 1) {
                p.lineTo(cx, cy);
                p.close();
            } else if (g.arcType == 2) {
                p.close();
            }
            break;
        }
        case model::ShapeGeometry::POLYGON: {
            size_t n = pts.size() / 2;
            if (n < 2) break;
            p.moveTo(pts[0], pts[1]);
            for (size_t k = 1; k < n; k++) p.lineTo(pts[2 * k], pts[2 * k + 1]);
            bool closed = n > 2 && pts[0] == pts[2 * (n - 1)] && pts[1] == pts[2 * (n - 1) + 1];
            if (closed) p.close();
            break;
        }
        case model::ShapeGeometry::CURVE: {
            // The stored points lie on the curve; curved segments get Catmull-Rom tangents.
            size_t n = pts.size() / 2;
            if (n < 2) break;
            p.moveTo(pts[0], pts[1]);
            for (size_t k = 0; k + 1 < n; k++) {
                double x0 = pts[2 * k], y0 = pts[2 * k + 1];
                double x1 = pts[2 * k + 2], y1 = pts[2 * k + 3];
                bool curved = k < g.segmentTypes.size() && g.segmentTypes[k] == 1 && n > 2;
                if (!curved) {
                    p.lineTo(x1, y1);
                    continue;
                }
                size_t prev = k > 0 ? k - 1 : k;
                size_t next = k + 2 < n ? k + 2 : k + 1;
                double t0x = (x1 - pts[2 * prev]) / 6, t0y = (y1 - pts[2 * prev + 1]) / 6;
                double t1x = (pts[2 * next] - x0) / 6, t1y = (pts[2 * next + 1] - y0) / 6;
                p.cubicTo(x0 + t0x, y0 + t0y, x1 - t1x, y1 - t1y, x1, y1);
            }
            bool closed = n > 2 && pts[0] == pts[2 * (n - 1)] && pts[1] == pts[2 * (n - 1) + 1];
            if (closed) p.close();
            break;
        }
        default:
            break;
    }
    return p;
}

// [한글] 패스의 테두리를 선 종류에 맞춰 그린다 (선분마다 Device::drawLine).
void ShapeRenderer::stroke(Device& dev, const raster::Path& path, double width, int32_t argb, int32_t type) {
    const std::vector<int32_t>& verbs = path.verbs();
    const std::vector<double>& c = path.coords();
    size_t i = 0;
    double sx = 0, sy = 0, px = 0, py = 0;
    for (int32_t verb : verbs) {
        if (verb == raster::Path::MOVE) {
            px = sx = c[i];
            py = sy = c[i + 1];
            i += 2;
        } else if (verb == raster::Path::LINE) {
            dev.drawLine(px, py, c[i], c[i + 1], width, argb, type);
            px = c[i];
            py = c[i + 1];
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
                dev.drawLine(px, py, nx, ny, width, argb, type);
                px = nx;
                py = ny;
            }
            i += cubic ? 6 : 4;
        } else if (verb == raster::Path::CLOSE) {
            if (px != sx || py != sy) dev.drawLine(px, py, sx, sy, width, argb, type);
            px = sx;
            py = sy;
        }
    }
}

// [한글] 개체 하나: 행렬로 변환한 외곽을 채우기(단색·무늬·그러데이션·그림)로 칠하고, 테두리와 화살표를 그린다.
// 무늬와 그림 채우기는 축에 나란한 사각형일 때 상자 채우기로, 그 밖은 패스 안 채우기로 한다.
void ShapeRenderer::draw(RenderContext& ctx, Device& dev, const model::ShapeGeometry& g, const double* m) {
    if (g.type == model::ShapeGeometry::NONE) return;
    raster::Path local = outline(g);
    if (local.isEmpty()) return;
    // Path::transformed takes (a, b, c, d, e, f) with x' = a*x + c*y + e, y' = b*x + d*y + f.
    raster::Path path = local.transformed(m[0], m[3], m[1], m[4], m[2], m[5]);

    const model::BorderFill& f = g.fill;
    bool fillable = g.type != model::ShapeGeometry::LINE && !(g.type == model::ShapeGeometry::ARC && g.arcType == 0);
    drawShadow(dev, g, m, path, fillable);
    if (fillable && f.fillType != 0) {
        bool axisRect = g.type == model::ShapeGeometry::RECT && g.roundRate == 0 && m[1] == 0 && m[3] == 0;
        if ((f.fillType & 0x1) != 0 && f.backgroundColor != -1) {
            dev.fillPath(path, withAlpha(RenderContext::colorRef(f.backgroundColor), g.fillAlpha));
        }
        if ((f.fillType & 0x1) != 0 && f.patternType >= 0 && f.patternType <= 5 && f.patternColor != -1 && axisRect) {
            double box[4];
            bounds(g, m, box);
            BorderPainter::hatch(dev, f.patternType, withAlpha(RenderContext::colorRef(f.patternColor), g.fillAlpha), box[0],
                                 box[1], box[2], box[3]);
        }
        if ((f.fillType & 0x6) != 0) {
            if (axisRect) {
                double box[4];
                bounds(g, m, box);
                model::BorderFill rest = f;
                rest.fillType &= 0x6;
                BorderPainter::fill(ctx, dev, rest, box[0], box[1], box[2], box[3]);
            } else if ((f.fillType & 0x4) != 0 && !f.gradientColors.empty()) {
                double box[4];
                bounds(g, m, box);
                std::vector<int32_t> colors;
                for (int32_t c : f.gradientColors) colors.push_back(RenderContext::colorRef(c));
                dev.fillGradientPath(path, box[0], box[1], box[2], box[3], colors, f.gradientType, f.gradientAngle,
                                     f.gradientCenterX, f.gradientCenterY, 255 - std::max(0, std::min(255, g.fillAlpha)));
            }
        }
    }
    if (g.lineType > 0 && g.lineColor != -1) {
        double width = g.lineWidth > 0 ? g.lineWidth : DEFAULT_LINE_WIDTH;
        stroke(dev, path, width, RenderContext::colorRef(g.lineColor), g.lineType);
        drawLineEnds(dev, g, path, width, RenderContext::colorRef(g.lineColor));
    }
}

// [한글] 그림자 종류별 변환: 1~4 평행 이동(왼쪽 위/오른쪽 위/왼쪽 아래/오른쪽 아래), 5~8 기울임, 9~12 평행 이동의 다른 형태, 13 축소, 14 확대.
// 저장된 오프셋을 더한 결과를 out 에 넣는다. 지원하지 않는 종류면 false.
bool ShapeRenderer::shadowMatrix(int32_t type, const double* box, double offsetX, double offsetY, double* out) {
    const double preset = 600;      // parallel shadow distance before the stored offset
    const double narrow = 0.75, enlarge = 1.25;
    const double shearHeight = 0.5, shearSlope = 0.56756;
    double x = box[0], y = box[1], w = box[2], h = box[3];
    double bottom = y + h;
    // out: x' = out[0]*x + out[2]*y + out[4], y' = out[1]*x + out[3]*y + out[5]
    double r[6] = {1, 0, 0, 1, 0, 0};
    if (type >= 1 && type <= 4) {
        r[4] = (type == 1 || type == 3) ? -preset : preset;
        r[5] = type <= 2 ? -preset : preset;
    } else if (type == 13 || type == 14) {
        double s = type == 13 ? narrow : enlarge;
        double ax = type == 13 ? x : x + w;
        double ay = type == 13 ? y : bottom;
        r[0] = s;
        r[3] = s;
        r[4] = ax - s * ax - preset;
        r[5] = ay - s * ay - preset;
    } else if (type >= 5 && type <= 8) {
        double c = (type == 5 || type == 7) ? shearSlope : -shearSlope;
        double dy = type <= 6 ? shearHeight : -shearHeight;
        r[2] = c;
        r[3] = dy;
        r[4] = -c * bottom;
        r[5] = bottom - dy * bottom;
    } else if (type >= 9 && type <= 12) {
        // Perspective shadows: drawn as a parallel shadow in the same direction.
        r[4] = (type == 9 || type == 11) ? -preset : preset;
        r[5] = type <= 10 ? -preset : preset;
    } else {
        return false;
    }
    r[4] += offsetX;
    r[5] += offsetY;
    for (int32_t i = 0; i < 6; i++) out[i] = r[i];
    return true;
}

// [한글] 그림자 오프셋의 기준점 (개체 크기에 비례).
void ShapeRenderer::shadowOrigin(const model::ShapeGeometry& g, double w, double h, double& dx, double& dy) {
    dx = 0;
    dy = 0;
    double box[4] = {0, 0, w, h};
    double sm[6];
    if (g.shadowType <= 0 || !shadowMatrix(g.shadowType, box, g.shadowOffsetX, g.shadowOffsetY, sm)) return;
    double minX = 0, minY = 0;
    const double cx[4] = {0, w, 0, w}, cy[4] = {0, 0, h, h};
    for (int32_t i = 0; i < 4; i++) {
        minX = std::min(minX, sm[0] * cx[i] + sm[2] * cy[i] + sm[4]);
        minY = std::min(minY, sm[1] * cx[i] + sm[3] * cy[i] + sm[5]);
    }
    dx = -minX;
    dy = -minY;
}

// [한글] 개체 외곽을 그림자 행렬로 옮겨 그림자 색·투명도로 채운다.
void ShapeRenderer::drawShadow(Device& dev, const model::ShapeGeometry& g, const double* m, const raster::Path& path,
                               bool fillable) {
    if (g.shadowType <= 0 || g.shadowAlpha >= 255) return;
    double box[4];
    bounds(g, m, box);
    double sm[6];
    if (!shadowMatrix(g.shadowType, box, g.shadowOffsetX, g.shadowOffsetY, sm)) return;
    raster::Path shadow = path.transformed(sm[0], sm[1], sm[2], sm[3], sm[4], sm[5]);
    int32_t color = withAlpha(RenderContext::colorRef(g.shadowColor), g.shadowAlpha);
    if (fillable) {
        dev.fillPath(shadow, color);
    } else if (g.lineType > 0) {
        stroke(dev, shadow, g.lineWidth > 0 ? g.lineWidth : DEFAULT_LINE_WIDTH, color, g.lineType);
    }
}

// [한글] 열린 선의 시작/끝 방향을 구해 화살표 머리를 그린다 (닫힌 도형은 끝이 없음).
void ShapeRenderer::drawLineEnds(Device& dev, const model::ShapeGeometry& g, const raster::Path& path, double width,
                                 int32_t argb) {
    if (g.headStyle <= 0 && g.tailStyle <= 0) return;
    const std::vector<int32_t>& verbs = path.verbs();
    const std::vector<double>& c = path.coords();
    for (int32_t v : verbs) {
        if (v == raster::Path::CLOSE) return;  // closed outlines have no ends
    }
    // Points in order (control points included: they give the end directions of curves).
    std::vector<double> pts(c.begin(), c.end());
    size_t n = pts.size() / 2;
    if (n < 2) return;
    auto direction = [&](size_t end, bool forward, double& dx, double& dy) {
        double ex = pts[2 * end], ey = pts[2 * end + 1];
        for (size_t k = 1; k < n; k++) {
            size_t i = forward ? k : n - 1 - k;
            double ddx = ex - pts[2 * i], ddy = ey - pts[2 * i + 1];
            double len = std::hypot(ddx, ddy);
            if (len > 1e-6) {
                dx = ddx / len;
                dy = ddy / len;
                return true;
            }
        }
        return false;
    };
    double dx, dy;
    if (g.headStyle > 0 && direction(0, true, dx, dy))
        drawLineEnd(dev, g.headStyle, g.headSize, g.headFill, pts[0], pts[1], dx, dy, width, argb);
    if (g.tailStyle > 0 && direction(n - 1, false, dx, dy))
        drawLineEnd(dev, g.tailStyle, g.tailSize, g.tailFill, pts[2 * n - 2], pts[2 * n - 1], dx, dy, width, argb);
}

// [한글] 화살표 머리 하나: 종류(화살, 오목 화살, 마름모, 원, 사각형 등), 크기, 채움 여부.
void ShapeRenderer::drawLineEnd(Device& dev, int32_t style, int32_t size, bool fill, double x, double y, double dx,
                                double dy, double width, int32_t argb) {
    if (size < 0 || size > 8) size = 4;
    double unit = std::max(width, MIN_ARROW_UNIT);
    double length = unit * (2 + 2 * (size / 3));
    double h = unit * (2 + 2 * (size % 3)) / 2;
    // Local coordinates: tip at (0, 0), `along` runs back into the line, `perp` across it.
    auto px = [&](double along, double perp) { return x - dx * along + dy * perp; };
    auto py = [&](double along, double perp) { return y - dy * along - dx * perp; };
    raster::Path head;
    bool filled = true;
    switch (style) {
        case 1:  // arrow
            head.moveTo(px(0, 0), py(0, 0));
            head.lineTo(px(length, -h), py(length, -h));
            head.lineTo(px(length, h), py(length, h));
            head.close();
            break;
        case 2:  // spear: two open strokes
            head.moveTo(px(length, -h), py(length, -h));
            head.lineTo(px(0, 0), py(0, 0));
            head.lineTo(px(length, h), py(length, h));
            filled = false;
            break;
        case 3:  // concave arrow
            head.moveTo(px(0, 0), py(0, 0));
            head.lineTo(px(length, -h), py(length, -h));
            head.lineTo(px(length * 0.7, 0), py(length * 0.7, 0));
            head.lineTo(px(length, h), py(length, h));
            head.close();
            break;
        case 4:  // diamond
            head.moveTo(px(0, 0), py(0, 0));
            head.lineTo(px(length / 2, -h), py(length / 2, -h));
            head.lineTo(px(length, 0), py(length, 0));
            head.lineTo(px(length / 2, h), py(length / 2, h));
            head.close();
            filled = fill;
            break;
        case 5: {  // circle
            double cx = length / 2, rx = length * 0.4, ry = h * 0.8, k = 0.5522847498;
            head.moveTo(px(cx + rx, 0), py(cx + rx, 0));
            head.cubicTo(px(cx + rx, k * ry), py(cx + rx, k * ry), px(cx + k * rx, ry), py(cx + k * rx, ry), px(cx, ry),
                         py(cx, ry));
            head.cubicTo(px(cx - k * rx, ry), py(cx - k * rx, ry), px(cx - rx, k * ry), py(cx - rx, k * ry),
                         px(cx - rx, 0), py(cx - rx, 0));
            head.cubicTo(px(cx - rx, -k * ry), py(cx - rx, -k * ry), px(cx - k * rx, -ry), py(cx - k * rx, -ry),
                         px(cx, -ry), py(cx, -ry));
            head.cubicTo(px(cx + k * rx, -ry), py(cx + k * rx, -ry), px(cx + rx, -k * ry), py(cx + rx, -k * ry),
                         px(cx + rx, 0), py(cx + rx, 0));
            head.close();
            filled = fill;
            break;
        }
        case 6:  // box
            head.moveTo(px(0, -h), py(0, -h));
            head.lineTo(px(length, -h), py(length, -h));
            head.lineTo(px(length, h), py(length, h));
            head.lineTo(px(0, h), py(0, h));
            head.close();
            filled = fill;
            break;
        default:
            return;
    }
    if (filled) {
        dev.fillPath(head, argb);
    } else {
        if (style != 2) dev.fillPath(head, static_cast<int32_t>(0xFFFFFFFF));  // empty shapes hide the line under them
        stroke(dev, head, width, argb, Device::LINE_SOLID);
    }
}

} // namespace render
} // namespace hwpimg
