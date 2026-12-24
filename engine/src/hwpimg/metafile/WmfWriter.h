// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

// Java mapping: hwpimg.metafile.WmfWriter
//
// [한글] 간단한 WMF 작성기 (차트, OLE 꾸러미 이름표를 그림으로 만들 때 쓴다).
//
// A small WMF writer: rectangles, polygons, lines and text in a placeable metafile.
#pragma once

#include <algorithm>
#include <cmath>
#include <cstdint>
#include <cstring>
#include <string>
#include <vector>

namespace hwpimg {
namespace metafile {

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

} // namespace metafile
} // namespace hwpimg
