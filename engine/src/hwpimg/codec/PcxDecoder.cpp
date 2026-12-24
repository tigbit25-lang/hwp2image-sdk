// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/codec/PcxDecoder.h"

#include "hwpimg/HwpException.h"

namespace hwpimg {
namespace codec {

namespace {
// [한글] PCX 읽기 (옛 한글 문서의 그림). 바이트/2바이트 읽기 도우미.
int32_t at(const std::vector<uint8_t>& d, int64_t o) {
    return o >= 0 && o < static_cast<int64_t>(d.size()) ? d[static_cast<size_t>(o)] & 0xFF : 0;
}
int32_t u16(const std::vector<uint8_t>& d, int64_t o) {
    return at(d, o) | (at(d, o + 1) << 8);
}
}

// [한글] 첫 바이트 0x0A, 인코딩 1(RLE) 로 판별.
bool PcxDecoder::isPcx(const std::vector<uint8_t>& d) {
    return d.size() > 128 && (d[0] & 0xFF) == 0x0A && (d[1] & 0xFF) <= 5 && (d[2] & 0xFF) == 1;
}

// [한글] RLE 를 풀고 (상위 2비트가 11 이면 반복 횟수), 비트 수·평면 수에 따라 화소를 만든다.
// 8비트 1평면은 파일 끝 769바이트(0x0C + 256색)의 팔레트를, 그 밖은 머리의 16색 팔레트를 쓴다.
std::unique_ptr<raster::Bitmap> PcxDecoder::decode(const std::vector<uint8_t>& d) {
    if (!isPcx(d)) throw HwpException(ErrorCode::UnsupportedFormat, "Not a PCX image");
    int32_t bits = at(d, 3);
    int32_t width = u16(d, 8) - u16(d, 4) + 1;
    int32_t height = u16(d, 10) - u16(d, 6) + 1;
    int32_t planes = at(d, 65);
    int32_t bytesPerLine = u16(d, 66);
    if (width <= 0 || height <= 0 || static_cast<int64_t>(width) * height > raster::Bitmap::MAX_PIXELS || bytesPerLine <= 0) {
        throw HwpException(ErrorCode::Unsupported, "PCX image size is out of range");
    }
    int64_t scan = static_cast<int64_t>(bytesPerLine) * planes;
    std::vector<uint8_t> buf(static_cast<size_t>(scan * height), 0);
    int64_t p = 128;
    int64_t o = 0;
    while (o < static_cast<int64_t>(buf.size()) && p < static_cast<int64_t>(d.size())) {
        int32_t b = at(d, p++);
        int32_t run = 1;
        if ((b & 0xC0) == 0xC0) {
            run = b & 0x3F;
            b = at(d, p++);
        }
        for (int32_t i = 0; i < run && o < static_cast<int64_t>(buf.size()); i++) buf[static_cast<size_t>(o++)] = static_cast<uint8_t>(b);
    }
    std::vector<int32_t> pal(256, raster::Bitmap::argb(255, 0, 0, 0));
    if (bits == 8 && planes == 1 && d.size() >= 769 && at(d, static_cast<int64_t>(d.size()) - 769) == 12) {
        int64_t base = static_cast<int64_t>(d.size()) - 768;
        for (int32_t i = 0; i < 256; i++) pal[static_cast<size_t>(i)] = raster::Bitmap::argb(255, at(d, base + 3 * i), at(d, base + 3 * i + 1), at(d, base + 3 * i + 2));
    } else {
        for (int32_t i = 0; i < 16; i++) pal[static_cast<size_t>(i)] = raster::Bitmap::argb(255, at(d, 16 + 3 * i), at(d, 17 + 3 * i), at(d, 18 + 3 * i));
        if (bits == 1 && planes == 1) {
            pal[0] = raster::Bitmap::argb(255, 0, 0, 0);
            pal[1] = raster::Bitmap::argb(255, 255, 255, 255);
        }
    }
    std::unique_ptr<raster::Bitmap> out(new raster::Bitmap(width, height, 0));
    for (int32_t y = 0; y < height; y++) {
        size_t row = static_cast<size_t>(y * scan);
        for (int32_t x = 0; x < width; x++) {
            int32_t argb;
            if (bits == 8 && planes >= 3) {
                argb = raster::Bitmap::argb(255, buf[row + x] & 0xFF, buf[row + bytesPerLine + x] & 0xFF,
                                            buf[row + 2 * static_cast<size_t>(bytesPerLine) + x] & 0xFF);
            } else if (bits == 8) {
                argb = pal[buf[row + x] & 0xFF];
            } else if (bits == 1) {
                int32_t idx = 0;
                for (int32_t pl = 0; pl < planes; pl++) {
                    int32_t bit = (buf[row + static_cast<size_t>(pl) * bytesPerLine + x / 8] >> (7 - x % 8)) & 1;
                    idx |= bit << pl;
                }
                argb = pal[static_cast<size_t>(idx)];
            } else {
                throw HwpException(ErrorCode::Unsupported, "PCX bit depth is not supported");
            }
            out->set(x, y, argb);
        }
    }
    return out;
}

} // namespace codec
} // namespace hwpimg
