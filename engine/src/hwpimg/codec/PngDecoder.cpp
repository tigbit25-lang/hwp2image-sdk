// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/codec/PngDecoder.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/io/ByteReader.h"
#include "hwpimg/io/Inflate.h"

#include <cstdlib>

namespace hwpimg {
namespace codec {

using io::ByteReader;

namespace {

// [한글] PNG 읽기 (문서에 들어 있는 그림). Adam7 비월 주사 7단계의 시작 위치와 간격.
const int32_t ADAM7_X0[7] = {0, 4, 0, 2, 0, 1, 0};
const int32_t ADAM7_Y0[7] = {0, 0, 4, 0, 2, 0, 1};
const int32_t ADAM7_DX[7] = {8, 8, 4, 4, 2, 2, 1};
const int32_t ADAM7_DY[7] = {8, 8, 8, 4, 4, 2, 2};

// [한글] Paeth 예측기 (필터 풀기에 씀).
int32_t paeth(int32_t a, int32_t b, int32_t c) {
    int32_t p = a + b - c;
    int32_t pa = std::abs(p - a), pb = std::abs(p - b), pc = std::abs(p - c);
    if (pa <= pb && pa <= pc) return a;
    if (pb <= pc) return b;
    return c;
}

// [한글] IHDR 정보와 팔레트(PLTE), 투명색(tRNS).
struct Header {
    int32_t width = 0;
    int32_t height = 0;
    int32_t depth = 8;
    int32_t colorType = 0;
    int32_t interlace = 0;
    std::vector<int32_t> palette;  // ARGB
    bool hasKey = false;
    int32_t keyR = -1, keyG = -1, keyB = -1;  // tRNS colour key (sample values)
};

// [한글] 색 종류별 채널 수: 0 회색 1, 2 RGB 3, 3 팔레트 1, 4 회색+알파 2, 6 RGBA 4. 그 밖은 0.
int32_t channels(int32_t colorType) {
    switch (colorType) {
        case 0: return 1;
        case 2: return 3;
        case 3: return 1;
        case 4: return 2;
        case 6: return 4;
        default: return 0;
    }
}

// Reconstructs filtered scanlines of one (sub)image in place. Returns bytes consumed.
// [한글] raw[offset..] 의 rows 행에서 행마다 앞 1바이트 필터 종류로 필터를 푼다 (bpp: 화소당 바이트, 최소 1).
// 결과: 다음 행 데이터가 시작하는 위치. 데이터가 모자라면 CorruptFile.
int64_t unfilter(std::vector<uint8_t>& raw, int64_t offset, int32_t rowBytes, int32_t rows, int32_t bpp) {
    std::vector<uint8_t> prev(static_cast<size_t>(rowBytes), 0);
    int64_t p = offset;
    for (int32_t y = 0; y < rows; y++) {
        if (p + 1 + rowBytes > static_cast<int64_t>(raw.size())) {
            throw HwpException(ErrorCode::CorruptFile, "PNG image data is truncated");
        }
        int32_t filter = raw[static_cast<size_t>(p)] & 0xFF;
        size_t row = static_cast<size_t>(p + 1);
        for (int32_t i = 0; i < rowBytes; i++) {
            int32_t x = raw[row + i] & 0xFF;
            int32_t a = i >= bpp ? raw[row + i - bpp] & 0xFF : 0;
            int32_t b = prev[i] & 0xFF;
            int32_t c = i >= bpp ? prev[i - bpp] & 0xFF : 0;
            switch (filter) {
                case 0: break;
                case 1: x += a; break;
                case 2: x += b; break;
                case 3: x += (a + b) >> 1; break;
                case 4: x += paeth(a, b, c); break;
                default: throw HwpException(ErrorCode::CorruptFile, "PNG filter type is invalid");
            }
            raw[row + i] = static_cast<uint8_t>(x & 0xFF);
        }
        for (int32_t i = 0; i < rowBytes; i++) prev[i] = raw[row + i];
        p += 1 + rowBytes;
    }
    return p - offset;
}

// [한글] 한 행에서 index 번째 표본 값 (비트 깊이 1/2/4/8, 높은 비트부터).
int32_t sampleAt(const std::vector<uint8_t>& raw, size_t row, int32_t index, int32_t depth) {
    if (depth == 8) return raw[row + index] & 0xFF;
    if (depth == 16) return raw[row + 2 * static_cast<size_t>(index)] & 0xFF;  // high byte
    int32_t bitPos = index * depth;
    int32_t byte = raw[row + (bitPos >> 3)] & 0xFF;
    int32_t shift = 8 - depth - (bitPos & 7);
    return (byte >> shift) & ((1 << depth) - 1);
}

// [한글] 16비트 표본 (빅엔디언).
int32_t sample16(const std::vector<uint8_t>& raw, size_t row, int32_t index) {
    return ((raw[row + 2 * static_cast<size_t>(index)] & 0xFF) << 8) | (raw[row + 2 * static_cast<size_t>(index) + 1] & 0xFF);
}

// [한글] depth 비트 값을 0..255 로 늘린다 (16비트는 상위 바이트).
int32_t scaleTo8(int32_t v, int32_t depth) {
    switch (depth) {
        case 1: return v * 255;
        case 2: return v * 85;
        case 4: return v * 17;
        default: return v;
    }
}

// [한글] 행의 x 번째 화소를 ARGB 로 (색 종류·비트 깊이·팔레트·투명색 반영).
int32_t pixelAt(const Header& h, const std::vector<uint8_t>& raw, size_t row, int32_t x) {
    int32_t ch = channels(h.colorType);
    int32_t d = h.depth;
    switch (h.colorType) {
        case 0: {
            int32_t s = sampleAt(raw, row, x, d);
            int32_t full = d == 16 ? sample16(raw, row, x) : s;
            int32_t g = scaleTo8(s, d);
            int32_t a = (h.hasKey && full == h.keyR) ? 0 : 255;
            return raster::Bitmap::argb(a, g, g, g);
        }
        case 2: {
            int32_t r = sampleAt(raw, row, x * ch, d);
            int32_t g = sampleAt(raw, row, x * ch + 1, d);
            int32_t b = sampleAt(raw, row, x * ch + 2, d);
            int32_t a = 255;
            if (h.hasKey) {
                int32_t fr = d == 16 ? sample16(raw, row, x * ch) : r;
                int32_t fg = d == 16 ? sample16(raw, row, x * ch + 1) : g;
                int32_t fb = d == 16 ? sample16(raw, row, x * ch + 2) : b;
                if (fr == h.keyR && fg == h.keyG && fb == h.keyB) a = 0;
            }
            return raster::Bitmap::argb(a, r, g, b);
        }
        case 3: {
            int32_t i = sampleAt(raw, row, x, d);
            if (i < static_cast<int32_t>(h.palette.size())) return h.palette[static_cast<size_t>(i)];
            return raster::Bitmap::argb(255, 0, 0, 0);
        }
        case 4: {
            int32_t g = sampleAt(raw, row, x * 2, d);
            int32_t a = sampleAt(raw, row, x * 2 + 1, d);
            return raster::Bitmap::argb(a, g, g, g);
        }
        default: {
            return raster::Bitmap::argb(sampleAt(raw, row, x * 4 + 3, d), sampleAt(raw, row, x * 4, d),
                                        sampleAt(raw, row, x * 4 + 1, d), sampleAt(raw, row, x * 4 + 2, d));
        }
    }
}

} // namespace

// [한글] PNG 서명 8바이트로 판별.
bool PngDecoder::isPng(const std::vector<uint8_t>& d) {
    return d.size() >= 8 && (d[0] & 0xFF) == 0x89 && d[1] == 'P' && d[2] == 'N' && d[3] == 'G' &&
           d[4] == 0x0D && d[5] == 0x0A && d[6] == 0x1A && d[7] == 0x0A;
}

// [한글] PNG 를 ARGB 비트맵으로 푼다. 청크를 차례로 읽어 IHDR/PLTE/tRNS/IDAT 를 모으고,
// IDAT 를 이어 zlib 해제한 뒤 필터를 풀어 화소를 만든다. 비월 주사(Adam7)는 7단계를 각각 풀어 제자리에 놓는다.
// 오류: 서명·IHDR 이 틀리거나 크기가 상한(Bitmap::MAX_PIXELS)을 넘으면 CorruptFile/Unsupported.
std::unique_ptr<raster::Bitmap> PngDecoder::decode(const std::vector<uint8_t>& data) {
    if (!isPng(data)) throw HwpException(ErrorCode::UnsupportedFormat, "Not a PNG image");
    Header h;
    std::vector<uint8_t> idat;
    std::vector<int32_t> alphas;
    int64_t p = 8;
    bool seenHeader = false;
    while (p + 8 <= static_cast<int64_t>(data.size())) {
        int64_t len = ByteReader::u32beAt(data, p);
        int64_t type = ByteReader::u32beAt(data, p + 4);
        int64_t body = p + 8;
        if (len < 0 || body + len > static_cast<int64_t>(data.size())) break;  // truncated: use what we have
        if (type == 0x49484452LL) {  // IHDR
            if (len < 13) throw HwpException(ErrorCode::CorruptFile, "PNG header is too short");
            int64_t w = ByteReader::u32beAt(data, body);
            int64_t ht = ByteReader::u32beAt(data, body + 4);
            if (w <= 0 || ht <= 0 || w * ht > raster::Bitmap::MAX_PIXELS) {
                throw HwpException(ErrorCode::Unsupported, "PNG image size is out of range");
            }
            h.width = static_cast<int32_t>(w);
            h.height = static_cast<int32_t>(ht);
            h.depth = ByteReader::u8At(data, body + 8);
            h.colorType = ByteReader::u8At(data, body + 9);
            h.interlace = ByteReader::u8At(data, body + 12);
            if (channels(h.colorType) == 0) throw HwpException(ErrorCode::CorruptFile, "PNG colour type is invalid");
            if (h.depth != 1 && h.depth != 2 && h.depth != 4 && h.depth != 8 && h.depth != 16) {
                throw HwpException(ErrorCode::CorruptFile, "PNG bit depth is invalid");
            }
            seenHeader = true;
        } else if (type == 0x504C5445LL) {  // PLTE
            for (int64_t i = 0; i + 2 < len; i += 3) {
                h.palette.push_back(raster::Bitmap::argb(255, ByteReader::u8At(data, body + i),
                                                         ByteReader::u8At(data, body + i + 1),
                                                         ByteReader::u8At(data, body + i + 2)));
            }
        } else if (type == 0x74524E53LL) {  // tRNS
            if (h.colorType == 3) {
                for (int64_t i = 0; i < len; i++) alphas.push_back(ByteReader::u8At(data, body + i));
            } else if (h.colorType == 0 && len >= 2) {
                h.hasKey = true;
                h.keyR = ByteReader::u16beAt(data, body);
            } else if (h.colorType == 2 && len >= 6) {
                h.hasKey = true;
                h.keyR = ByteReader::u16beAt(data, body);
                h.keyG = ByteReader::u16beAt(data, body + 2);
                h.keyB = ByteReader::u16beAt(data, body + 4);
            }
        } else if (type == 0x49444154LL) {  // IDAT
            idat.insert(idat.end(), data.begin() + body, data.begin() + body + len);
        } else if (type == 0x49454E44LL) {  // IEND
            break;
        }
        p = body + len + 4;
    }
    if (!seenHeader) throw HwpException(ErrorCode::CorruptFile, "PNG has no header");
    for (size_t i = 0; i < alphas.size() && i < h.palette.size(); i++) {
        int32_t c = h.palette[i];
        h.palette[i] = raster::Bitmap::argb(alphas[i], (c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF);
    }

    std::vector<uint8_t> raw = io::Inflate::inflateZlib(idat);
    int32_t bitsPerPixel = channels(h.colorType) * h.depth;
    int32_t bpp = (bitsPerPixel + 7) / 8;
    std::unique_ptr<raster::Bitmap> out(new raster::Bitmap(h.width, h.height, 0));

    if (h.interlace == 0) {
        int32_t rowBytes = static_cast<int32_t>((static_cast<int64_t>(h.width) * bitsPerPixel + 7) / 8);
        unfilter(raw, 0, rowBytes, h.height, bpp);
        for (int32_t y = 0; y < h.height; y++) {
            size_t row = static_cast<size_t>(y) * (rowBytes + 1) + 1;
            for (int32_t x = 0; x < h.width; x++) out->set(x, y, pixelAt(h, raw, row, x));
        }
        return out;
    }
    int64_t offset = 0;
    for (int32_t pass = 0; pass < 7; pass++) {
        int32_t pw = (h.width - ADAM7_X0[pass] + ADAM7_DX[pass] - 1) / ADAM7_DX[pass];
        int32_t ph = (h.height - ADAM7_Y0[pass] + ADAM7_DY[pass] - 1) / ADAM7_DY[pass];
        if (pw <= 0 || ph <= 0) continue;
        int32_t rowBytes = static_cast<int32_t>((static_cast<int64_t>(pw) * bitsPerPixel + 7) / 8);
        unfilter(raw, offset, rowBytes, ph, bpp);
        for (int32_t y = 0; y < ph; y++) {
            size_t row = static_cast<size_t>(offset) + static_cast<size_t>(y) * (rowBytes + 1) + 1;
            for (int32_t x = 0; x < pw; x++) {
                out->set(ADAM7_X0[pass] + x * ADAM7_DX[pass], ADAM7_Y0[pass] + y * ADAM7_DY[pass],
                         pixelAt(h, raw, row, x));
            }
        }
        offset += static_cast<int64_t>(ph) * (rowBytes + 1);
    }
    return out;
}

} // namespace codec
} // namespace hwpimg
