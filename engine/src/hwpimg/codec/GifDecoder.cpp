// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/codec/GifDecoder.h"

#include "hwpimg/HwpException.h"

namespace hwpimg {
namespace codec {

namespace {

// [한글] GIF 읽기 (첫 그림만). o 위치 바이트 (범위 밖이면 CorruptFile).
int32_t at(const std::vector<uint8_t>& d, int64_t o) {
    if (o < 0 || o >= static_cast<int64_t>(d.size())) throw HwpException(ErrorCode::CorruptFile, "GIF is truncated");
    return d[static_cast<size_t>(o)] & 0xFF;
}

// [한글] count 개 RGB 색표를 ARGB 로 읽는다.
std::vector<int32_t> readTable(const std::vector<uint8_t>& d, int64_t o, int32_t count) {
    std::vector<int32_t> t;
    for (int32_t i = 0; i < count; i++) {
        t.push_back(raster::Bitmap::argb(255, at(d, o + 3LL * i), at(d, o + 3LL * i + 1), at(d, o + 3LL * i + 2)));
    }
    return t;
}

// LZW decoding of the concatenated sub-blocks (GIF89a appendix F).
// [한글] GIF LZW 해제 (낮은 비트부터, 최소 코드 크기+1 에서 12비트까지). 색 번호 배열을 expected 개까지 만든다.
// CLEAR 코드면 사전을 다시 시작하고, END 코드면 멈춘다.
std::vector<int32_t> lzw(const std::vector<uint8_t>& data, int32_t minCodeSize, int64_t expected) {
    std::vector<int32_t> out;
    out.reserve(static_cast<size_t>(expected));
    if (minCodeSize < 2 || minCodeSize > 11) return out;
    int32_t clear = 1 << minCodeSize;
    int32_t eoi = clear + 1;
    std::vector<int32_t> prefix(4096, 0), suffix(4096, 0), length(4096, 0);
    for (int32_t i = 0; i < clear; i++) {
        suffix[static_cast<size_t>(i)] = i;
        length[static_cast<size_t>(i)] = 1;
    }
    int32_t codeSize = minCodeSize + 1;
    int32_t next = clear + 2;
    int32_t prev = -1;
    int64_t bitPos = 0;
    int64_t totalBits = static_cast<int64_t>(data.size()) * 8;
    std::vector<int32_t> stack(4096);
    while (bitPos + codeSize <= totalBits && static_cast<int64_t>(out.size()) < expected) {
        int32_t code = 0;
        for (int32_t i = 0; i < codeSize; i++) {
            int64_t b = bitPos + i;
            code |= ((data[static_cast<size_t>(b >> 3)] >> (b & 7)) & 1) << i;
        }
        bitPos += codeSize;
        if (code == clear) {
            codeSize = minCodeSize + 1;
            next = clear + 2;
            prev = -1;
            continue;
        }
        if (code == eoi) break;
        int32_t cur = code;
        int32_t firstChar;
        int32_t sp = 0;
        if (prev < 0) {
            if (code >= clear) break;
            out.push_back(code);
            prev = code;
            continue;
        }
        if (code >= next) {          // KwKwK case
            if (code != next) break;
            cur = prev;
        }
        while (cur >= clear && sp < 4095) {
            stack[static_cast<size_t>(sp++)] = suffix[static_cast<size_t>(cur)];
            cur = prefix[static_cast<size_t>(cur)];
        }
        stack[static_cast<size_t>(sp++)] = cur;
        firstChar = cur;
        while (sp > 0) out.push_back(stack[static_cast<size_t>(--sp)]);
        if (code >= next) out.push_back(firstChar);
        if (next < 4096) {
            prefix[static_cast<size_t>(next)] = prev;
            suffix[static_cast<size_t>(next)] = firstChar;
            next++;
            if (next == (1 << codeSize) && codeSize < 12) codeSize++;
        }
        prev = code;
    }
    return out;
}

} // namespace

// [한글] 'GIF87a' / 'GIF89a' 로 판별.
bool GifDecoder::isGif(const std::vector<uint8_t>& d) {
    return d.size() >= 6 && d[0] == 'G' && d[1] == 'I' && d[2] == 'F' && d[3] == '8' && (d[4] == '7' || d[4] == '9') &&
           d[5] == 'a';
}

// [한글] 전체 색표, 그래픽 제어 확장(투명색), 첫 그림 설명자와 그 지역 색표를 읽어 비트맵을 만든다.
// 비월(interlace) 그림은 행 순서를 되돌린다. 투명색은 알파 0 으로 둔다.
std::unique_ptr<raster::Bitmap> GifDecoder::decode(const std::vector<uint8_t>& d) {
    if (!isGif(d)) throw HwpException(ErrorCode::UnsupportedFormat, "Not a GIF image");
    int32_t screenW = at(d, 6) | (at(d, 7) << 8);
    int32_t screenH = at(d, 8) | (at(d, 9) << 8);
    int32_t flags = at(d, 10);
    int64_t p = 13;
    std::vector<int32_t> global;
    if ((flags & 0x80) != 0) {
        int32_t n = 2 << (flags & 7);
        global = readTable(d, p, n);
        p += 3LL * n;
    }
    int32_t transparent = -1;
    while (p < static_cast<int64_t>(d.size())) {
        int32_t block = at(d, p++);
        if (block == 0x21) {  // extension
            int32_t label = at(d, p++);
            if (label == 0xF9 && at(d, p) >= 4) {
                if ((at(d, p + 1) & 1) != 0) transparent = at(d, p + 4);
            }
            while (true) {
                int32_t len = at(d, p++);
                if (len == 0) break;
                p += len;
            }
        } else if (block == 0x2C) {  // image descriptor
            int32_t left = at(d, p) | (at(d, p + 1) << 8);
            int32_t top = at(d, p + 2) | (at(d, p + 3) << 8);
            int32_t w = at(d, p + 4) | (at(d, p + 5) << 8);
            int32_t h = at(d, p + 6) | (at(d, p + 7) << 8);
            int32_t f = at(d, p + 8);
            p += 9;
            std::vector<int32_t> table = global;
            if ((f & 0x80) != 0) {
                int32_t n = 2 << (f & 7);
                table = readTable(d, p, n);
                p += 3LL * n;
            }
            if (screenW <= 0 || screenH <= 0) {
                screenW = left + w;
                screenH = top + h;
            }
            if (static_cast<int64_t>(screenW) * screenH > raster::Bitmap::MAX_PIXELS || w <= 0 || h <= 0) {
                throw HwpException(ErrorCode::Unsupported, "GIF image size is out of range");
            }
            int32_t minCode = at(d, p++);
            std::vector<uint8_t> packed;
            while (p < static_cast<int64_t>(d.size())) {
                int32_t len = at(d, p++);
                if (len == 0) break;
                for (int32_t i = 0; i < len && p + i < static_cast<int64_t>(d.size()); i++) packed.push_back(d[static_cast<size_t>(p + i)]);
                p += len;
            }
            std::vector<int32_t> idx = lzw(packed, minCode, static_cast<int64_t>(w) * h);
            std::unique_ptr<raster::Bitmap> out(new raster::Bitmap(screenW, screenH, 0));
            bool interlaced = (f & 0x40) != 0;
            std::vector<int32_t> rowOrder;
            if (interlaced) {
                const int32_t starts[4] = {0, 4, 2, 1};
                const int32_t steps[4] = {8, 8, 4, 2};
                for (int32_t pass = 0; pass < 4; pass++) {
                    for (int32_t y = starts[pass]; y < h; y += steps[pass]) rowOrder.push_back(y);
                }
            } else {
                for (int32_t y = 0; y < h; y++) rowOrder.push_back(y);
            }
            for (size_t i = 0; i < idx.size(); i++) {
                int32_t row = rowOrder[i / static_cast<size_t>(w)];
                int32_t x = static_cast<int32_t>(i % static_cast<size_t>(w));
                int32_t c = idx[i];
                if (c == transparent) continue;
                int32_t px = left + x, py = top + row;
                if (px < screenW && py < screenH && c < static_cast<int32_t>(table.size())) out->set(px, py, table[static_cast<size_t>(c)]);
            }
            return out;
        } else if (block == 0x3B) {
            break;
        } else {
            break;
        }
    }
    throw HwpException(ErrorCode::CorruptFile, "GIF has no image");
}

} // namespace codec
} // namespace hwpimg
