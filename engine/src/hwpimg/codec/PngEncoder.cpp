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

const int32_t IDAT_CHUNK = 1 << 20;

void writeChunk(ByteWriter& w, const char* type, const std::vector<uint8_t>& data, int32_t offset, int32_t length) {
    w.u32be(length);
    std::vector<uint8_t> crcData;
    crcData.reserve(static_cast<size_t>(length) + 4);
    for (int32_t i = 0; i < 4; i++) crcData.push_back(static_cast<uint8_t>(type[i]));
    crcData.insert(crcData.end(), data.begin() + offset, data.begin() + offset + length);
    w.bytes(crcData);
    w.u32be(io::Checksum::crc32(crcData, 0, static_cast<int32_t>(crcData.size()), 0));
}

int32_t paeth(int32_t a, int32_t b, int32_t c) {
    int32_t p = a + b - c;
    int32_t pa = p > a ? p - a : a - p;
    int32_t pb = p > b ? p - b : b - p;
    int32_t pc = p > c ? p - c : c - p;
    if (pa <= pb && pa <= pc) return a;
    return pb <= pc ? b : c;
}

} // namespace

std::vector<uint8_t> PngEncoder::filterRows(const raster::Bitmap& bmp, bool withAlpha) {
    int32_t w = bmp.width();
    int32_t h = bmp.height();
    int32_t bpp = withAlpha ? 4 : 3;
    int32_t stride = w * bpp;
    std::vector<uint8_t> out;
    out.reserve(static_cast<size_t>(stride + 1) * h);
    std::vector<int32_t> prev(static_cast<size_t>(stride), 0);
    std::vector<int32_t> cur(static_cast<size_t>(stride), 0);
    std::vector<int32_t> best(static_cast<size_t>(stride), 0);
    std::vector<int32_t> trial(static_cast<size_t>(stride), 0);
    const std::vector<int32_t>& px = bmp.pixels();

    for (int32_t y = 0; y < h; y++) {
        for (int32_t x = 0; x < w; x++) {
            int32_t p = px[static_cast<size_t>(y) * w + x];
            int32_t o = x * bpp;
            cur[o] = (p >> 16) & 0xFF;
            cur[o + 1] = (p >> 8) & 0xFF;
            cur[o + 2] = p & 0xFF;
            if (withAlpha) cur[o + 3] = (p >> 24) & 0xFF;
        }
        int32_t bestType = 0;
        int64_t bestSum = -1;
        for (int32_t type = 0; type < 5; type++) {
            int64_t sum = 0;
            for (int32_t i = 0; i < stride; i++) {
                int32_t a = i >= bpp ? cur[i - bpp] : 0;
                int32_t b = prev[i];
                int32_t c = i >= bpp ? prev[i - bpp] : 0;
                int32_t v;
                switch (type) {
                case 0: v = cur[i]; break;
                case 1: v = cur[i] - a; break;
                case 2: v = cur[i] - b; break;
                case 3: v = cur[i] - ((a + b) >> 1); break;
                default: v = cur[i] - paeth(a, b, c); break;
                }
                v &= 0xFF;
                trial[i] = v;
                sum += v < 128 ? v : 256 - v;
            }
            if (bestSum < 0 || sum < bestSum) {
                bestSum = sum;
                bestType = type;
                best.swap(trial);
            }
        }
        out.push_back(static_cast<uint8_t>(bestType));
        for (int32_t i = 0; i < stride; i++) out.push_back(static_cast<uint8_t>(best[i]));
        prev.swap(cur);
    }
    return out;
}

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

    std::vector<uint8_t> z = io::Deflate::deflateZlib(filterRows(bmp, alpha), 6);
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
