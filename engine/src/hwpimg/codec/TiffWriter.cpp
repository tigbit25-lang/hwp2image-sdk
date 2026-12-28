// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/codec/TiffWriter.h"

#include "hwpimg/HwpException.h"

namespace hwpimg {
namespace codec {

namespace {
// [한글] TIFF 저장기 (여러 쪽 TIFF). IFD 항목 자료형 번호와, 한 스트립의 목표 크기(64KB).
const int32_t TYPE_SHORT = 3;
const int32_t TYPE_LONG = 4;
const int32_t TYPE_RATIONAL = 5;
const int32_t STRIP_TARGET_BYTES = 64 * 1024;

// [한글] IFD 항목 하나: 태그, 자료형, 개수, 값(또는 값이 있는 위치).
struct Entry {
    int32_t tag;
    int32_t type;
    int64_t count;
    int64_t value; // inline value or offset
};
} // namespace

// [한글] compression: 0 무압축, 1 LZW(가로 차분 예측기 2 사용), 2 PackBits (파일에는 태그 값 1/5/32773 으로 적음). dpi 가 0 이하이면 96.
TiffWriter::TiffWriter(int32_t compression, int32_t dpi) : compression_(compression), dpi_(dpi > 0 ? dpi : 96) {
    out_.u8('I');
    out_.u8('I');
    out_.u16le(42);
    nextIfdLinkPos_ = out_.size();
    out_.u32le(0);
}

// [한글] 쪽 하나를 24비트 RGB 로, 행들을 스트립으로 나눠 압축한다. 파일에는 아직 쓰지 않는다.
EncodedPage TiffWriter::encodePage(const raster::Bitmap& bmp) const {
    int32_t w = bmp.width();
    int32_t h = bmp.height();
    int32_t rowBytes = w * 3;
    int32_t rowsPerStrip = STRIP_TARGET_BYTES / rowBytes;
    if (rowsPerStrip < 1) rowsPerStrip = 1;
    if (rowsPerStrip > h) rowsPerStrip = h;
    const std::vector<int32_t>& px = bmp.pixels();

    EncodedPage page;
    page.width = w;
    page.height = h;
    page.rowsPerPart = rowsPerStrip;
    for (int32_t y0 = 0; y0 < h; y0 += rowsPerStrip) {
        int32_t rows = y0 + rowsPerStrip <= h ? rowsPerStrip : h - y0;
        std::vector<uint8_t> raw;
        raw.reserve(static_cast<size_t>(rows) * rowBytes);
        for (int32_t y = y0; y < y0 + rows; y++) {
            int32_t pr = 0, pg = 0, pb = 0;
            for (int32_t x = 0; x < w; x++) {
                int32_t p = px[static_cast<size_t>(y) * w + x];
                int32_t a = (p >> 24) & 0xFF;
                int32_t r = (p >> 16) & 0xFF;
                int32_t g = (p >> 8) & 0xFF;
                int32_t b = p & 0xFF;
                if (a != 0xFF) {
                    r = (r * a + 255 * (255 - a) + 127) / 255;
                    g = (g * a + 255 * (255 - a) + 127) / 255;
                    b = (b * a + 255 * (255 - a) + 127) / 255;
                }
                if (compression_ == COMPRESSION_LZW) { // horizontal differencing (Predictor 2)
                    raw.push_back(static_cast<uint8_t>((r - pr) & 0xFF));
                    raw.push_back(static_cast<uint8_t>((g - pg) & 0xFF));
                    raw.push_back(static_cast<uint8_t>((b - pb) & 0xFF));
                    pr = r;
                    pg = g;
                    pb = b;
                } else {
                    raw.push_back(static_cast<uint8_t>(r));
                    raw.push_back(static_cast<uint8_t>(g));
                    raw.push_back(static_cast<uint8_t>(b));
                }
            }
        }
        std::vector<uint8_t> data;
        if (compression_ == COMPRESSION_LZW) data = lzw(raw);
        else if (compression_ == COMPRESSION_PACKBITS) data = packBits(raw, rowBytes);
        else data.swap(raw);
        page.parts.push_back(std::move(data));
    }
    return page;
}

// [한글] 압축한 쪽 하나를 파일에 붙이고 그 쪽의 IFD 를 쓴다.
// 쪽 번호(PageNumber) 태그의 위치를 기억해 두었다가 finish 에서 전체 쪽 수를 채운다.
void TiffWriter::append(const EncodedPage& page) {
    int32_t w = page.width;
    int32_t h = page.height;
    int32_t rowsPerStrip = page.rowsPerPart;
    std::vector<int64_t> stripOffsets;
    std::vector<int64_t> stripCounts;
    for (const std::vector<uint8_t>& data : page.parts) {
        if ((out_.size() & 1) != 0) out_.u8(0); // keep word alignment
        stripOffsets.push_back(out_.size());
        stripCounts.push_back(static_cast<int64_t>(data.size()));
        out_.bytes(data);
    }

    // Out-of-line values: BitsPerSample, resolutions, strip arrays.
    if ((out_.size() & 1) != 0) out_.u8(0);
    int32_t bitsPos = out_.size();
    out_.u16le(8);
    out_.u16le(8);
    out_.u16le(8);
    int32_t xresPos = out_.size();
    out_.u32le(dpi_);
    out_.u32le(1);
    int32_t yresPos = out_.size();
    out_.u32le(dpi_);
    out_.u32le(1);
    int32_t n = static_cast<int32_t>(stripOffsets.size());
    int64_t offsetsValue = stripOffsets[0];
    int64_t countsValue = stripCounts[0];
    if (n > 1) {
        offsetsValue = out_.size();
        for (int64_t v : stripOffsets) out_.u32le(v);
        countsValue = out_.size();
        for (int64_t v : stripCounts) out_.u32le(v);
    }

    int32_t compressionTag = compression_ == COMPRESSION_LZW ? 5 : (compression_ == COMPRESSION_PACKBITS ? 32773 : 1);
    std::vector<Entry> entries;
    entries.push_back({254, TYPE_LONG, 1, 2}); // NewSubfileType: page of a multi-page document
    entries.push_back({256, TYPE_LONG, 1, w});
    entries.push_back({257, TYPE_LONG, 1, h});
    entries.push_back({258, TYPE_SHORT, 3, bitsPos});
    entries.push_back({259, TYPE_SHORT, 1, compressionTag});
    entries.push_back({262, TYPE_SHORT, 1, 2}); // RGB
    entries.push_back({273, TYPE_LONG, n, offsetsValue});
    entries.push_back({277, TYPE_SHORT, 1, 3});
    entries.push_back({278, TYPE_LONG, 1, rowsPerStrip});
    entries.push_back({279, TYPE_LONG, n, countsValue});
    entries.push_back({282, TYPE_RATIONAL, 1, xresPos});
    entries.push_back({283, TYPE_RATIONAL, 1, yresPos});
    entries.push_back({284, TYPE_SHORT, 1, 1}); // chunky
    entries.push_back({296, TYPE_SHORT, 1, 2}); // inch
    entries.push_back({297, TYPE_SHORT, 2, 0}); // PageNumber, patched in finish()
    if (compression_ == COMPRESSION_LZW) entries.push_back({317, TYPE_SHORT, 1, 2});

    if ((out_.size() & 1) != 0) out_.u8(0);
    int32_t ifdPos = out_.size();
    out_.patchU32le(nextIfdLinkPos_, ifdPos);
    out_.u16le(static_cast<int32_t>(entries.size()));
    for (const Entry& e : entries) {
        out_.u16le(e.tag);
        out_.u16le(e.type);
        out_.u32le(e.count);
        if (e.tag == 297) {
            pageNumberPos_.push_back(out_.size());
            out_.u32le(0);
        } else if (e.type == TYPE_SHORT && e.count == 1) {
            out_.u16le(static_cast<int32_t>(e.value));
            out_.u16le(0);
        } else {
            out_.u32le(e.value);
        }
    }
    nextIfdLinkPos_ = out_.size();
    out_.u32le(0);
}

// [한글] 모든 쪽의 PageNumber 에 (쪽 번호, 전체 쪽 수)를 채우고 파일 바이트를 돌려준다. 쪽이 없으면 InvalidArgument.
std::vector<uint8_t> TiffWriter::finish() {
    if (pageNumberPos_.empty()) {
        throw HwpException(ErrorCode::InvalidArgument, "TIFF needs at least one page");
    }
    int32_t total = static_cast<int32_t>(pageNumberPos_.size());
    for (int32_t i = 0; i < total; i++) {
        // Two SHORTs packed in the value field: page index, total pages.
        out_.patchU32le(pageNumberPos_[i], static_cast<int64_t>(i) | (static_cast<int64_t>(total) << 16));
    }
    return out_.take();
}

// [한글] TIFF LZW 압축 (높은 비트부터, 9~12비트 코드, 256=CLEAR, 257=EOI).
// 코드 폭은 libtiff 와 같이 디코더 기준 '한 단계 일찍' 늘린다. 사전이 차면 CLEAR 를 내고 다시 시작한다.
std::vector<uint8_t> TiffWriter::lzw(const std::vector<uint8_t>& data) {
    const int32_t CLEAR = 256;
    const int32_t EOI = 257;
    const int32_t HASH_BITS = 14;  // four times the 4096 codes
    const int32_t HASH_SIZE = 1 << HASH_BITS;
    std::vector<int32_t> hashKey(HASH_SIZE, -1);
    std::vector<int32_t> hashCode(HASH_SIZE, 0);
    std::vector<uint8_t> out;
    out.reserve(data.size() / 2 + 16);
    int64_t acc = 0;
    int32_t accBits = 0;
    int32_t width = 9;
    int32_t next = 258;

    auto emit = [&](int32_t code) {
        acc = (acc << width) | code;
        accBits += width;
        while (accBits >= 8) {
            out.push_back(static_cast<uint8_t>((acc >> (accBits - 8)) & 0xFF));
            accBits -= 8;
        }
        acc &= (1LL << accBits) - 1;
    };

    emit(CLEAR);
    if (data.empty()) {
        emit(EOI);
        if (accBits > 0) out.push_back(static_cast<uint8_t>((acc << (8 - accBits)) & 0xFF));
        return out;
    }
    int32_t prefix = data[0] & 0xFF;
    for (size_t i = 1; i < data.size(); i++) {
        int32_t c = data[i] & 0xFF;
        int32_t key = (prefix << 8) | c;
        int32_t h = static_cast<int32_t>((static_cast<int64_t>(key) * 2654435761LL >> (32 - HASH_BITS)) & (HASH_SIZE - 1));
        while (hashKey[h] != -1 && hashKey[h] != key) h = (h + 1) & (HASH_SIZE - 1);
        if (hashKey[h] == key) {
            prefix = hashCode[h];
            continue;
        }
        emit(prefix);
        hashKey[h] = key;
        hashCode[h] = next++;
        // Same width schedule as libtiff's encoder ("early change" seen from the decoder).
        if (next == 512) width = 10;
        else if (next == 1024) width = 11;
        else if (next == 2048) width = 12;
        else if (next == 4094) {
            emit(CLEAR);
            std::fill(hashKey.begin(), hashKey.end(), -1);
            next = 258;
            width = 9;
        }
        prefix = c;
    }
    emit(prefix);
    emit(EOI);
    if (accBits > 0) out.push_back(static_cast<uint8_t>((acc << (8 - accBits)) & 0xFF));
    return out;
}

// [한글] PackBits 압축 (같은 바이트 연속은 반복 코드, 나머지는 그대로). 연속은 행을 넘지 않는다 (TIFF 6.0 9장).
std::vector<uint8_t> TiffWriter::packBits(const std::vector<uint8_t>& data, int32_t rowBytes) {
    std::vector<uint8_t> out;
    out.reserve(data.size() + data.size() / 64 + 16);
    // PackBits runs must not cross rows (TIFF 6.0 section 9).
    for (size_t row = 0; row < data.size(); row += static_cast<size_t>(rowBytes)) {
        size_t end = row + static_cast<size_t>(rowBytes);
        if (end > data.size()) end = data.size();
        size_t i = row;
        while (i < end) {
            size_t run = 1;
            while (i + run < end && run < 128 && data[i + run] == data[i]) run++;
            if (run >= 2) {
                out.push_back(static_cast<uint8_t>(257 - static_cast<int32_t>(run))); // -(run-1)
                out.push_back(data[i]);
                i += run;
            } else {
                size_t lit = 1;
                while (i + lit < end && lit < 128) {
                    if (i + lit + 1 < end && data[i + lit] == data[i + lit + 1]) break;
                    lit++;
                }
                out.push_back(static_cast<uint8_t>(lit - 1));
                out.insert(out.end(), data.begin() + static_cast<int64_t>(i), data.begin() + static_cast<int64_t>(i + lit));
                i += lit;
            }
        }
    }
    return out;
}

} // namespace codec
} // namespace hwpimg
