// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/codec/PngEncoder.h"

#include "hwpimg/codec/ByteWriter.h"
#include "hwpimg/io/Checksum.h"
#include "hwpimg/io/Deflate.h"

#include <algorithm>
#include <cstring>

namespace hwpimg {
namespace codec {

namespace {

// [한글] PNG 저장기. 압축된 그림 데이터는 1MB 씩 IDAT 청크로 나눠 쓴다.
const int32_t IDAT_CHUNK = 1 << 20;

// [한글] PNG 청크 하나: 빅엔디언 길이, 4글자 종류, 데이터, (종류+데이터)의 CRC-32.
void writeChunk(ByteWriter& w, const char* type, const std::vector<uint8_t>& data, int32_t offset, int32_t length) {
    w.u32be(length);
    std::vector<uint8_t> crcData;
    crcData.reserve(static_cast<size_t>(length) + 4);
    for (int32_t i = 0; i < 4; i++) crcData.push_back(static_cast<uint8_t>(type[i]));
    crcData.insert(crcData.end(), data.begin() + offset, data.begin() + offset + length);
    w.bytes(crcData);
    w.u32be(io::Checksum::crc32(crcData, 0, static_cast<int32_t>(crcData.size()), 0));
}

// [한글] PNG Paeth 예측기: 왼쪽 a, 위 b, 왼쪽 위 c 중 a+b-c 에 가장 가까운 값.
int32_t paeth(int32_t a, int32_t b, int32_t c) {
    int32_t p = a + b - c;
    int32_t pa = p > a ? p - a : a - p;
    int32_t pb = p > b ? p - b : b - p;
    int32_t pc = p > c ? p - c : c - p;
    if (pa <= pb && pa <= pc) return a;
    return pb <= pc ? b : c;
}

// [한글] 필터 합을 잴 때의 바이트 값: 부호 있는 수로 보았을 때의 절댓값.
int32_t cost(int32_t v) {
    v &= 0xFF;
    return v < 128 ? v : 256 - v;
}

/// Pixels handled at a time; plain background is skipped in steps of this many.
const int32_t SPAN = 16;
const int32_t SPAN_BYTES = (SPAN + 1) * 4;

// [한글] 화소 count 개를 필터에 쓸 바이트(R, G, B, 있으면 A)로 푼다.
void unpack(const int32_t* px, int32_t count, bool withAlpha, uint8_t* out) {
    if (withAlpha) {
        for (int32_t x = 0; x < count; x++) {
            out[x * 4] = static_cast<uint8_t>(px[x] >> 16);
            out[x * 4 + 1] = static_cast<uint8_t>(px[x] >> 8);
            out[x * 4 + 2] = static_cast<uint8_t>(px[x]);
            out[x * 4 + 3] = static_cast<uint8_t>(px[x] >> 24);
        }
    } else {
        for (int32_t x = 0; x < count; x++) {
            out[x * 3] = static_cast<uint8_t>(px[x] >> 16);
            out[x * 3 + 1] = static_cast<uint8_t>(px[x] >> 8);
            out[x * 3 + 2] = static_cast<uint8_t>(px[x]);
        }
    }
}

// [한글] 한 구간의 바이트와 그 왼쪽 화소, 그리고 위 행의 같은 자리. 첫 화소의 왼쪽과 첫 행의 위는 0이다.
struct SpanBytes {
    uint8_t cur[SPAN_BYTES];
    uint8_t up[SPAN_BYTES];

    void load(const int32_t* row, const int32_t* above, int32_t x, int32_t count, int32_t bpp) {
        int32_t lead = x > 0 ? 1 : 0;
        std::memset(cur, 0, sizeof(cur));
        std::memset(up, 0, sizeof(up));
        unpack(row + x - lead, count + lead, bpp == 4, cur + (1 - lead) * bpp);
        if (above != nullptr) unpack(above + x - lead, count + lead, bpp == 4, up + (1 - lead) * bpp);
    }
};

} // namespace

// [한글] 행마다 PNG 필터(없음/왼쪽/위/평균/Paeth)를 붙인 원시 데이터를 만든다 (RGB 또는 RGBA, 8비트).
// 필터는 행마다 다섯 가지의 바이트 절댓값 합을 재어 가장 작은 것을 고른다 (압축이 잘 되는 흔한 방법).
// 위 행과 똑같은 행(빈 종이)은 바로 '위' 필터로 0만 남긴다. 글자가 있는 행도 대부분은 빈 바탕이므로, 왼쪽과 위까지
// 모두 같은 색인 구간은 건너뛴다: 그런 구간은 '없음' 말고는 모든 필터의 결과가 0이다.
std::vector<uint8_t> PngEncoder::filterRows(const raster::Bitmap& bmp, bool withAlpha) {
    int32_t w = bmp.width();
    int32_t h = bmp.height();
    int32_t bpp = withAlpha ? 4 : 3;
    int32_t stride = w * bpp;
    std::vector<uint8_t> out(static_cast<size_t>(stride + 1) * static_cast<size_t>(h), 0);
    std::vector<int32_t> busy;  // first pixel of each span that is not plain background
    const std::vector<int32_t>& px = bmp.pixels();
    SpanBytes s;

    for (int32_t y = 0; y < h; y++) {
        const int32_t* row = px.data() + static_cast<size_t>(y) * w;
        const int32_t* above = y > 0 ? row - w : nullptr;
        uint8_t* dst = out.data() + static_cast<size_t>(y) * (stride + 1);
        // Rows equal to the one above (blank paper, mostly) filter to zeros with Up.
        if (above != nullptr && std::memcmp(row, above, static_cast<size_t>(w) * sizeof(int32_t)) == 0) {
            dst[0] = 2;
            continue;
        }
        int64_t sums[5] = {0, 0, 0, 0, 0};
        busy.clear();
        for (int32_t x = 0; x < w; x += SPAN) {
            int32_t n = std::min(SPAN, w - x);
            size_t bytes = static_cast<size_t>(n) * sizeof(int32_t);
            if (x > 0 && above != nullptr && std::memcmp(row + x - 1, row + x, bytes) == 0 &&
                std::memcmp(row + x - 1, above + x - 1, bytes + sizeof(int32_t)) == 0) {
                int32_t p = row[x];
                int32_t pixel = cost(p >> 16) + cost(p >> 8) + cost(p) + (withAlpha ? cost(p >> 24) : 0);
                sums[0] += static_cast<int64_t>(pixel) * n;
                continue;
            }
            busy.push_back(x);
            s.load(row, above, x, n, bpp);
            int32_t s0 = 0, s1 = 0, s2 = 0, s3 = 0, s4 = 0;
            for (int32_t i = bpp; i < (n + 1) * bpp; i++) {
                int32_t c = s.cur[i];
                int32_t a = s.cur[i - bpp];
                int32_t b = s.up[i];
                s0 += cost(c);
                s1 += cost(c - a);
                s2 += cost(c - b);
                s3 += cost(c - ((a + b) >> 1));
                s4 += cost(c - paeth(a, b, s.up[i - bpp]));
            }
            sums[0] += s0;
            sums[1] += s1;
            sums[2] += s2;
            sums[3] += s3;
            sums[4] += s4;
        }
        int32_t bestType = 0;
        for (int32_t t = 1; t < 5; t++) {
            if (sums[t] < sums[bestType]) bestType = t;
        }
        dst[0] = static_cast<uint8_t>(bestType);
        if (bestType == 0) {
            unpack(row, w, withAlpha, dst + 1);
            continue;
        }
        for (int32_t x : busy) {
            int32_t n = std::min(SPAN, w - x);
            s.load(row, above, x, n, bpp);
            uint8_t* to = dst + 1 + (x - 1) * bpp;  // s.cur[bpp] is the first byte of pixel x
            for (int32_t i = bpp; i < (n + 1) * bpp; i++) {
                int32_t a = s.cur[i - bpp];
                int32_t b = s.up[i];
                int32_t guess = bestType == 1 ? a : bestType == 2 ? b : bestType == 3 ? (a + b) >> 1
                                                                      : paeth(a, b, s.up[i - bpp]);
                to[i] = static_cast<uint8_t>(s.cur[i] - guess);
            }
        }
    }
    return out;
}

// [한글] 비트맵을 PNG 파일 바이트로 만든다: 서명, IHDR, (dpi>0 이면) pHYs 해상도, IDAT(zlib 압축), IEND.
// 알파가 모두 255 면 RGB 로, 아니면 RGBA 로 저장한다.
std::vector<uint8_t> PngEncoder::encode(const raster::Bitmap& bmp, int32_t dpi) {
    bool alpha = !bmp.isOpaque();
    ByteWriter w;
    const uint8_t sig[8] = {0x89, 'P', 'N', 'G', 0x0D, 0x0A, 0x1A, 0x0A};
    for (uint8_t b : sig) w.u8(b);

    ByteWriter ihdr;
    ihdr.u32be(bmp.width());
    ihdr.u32be(bmp.height());
    ihdr.u8(8);              // bit depth
    ihdr.u8(alpha ? 6 : 2);  // colour type: RGBA or RGB
    ihdr.u8(0);
    ihdr.u8(0);
    ihdr.u8(0);
    writeChunk(w, "IHDR", ihdr.data(), 0, ihdr.size());

    if (dpi > 0) {
        ByteWriter phys;
        int64_t ppm = (static_cast<int64_t>(dpi) * 10000 + 127) / 254; // pixels per metre
        phys.u32be(ppm);
        phys.u32be(ppm);
        phys.u8(1);
        writeChunk(w, "pHYs", phys.data(), 0, phys.size());
    }

    std::vector<uint8_t> z = io::Deflate::deflateZlib(filterRows(bmp, alpha), 4);
    for (int32_t off = 0; off < static_cast<int32_t>(z.size()); off += IDAT_CHUNK) {
        int32_t len = static_cast<int32_t>(z.size()) - off;
        if (len > IDAT_CHUNK) len = IDAT_CHUNK;
        writeChunk(w, "IDAT", z, off, len);
    }
    std::vector<uint8_t> empty;
    writeChunk(w, "IEND", empty, 0, 0);
    return w.take();
}

} // namespace codec
} // namespace hwpimg
