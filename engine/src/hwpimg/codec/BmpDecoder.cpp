// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/codec/BmpDecoder.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/io/ByteReader.h"

namespace hwpimg {
namespace codec {

namespace {

// [한글] BMP/DIB 읽기. 리틀엔디언 정수 읽기 도우미 (범위 밖이면 CorruptFile).
int32_t u16(const std::vector<uint8_t>& d, int64_t o) {
    if (o < 0 || o + 2 > static_cast<int64_t>(d.size())) throw HwpException(ErrorCode::CorruptFile, "BMP is truncated");
    return (d[static_cast<size_t>(o)] & 0xFF) | ((d[static_cast<size_t>(o + 1)] & 0xFF) << 8);
}

int64_t u32(const std::vector<uint8_t>& d, int64_t o) {
    return static_cast<int64_t>(u16(d, o)) | (static_cast<int64_t>(u16(d, o + 2)) << 16);
}

int32_t i32(const std::vector<uint8_t>& d, int64_t o) {
    int64_t v = u32(d, o);
    return static_cast<int32_t>(v >= 0x80000000LL ? v - 0x100000000LL : v);
}

int32_t byteAt(const std::vector<uint8_t>& d, int64_t o) {
    if (o < 0 || o >= static_cast<int64_t>(d.size())) return 0;
    return d[static_cast<size_t>(o)] & 0xFF;
}

// Extracts a channel described by a BITFIELDS mask and scales it to 0..255.
// [한글] 비트 마스크(BI_BITFIELDS)로 채널 값을 꺼내 0..255 로 맞춘다.
int32_t channel(int64_t pixel, int64_t mask) {
    if (mask == 0) return -1;
    int32_t shift = 0;
    while (((mask >> shift) & 1) == 0) shift++;
    int64_t m = mask >> shift;
    int64_t v = (pixel >> shift) & m;
    return static_cast<int32_t>(v * 255 / m);
}

// [한글] 알려진 DIB 머리 크기(12, 40, 52, 56, 64, 108, 124)인지.
bool isDibHeaderSize(int64_t s) {
    return s == 12 || s == 40 || s == 52 || s == 56 || s == 64 || s == 108 || s == 124;
}

} // namespace

// [한글] 'BM' 파일 머리, 또는 파일 머리 없는 DIB(머리 크기로 판별).
bool BmpDecoder::isBmp(const std::vector<uint8_t>& d) {
    if (d.size() >= 18 && d[0] == 'B' && d[1] == 'M') return true;
    return d.size() >= 16 && isDibHeaderSize(u32(d, 0));
}

// [한글] 1/4/8비트 팔레트, 16/24/32비트, RLE4/RLE8, 비트필드를 ARGB 로 푼다. 높이가 음수면 위에서 아래 순서.
// JPEG/PNG 를 품은 BMP(압축 4, 5)는 Unsupported. 32비트 BI_RGB 의 알파 바이트는 무시한다 (윈도우와 같게).
std::unique_ptr<raster::Bitmap> BmpDecoder::decode(const std::vector<uint8_t>& d) {
    if (!isBmp(d)) throw HwpException(ErrorCode::UnsupportedFormat, "Not a BMP image");
    int64_t dib = (d[0] == 'B' && d[1] == 'M') ? 14 : 0;
    int64_t headerSize = u32(d, dib);
    int32_t width, height, bpp, compression = 0;
    int64_t colorsUsed = 0;
    int64_t masks[4] = {0, 0, 0, 0};
    if (headerSize == 12) {
        width = u16(d, dib + 4);
        height = static_cast<int16_t>(u16(d, dib + 6));
        bpp = u16(d, dib + 10);
    } else {
        width = i32(d, dib + 4);
        height = i32(d, dib + 8);
        bpp = u16(d, dib + 14);
        compression = static_cast<int32_t>(u32(d, dib + 16));
        colorsUsed = u32(d, dib + 32);
        if (compression == 3 || compression == 6) {
            int64_t m = headerSize >= 52 ? dib + 40 : dib + headerSize;
            masks[0] = u32(d, m);
            masks[1] = u32(d, m + 4);
            masks[2] = u32(d, m + 8);
            if (headerSize >= 56 || compression == 6) masks[3] = u32(d, m + 12);
        }
    }
    bool topDown = height < 0;
    if (topDown) height = -height;
    if (width <= 0 || height <= 0 || static_cast<int64_t>(width) * height > raster::Bitmap::MAX_PIXELS) {
        throw HwpException(ErrorCode::Unsupported, "BMP image size is out of range");
    }
    if (compression == 4 || compression == 5) {
        throw HwpException(ErrorCode::Unsupported, "BMP with embedded JPEG/PNG is not supported");
    }

    // Palette.
    int64_t paletteOffset = dib + headerSize + ((compression == 3 && headerSize == 40) ? 12 : 0);
    int32_t entry = headerSize == 12 ? 3 : 4;
    std::vector<int32_t> palette;
    if (bpp <= 8) {
        int64_t count = colorsUsed > 0 && colorsUsed <= 256 ? colorsUsed : (1LL << bpp);
        for (int64_t i = 0; i < count; i++) {
            int64_t o = paletteOffset + i * entry;
            palette.push_back(raster::Bitmap::argb(255, byteAt(d, o + 2), byteAt(d, o + 1), byteAt(d, o)));
        }
    }
    int64_t pixels = dib == 14 ? u32(d, 10) : paletteOffset + static_cast<int64_t>(palette.size()) * entry;

    std::unique_ptr<raster::Bitmap> out(new raster::Bitmap(width, height, raster::Bitmap::argb(255, 0, 0, 0)));
    auto put = [&](int32_t x, int32_t row, int32_t argb) {
        if (x < 0 || x >= width || row < 0 || row >= height) return;
        out->set(x, topDown ? row : height - 1 - row, argb);
    };
    auto pal = [&](int32_t i) {
        return i < static_cast<int32_t>(palette.size()) ? palette[static_cast<size_t>(i)] : raster::Bitmap::argb(255, 0, 0, 0);
    };

    if (compression == 1 || compression == 2) {  // RLE8 / RLE4, rows bottom-up
        int64_t p = pixels;
        int32_t x = 0, row = 0;
        bool rle4 = compression == 2;
        while (p + 1 < static_cast<int64_t>(d.size()) && row < height) {
            int32_t count = byteAt(d, p), value = byteAt(d, p + 1);
            p += 2;
            if (count > 0) {
                for (int32_t i = 0; i < count; i++) {
                    int32_t idx = rle4 ? ((i & 1) == 0 ? value >> 4 : value & 15) : value;
                    put(x++, row, pal(idx));
                }
            } else if (value == 0) {
                x = 0;
                row++;
            } else if (value == 1) {
                break;
            } else if (value == 2) {
                x += byteAt(d, p);
                row += byteAt(d, p + 1);
                p += 2;
            } else {
                int32_t n = value;
                for (int32_t i = 0; i < n; i++) {
                    int32_t idx = rle4 ? ((i & 1) == 0 ? byteAt(d, p + i / 2) >> 4 : byteAt(d, p + i / 2) & 15)
                                       : byteAt(d, p + i);
                    put(x++, row, pal(idx));
                }
                int32_t bytes = rle4 ? (n + 1) / 2 : n;
                p += bytes + (bytes & 1);
            }
        }
        return out;
    }

    int64_t stride = ((static_cast<int64_t>(width) * bpp + 31) / 32) * 4;
    bool useAlpha = false;
    for (int32_t row = 0; row < height; row++) {
        int64_t r = pixels + stride * row;
        for (int32_t x = 0; x < width; x++) {
            int32_t argb;
            if (bpp <= 8) {
                int64_t bit = static_cast<int64_t>(x) * bpp;
                int32_t byte = byteAt(d, r + bit / 8);
                int32_t idx = (byte >> (8 - bpp - static_cast<int32_t>(bit % 8))) & ((1 << bpp) - 1);
                argb = pal(idx);
            } else if (bpp == 24) {
                int64_t o = r + 3LL * x;
                argb = raster::Bitmap::argb(255, byteAt(d, o + 2), byteAt(d, o + 1), byteAt(d, o));
            } else if (bpp == 16) {
                int64_t v = byteAt(d, r + 2LL * x) | (byteAt(d, r + 2LL * x + 1) << 8);
                if (compression == 3) {
                    argb = raster::Bitmap::argb(255, channel(v, masks[0]), channel(v, masks[1]), channel(v, masks[2]));
                } else {
                    argb = raster::Bitmap::argb(255, ((v >> 10) & 31) * 255 / 31, ((v >> 5) & 31) * 255 / 31, (v & 31) * 255 / 31);
                }
            } else if (bpp == 32) {
                int64_t o = r + 4LL * x;
                int64_t v = byteAt(d, o) | (byteAt(d, o + 1) << 8) | (byteAt(d, o + 2) << 16) | (static_cast<int64_t>(byteAt(d, o + 3)) << 24);
                if (compression == 3 || compression == 6) {
                    int32_t a = channel(v, masks[3]);
                    argb = raster::Bitmap::argb(a < 0 ? 255 : a, channel(v, masks[0]), channel(v, masks[1]), channel(v, masks[2]));
                    if (a > 0) useAlpha = true;
                } else {
                    // BI_RGB has no alpha channel: the fourth byte is ignored, as Windows does.
                    argb = raster::Bitmap::argb(255, byteAt(d, o + 2), byteAt(d, o + 1), byteAt(d, o));
                }
            } else {
                throw HwpException(ErrorCode::Unsupported, "BMP bit depth is not supported");
            }
            put(x, row, argb);
        }
    }
    // 32-bit BI_RGB files usually leave the alpha byte at 0: treat them as opaque.
    if (bpp == 32 && !useAlpha) {  // also BITFIELDS files whose alpha is all zero
        for (int32_t& px : out->pixels()) px = raster::Bitmap::argb(255, (px >> 16) & 0xFF, (px >> 8) & 0xFF, px & 0xFF);
    }
    return out;
}

} // namespace codec
} // namespace hwpimg
