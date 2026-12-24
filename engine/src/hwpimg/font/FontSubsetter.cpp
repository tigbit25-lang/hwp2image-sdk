// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/font/FontSubsetter.h"

#include "hwpimg/codec/ByteWriter.h"
#include "hwpimg/io/ByteReader.h"

#include <algorithm>
#include <cstring>
#include <string>

namespace hwpimg {
namespace font {

namespace {

// [한글] 벡터 PDF 에 넣을 글꼴 부분집합 만들기 (쓴 글리프만 남긴 TrueType). 출력 테이블 하나.
struct Table {
    std::string tag;
    std::vector<uint8_t> data;
};

// [한글] TrueType 테이블 체크섬 (4바이트 빅엔디언 합).
int64_t checksum(const std::vector<uint8_t>& d) {
    uint32_t sum = 0;
    for (size_t i = 0; i < d.size(); i += 4) {
        uint32_t v = 0;
        for (size_t k = 0; k < 4; k++) v = (v << 8) | (i + k < d.size() ? d[i + k] : 0);
        sum += v;
    }
    return sum;
}

// [한글] 원본 테이블을 그대로 복사 (없으면 빈 벡터).
std::vector<uint8_t> copyTable(const TrueTypeFont& font, const char* tag) {
    int64_t len = 0;
    int64_t at = font.table(tag, len);
    if (at < 0 || len <= 0 || at + len > static_cast<int64_t>(font.data().size())) return {};
    return std::vector<uint8_t>(font.data().begin() + at, font.data().begin() + at + len);
}

// [한글] 빅엔디언 16/32비트 값을 그 자리에 쓴다.
void put16(std::vector<uint8_t>& d, size_t at, int32_t v) {
    if (at + 2 > d.size()) return;
    d[at] = static_cast<uint8_t>((v >> 8) & 0xFF);
    d[at + 1] = static_cast<uint8_t>(v & 0xFF);
}

void put32(std::vector<uint8_t>& d, size_t at, int64_t v) {
    if (at + 4 > d.size()) return;
    for (int k = 0; k < 4; k++) d[at + static_cast<size_t>(k)] = static_cast<uint8_t>((v >> (24 - 8 * k)) & 0xFF);
}

} // namespace

// [한글] glyphs 에 든 글리프(+0번, 복합 글리프의 부품)만 남긴 글꼴 파일을 만든다.
// 글리프 번호는 바꾸지 않고 나머지 글리프를 빈 것으로 둔다 (PDF 의 글리프 번호가 그대로 맞도록).
// glyf/loca 를 다시 쓰고 head 의 loca 형식과 체크섬 조정값을 고친다. cmap 은 빈 것을 넣는다 (PDF 는 글리프 번호로 찾음).
std::vector<uint8_t> FontSubsetter::subset(const TrueTypeFont& font, const std::set<int32_t>& glyphs) {
    // Close the set over composite glyph components.
    std::set<int32_t> keep(glyphs);
    keep.insert(0);
    std::vector<int32_t> todo(keep.begin(), keep.end());
    while (!todo.empty()) {
        int32_t g = todo.back();
        todo.pop_back();
        std::vector<int32_t> parts;
        font.components(g, parts);
        for (int32_t c : parts) {
            if (c >= 0 && c < font.numGlyphs() && keep.insert(c).second) todo.push_back(c);
        }
    }

    // glyf with only the kept outlines; loca in the long format.
    std::vector<uint8_t> glyf;
    std::vector<uint8_t> loca;
    const std::vector<uint8_t>& src = font.data();
    auto locaPut = [&loca](size_t v) {
        for (int k = 0; k < 4; k++) loca.push_back(static_cast<uint8_t>((v >> (24 - 8 * k)) & 0xFF));
    };
    for (int32_t g = 0; g < font.numGlyphs(); g++) {
        locaPut(glyf.size());
        int64_t start = 0, end = 0;
        if (keep.count(g) == 0 || !font.glyphBytes(g, start, end)) continue;
        glyf.insert(glyf.end(), src.begin() + start, src.begin() + end);
        while (glyf.size() % 4 != 0) glyf.push_back(0);
    }
    locaPut(glyf.size());

    std::vector<Table> tables;
    std::vector<uint8_t> head = copyTable(font, "head");
    put32(head, 8, 0);       // checkSumAdjustment, set below
    put16(head, 50, 1);      // indexToLocFormat: long
    const char* copied[] = {"OS/2", "cvt ", "fpgm", "hhea", "hmtx", "maxp", "name", "prep"};
    for (const char* tag : copied) {
        std::vector<uint8_t> d = copyTable(font, tag);
        if (!d.empty()) tables.push_back({tag, std::move(d)});
    }
    // An empty Windows Unicode cmap: PDF addresses glyphs by index, but readers expect the table.
    codec::ByteWriter cmap;
    cmap.u16be(0);       // version
    cmap.u16be(1);       // one subtable
    cmap.u16be(3);       // platform: Windows
    cmap.u16be(1);       // encoding: Unicode BMP
    cmap.u32be(12);      // offset
    cmap.u16be(4);       // format 4
    cmap.u16be(24);      // length
    cmap.u16be(0);       // language
    cmap.u16be(2);       // segCountX2
    cmap.u16be(2);       // searchRange
    cmap.u16be(0);       // entrySelector
    cmap.u16be(0);       // rangeShift
    cmap.u16be(0xFFFF);  // endCode
    cmap.u16be(0);       // reservedPad
    cmap.u16be(0xFFFF);  // startCode
    cmap.u16be(1);       // idDelta
    cmap.u16be(0);       // idRangeOffset
    tables.push_back({"cmap", cmap.take()});
    tables.push_back({"glyf", std::move(glyf)});
    tables.push_back({"head", head});
    tables.push_back({"loca", std::move(loca)});
    // post format 3: no glyph names.
    std::vector<uint8_t> post = copyTable(font, "post");
    if (post.size() >= 32) {
        post.resize(32);
        put32(post, 0, 0x00030000);
        tables.push_back({"post", std::move(post)});
    }
    std::sort(tables.begin(), tables.end(), [](const Table& a, const Table& b) { return a.tag < b.tag; });

    int32_t n = static_cast<int32_t>(tables.size());
    int32_t entrySelector = 0;
    while ((2 << entrySelector) <= n) entrySelector++;
    int32_t searchRange = 16 << entrySelector;
    codec::ByteWriter out;
    out.u32be(0x00010000);
    out.u16be(n);
    out.u16be(searchRange);
    out.u16be(entrySelector);
    out.u16be(n * 16 - searchRange);
    int64_t offset = 12 + 16LL * n;
    size_t headOffset = 0;
    for (const Table& t : tables) {
        for (char c : t.tag) out.u8(c);
        out.u32be(checksum(t.data));
        out.u32be(offset);
        out.u32be(static_cast<int64_t>(t.data.size()));
        if (t.tag == "head") headOffset = static_cast<size_t>(offset);
        offset += (static_cast<int64_t>(t.data.size()) + 3) / 4 * 4;
    }
    for (const Table& t : tables) {
        out.bytes(t.data);
        for (size_t pad = t.data.size(); pad % 4 != 0; pad++) out.u8(0);
    }
    std::vector<uint8_t> file = out.take();
    put32(file, headOffset + 8, (0xB1B0AFBALL - checksum(file)) & 0xFFFFFFFFLL);
    return file;
}

} // namespace font
} // namespace hwpimg
