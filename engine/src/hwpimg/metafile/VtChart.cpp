// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.metafile.VtChart (WmfWriter -> private static class VtChart.WmfWriter)
#include "hwpimg/metafile/VtChart.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/io/CfbReader.h"
#include "hwpimg/io/Cp949.h"
#include "hwpimg/xml/XmlElement.h"

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <limits>
#include <map>

namespace hwpimg {
namespace metafile {

namespace {

const double NO_VALUE = std::numeric_limits<double>::quiet_NaN();

uint32_t le32(const std::vector<uint8_t>& d, size_t o) {
    if (o + 4 > d.size()) return 0;
    return static_cast<uint32_t>(d[o]) | (static_cast<uint32_t>(d[o + 1]) << 8) | (static_cast<uint32_t>(d[o + 2]) << 16)
        | (static_cast<uint32_t>(d[o + 3]) << 24);
}

uint32_t le16(const std::vector<uint8_t>& d, size_t o) {
    if (o + 2 > d.size()) return 0;
    return static_cast<uint32_t>(d[o]) | (static_cast<uint32_t>(d[o + 1]) << 8);
}

double leDouble(const std::vector<uint8_t>& d, size_t o) {
    if (o + 8 > d.size()) return NO_VALUE;
    uint64_t bits = 0;
    for (int32_t i = 7; i >= 0; i--) bits = (bits << 8) | d[o + static_cast<size_t>(i)];
    double v;
    std::memcpy(&v, &bits, sizeof v);
    return std::isfinite(v) ? v : NO_VALUE;
}

size_t find(const std::vector<uint8_t>& d, const std::string& s, size_t from) {
    if (s.empty() || d.size() < s.size()) return std::string::npos;
    for (size_t i = from; i + s.size() <= d.size(); i++) {
        if (std::memcmp(&d[i], s.data(), s.size()) == 0) return i;
    }
    return std::string::npos;
}

// "Contents" 스트림 바이트. 차트가 아니면 빈 벡터.
std::vector<uint8_t> contents(const std::vector<uint8_t>& data) {
    std::vector<uint8_t> cfbData;
    if (io::CfbReader::isCfb(data)) {
        cfbData = data;
    } else if (data.size() > 8) {
        std::vector<uint8_t> rest(data.begin() + 4, data.end());
        if (io::CfbReader::isCfb(rest)) cfbData = std::move(rest);
    }
    if (cfbData.empty()) return std::vector<uint8_t>();
    try {
        io::CfbReader cfb(cfbData);
        if (!cfb.hasStream("Contents")) return std::vector<uint8_t>();
        std::vector<uint8_t> c = cfb.readStream("Contents");
        if (find(c, std::string("VtChart\0", 8), 0) == std::string::npos) return std::vector<uint8_t>();
        return c;
    } catch (const HwpException&) {
        return std::vector<uint8_t>();
    }
}

// 직렬화된 클래스 정의: [u32 번호][u16 이름 길이(끝 0 포함)][이름\0][u16 버전].
// 이름 -> 번호 표를 만든다 (같은 이름은 처음 것).
std::map<std::string, uint32_t> classIndexes(const std::vector<uint8_t>& c) {
    std::map<std::string, uint32_t> out;
    for (size_t i = 6; i + 3 < c.size(); i++) {
        if (c[i] != 'V' || c[i + 1] != 't') continue;
        uint32_t len = le16(c, i - 2);
        if (len < 3 || len > 40 || i + len > c.size() || c[i + len - 1] != 0) continue;
        std::string name(reinterpret_cast<const char*>(&c[i]), len - 1);
        bool ok = true;
        for (char ch : name) ok = ok && ((ch >= 'A' && ch <= 'Z') || (ch >= 'a' && ch <= 'z') || (ch >= '0' && ch <= '9'));
        if (!ok) continue;
        if (out.find(name) == out.end()) out[name] = le32(c, i - 6);
        i += len - 1;
    }
    return out;
}

// p 위치에 클래스 정의(이름)가 있으면 건너뛴다.
size_t skipClassDef(const std::vector<uint8_t>& c, size_t p) {
    uint32_t len = le16(c, p);
    if (len >= 3 && len <= 40 && p + 2 + len + 2 <= c.size() && c[p + 2] == 'V' && c[p + 3] == 't'
        && c[p + 2 + len - 1] == 0) {
        return p + 2 + len + 2;
    }
    return p;
}

// 문자열 값: [u16 길이][CP949 바이트\0\0][UTF-16\0\0] 뒤에 1바이트. CP949 부분만 돌려준다.
std::string readString(const std::vector<uint8_t>& c, size_t& p) {
    uint32_t n = le16(c, p);
    size_t at = p + 2;
    if (at + n > c.size()) {
        p = c.size();
        return std::string();
    }
    size_t end = at;
    while (end < at + n && c[end] != 0) end++;
    std::string s(reinterpret_cast<const char*>(c.data() + at), end - at);
    p = at + n + 1;
    return s;
}

struct Cell {
    bool text = false;
    bool present = false;
    std::string s;
    double v = NO_VALUE;
};

// VtDataGrid 의 VtObject: [u16 행][u16 열] 다음에 행 우선 순서의 칸들.
// 칸: 0xFFFFFFFF(빈 칸) 또는 [u32 개체 번호][u32 클래스 번호][값].
// 칸 사이에는 VtValue 머리 [u32 VtValue][u32 VtObject] 가 끼어 있을 수 있다.
bool readGrid(const std::vector<uint8_t>& c, const std::map<std::string, uint32_t>& cls, int32_t& rows,
              int32_t& cols, std::vector<Cell>& cells) {
    auto idx = [&cls](const char* n) {
        auto it = cls.find(n);
        return it == cls.end() ? 0xFFFFFFFFu : it->second;
    };
    uint32_t strIdx = idx("VtString"), dblIdx = idx("VtDouble"), valIdx = idx("VtValue"), objIdx = idx("VtObject");
    uint32_t intIdx = idx("VtInteger");
    size_t grid = find(c, std::string("VtDataGrid\0", 11), 0);
    if (grid == std::string::npos) return false;
    size_t o = find(c, std::string("VtObject\0", 9), grid);
    if (o == std::string::npos) return false;
    size_t p = o + 9 + 2;
    rows = static_cast<int32_t>(le16(c, p));
    cols = static_cast<int32_t>(le16(c, p + 2));
    p += 4;
    if (rows < 2 || cols < 2 || static_cast<int64_t>(rows) * cols > VtChart::MAX_CELLS) return false;
    size_t total = static_cast<size_t>(rows) * static_cast<size_t>(cols);
    cells.assign(total, Cell());
    size_t k = 0;
    int32_t guard = 0;
    while (k < total && p + 4 <= c.size() && guard++ < VtChart::MAX_CELLS * 4) {
        uint32_t v = le32(c, p);
        if (v == 0xFFFFFFFFu) {
            k++;
            p += 4;
            continue;
        }
        if (v == valIdx) {
            size_t q = skipClassDef(c, p + 4);
            if (le32(c, q) == objIdx) {
                p = q + 4;
                continue;
            }
        }
        uint32_t type = le32(c, p + 4);
        p = skipClassDef(c, p + 8);
        Cell& cell = cells[k];
        if (type == strIdx) {
            cell.text = true;
            cell.present = true;
            cell.s = readString(c, p);
        } else if (type == dblIdx) {
            cell.present = true;
            cell.v = leDouble(c, p);
            p += 10;
        } else if (type == intIdx && p + 4 <= c.size()) {
            // 정수 값: 부호 있는 32비트 하나 (오래된 차트는 정수로 저장하기도 한다).
            cell.present = true;
            cell.v = static_cast<double>(static_cast<int32_t>(le32(c, p)));
            p += 4;
        } else {
            break;
        }
        k++;
    }
    return k > 0;
}

// 제목: VtChartTitle 부분의 문자열 중 글꼴 이름 다음 것.
std::string readTitle(const std::vector<uint8_t>& c, const std::map<std::string, uint32_t>& cls) {
    auto it = cls.find("VtString");
    if (it == cls.end()) return std::string();
    size_t t = find(c, std::string("VtChartTitle\0", 13), 0);
    size_t l = find(c, std::string("VtList\0", 7), t == std::string::npos ? 0 : t);
    if (t == std::string::npos || l == std::string::npos) return std::string();
    std::vector<std::string> found;
    for (size_t p = t; p + 6 < l; p++) {
        if (le32(c, p) != it->second) continue;
        uint32_t n = le16(c, p + 4);
        if (n < 4 || n > 400 || p + 6 + n > l || c[p + 6 + n - 1] != 0 || c[p + 6 + n - 2] != 0) continue;
        size_t q = p + 4;
        found.push_back(readString(c, q));
        p = q - 1;
    }
    return found.size() >= 2 ? found[1] : std::string();
}

// ---- WMF 작성 ----

class WmfWriter {
public:
    explicit WmfWriter(int32_t w, int32_t h) : w_(w), h_(h) {
        record(0x0103, {8});                  // SETMAPMODE: MM_ANISOTROPIC
        record(0x020B, {0, 0});               // SETWINDOWORG
        record(0x020C, {h, w});               // SETWINDOWEXT
        record(0x0102, {1});                  // SETBKMODE: TRANSPARENT
    }

    void rect(double x0, double y0, double x1, double y1, int32_t fill, int32_t line) {
        select(fill, line, 0);
        record(0x041B, {r(y1), r(x1), r(y0), r(x0)});
        release();
    }

    void polygon(const std::vector<double>& pts, int32_t fill, int32_t line) {
        select(fill, line, 0);
        points(0x0324, pts);
        release();
    }

    void polyline(const std::vector<double>& pts, int32_t color, double width) {
        select(-1, color, width);
        points(0x0325, pts);
        release();
    }

    /// align: 0 왼쪽, 1 가운데, 2 오른쪽. (x, y)는 글자 칸의 세로 가운데.
    void text(double x, double y, const std::string& s, double size, int32_t color, int32_t align, bool bold) {
        if (s.empty()) return;
        // 글꼴 이름 "굴림" (CP949), 32바이트.
        static const uint8_t FACE[] = {0xB1, 0xBC, 0xB8, 0xB2};
        std::vector<uint8_t> face(32, 0);
        std::memcpy(face.data(), FACE, sizeof FACE);
        // LOGFONT16: 높이(음수 = 글자 크기), 너비, 기울기, 방향, 굵기, (기울임, 밑줄), (취소선, 문자 집합 129),
        // (출력 정밀도, 자르기 정밀도), (품질, 피치) + 글꼴 이름.
        std::vector<int32_t> words = {-r(size), 0, 0, 0, bold ? 700 : 400, 0, 129 << 8, 0, 0};
        for (size_t i = 0; i < 32; i += 2) words.push_back(face[i] | (face[i + 1] << 8));
        record(0x02FB, words);                // CREATEFONTINDIRECT
        record(0x012D, {0});                  // SELECTOBJECT
        record(0x0209, {color & 0xFFFF, (color >> 16) & 0xFFFF});  // SETTEXTCOLOR
        int32_t ta = (align == 1 ? 6 : (align == 2 ? 2 : 0));
        record(0x012E, {ta});                 // SETTEXTALIGN (TA_TOP)
        std::vector<int32_t> t = {static_cast<int32_t>(s.size())};
        for (size_t i = 0; i < s.size(); i += 2) {
            int32_t lo = static_cast<uint8_t>(s[i]);
            int32_t hi = i + 1 < s.size() ? static_cast<uint8_t>(s[i + 1]) : 0;
            t.push_back(lo | (hi << 8));
        }
        t.push_back(r(y - size * 0.55));
        t.push_back(r(x));
        record(0x0521, t);                    // TEXTOUT
        record(0x01F0, {0});                  // DELETEOBJECT
    }

    std::vector<uint8_t> finish() {
        record(0x0000, {});                   // EOF
        std::vector<uint8_t> out;
        auto put16 = [&out](int32_t v) {
            out.push_back(static_cast<uint8_t>(v & 0xFF));
            out.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
        };
        auto put32 = [&put16](uint32_t v) {
            put16(static_cast<int32_t>(v & 0xFFFF));
            put16(static_cast<int32_t>(v >> 16));
        };
        // 위치 지정 머리 (placeable header): 틀 = 창 전체.
        int32_t head[10] = {static_cast<int32_t>(0xCDD7), static_cast<int32_t>(0x9AC6), 0, 0, 0, w_, h_, 1440, 0, 0};
        int32_t sum = 0;
        for (int32_t i = 0; i < 10; i++) sum ^= head[i] & 0xFFFF;
        for (int32_t i = 0; i < 10; i++) put16(head[i]);
        put16(sum);
        put16(1);
        put16(9);
        put16(0x0300);
        put32(static_cast<uint32_t>(9 + body_.size() / 2));
        put16(2);
        put32(maxRecord_);
        put16(0);
        out.insert(out.end(), body_.begin(), body_.end());
        return out;
    }

private:
    int32_t w_, h_;
    std::vector<uint8_t> body_;
    uint32_t maxRecord_ = 0;
    int32_t objects_ = 0;

    static int32_t r(double v) {
        double c = std::max(-32000.0, std::min(32000.0, v));
        return static_cast<int32_t>(std::floor(c + 0.5));
    }

    void record(int32_t fn, const std::vector<int32_t>& words) {
        uint32_t size = static_cast<uint32_t>(3 + words.size());
        maxRecord_ = std::max(maxRecord_, size);
        for (int32_t i = 0; i < 2; i++) body_.push_back(static_cast<uint8_t>((size >> (8 * i)) & 0xFF));
        body_.push_back(static_cast<uint8_t>((size >> 16) & 0xFF));
        body_.push_back(static_cast<uint8_t>((size >> 24) & 0xFF));
        body_.push_back(static_cast<uint8_t>(fn & 0xFF));
        body_.push_back(static_cast<uint8_t>((fn >> 8) & 0xFF));
        for (int32_t v : words) {
            body_.push_back(static_cast<uint8_t>(v & 0xFF));
            body_.push_back(static_cast<uint8_t>((v >> 8) & 0xFF));
        }
    }

    void points(int32_t fn, const std::vector<double>& pts) {
        size_t n = pts.size() / 2;
        if (n < 2) return;
        std::vector<int32_t> w = {static_cast<int32_t>(n)};
        for (size_t i = 0; i < n; i++) {
            w.push_back(r(pts[2 * i]));
            w.push_back(r(pts[2 * i + 1]));
        }
        record(fn, w);
    }

    // 펜(0번)과 붓(1번)을 만들어 고른다. fill/line < 0 이면 없음.
    void select(int32_t fill, int32_t line, double width) {
        record(0x02FA, {line < 0 ? 5 : 0, r(width), 0, line < 0 ? 0 : (line & 0xFFFF), line < 0 ? 0 : ((line >> 16) & 0xFF)});
        record(0x012D, {0});
        record(0x02FC, {fill < 0 ? 1 : 0, fill < 0 ? 0 : (fill & 0xFFFF), fill < 0 ? 0 : ((fill >> 16) & 0xFF), 0});
        record(0x012D, {1});
    }

    void release() {
        record(0x01F0, {0});
        record(0x01F0, {1});
    }
};

// RGB(0xRRGGBB) -> COLORREF(0x00BBGGRR)
int32_t ref(int32_t rgb) {
    return ((rgb & 0xFF) << 16) | (rgb & 0xFF00) | ((rgb >> 16) & 0xFF);
}

const int32_t PALETTE[] = {0x5B7FD6, 0xFF8C2E, 0xA5A5A5, 0xFFC000, 0x4FA3D8, 0x70AD47,
                           0x264478, 0x9E480E, 0x636363, 0x997300, 0x255E91, 0x43682B};

int32_t seriesColor(size_t i) {
    return ref(PALETTE[i % (sizeof PALETTE / sizeof PALETTE[0])]);
}

// CP949 글자열의 대략 너비 (글자 크기 단위): 두 바이트 글자 1.0, 한 바이트 글자 0.55.
double textWidth(const std::string& s) {
    double w = 0;
    for (size_t i = 0; i < s.size(); i++) {
        uint8_t b = static_cast<uint8_t>(s[i]);
        if (b >= 0x80) {
            w += 1.0;
            i++;
        } else {
            w += b == ' ' ? 0.3 : 0.55;
        }
    }
    return w;
}

std::string number(double v, int32_t decimals) {
    char buf[64];
    std::snprintf(buf, sizeof buf, "%.*f", decimals, v);
    std::string s(buf);
    if (s == "-0") s = "0";
    return s;
}

// 축 눈금: [lo, hi]를 1, 2, 5 x 10^n 간격으로 나눈다.
struct Scale {
    double lo = 0, hi = 1, step = 1;
    int32_t decimals = 0;
};

Scale niceScale(double mn, double mx) {
    Scale s;
    if (!(mx > mn)) {
        if (mn == 0 && mx == 0) {
            mx = 1;
        } else {
            double a = std::fabs(mx);
            mn = std::min(0.0, mn);
            mx = mx + a * 0.1 + (a == 0 ? 1 : 0);
        }
    }
    double raw = (mx - mn) / 5.0;
    double mag = std::pow(10.0, std::floor(std::log10(raw)));
    double f = raw / mag;
    double nf = f <= 1 ? 1 : (f <= 2 ? 2 : (f <= 5 ? 5 : 10));
    s.step = nf * mag;
    s.lo = std::floor(mn / s.step + 1e-9) * s.step;
    s.hi = std::ceil(mx / s.step - 1e-9) * s.step;
    if (s.hi <= s.lo) s.hi = s.lo + s.step;
    s.decimals = s.step >= 1 ? 0 : static_cast<int32_t>(std::ceil(-std::log10(s.step) - 1e-9));
    s.decimals = std::max(0, std::min(6, s.decimals));
    return s;
}

void range(const VtChart::Data& d, size_t from, size_t to, double& mn, double& mx) {
    mn = 0;
    mx = 0;
    bool any = false;
    for (size_t s = from; s < to && s < d.values.size(); s++) {
        for (double v : d.values[s]) {
            if (std::isnan(v)) continue;
            if (!any) mn = mx = v;
            any = true;
            mn = std::min(mn, v);
            mx = std::max(mx, v);
        }
    }
    mn = std::min(mn, 0.0);  // 막대는 0에서 시작
    if (mx < 0) mx = 0;
}

// ---- OOXML 차트 ----

std::u16string utf8To16(const std::string& s) {
    std::u16string out;
    for (size_t i = 0; i < s.size();) {
        uint8_t b = static_cast<uint8_t>(s[i]);
        uint32_t cp = 0;
        size_t n = 1;
        if (b < 0x80) cp = b;
        else if ((b >> 5) == 6) { cp = b & 0x1F; n = 2; }
        else if ((b >> 4) == 14) { cp = b & 0x0F; n = 3; }
        else if ((b >> 3) == 30) { cp = b & 0x07; n = 4; }
        else { i++; continue; }
        if (i + n > s.size()) break;
        for (size_t k = 1; k < n; k++) cp = (cp << 6) | (static_cast<uint8_t>(s[i + k]) & 0x3F);
        i += n;
        if (cp >= 0x10000) out.push_back(u'?');
        else out.push_back(static_cast<char16_t>(cp));
    }
    return out;
}

// OOXML 글자 이스케이프 _xHHHH_ 풀기 (_x005F_ 는 밑줄 자체).
std::u16string unescapeOoxml(const std::u16string& s) {
    std::u16string out;
    for (size_t i = 0; i < s.size(); i++) {
        if (s[i] == u'_' && i + 6 < s.size() && s[i + 1] == u'x' && s[i + 6] == u'_') {
            uint32_t v = 0;
            bool hex = true;
            for (size_t k = 2; k < 6; k++) {
                char16_t c = s[i + k];
                int32_t d = (c >= u'0' && c <= u'9') ? c - u'0' : (c >= u'a' && c <= u'f') ? c - u'a' + 10
                          : (c >= u'A' && c <= u'F') ? c - u'A' + 10 : -1;
                if (d < 0) hex = false;
                v = v * 16 + static_cast<uint32_t>(d < 0 ? 0 : d);
            }
            if (hex) {
                out.push_back(static_cast<char16_t>(v));
                i += 6;
                continue;
            }
        }
        out.push_back(s[i]);
    }
    return out;
}

std::string cp949(const std::string& utf8) {
    return io::Cp949::encode(unescapeOoxml(utf8To16(utf8)));
}

// 값 목록: strLit/strCache/numLit/numCache 의 c:pt (idx 순).
std::vector<std::string> points(const xml::XmlElement* el) {
    std::vector<std::string> out;
    if (el == nullptr) return out;
    const xml::XmlElement* holder = nullptr;
    for (const char* n : {"strLit", "numLit", "strRef", "numRef", "multiLvlStrRef"}) {
        if ((holder = el->child(n)) != nullptr) break;
    }
    if (holder == nullptr) return out;
    for (const char* n : {"strCache", "numCache", "multiLvlStrCache"}) {
        if (const xml::XmlElement* c = holder->child(n)) {
            holder = c;
            break;
        }
    }
    int32_t count = 0;
    if (const xml::XmlElement* pc = holder->child("ptCount")) count = pc->attrInt("val", 0);
    std::vector<const xml::XmlElement*> pts = holder->childrenNamed("pt");
    if (pts.empty()) {
        // 여러 단계 항목: 첫 단계(lvl)의 점들.
        if (const xml::XmlElement* lvl = holder->child("lvl")) pts = lvl->childrenNamed("pt");
    }
    count = std::max(count, static_cast<int32_t>(pts.size()));
    count = std::min(count, VtChart::MAX_CELLS);
    out.assign(static_cast<size_t>(count), std::string());
    for (size_t i = 0; i < pts.size(); i++) {
        int32_t idx = pts[i]->attrInt("idx", static_cast<int32_t>(i));
        const xml::XmlElement* v = pts[i]->child("v");
        if (idx >= 0 && idx < count && v != nullptr) out[static_cast<size_t>(idx)] = v->allText();
    }
    return out;
}

double toNumber(const std::string& s) {
    if (s.empty()) return NO_VALUE;
    char* end = nullptr;
    double v = std::strtod(s.c_str(), &end);
    if (end == s.c_str() || !std::isfinite(v)) return NO_VALUE;
    return v;
}

std::string seriesName(const xml::XmlElement& ser) {
    const xml::XmlElement* tx = ser.child("tx");
    if (tx == nullptr) return std::string();
    if (const xml::XmlElement* v = tx->child("v")) return v->allText();
    std::vector<std::string> p = points(tx);
    if (!p.empty()) return p[0];
    return tx->allText();
}

int32_t ooxmlType(const xml::XmlElement& chart) {
    std::string n = chart.localName();
    if (n == "barChart" || n == "bar3DChart") {
        const xml::XmlElement* dir = chart.child("barDir");
        bool horizontal = dir != nullptr && dir->attr("val") == "bar";
        return horizontal ? VtChart::HBAR : VtChart::BAR;
    }
    if (n == "pieChart" || n == "pie3DChart" || n == "doughnutChart" || n == "ofPieChart") return VtChart::PIE;
    if (n == "areaChart" || n == "area3DChart") return VtChart::AREA;
    if (n.size() > 5 && n.compare(n.size() - 5, 5, "Chart") == 0) return VtChart::LINE;
    return -1;
}

} // namespace

bool VtChart::parseOoxml(const std::vector<uint8_t>& xmlBytes, Data& out) {
    std::shared_ptr<xml::XmlElement> root;
    try {
        bool damaged = false;
        root = xml::XmlParser::parseSalvage(xmlBytes, damaged);
    } catch (const HwpException&) {
        return false;
    }
    if (!root) return false;
    const xml::XmlElement* plot = root->find("plotArea");
    if (plot == nullptr) return false;
    out = Data();
    // 차트 종류별 묶음: 막대가 먼저 오면 혼합(막대 + 꺾은선)으로 그린다.
    std::vector<const xml::XmlElement*> groups;
    for (const auto& c : plot->children) {
        if (!c->isText() && ooxmlType(*c) >= 0) groups.push_back(c.get());
    }
    if (groups.empty()) return false;
    out.type = ooxmlType(*groups[0]);
    if (groups.size() > 1 && out.type == BAR) out.type = COMBINATION;
    bool anyValue = false;
    for (const xml::XmlElement* g : groups) {
        bool scatter = g->localName() == "scatterChart" || g->localName() == "bubbleChart";
        for (const xml::XmlElement* ser : g->childrenNamed("ser")) {
            if (static_cast<int32_t>(out.series.size()) >= MAX_SERIES) break;
            std::vector<std::string> cats = points(ser->child(scatter ? "xVal" : "cat"));
            std::vector<std::string> vals = points(ser->child(scatter ? "yVal" : "val"));
            if (out.categories.empty()) {
                for (const std::string& c : cats) {
                    double x = scatter ? toNumber(c) : NO_VALUE;
                    out.categories.push_back(std::isnan(x) ? cp949(c) : number(x, x == std::floor(x) ? 0 : 2));
                }
            }
            std::vector<double> v;
            for (const std::string& x : vals) {
                v.push_back(toNumber(x));
                anyValue = anyValue || !std::isnan(v.back());
            }
            out.series.push_back(cp949(seriesName(*ser)));
            out.values.push_back(std::move(v));
        }
    }
    size_t n = 0;
    for (const std::vector<double>& v : out.values) n = std::max(n, v.size());
    while (out.categories.size() < n) out.categories.push_back(std::to_string(out.categories.size() + 1));
    for (std::vector<double>& v : out.values) v.resize(out.categories.size(), NO_VALUE);
    // 제목: c:title 의 글자 (자동 제목이 지워진 경우는 없음).
    const xml::XmlElement* chart = root->find("chart");
    const xml::XmlElement* title = chart != nullptr ? chart->child("title") : nullptr;
    if (title != nullptr) {
        std::string t;
        if (const xml::XmlElement* tx = title->child("tx")) t = tx->allText();
        out.title = cp949(t);
    }
    return anyValue && !out.categories.empty();
}

bool VtChart::parse(const std::vector<uint8_t>& oleData, Data& out) {
    std::vector<uint8_t> c = contents(oleData);
    if (c.empty()) return false;
    std::map<std::string, uint32_t> cls = classIndexes(c);
    int32_t rows = 0, cols = 0;
    std::vector<Cell> cells;
    if (!readGrid(c, cls, rows, cols, cells)) return false;

    out = Data();
    size_t list = find(c, std::string("VtList\0", 7), 0);
    if (list != std::string::npos) {
        uint32_t t = le16(c, list + 7 + 32);
        out.type = t <= 26 ? static_cast<int32_t>(t) : BAR;
    }
    out.title = readTitle(c, cls);

    // 계열 방향: 저장 형식에서 방향 표시를 찾지 못했다. 데이터 칸이 적은 쪽을 계열로 본다
    // (한글이 만든 차트: 행=계열, 오래된 차트: 열=계열. 둘 다 계열 수가 항목 수보다 적다).
    int32_t dataRows = rows - 1, dataCols = cols - 1;
    bool seriesInRows = dataRows < dataCols;
    int32_t nSeries = seriesInRows ? dataRows : dataCols;
    int32_t nCats = seriesInRows ? dataCols : dataRows;
    if (nSeries <= 0 || nCats <= 0) return false;
    nSeries = std::min(nSeries, MAX_SERIES);
    auto cell = [&](int32_t r, int32_t col) -> const Cell& { return cells[static_cast<size_t>(r) * cols + col]; };
    auto label = [](const Cell& cl) {
        if (!cl.present) return std::string();
        if (cl.text) return cl.s;
        return std::isnan(cl.v) ? std::string() : number(cl.v, cl.v == std::floor(cl.v) ? 0 : 2);
    };
    for (int32_t c2 = 0; c2 < nCats; c2++)
        out.categories.push_back(label(seriesInRows ? cell(0, c2 + 1) : cell(c2 + 1, 0)));
    bool anyValue = false;
    for (int32_t s = 0; s < nSeries; s++) {
        out.series.push_back(label(seriesInRows ? cell(s + 1, 0) : cell(0, s + 1)));
        std::vector<double> vals;
        for (int32_t c2 = 0; c2 < nCats; c2++) {
            const Cell& v = seriesInRows ? cell(s + 1, c2 + 1) : cell(c2 + 1, s + 1);
            vals.push_back(v.present && !v.text ? v.v : NO_VALUE);
            anyValue = anyValue || !std::isnan(vals.back());
        }
        out.values.push_back(std::move(vals));
    }
    return anyValue;
}

std::vector<uint8_t> VtChart::render(const std::vector<uint8_t>& oleData, double width, double height) {
    Data d;
    if (!parse(oleData, d)) return std::vector<uint8_t>();
    return toWmf(d, width, height);
}

std::vector<uint8_t> VtChart::toWmf(const Data& d, double width, double height) {
    if (width <= 0 || height <= 0 || d.values.empty() || d.categories.empty()) return std::vector<uint8_t>();
    // 논리 단위: HWPUNIT / unit (WMF 좌표는 16비트).
    double unit = std::max(4.0, std::max(width, height) / 30000.0);
    double W = std::floor(width / unit), H = std::floor(height / unit);
    if (W < 20 || H < 20) return std::vector<uint8_t>();
    WmfWriter wmf(static_cast<int32_t>(W), static_cast<int32_t>(H));
    const int32_t textColor = ref(0x404040), gridColor = ref(0xD9D9D9), axisColor = ref(0x868686);
    double fs = std::min(900.0 / unit, H / 14.0);  // 9pt
    double m = fs * 0.6;

    wmf.rect(0, 0, W, H, ref(0xFFFFFF), ref(0xBFBFBF));

    double top = m, bottom = H - m, left = m, right = W - m;
    if (!d.title.empty()) {
        double ts = fs * 1.3;
        wmf.text(W / 2, top + ts * 0.6, d.title, ts, textColor, 1, false);
        top += ts * 1.6;
    }

    bool pie = d.type == PIE || d.type == PIE_3D;
    bool hbar = d.type == HBAR || d.type == HBAR_3D;
    bool combo = (d.type == COMBINATION || d.type == COMBINATION_3D) && d.values.size() > 1;
    bool line = d.type == LINE || d.type == LINE_3D || (d.type >= 6 && d.type <= 7) || d.type == 16 || d.type == 18;
    bool area = d.type == AREA || d.type == AREA_3D;

    // 범례: 오른쪽. 원형은 항목, 그 밖은 계열 (계열이 둘 이상일 때).
    const std::vector<std::string>& legend = pie ? d.categories : d.series;
    bool showLegend = pie ? true : d.series.size() > 1;
    if (showLegend) {
        double lw = 0;
        size_t shown = 0;
        for (const std::string& s : legend) {
            lw = std::max(lw, textWidth(s));
            if (++shown >= 30) break;
        }
        double boxW = std::min(W * 0.35, fs * (lw + 2.2));
        double rowH = fs * 1.5;
        size_t n = std::min(legend.size(), static_cast<size_t>(std::max(1.0, std::floor((bottom - top) / rowH))));
        double y0 = (top + bottom) / 2 - rowH * static_cast<double>(n) / 2;
        double x0 = right - boxW;
        for (size_t i = 0; i < n; i++) {
            // 가로 막대는 범례도 아래에서 위로 (막대 순서와 같게).
            double row = hbar ? static_cast<double>(n - 1 - i) : static_cast<double>(i);
            double cy = y0 + rowH * (row + 0.5);
            wmf.rect(x0, cy - fs * 0.35, x0 + fs * 0.7, cy + fs * 0.35, seriesColor(i), -1);
            wmf.text(x0 + fs * 1.1, cy, legend[i], fs, textColor, 0, false);
        }
        right = x0 - m;
    }

    if (pie) {
        // 첫 계열의 값으로 원형. 12시 방향에서 시계 방향.
        const std::vector<double>& v = d.values[0];
        double sum = 0;
        for (double x : v) sum += std::isnan(x) || x < 0 ? 0 : x;
        if (sum <= 0) return wmf.finish();
        double cx = (left + right) / 2, cy = (top + bottom) / 2;
        double rad = std::max(1.0, std::min(right - left, bottom - top) / 2 - m);
        const double PI = 3.14159265358979323846;
        double a = -PI / 2;
        for (size_t i = 0; i < v.size(); i++) {
            double x = std::isnan(v[i]) || v[i] < 0 ? 0 : v[i];
            if (x <= 0) continue;
            double sweep = 2 * PI * x / sum;
            std::vector<double> pts = {cx, cy};
            int32_t steps = std::max(2, static_cast<int32_t>(std::ceil(sweep / (PI / 90))));
            for (int32_t k = 0; k <= steps; k++) {
                double t = a + sweep * k / steps;
                pts.push_back(cx + rad * std::cos(t));
                pts.push_back(cy + rad * std::sin(t));
            }
            wmf.polygon(pts, seriesColor(i), ref(0xFFFFFF));
            a += sweep;
        }
        return wmf.finish();
    }

    // 값 축 눈금.
    double mn, mx;
    range(d, 0, combo ? 1 : d.values.size(), mn, mx);
    Scale sc = niceScale(mn, mx);
    Scale sc2;
    if (combo) {
        double mn2, mx2;
        range(d, 1, d.values.size(), mn2, mx2);
        sc2 = niceScale(mn2, mx2);
    }
    std::vector<double> ticks;
    for (int32_t k = 0; k <= 50 && sc.lo + sc.step * k <= sc.hi + sc.step * 1e-6; k++) ticks.push_back(sc.lo + sc.step * k);
    size_t nTicks = ticks.size();

    double valueLabelW = 0;
    for (double t : ticks) valueLabelW = std::max(valueLabelW, textWidth(number(t, sc.decimals)) * fs);
    double catLabelW = 0;
    for (const std::string& s : d.categories) catLabelW = std::max(catLabelW, textWidth(s) * fs);

    size_t nCats = d.categories.size();
    double px0, py0, px1, py1;  // 그림 영역
    if (hbar) {
        px0 = left + std::min(catLabelW, (right - left) * 0.35) + m;
        px1 = right - m;
        py0 = top + m;
        py1 = bottom - fs * 1.6;
    } else {
        px0 = left + valueLabelW + m;
        px1 = right - m;
        if (combo) {
            double w2 = 0;
            for (int32_t k = 0; k <= 50 && sc2.lo + sc2.step * k <= sc2.hi + sc2.step * 1e-6; k++)
                w2 = std::max(w2, textWidth(number(sc2.lo + sc2.step * k, sc2.decimals)) * fs);
            px1 = right - w2 - m;
        }
        py0 = top + m;
        py1 = bottom - fs * 1.6;
    }
    if (px1 - px0 < fs || py1 - py0 < fs) return wmf.finish();

    // 값 -> 좌표
    auto vpos = [&](double v, const Scale& s) {
        double t = (v - s.lo) / (s.hi - s.lo);
        return hbar ? px0 + (px1 - px0) * t : py1 - (py1 - py0) * t;
    };

    // 눈금선과 값 이름표
    for (size_t i = 0; i < nTicks; i++) {
        double p = vpos(ticks[i], sc);
        std::string lab = number(ticks[i], sc.decimals);
        if (hbar) {
            wmf.polyline({p, py0, p, py1}, gridColor, 0);
            wmf.text(p, py1 + fs * 0.9, lab, fs, textColor, 1, false);
        } else {
            wmf.polyline({px0, p, px1, p}, gridColor, 0);
            wmf.text(px0 - fs * 0.4, p, lab, fs, textColor, 2, false);
        }
    }
    if (combo) {
        for (int32_t k = 0; k <= 50 && sc2.lo + sc2.step * k <= sc2.hi + sc2.step * 1e-6; k++)
            wmf.text(px1 + fs * 0.4, vpos(sc2.lo + sc2.step * k, sc2), number(sc2.lo + sc2.step * k, sc2.decimals), fs,
                     textColor, 0, false);
    }

    // 항목 축과 이름표 (겹치지 않게 건너뛴다)
    double band = (hbar ? (py1 - py0) : (px1 - px0)) / static_cast<double>(nCats);
    double zero = vpos(std::max(sc.lo, std::min(sc.hi, 0.0)), sc);
    if (hbar) wmf.polyline({zero, py0, zero, py1}, axisColor, 0);
    else wmf.polyline({px0, zero, px1, zero}, axisColor, 0);
    // 이름표는 앞 이름표와 겹치지 않을 때만 쓴다 (항목이 많으면 건너뛴다).
    double lastEnd = -1e18;
    for (size_t c = 0; c < nCats; c++) {
        if (d.categories[c].empty()) continue;
        double mid = hbar ? py1 - band * (static_cast<double>(c) + 0.5) : px0 + band * (static_cast<double>(c) + 0.5);
        if (hbar) {
            // 아래에서 위로 쌓이므로 위쪽 끝을 비교한다.
            if (lastEnd > -1e17 && mid + fs * 0.6 > lastEnd - fs * 0.1) continue;
            wmf.text(px0 - fs * 0.4, mid, d.categories[c], fs, textColor, 2, false);
            lastEnd = mid - fs * 0.6;
        } else {
            double half = textWidth(d.categories[c]) * fs / 2;
            if (mid - half < lastEnd + fs * 0.3) continue;
            wmf.text(mid, py1 + fs * 0.9, d.categories[c], fs, textColor, 1, false);
            lastEnd = mid + half;
        }
    }

    // 계열
    size_t barSeries = (line || area) ? 0 : (combo ? 1 : d.values.size());
    double gap = band * 0.2;
    double barW = barSeries > 0 ? (band - 2 * gap) / static_cast<double>(barSeries) : 0;
    for (size_t s = 0; s < d.values.size(); s++) {
        const std::vector<double>& v = d.values[s];
        bool asBar = s < barSeries;
        const Scale& ss = combo && s > 0 ? sc2 : sc;
        double base = vpos(std::max(ss.lo, std::min(ss.hi, 0.0)), ss);
        if (asBar) {
            for (size_t c = 0; c < nCats && c < v.size(); c++) {
                if (std::isnan(v[c])) continue;
                // 가로 막대: 첫 항목이 맨 아래, 항목 안에서도 첫 계열이 아래 (한컴 차트와 같은 순서).
                double a0 = hbar ? py1 - band * static_cast<double>(c) - gap - barW * static_cast<double>(s + 1)
                                 : px0 + band * static_cast<double>(c) + gap + barW * static_cast<double>(s);
                double p = vpos(std::max(ss.lo, std::min(ss.hi, v[c])), ss);
                if (hbar) wmf.rect(std::min(base, p), a0, std::max(base, p), a0 + barW, seriesColor(s), -1);
                else wmf.rect(a0, std::min(base, p), a0 + barW, std::max(base, p), seriesColor(s), -1);
            }
            continue;
        }
        // 꺾은선 / 영역: 값이 없는 곳에서 끊는다.
        std::vector<double> pts;
        auto flush = [&]() {
            if (pts.size() >= 4) {
                if (area) {
                    std::vector<double> poly = pts;
                    poly.push_back(pts[pts.size() - 2]);
                    poly.push_back(base);
                    poly.push_back(pts[0]);
                    poly.push_back(base);
                    wmf.polygon(poly, seriesColor(s), -1);
                } else {
                    wmf.polyline(pts, seriesColor(s), fs * 0.15);
                }
            }
            pts.clear();
        };
        for (size_t c = 0; c < nCats && c < v.size(); c++) {
            if (std::isnan(v[c])) {
                flush();
                continue;
            }
            double mid = hbar ? py1 - band * (static_cast<double>(c) + 0.5) : px0 + band * (static_cast<double>(c) + 0.5);
            double p = vpos(std::max(ss.lo, std::min(ss.hi, v[c])), ss);
            pts.push_back(hbar ? p : mid);
            pts.push_back(hbar ? mid : p);
        }
        flush();
    }
    return wmf.finish();
}

} // namespace metafile
} // namespace hwpimg
