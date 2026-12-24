// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/codec/PngEncoder.h"

#include "hwpimg/codec/ByteWriter.h"
#include "hwpimg/io/Checksum.h"
#include "hwpimg/io/Deflate.h"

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

} // namespace

// [한글] 행마다 PNG 필터(없음/왼쪽/위/평균/Paeth)를 붙인 원시 데이터를 만든다 (RGB 또는 RGBA, 8비트).
// 필터는 행마다 다섯 가지를 다 해 보고 바이트 절댓값 합이 가장 작은 것을 고른다 (압축이 잘 되는 흔한 방법).
// 위 행과 똑같은 행(빈 종이)은 바로 '위' 필터로 0만 남긴다.
std::vector<uint8_t> PngEncoder::filterRows(const raster::Bitmap& bmp, bool withAlpha) {
    int32_t w = bmp.width();
    int32_t h = bmp.height();
    int32_t bpp = withAlpha ? 4 : 3;
    int32_t stride = w * bpp;
    std::vector<uint8_t> out;
    out.reserve(static_cast<size_t>(stride + 1) * h);
    std::vector<uint8_t> prev(static_cast<size_t>(stride), 0);
    std::vector<uint8_t> cur(static_cast<size_t>(stride), 0);
    std::vector<uint8_t> trial[5];
    for (auto& t : trial) t.assign(static_cast<size_t>(stride), 0);
    const std::vector<int32_t>& px = bmp.pixels();
    auto cost = [](uint8_t v) { return v < 128 ? v : 256 - v; };

    for (int32_t y = 0; y < h; y++) {
        const int32_t* row = px.data() + static_cast<size_t>(y) * w;
        for (int32_t x = 0; x < w; x++) {
            int32_t p = row[x];
            int32_t o = x * bpp;
            cur[o] = static_cast<uint8_t>(p >> 16);
            cur[o + 1] = static_cast<uint8_t>(p >> 8);
            cur[o + 2] = static_cast<uint8_t>(p);
            if (withAlpha) cur[o + 3] = static_cast<uint8_t>(p >> 24);
        }
        // Rows equal to the one above (blank paper, mostly) filter to zeros with Up.
        if (y > 0 && cur == prev) {
            out.push_back(2);
            out.insert(out.end(), static_cast<size_t>(stride), 0);
            continue;
        }
        const uint8_t* c = cur.data();
        const uint8_t* u = prev.data();
        int64_t sums[5] = {0, 0, 0, 0, 0};
        for (int32_t i = 0; i < stride; i++) {
            int32_t a = i >= bpp ? c[i - bpp] : 0;
            int32_t b = u[i];
            int32_t d = i >= bpp ? u[i - bpp] : 0;
            uint8_t v0 = c[i];
            uint8_t v1 = static_cast<uint8_t>(c[i] - a);
            uint8_t v2 = static_cast<uint8_t>(c[i] - b);
            uint8_t v3 = static_cast<uint8_t>(c[i] - ((a + b) >> 1));
            uint8_t v4 = static_cast<uint8_t>(c[i] - paeth(a, b, d));
            trial[0][i] = v0;
            trial[1][i] = v1;
            trial[2][i] = v2;
            trial[3][i] = v3;
            trial[4][i] = v4;
            sums[0] += cost(v0);
            sums[1] += cost(v1);
            sums[2] += cost(v2);
            sums[3] += cost(v3);
            sums[4] += cost(v4);
        }
        int32_t bestType = 0;
        for (int32_t t = 1; t < 5; t++) {
            if (sums[t] < sums[bestType]) bestType = t;
        }
        out.push_back(static_cast<uint8_t>(bestType));
        out.insert(out.end(), trial[bestType].begin(), trial[bestType].end());
        prev.swap(cur);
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
