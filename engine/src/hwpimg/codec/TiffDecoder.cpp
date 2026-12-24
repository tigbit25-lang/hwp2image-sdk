// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/codec/TiffDecoder.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/io/Inflate.h"

#include <algorithm>
#include <map>

namespace hwpimg {
namespace codec {

namespace {

// [한글] TIFF 읽기 (문서에 들어 있는 그림). 바이트 순서(II 리틀/MM 빅)에 맞춰 정수를 읽는 도우미.
class Reader {
public:
    Reader(const std::vector<uint8_t>& d, bool little) : d_(d), little_(little) {}

    int32_t u8(int64_t o) const {
        if (o < 0 || o >= static_cast<int64_t>(d_.size())) throw HwpException(ErrorCode::CorruptFile, "TIFF is truncated");
        return d_[static_cast<size_t>(o)] & 0xFF;
    }
    int32_t u16(int64_t o) const {
        return little_ ? (u8(o) | (u8(o + 1) << 8)) : ((u8(o) << 8) | u8(o + 1));
    }
    int64_t u32(int64_t o) const {
        int64_t a = u16(o), b = u16(o + 2);
        return little_ ? (a | (b << 16)) : ((a << 16) | b);
    }

private:
    const std::vector<uint8_t>& d_;
    bool little_;
};

// Values of one IFD entry as integers (types BYTE, SHORT, LONG).
// [한글] IFD 항목의 값 배열 (SHORT/LONG; 4바이트에 들어가면 항목 안, 아니면 가리키는 위치에서).
std::vector<int64_t> values(const Reader& r, int64_t entry) {
    int32_t type = r.u16(entry + 2);
    int64_t count = r.u32(entry + 4);
    int32_t size = (type == 1 || type == 2 || type == 6 || type == 7) ? 1 : (type == 3 || type == 8) ? 2 : (type == 4 || type == 9) ? 4 : 0;
    std::vector<int64_t> out;
    if (size == 0 || count <= 0 || count > 1 << 24) return out;
    int64_t at = count * size <= 4 ? entry + 8 : r.u32(entry + 8);
    for (int64_t i = 0; i < count; i++) {
        int64_t o = at + i * size;
        out.push_back(size == 1 ? r.u8(o) : size == 2 ? r.u16(o) : r.u32(o));
    }
    return out;
}

// [한글] TIFF LZW 해제 (높은 비트부터, 9~12비트, '일찍 늘리기'). expected 바이트까지만 만든다.
std::vector<uint8_t> unLzw(const std::vector<uint8_t>& in, int64_t expected) {
    std::vector<uint8_t> out;
    out.reserve(static_cast<size_t>(expected));
    std::vector<std::vector<uint8_t>> table;
    auto reset = [&]() {
        table.clear();
        for (int32_t i = 0; i < 256; i++) table.push_back(std::vector<uint8_t>(1, static_cast<uint8_t>(i)));
        table.push_back(std::vector<uint8_t>());  // 256 clear
        table.push_back(std::vector<uint8_t>());  // 257 end
    };
    reset();
    int64_t bitPos = 0;
    int64_t total = static_cast<int64_t>(in.size()) * 8;
    int32_t width = 9;
    int32_t prev = -1;
    while (bitPos + width <= total && static_cast<int64_t>(out.size()) < expected) {
        int32_t code = 0;
        for (int32_t i = 0; i < width; i++) {
            int64_t b = bitPos + i;
            code = (code << 1) | ((in[static_cast<size_t>(b >> 3)] >> (7 - (b & 7))) & 1);
        }
        bitPos += width;
        if (code == 257) break;
        if (code == 256) {
            reset();
            width = 9;
            prev = -1;
            continue;
        }
        std::vector<uint8_t> entry;
        if (code < static_cast<int32_t>(table.size())) {
            entry = table[static_cast<size_t>(code)];
            if (prev >= 0) {
                std::vector<uint8_t> add = table[static_cast<size_t>(prev)];
                add.push_back(entry[0]);
                table.push_back(add);
            }
        } else {
            if (prev < 0) break;
            entry = table[static_cast<size_t>(prev)];
            entry.push_back(entry[0]);
            table.push_back(entry);
        }
        out.insert(out.end(), entry.begin(), entry.end());
        prev = code;
        int32_t next = static_cast<int32_t>(table.size());
        if (next + 1 >= 512 && width == 9) width = 10;
        else if (next + 1 >= 1024 && width == 10) width = 11;
        else if (next + 1 >= 2048 && width == 11) width = 12;
    }
    return out;
}

// [한글] PackBits 해제. expected 바이트까지만 만든다.
std::vector<uint8_t> unPackBits(const std::vector<uint8_t>& in, int64_t expected) {
    std::vector<uint8_t> out;
    size_t p = 0;
    while (p < in.size() && static_cast<int64_t>(out.size()) < expected) {
        int32_t n = in[p++] & 0xFF;
        if (n < 128) {
            for (int32_t i = 0; i <= n && p < in.size(); i++) out.push_back(in[p++]);
        } else if (n > 128) {
            if (p >= in.size()) break;
            uint8_t v = in[p++];
            for (int32_t i = 0; i < 257 - n; i++) out.push_back(v);
        }
    }
    return out;
}

// [한글] 행에서 index 번째 표본 (1/2/4/8/16비트). 0..255 로 맞춰 돌려준다.
int32_t sample(const std::vector<uint8_t>& buf, int64_t rowStart, int64_t index, int32_t bits) {
    if (bits == 8) {
        int64_t o = rowStart + index;
        return o < static_cast<int64_t>(buf.size()) ? buf[static_cast<size_t>(o)] & 0xFF : 0;
    }
    if (bits == 16) {
        int64_t o = rowStart + 2 * index;  // byte order already normalised to big-endian high byte first
        return o < static_cast<int64_t>(buf.size()) ? buf[static_cast<size_t>(o)] & 0xFF : 0;
    }
    int64_t bit = index * bits;
    int64_t o = rowStart + bit / 8;
    if (o >= static_cast<int64_t>(buf.size())) return 0;
    int32_t byte = buf[static_cast<size_t>(o)] & 0xFF;
    int32_t v = (byte >> (8 - bits - static_cast<int32_t>(bit % 8))) & ((1 << bits) - 1);
    return v * 255 / ((1 << bits) - 1);
}

} // namespace

// [한글] 'II*' 또는 'MM*' 머리로 판별.
bool TiffDecoder::isTiff(const std::vector<uint8_t>& d) {
    return d.size() >= 8 && ((d[0] == 'I' && d[1] == 'I' && d[2] == 42 && d[3] == 0) ||
                             (d[0] == 'M' && d[1] == 'M' && d[2] == 0 && d[3] == 42));
}

// [한글] 첫 쪽(IFD)만 ARGB 비트맵으로 푼다. 스트립·타일, 압축 1(없음)/5(LZW)/32773(PackBits)/8·32946(Deflate),
// 회색·RGB·팔레트·CMYK, 평면 배치 1·2 를 지원한다.
// 오류: 크기가 0이거나 상한을 넘으면 CorruptFile, 지원하지 않는 압축·비트 수는 Unsupported.
std::unique_ptr<raster::Bitmap> TiffDecoder::decode(const std::vector<uint8_t>& d) {
    if (!isTiff(d)) throw HwpException(ErrorCode::UnsupportedFormat, "Not a TIFF image");
    bool little = d[0] == 'I';
    Reader r(d, little);
    int64_t ifd = r.u32(4);
    int32_t n = r.u16(ifd);
    std::map<int32_t, std::vector<int64_t>> tags;
    for (int32_t i = 0; i < n; i++) {
        int64_t e = ifd + 2 + 12LL * i;
        tags[r.u16(e)] = values(r, e);
    }
    auto tag = [&](int32_t id, int64_t def) { auto it = tags.find(id); return it == tags.end() || it->second.empty() ? def : it->second[0]; };
    int64_t width = tag(256, 0), height = tag(257, 0);
    int32_t bits = static_cast<int32_t>(tag(258, 1));
    int32_t compression = static_cast<int32_t>(tag(259, 1));
    int32_t photometric = static_cast<int32_t>(tag(262, 1));
    int32_t spp = static_cast<int32_t>(tag(277, 1));
    int64_t rowsPerStrip = tag(278, height);
    int32_t planar = static_cast<int32_t>(tag(284, 1));
    int32_t predictor = static_cast<int32_t>(tag(317, 1));
    int32_t extra = static_cast<int32_t>(tag(338, 0));
    if (width <= 0 || height <= 0 || width * height > raster::Bitmap::MAX_PIXELS) {
        throw HwpException(ErrorCode::Unsupported, "TIFF image size is out of range");
    }
    if (compression != 1 && compression != 5 && compression != 32773 && compression != 8 && compression != 32946) {
        throw HwpException(ErrorCode::Unsupported, "TIFF compression is not supported");
    }
    if (bits != 1 && bits != 2 && bits != 4 && bits != 8 && bits != 16) {
        throw HwpException(ErrorCode::Unsupported, "TIFF bit depth is not supported");
    }

    bool tiled = tags.count(322) != 0;
    int64_t tileW = tiled ? tag(322, width) : width;
    int64_t tileH = tiled ? tag(323, height) : rowsPerStrip;
    if (tileW <= 0 || tileH <= 0) throw HwpException(ErrorCode::CorruptFile, "TIFF tile size is invalid");
    std::vector<int64_t> offsets = tiled ? tags[324] : tags[273];
    std::vector<int64_t> counts = tiled ? tags[325] : tags[279];
    int32_t planes = planar == 2 ? spp : 1;
    int32_t chunkSpp = planar == 2 ? 1 : spp;
    int64_t tilesAcross = (width + tileW - 1) / tileW;
    int64_t tilesDown = (height + tileH - 1) / tileH;
    int64_t rowBytes = (tileW * chunkSpp * bits + 7) / 8;

    // Full image buffer per plane, rows of width * chunkSpp samples.
    int64_t imgRowBytes = (width * chunkSpp * bits + 7) / 8;
    std::vector<std::vector<uint8_t>> planesData(static_cast<size_t>(planes),
                                                 std::vector<uint8_t>(static_cast<size_t>(imgRowBytes * height), 0));
    for (int32_t pl = 0; pl < planes; pl++) {
        for (int64_t ty = 0; ty < tilesDown; ty++) {
            for (int64_t tx = 0; tx < tilesAcross; tx++) {
                size_t idx = static_cast<size_t>(pl * tilesAcross * tilesDown + ty * tilesAcross + tx);
                if (idx >= offsets.size()) continue;
                int64_t off = offsets[idx];
                int64_t cnt = idx < counts.size() ? counts[idx] : static_cast<int64_t>(d.size()) - off;
                if (off < 0 || off >= static_cast<int64_t>(d.size())) continue;
                if (off + cnt > static_cast<int64_t>(d.size())) cnt = static_cast<int64_t>(d.size()) - off;
                std::vector<uint8_t> raw(d.begin() + off, d.begin() + off + cnt);
                int64_t rows = tiled ? tileH : std::min(tileH, height - ty * tileH);
                int64_t expected = rowBytes * rows;
                std::vector<uint8_t> chunk;
                if (compression == 1) chunk = raw;
                else if (compression == 5) chunk = unLzw(raw, expected);
                else if (compression == 32773) chunk = unPackBits(raw, expected);
                else chunk = io::Inflate::inflateZlib(raw);
                chunk.resize(static_cast<size_t>(expected), 0);
                if (bits == 16 && little) {
                    for (size_t i = 0; i + 1 < chunk.size(); i += 2) std::swap(chunk[i], chunk[i + 1]);
                }
                if (predictor == 2 && bits == 8) {
                    for (int64_t y = 0; y < rows; y++) {
                        for (int64_t x = chunkSpp; x < tileW * chunkSpp; x++) {
                            size_t o = static_cast<size_t>(y * rowBytes + x);
                            chunk[o] = static_cast<uint8_t>((chunk[o] + chunk[o - static_cast<size_t>(chunkSpp)]) & 0xFF);
                        }
                    }
                }
                // Copy into the image buffer (byte-aligned rows; bit depths < 8 only occur untiled).
                for (int64_t y = 0; y < rows; y++) {
                    int64_t iy = ty * tileH + y;
                    if (iy >= height) break;
                    int64_t xBytes = (tx * tileW * chunkSpp * bits) / 8;
                    int64_t copy = std::min(rowBytes, imgRowBytes - xBytes);
                    for (int64_t b = 0; b < copy; b++) {
                        planesData[static_cast<size_t>(pl)][static_cast<size_t>(iy * imgRowBytes + xBytes + b)] =
                            chunk[static_cast<size_t>(y * rowBytes + b)];
                    }
                }
            }
        }
    }

    std::vector<int32_t> palette;
    if (photometric == 3) {
        const std::vector<int64_t>& cm = tags[320];
        int64_t entries = static_cast<int64_t>(cm.size()) / 3;
        for (int64_t i = 0; i < entries; i++) {
            palette.push_back(raster::Bitmap::argb(255, static_cast<int32_t>(cm[static_cast<size_t>(i)] >> 8),
                                                   static_cast<int32_t>(cm[static_cast<size_t>(entries + i)] >> 8),
                                                   static_cast<int32_t>(cm[static_cast<size_t>(2 * entries + i)] >> 8)));
        }
    }
    std::unique_ptr<raster::Bitmap> out(new raster::Bitmap(static_cast<int32_t>(width), static_cast<int32_t>(height), 0));
    for (int64_t y = 0; y < height; y++) {
        for (int64_t x = 0; x < width; x++) {
            int32_t s[5] = {0, 0, 0, 0, 255};
            for (int32_t c = 0; c < spp && c < 5; c++) {
                if (planar == 2) s[c] = sample(planesData[static_cast<size_t>(c)], y * imgRowBytes, x, bits);
                else s[c] = sample(planesData[0], y * imgRowBytes, x * spp + c, bits);
            }
            int32_t argb;
            if (photometric == 3) {
                int64_t bit = x * bits;
                int64_t o = y * imgRowBytes + bit / 8;
                int32_t byte = planesData[0][static_cast<size_t>(o)] & 0xFF;
                int32_t i = bits == 8 ? byte : (byte >> (8 - bits - static_cast<int32_t>(bit % 8))) & ((1 << bits) - 1);
                argb = i < static_cast<int32_t>(palette.size()) ? palette[static_cast<size_t>(i)] : raster::Bitmap::argb(255, 0, 0, 0);
            } else if (photometric == 0 || photometric == 1) {
                int32_t g = photometric == 0 ? 255 - s[0] : s[0];
                int32_t a = spp >= 2 ? s[1] : 255;
                argb = raster::Bitmap::argb(a, g, g, g);
            } else if (photometric == 5 && spp >= 4) {
                int32_t k = s[3];
                argb = raster::Bitmap::argb(255, (255 - s[0]) * (255 - k) / 255, (255 - s[1]) * (255 - k) / 255,
                                            (255 - s[2]) * (255 - k) / 255);
            } else {
                int32_t a = spp >= 4 ? s[3] : 255;
                int32_t rr = s[0], gg = s[1], bb = s[2];
                if (spp >= 4 && extra == 1 && a > 0 && a < 255) {  // associated (premultiplied) alpha
                    rr = std::min(255, rr * 255 / a);
                    gg = std::min(255, gg * 255 / a);
                    bb = std::min(255, bb * 255 / a);
                }
                argb = raster::Bitmap::argb(a, rr, gg, bb);
            }
            out->set(static_cast<int32_t>(x), static_cast<int32_t>(y), argb);
        }
    }
    return out;
}

} // namespace codec
} // namespace hwpimg
