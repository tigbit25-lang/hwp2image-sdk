// Copyright (c) 2026 Wonki Moon
// SPDX-License-Identifier: PolyForm-Noncommercial-1.0.0
// Noncommercial use only; commercial use needs a separate license. See LICENSE.

#include "hwpimg/font/FontInfoReader.h"

#include "hwpimg/HwpException.h"
#include "hwpimg/font/TrueTypeFont.h"
#include "hwpimg/io/ByteReader.h"
#include "hwpimg/io/RandomAccessFile.h"

namespace hwpimg {
namespace font {

using io::ByteReader;
using io::RandomAccessFile;

namespace {

// [한글] 글꼴 파일의 이름과 스타일만 빠르게 읽는다 (글꼴 폴더를 등록할 때; 전체는 처음 쓸 때 읽음).
const int64_t TAG_TTCF = 0x74746366LL;  // 'ttcf'
const int64_t TAG_TRUE = 0x74727565LL;  // 'true'
const int64_t SFNT_V1 = 0x00010000LL;
const int64_t TAG_NAME = 0x6E616D65LL;  // 'name'
const int64_t TAG_HEAD = 0x68656164LL;  // 'head'
const int64_t TAG_OS2 = 0x4F532F32LL;   // 'OS/2'
const int64_t TAG_GLYF = 0x676C7966LL;  // 'glyf'
const int32_t MAX_TABLE_READ = 1024 * 1024;

// Reads `length` bytes at `offset`, or an empty buffer when the range is not in the file.
// [한글] 파일에서 테이블 하나를 읽는다 (1MB 상한).
std::vector<uint8_t> readTable(RandomAccessFile& file, int64_t offset, int64_t length) {
    if (length <= 0 || length > MAX_TABLE_READ) return std::vector<uint8_t>();
    return file.read(offset, static_cast<int32_t>(length));
}

// [한글] base 위치의 글꼴 하나에서 계열 이름들, 굵게/기울임, TrueType 외곽선 여부를 읽는다. 읽을 수 없으면 false.
bool readFace(RandomAccessFile& file, int64_t base, FontFaceInfo& info) {
    std::vector<uint8_t> header = readTable(file, base, 12);
    if (header.empty()) return false;
    int64_t version = ByteReader::u32beAt(header, 0);
    if (version != SFNT_V1 && version != TAG_TRUE) return false;  // CFF (.otf) and others
    int32_t numTables = ByteReader::u16beAt(header, 4);
    std::vector<uint8_t> dir = readTable(file, base + 12, 16LL * numTables);
    if (dir.empty()) return false;
    int64_t nameOff = -1, nameLen = 0, headOff = -1, os2Off = -1, os2Len = 0;
    bool hasGlyf = false;
    for (int32_t i = 0; i < numTables; i++) {
        int64_t tag = ByteReader::u32beAt(dir, 16LL * i);
        int64_t off = ByteReader::u32beAt(dir, 16LL * i + 8);
        int64_t len = ByteReader::u32beAt(dir, 16LL * i + 12);
        if (tag == TAG_NAME) { nameOff = off; nameLen = len; }
        else if (tag == TAG_HEAD) { headOff = off; }
        else if (tag == TAG_OS2) { os2Off = off; os2Len = len; }
        else if (tag == TAG_GLYF) { hasGlyf = true; }
    }
    if (!hasGlyf || nameOff < 0) return false;
    std::vector<uint8_t> name = readTable(file, nameOff, nameLen);
    if (name.empty()) return false;
    TrueTypeFont::parseNames(name, 0, nameLen, info.familyNames, info.fullNames);
    if (info.familyNames.empty()) return false;
    if (headOff >= 0) {
        std::vector<uint8_t> head = readTable(file, headOff, 54);
        if (!head.empty()) {
            int32_t macStyle = ByteReader::u16beAt(head, 44);
            info.bold = (macStyle & 1) != 0;
            info.italic = (macStyle & 2) != 0;
        }
    }
    if (os2Off >= 0 && os2Len >= 64) {
        std::vector<uint8_t> os2 = readTable(file, os2Off, 64);
        if (!os2.empty()) {
            int32_t weight = ByteReader::u16beAt(os2, 4);
            int32_t fsSelection = ByteReader::u16beAt(os2, 62);
            if ((fsSelection & 1) != 0) info.italic = true;
            if ((fsSelection & 0x20) != 0 || weight >= 600) info.bold = true;
        }
    }
    return true;
}

} // namespace

// [한글] 파일 안 모든 글꼴의 정보 (TTC 는 최대 256개). 글꼴이 아니거나 깨진 글꼴은 건너뛴다.
std::vector<FontFaceInfo> FontInfoReader::read(const std::string& path) {
    std::vector<FontFaceInfo> faces;
    RandomAccessFile file(path);
    std::vector<uint8_t> header = file.read(0, 12);
    if (header.size() < 12) return faces;
    std::vector<int64_t> offsets;
    if (ByteReader::u32beAt(header, 0) == TAG_TTCF) {
        int64_t count = ByteReader::u32beAt(header, 8);
        if (count <= 0 || count > 256) return faces;
        std::vector<uint8_t> table = readTable(file, 12, 4 * count);
        if (table.empty()) return faces;
        for (int64_t i = 0; i < count; i++) offsets.push_back(ByteReader::u32beAt(table, 4 * i));
    } else {
        offsets.push_back(0);
    }
    for (size_t i = 0; i < offsets.size(); i++) {
        FontFaceInfo info;
        info.faceIndex = static_cast<int32_t>(i);
        try {
            if (readFace(file, offsets[i], info)) faces.push_back(info);
        } catch (const HwpException&) {
            // Damaged face: skip it.
        }
    }
    return faces;
}

} // namespace font
} // namespace hwpimg
